#include "loop.hpp"
#include <algorithm>
#include <cmath>

namespace rdsim {
namespace {
struct Lcg {
    unsigned x;
    double unit() { // [0, 1)
        x = 1664525u * x + 1013904223u;
        return double(x) / 4294967296.0;
    }
};
// Independent periodic virtual clock with bounded deterministic jitter (|offset| <= jitter * period).
struct Clock {
    Ns base{}, period{}, next{};
    double jitter{};
    Lcg rng{1};
    std::uint64_t k{};
    void begin(Ns b, Ns p, double j, unsigned seed) {
        base = next = b;
        period = p;
        jitter = j;
        rng = {seed};
        k = 0;
    }
    void advance() {
        ++k;
        const double offset = jitter * double(period) * (2 * rng.unit() - 1);
        next = Ns(static_cast<long long>(base + k * period) + std::llround(offset));
    }
};
Header stamp(Source source, Id seq, Ns t, Session s) {
    return {schema, source, s.epoch, seq, t, t, s.clock, s.config, 0, Frame::vehicle, Sign::left};
}
AdapterCapabilities benchCaps(Id revision) {
    AdapterCapabilities c{};
    c.version = schema;
    c.revision = revision;
    c.adapter = 9;
    c.build = 77;
    c.provenance = Provenance::SYNTHETIC;
    c.layout = Layout::fourFrontSteer;
    c.frame = Frame::vehicle;
    c.sign = Sign::left;
    c.supported = bench;
    c.valid = true;
    for (unsigned i = 0; i < fieldCount; ++i)
        if (bench & tel(i + 1)) {
            c.units[i] = registry[i].unit;
            c.semantics[i] = i + 1;
        }
    return c;
}
// Bench producer: echoes the latest input record unchanged (A01), TEL-03 range, TEL-42 time, TEL-45.
TelemetryFrame benchFrame(Id seq, Ns t, Session s, Id revision, Ns period, const InputFrame& echo, double rotation,
                          bool contradict) {
    TelemetryFrame f{};
    f.header = stamp(Source::telemetry, seq, t, s);
    f.capabilityRevision = revision;
    f.adapter = 9;
    f.build = 77;
    f.physicsSeq = seq;
    f.layout = Layout::fourFrontSteer;
    f.stepSeconds = double(period) / 1e9;
    f.nativePeriod = period;
    f.present = f.valid = bench;
    const auto sample = [](Payload v, Ns at) { return Sample{v, at, Quality::verified, Provenance::SYNTHETIC, 31}; };
    f.fields[0][0] = sample(contradict ? -echo.rimRad - 0.25 : echo.rimRad, echo.header.sampled);
    f.fields[1][0] = sample(echo.velocity, echo.header.sampled);
    f.fields[2][0] = sample(rotation, t);
    f.fields[41][0] = sample(Id{t}, t);
    f.fields[44][0] = sample(true, t);
    return f;
}
struct Publication {
    double value{};
    Ns expiry{}, at{};
};
} // namespace

RimState integrate(const Plant& p, double h, RimState r, double torque, double hand) noexcept {
    const double accel =
        (torque + hand - p.viscous * r.speed - p.coulomb * std::clamp(r.speed / p.coulombSpeed, -1.0, 1.0)) /
        p.inertia;
    r.speed += h * accel; // Semi-implicit (symplectic) Euler: velocity first, then position.
    r.angle += h * r.speed;
    if (std::abs(r.angle) > p.travel) {
        r.angle = std::copysign(p.travel, r.angle);
        if (r.speed * r.angle > 0)
            r.speed = 0;
    }
    return r;
}

Metrics run(const Spec& s) {
    Metrics m{};
    ConfigError error;
    const auto sessionConfig = ConfigSnapshot::load(s.session, error);
    if (!sessionConfig) {
        m.setup = 1;
        return m;
    }
    const auto solverConfig = SolverConfig::load(s.solver, error);
    if (!solverConfig) {
        m.setup = 2;
        return m;
    }
    auto solver = TierASolver::create(*solverConfig, sessionConfig->get(), error);
    if (!solver) {
        m.setup = 3;
        return m;
    }
    std::optional<OscillationDetector> detector;
    if (!s.detector.empty()) {
        const auto d = DetectorConfig::load(s.detector, error);
        if (!d) {
            m.setup = 4;
            return m;
        }
        detector.emplace(*d);
    }
    const auto& cfg = sessionConfig->get();
    MockSession session(*sessionConfig);
    Session id{1, 33, cfg.revision};
    const auto caps = benchCaps(cfg.capabilityRevision);
    const Policy policy{Tier::A, Context::benchMock};
    const Plant& p = s.plant;
    const Ns end = origin + s.duration, lateFrom = end - std::min(lateSpan, s.duration);
    const auto active = [&](Inject k, Ns t) {
        for (unsigned i = 0; i < s.injectionCount; ++i) {
            const auto& j = s.injections[i];
            if (j.kind == k && origin + j.from <= t && t < origin + j.until)
                return true;
        }
        return false;
    };
    const auto period = [](unsigned hz) { return Ns(1'000'000'000ull / hz); };
    Clock input, telemetry, solve, watch, sink;
    input.begin(origin, period(s.inputHz), s.jitter, s.seed * 7 + 1);
    telemetry.begin(origin, period(s.telemetryHz), s.jitter, s.seed * 11 + 2);
    solve.begin(origin, period(s.solverHz), s.jitter, s.seed * 19 + 3);
    watch.begin(origin + period(s.watchdogHz), period(s.watchdogHz), s.jitter, s.seed * 23 + 4);
    sink.begin(origin, period(s.sinkHz), s.jitter, s.seed * 29 + 5);
    Ns grid = origin + s.step;
    const double h = double(s.step) / 1e9;
    const double alpha = p.lag > 0 ? 1 - std::exp(-h / p.lag) : 1;
    double theta = s.theta0, omega = s.omega0, torque = 0, applied = 0, used = 0;
    std::array<std::pair<Ns, double>, 1024> line{};
    std::size_t head = 0, size = 0;
    InputFrame in{};
    TelemetryFrame tframe{};
    bool haveInput = false, haveTelemetry = false, rearmPending = false, faulted = false, sinkHealthy = true;
    Id inputSeq = 0, telemetrySeq = 0, acceptedIn = 0, acceptedTel = 0;
    double previousAngle = 0, lastLimited = 0;
    Ns previousTime = 0, lastAccept = 0;
    Lcg noise{s.seed * 13 + 5}, drops{s.seed * 17 + 3};
    std::array<Publication, 16> pending{};
    std::size_t front = 0, queued = 0;
    Publication current{};
    int truth = 0;
    const double sign0 = s.theta0 < 0 ? -1.0 : 1.0;
    m.minSigned = s.theta0 * sign0;
    const double slew = cfg.slew.perSecond;
    unsigned rearmsDone = 0;

    const auto signals = [&](Ns t) {
        return Signals{!active(Inject::disconnect, t), !active(Inject::focusLoss, t), !active(Inject::ownershipLoss, t),
                       active(Inject::pause, t),       active(Inject::emergency, t), sinkHealthy};
    };
    const auto publish = [&](Ns t, double value, Ns expiry) {
        if (queued == pending.size()) {
            m.setup = 9; // bounded queue overflow is a harness defect, never silently dropped
            return;
        }
        pending[(front + queued++) % pending.size()] = {value, expiry, t + s.processing};
    };
    const auto noteFault = [&](Ns t) {
        if (!faulted && session.frame().mode == Mode::fault) {
            faulted = true;
            m.fault = session.frame().fault;
            m.faultAt = m.zeroRequestedAt = t;
        }
    };
    const auto logEvent = [&](EventKind kind, Ns t) {
        const auto& f = session.frame();
        m.eventLog.push_back({kind, t, id.epoch, f.header.epoch, cfg.revision, f.fault, f.mode});
        ++m.events;
    };
    const auto accept = [&](Ns t) {
        acceptedIn = in.header.seq;
        acceptedTel = tframe.header.seq;
        lastLimited = 0;
        lastAccept = t;
        if (s.record)
            m.samples.emplace_back(in.header.sampled, in.velocity);
        if (detector)
            detector->observe(in.header.sampled, in.velocity);
    };

    for (;;) {
        Ns t = grid;
        int which = 0; // Ties keep the earlier entry: grid, sink, watchdog, input, telemetry, solver, publication.
        const auto consider = [&](Ns time, int event) {
            if (time < t) {
                t = time;
                which = event;
            }
        };
        if (!s.sinkLast)
            consider(sink.next, 2);
        if (s.watchdog)
            consider(watch.next, 3);
        consider(input.next, 4);
        consider(telemetry.next, 5);
        consider(solve.next, 6);
        if (queued)
            consider(pending[front].at, 7);
        if (s.sinkLast)
            consider(sink.next, 2);
        if (t > end || m.setup)
            break;
        switch (which) {
        case 0: { // Plant: integrate [t - h, t) holding the actuator state from the interval onset (ZOH).
            const Ns from = t - s.step;
            while (size && line[head].first <= from) {
                applied = line[head].second;
                head = (head + 1) % line.size();
                --size;
            }
            if (!active(Inject::actuatorStuck, from))
                used = active(Inject::actuatorZero, from) ? 0.0 : applied;
            torque += alpha * (p.scale * used - torque);
            double hand = 0;
            const auto& d = s.disturbance;
            if (d.amplitude != 0 && from >= origin + d.onset && from < origin + d.onset + d.duration)
                hand = d.amplitude * std::sin(6.283185307179586 * d.frequency * double(from - origin - d.onset) / 1e9);
            const auto next = integrate(p, h, {theta, omega}, torque, hand);
            m.stopHits += std::abs(next.angle) == p.travel;
            theta = next.angle;
            omega = next.speed;
            m.maxAngle = std::max(m.maxAngle, std::abs(theta));
            m.maxSpeed = std::max(m.maxSpeed, std::abs(omega));
            m.minSigned = std::min(m.minSigned, theta * sign0);
            if (std::abs(omega) > labelBand)
                m.settleAt = t;
            const int now = omega > labelBand ? 1 : omega < -labelBand ? -1 : truth;
            if (truth && now != truth && t >= lateFrom)
                ++m.crossingsLate;
            truth = now;
            if (t >= origin + earlyFrom && t <= origin + earlyTo)
                m.peakEarly = std::max(m.peakEarly, std::abs(omega));
            if (t >= lateFrom)
                m.peakLate = std::max(m.peakLate, std::abs(omega));
            grid += s.step;
            break;
        }
        case 2: { // Mock sink: the output owner refuses expired output on its own clock.
            ++m.sinkTicks;
            double out = 0;
            if (current.value != 0 && t < current.expiry)
                out = current.value;
            else if (current.value != 0) {
                ++m.sinkRefused;
                if (!m.sinkRefusedAt)
                    m.sinkRefusedAt = t;
            }
            if (out != 0 && t >= current.expiry)
                ++m.sinkNonzeroAfterExpiry;
            if (sinkHealthy && active(Inject::sinkFail, t)) {
                m.sinkRetries += s.sinkRetries; // Bounded retries all fail, then terminal: no retry storm.
                sinkHealthy = false;
                m.sinkFailed = 1;
            } else if (sinkHealthy) {
                if (size == line.size()) {
                    m.setup = 9;
                    break;
                }
                line[(head + size++) % line.size()] = {t + p.delay, out};
                if (out == 0 && m.zeroRequestedAt && !m.sinkZeroAt)
                    m.sinkZeroAt = t;
            }
            sink.advance();
            break;
        }
        case 3: { // Watchdog services the session on its own clock (same single caller, see report 11).
            if (!active(Inject::watchdogStall, t)) {
                const auto mode = session.frame().mode;
                if ((mode == Mode::armed || mode == Mode::active) && !session.tick(t, signals(t))) {
                    noteFault(t);
                    publish(t, 0, 0);
                }
            }
            watch.advance();
            break;
        }
        case 4: { // Input producer: measured angle, finite-difference velocity over the actual interval.
            const bool drop = s.drop > 0 && drops.unit() < s.drop;
            if (!active(Inject::inputStall, t) && !drop) {
                double measured = theta + (s.noise > 0 ? s.noise * (2 * noise.unit() - 1) : 0);
                if (s.quantum > 0)
                    measured = std::trunc(measured / s.quantum) * s.quantum;
                measured = std::clamp(measured, -p.travel, p.travel);
                const double speed = previousTime ? (measured - previousAngle) / (double(t - previousTime) / 1e9) : 0;
                previousAngle = measured;
                previousTime = t;
                in = InputFrame{stamp(Source::input, ++inputSeq, t, id), measured / p.travel, measured, speed, 0, .5, 0,
                                std::nullopt, true};
                haveInput = true;
            }
            input.advance();
            break;
        }
        case 5: {
            if (!active(Inject::telemetryStall, t) && haveInput) {
                tframe = benchFrame(++telemetrySeq, t, id, cfg.capabilityRevision, telemetry.period, in, 2 * p.travel,
                                 active(Inject::contradiction, t));
                haveTelemetry = true;
            }
            telemetry.advance();
            break;
        }
        case 6: { // Solver evaluation tick.
            if (active(Inject::rearm, t) && session.frame().mode == Mode::fault && !rearmPending &&
                !rearmsDone) {
                rearmPending = true; // Explicit restoration: new epoch, fresh records, detector reset.
                ++rearmsDone;
                ++id.epoch;
                haveInput = haveTelemetry = false;
            }
            if (!active(Inject::solverStall, t) && haveInput && haveTelemetry) {
                const auto mode = session.frame().mode;
                const Signals sg = signals(t);
                if (mode == Mode::idle || (mode == Mode::fault && rearmPending)) {
                    const bool initial = mode == Mode::idle;
                    const bool ok = initial ? session.arm(t, sg, id, caps, policy, in, tframe)
                                           : session.rearm(t, sg, id, caps, policy, in, tframe);
                    if (ok) {
                        ++m.arms;
                        rearmPending = faulted = false;
                        if (detector && !initial)
                            detector->reset();
                        accept(t);
                        publish(t, 0, session.validUntil());
                    } else {
                        ++m.armRejections;
                        rearmPending = false;
                        logEvent(initial ? EventKind::armRejected : EventKind::rearmRejected, t);
                        noteFault(t);
                    }
                } else if (mode == Mode::armed || mode == Mode::active) {
                    ++m.evaluations;
                    const bool freshIn = in.header.seq != acceptedIn, freshTel = tframe.header.seq != acceptedTel;
                    const auto c = solver->candidate(t, id, in, tframe);
                    bool ok = false;
                    if (c.fault != Fault::none) {
                        ++m.candidateFaults;
                        session.inhibit(t, sg, c.fault);
                        logEvent(EventKind::inhibited, t);
                    } else {
                        for (std::size_t i = 0; i < termCount; ++i)
                            m.clipped[i] += c.evaluation.terms[i].clipped;
                        ok = freshIn && freshTel ? session.submit(t, sg, in, tframe, c.command, c.list())
                                                 : session.submit(t, sg, Hold{!freshIn, !freshTel}, in, tframe,
                                                                  c.command, c.list());
                    }
                    if (ok) {
                        ++m.accepted;
                        m.heldInput += !freshIn;
                        m.heldTelemetry += !freshTel;
                        const double limited = *session.frame().limited.read(Domain::NORMALIZED);
                        m.slewExcess = std::max(m.slewExcess, std::abs(limited - lastLimited) -
                                                                  slew * double(t - lastAccept) / 1e9);
                        m.maxCommand = std::max(m.maxCommand, std::abs(limited));
                        const Ns sampled = in.header.sampled;
                        const bool observeSample = freshIn;
                        acceptedIn = in.header.seq;
                        acceptedTel = tframe.header.seq;
                        lastLimited = limited;
                        lastAccept = t;
                        if (observeSample && s.record)
                            m.samples.emplace_back(sampled, in.velocity);
                        if (observeSample && detector) {
                            if (detector->observe(sampled, in.velocity) && !m.detectorAt) {
                                m.detectorAt = t;
                                if (s.detectorTrips) {
                                    session.inhibit(t, sg, Fault::oscillation);
                                    logEvent(EventKind::inhibited, t);
                                    ok = false;
                                }
                            }
                        }
                        if (ok) {
                            m.lastAccepted = t;
                            m.lastExpiry = session.validUntil();
                            publish(t, limited, m.lastExpiry);
                        }
                    }
                    if (!ok) {
                        noteFault(t);
                        if (session.frame().fault == Fault::number)
                            ++m.aggregateFaults;
                        publish(t, 0, 0);
                    }
                }
            }
            solve.advance();
            break;
        }
        case 7: {
            current = pending[front];
            front = (front + 1) % pending.size();
            --queued;
            break;
        }
        default:
            break;
        }
    }
    m.mode = session.frame().mode;
    if (m.fault == Fault::none)
        m.fault = session.frame().fault;
    m.finalAngle = theta;
    m.finalSpeed = omega;
    m.label = m.crossingsLate <= 2 && m.peakLate <= std::max(0.1, 0.5 * m.peakEarly) ? Label::stable
              : m.crossingsLate >= 6 && m.peakLate >= std::max(0.5 * m.peakEarly, 0.2)
                  ? Label::unstable
                  : Label::inconclusive;
    return m;
}
} // namespace rdsim
