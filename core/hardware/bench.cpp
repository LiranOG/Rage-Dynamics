// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 LiranOG
#include "bench.hpp"

namespace rd::bench {
bool Identity::valid() const noexcept {
    return instance != Key{} && product != Key{} && driver != Key{} && (vidPid & 65535u) && (vidPid >> 16);
}
bool Identity::queryKey() const noexcept {
    return valid() || (instance != Key{} && product == Key{} && driver == Key{} &&
                       (vidPid & 65535u) && (vidPid >> 16));
}
bool Identity::selects(const Identity& candidate) const noexcept {
    return queryKey() && candidate.valid() && instance == candidate.instance && vidPid == candidate.vidPid &&
           (product == Key{} || *this == candidate);
}
Evidence Snapshot::timing() const noexcept {
    return sampleUs && resolutionUs ? Evidence::declared : Evidence::unknown;
}
Word Snapshot::rejections() const noexcept {
    Word bad = 0;
    if (version != 1) bad |= reject::version;
    if (!device.valid()) bad |= reject::identity;
    if (!(flags & caps::attached)) bad |= reject::detached;
    if (flags & caps::excluded) bad |= reject::excluded;
    if (axes > axis.size()) bad |= reject::axisCount;
    if (effects > effect.size()) bad |= reject::effectCount;
    if (axes != reportedAxes) bad |= reject::axisMismatch;
    bool actuator = false;
    const Word checkedAxes = axes < axis.size() ? axes : static_cast<Word>(axis.size());
    for (Word i = 0; i < checkedAxes; ++i) {
        if (!(axis[i].object & 3u)) bad |= reject::axisObject;
        actuator |= axis[i].actuator();
        for (Word j = 0; j < i; ++j)
            if (axis[j].object == axis[i].object) bad |= reject::axisDuplicate;
    }
    const Word checkedEffects = effects < effect.size() ? effects : static_cast<Word>(effect.size());
    for (Word i = 0; i < checkedEffects; ++i) {
        if (effect[i].id == Key{} || !effect[i].family()) bad |= reject::effectInvalid;
        for (Word j = 0; j < i; ++j)
            if (effect[j].id == effect[i].id) bad |= reject::effectDuplicate;
    }
    if (!(flags & caps::forceFeedback) && (effects || actuator)) bad |= reject::ffInconsistent;
    return bad;
}
Word Snapshot::gaps() const noexcept {
    if (!(flags & caps::forceFeedback)) return gap::noForceFeedback;
    bool actuator = false;
    const Word checkedAxes = axes < axis.size() ? axes : static_cast<Word>(axis.size());
    for (Word i = 0; i < checkedAxes; ++i) actuator |= axis[i].actuator();
    return (effects ? 0u : gap::noEffects) | (actuator ? 0u : gap::noActuator);
}
// The data-path bit (flags & caps::userModePath) is deliberately absent from every predicate above. The vendor
// documents it as "data comes from a user-mode interface such as HID", not as a statement about the device.
Evidence Snapshot::inspect() const noexcept {
    if (rejections()) return Evidence::error;
    if (!(flags & caps::forceFeedback)) return Evidence::unsupported;
    return gaps() ? Evidence::unknown : Evidence::declared;
}
std::string ChallengeGate::text(Epoch epoch) { return "T0 READY " + std::to_string(epoch); }
Entry ChallengeGate::submit(std::string_view typed, Tick now) noexcept {
    if (used_) return Entry::reused;
    used_ = true;
    if (!epoch_ || epoch_ == UINT64_MAX || issued_ <= 0 || window_ <= 0 || window_ > INT64_MAX - issued_)
        return Entry::invalid;
    if (now < issued_) return Entry::early;
    if (now - issued_ >= window_) return Entry::late;
    try {
        return typed == text(epoch_) ? Entry::accepted : Entry::wrong;
    } catch (...) {
        return Entry::invalid;
    }
}
const char* name(Entry e) noexcept {
    switch (e) {
    case Entry::accepted: return "accepted";
    case Entry::early: return "early";
    case Entry::late: return "late";
    case Entry::wrong: return "wrong";
    case Entry::reused: return "reused";
    default: return "invalid";
    }
}
bool Selection::visit(const Identity& expected, const Identity& observed, bool sizeOk) noexcept {
    if (malformed || !sizeOk || visited >= 64 || !expected.queryKey()) {
        malformed = true;
        return false;
    }
    ++visited;
    if (observed.instance == expected.instance) {
        if (!expected.selects(observed) || matches) {
            malformed = true;
            return false;
        }
        ++matches;
    }
    return true;
}
bool append(Snapshot& s, Descriptor listed, Descriptor detail, bool validSizes) noexcept {
    if (!validSizes || listed != detail || listed.id == Key{} || !listed.family() ||
        s.effects >= s.effect.size()) return false;
    for (Word i = 0; i < s.effects; ++i)
        if (s.effect[i].id == listed.id) return false;
    s.effect[s.effects++] = listed;
    return true;
}
bool Journal::add(Call c) noexcept {
    if (count >= entries.size()) { dropped = true; return false; }
    entries[count++] = c;
    if (sink) sink->call(count, c);
    return true;
}
bool Cycle::fail(Step step) noexcept {
    if (!out_.firstFault) {
        out_.firstFault = step;
        note("fault_step", static_cast<std::uint64_t>(step));
    }
    phase_ = Phase::faulted;
    return false;
}
bool Cycle::run(Reader& io, Ownership* port, const Grant& permit, const Snapshot* prior) noexcept {
    if (std::this_thread::get_id() != owner_ || used_.exchange(true)) {
        cancel();
        return false;
    }
    const Grant g = permit;
    if (!epoch_ || epoch_ == UINT64_MAX || epoch_ != g.epoch || !g.bound.queryKey() ||
        g.scope != (port ? Scope::ownership : Scope::query) || g.issued <= 0 || g.until <= g.issued ||
        (port && (!prior || prior->device != g.bound || prior->inspect() != Evidence::declared ||
                  prior->timing() != Evidence::declared || prior->unknownFlags())))
        return fail(Step::permission);
    auto current = [&]() {
        const Tick t = io.now();
        if (t < last_ || t < g.issued || t >= g.until) return fail(Step::clock);
        last_ = t;
        if (cancelled_.load()) return fail(Step::state);
        return true;
    };
    if (!current()) return false;
    auto& r = out_;
    auto& log = r.log;
    unsigned seen = 0;
    auto check = [&](Step step, Code code) {
        if (log.dropped || log.count > log.entries.size()) return fail(Step::overflow);
        if (seen >= log.count) return fail(step);
        bool good = true;
        while (seen < log.count) {
            const auto& c = log.entries[seen++];
            if (c.code != Code::ok || (c.hr && *c.hr < 0)) good = fail(c.step);
            if (c.began < last_ || c.ended < c.began || c.ended >= g.until) good = fail(Step::clock);
            last_ = c.ended;
        }
        if (code != Code::ok || log.entries[seen-1].step != step) good = fail(step);
        return current() && good;
    };
    phase_ = Phase::querying;
    const Code scan = io.survey(g.bound, r.snapshot, log);
    r.support = scan == Code::ok ? r.snapshot.inspect() : Evidence::error;
    note("survey_code", static_cast<std::uint64_t>(scan));
    if (scan == Code::ok) {
        note("flags", r.snapshot.flags);
        note("user_mode_path", r.snapshot.userModePath());
        note("rejections", r.snapshot.rejections());
        note("gaps", r.snapshot.gaps());
    }
    note("support", static_cast<std::uint64_t>(r.support));
    bool ok = check(Step::select, scan);
    if (ok && (!g.bound.selects(r.snapshot.device) || (prior && *prior != r.snapshot)))
        ok = fail(Step::identity);
    if (ok && r.support != Evidence::declared) ok = fail(Step::caps);
    if (ok) {
        phase_ = Phase::selected;
        ok = check(Step::attached, io.attached(r.snapshot.device, log));
    }
    if (port && ok) {
        phase_ = Phase::authorized;
        const Code acquired = port->acquireOnce(log);
        ok = check(Step::acquire, acquired);
        // A late successful acquisition still requires cleanup. No second acquisition on any path.
        if (acquired == Code::ok) {
            phase_ = Phase::owned;
            auto read = [&](Step step, unsigned i) {
                auto& v = r.readings[i];
                const Tick floor = last_;
                if (!check(step, port->read(step, epoch_, v, log))) return false;
                if (i == 2) {
                    note("before_ffs_raw", v.value);
                    note("before_actuators_on", ffs::actuatorsEnabled(v.value));
                    note("before_ffs_unknown", ffs::unknownBits(v.value));
                } else if (i == 3) {
                    note("after_ffs_raw", v.value);
                    note("after_actuators_on", ffs::actuatorsEnabled(v.value));
                    note("after_ffs_unknown", ffs::unknownBits(v.value));
                }
                if (v.epoch != epoch_ || v.observed < floor || v.observed > last_ ||
                    v.observed < log.entries[seen-1].began || v.observed > log.entries[seen-1].ended ||
                    (i == 0 && v.value > 10000) || (i == 1 && v.value > 1) ||
                    (i >= 2 && !ffs::cleanIdle(v.value)))
                    return fail(step);
                return true;
            };
            if (ok) ok = read(Step::gain, 0) && read(Step::center, 1) && read(Step::before, 2);
            if (ok) ok = check(Step::attached, io.attached(r.snapshot.device, log));
            phase_ = Phase::stopping;
            r.stopRequested = true;
            const Code stop = port->stopAll(log);
            r.stopAccepted = stop == Code::ok;
            if (check(Step::stop, stop) && ok) read(Step::after, 3);
            const Code release = port->relinquish(log);
            r.unacquired = release == Code::ok;
            check(Step::relinquish, release);
        }
    }
    const Code close = io.dispose(log);
    r.disposed = close == Code::ok;
    check(Step::dispose, close);
    if (r.firstFault || cancelled_.load()) return fail(Step::state);
    phase_ = Phase::released;
    return true;
}
} // namespace rd::bench
