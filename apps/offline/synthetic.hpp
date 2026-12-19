// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "core/bridge/replay.hpp"
#include <fstream>
#include <stdexcept>

namespace rd::bridge::fixture {
constexpr Ns origin = 100'000'000;
constexpr ffb::Session session{1, 1, 21};
inline Binding binding(Mask mask = bench) {
    Binding b{session, 11, 12, {}, Policy{Tier::A, Context::benchMock}, Domain::NORMALIZED};
    auto& a = b.caps;
    a.version = schema;
    a.revision = 5;
    a.adapter = 2;
    a.build = 3;
    a.provenance = Provenance::SYNTHETIC;
    a.layout = Layout::fourFrontSteer;
    a.frame = Frame::vehicle;
    a.sign = Sign::left;
    a.supported = mask;
    a.unsupported = allFields ^ mask;
    a.valid = true;
    for (unsigned n = 1; n <= fieldCount; n++)
        if (mask & tel(n)) {
            a.units[n - 1] = registry[n - 1].unit;
            a.semantics[n - 1] = n;
        }
    return b;
}
inline Input axes(Id seq = 1, Ns when = origin) {
    InputState state{};
    state.status = {};
    state.sequence = seq;
    state.timestamp = Tick(when);
    state.steering = 0.;
    state.steeringRad = 0.;
    state.accelerator = .25;
    state.brake = .5;
    state.clutch = 0.;
    const auto f = canonical({1, Frame::wp03, Sign::right, state, 0., 0.}, session, when);
    if (!f)
        throw std::logic_error("canonical fixture");
    Input r{};
    r.frame = *f;
    r.device = 11;
    r.until = when + limits.input;
    r.valid = r.present = r.supported = 127;
    r.left = 1;
    r.right = 2;
    r.buttons[1] = false;
    r.buttons[2] = false;
    r.hats[0] = 0xffffffffU;
    return r;
}
inline void field(TelemetryFrame& t, unsigned n, Payload v, unsigned j = 0) {
    t.present |= tel(n);
    t.valid |= tel(n);
    if (registry[n - 1].wheel) {
        t.wheelPresent[j] |= tel(n);
        t.wheelValid[j] |= tel(n);
    }
    t.fields[n - 1][j] = {v, t.header.sampled, ffb::Quality::verified, Provenance::SYNTHETIC, n};
}
inline Telemetry samples(Id seq = 1, Ns when = origin, Ns echo = origin, unsigned hz = 120) {
    Telemetry r{};
    auto& t = r.frame;
    t.header = {schema, Source::telemetry, 1, seq, when, when, 1, 21, 0, Frame::vehicle, Sign::left};
    t.capabilityRevision = 5;
    t.adapter = 2;
    t.build = 3;
    t.physicsSeq = seq;
    t.layout = Layout::fourFrontSteer;
    t.stepSeconds = 1. / hz;
    t.nativePeriod = second / hz;
    field(t, 1, 0.);
    field(t, 2, 0.);
    field(t, 3, 6.);
    field(t, 42, when);
    field(t, 45, true);
    t.fields[0][0].sampled = t.fields[1][0].sampled = echo;
    r.stream = 12;
    r.until = when + limits.telemetry;
    return r;
}
template <class T> T require(std::optional<T> v) {
    if (!v)
        throw std::runtime_error("fixture validation failed");
    return *v;
}
inline std::string read(const char* path) {
    std::ifstream file(path);
    if (!file)
        throw std::runtime_error("run from project root with tests/fixtures/ffb02");
    return {std::istreambuf_iterator<char>(file), {}};
}
struct Setup {
    Binding b = binding();
    ConfigError error{};
    ConfigSnapshot cfg = require(ConfigSnapshot::load(read("tests/fixtures/ffb02/session.cfg"), error));
    SolverConfig params = require(SolverConfig::load(read("tests/fixtures/ffb02/solver.cfg"), error));
    TierASolver solver = require(TierASolver::create(params, cfg.get(), error));
    Replay make() const { return Replay(b, cfg, solver); }
};
} // namespace rd::bridge::fixture
