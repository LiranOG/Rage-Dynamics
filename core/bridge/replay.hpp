// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "wire.hpp"
#include "core/ffb/eligibility.hpp"
#include <algorithm>

namespace rd::bridge {
// Single-owner, one epoch. Synthetic time only. No output API.
// Non-default cadences may be inspected in tests but never authorize the frozen model.
class Replay {
  public:
    // Deterministic failure seam for tests. Returning false refuses the state allocation.
    using Admit = bool (*)(std::size_t bytes) noexcept;

  private:
    // INT-01A-R1 AUD-05: the session state, about 38 KB, is one block obtained at construction, off the
    // call stack, and never reallocated. begin() and step() allocate nothing for it. A refused allocation
    // leaves the replay failed: begin and step refuse, the deadline stays zero and fault() is invalidState.
    struct State {
        Binding binding_;
        ConfigSnapshot config_;
        TierASolver solver_;
        MockSession sink_;
        offline::Monitor monitor_;
        Actions actions_;
        Input in_{};
        Telemetry tel_{};
        State(const Binding& b, ConfigSnapshot config, TierASolver solver)
            : binding_(b), config_(config), solver_(solver), sink_(config) {}
    };
    std::unique_ptr<State> state_;
    Ns last_{}, end_{};
    bool used_{}, failed_{};
    static constexpr Signals healthy{true, true, true, false, false, true};
    static State* create(const Binding& b, ConfigSnapshot config, TierASolver solver, Admit admit) {
        if (admit && !admit(sizeof(State)))
            return nullptr;
        return new (std::nothrow) State(b, config, solver);
    }
    static const FfbFrame& refused() noexcept {
        static const FfbFrame frame = [] {
            FfbFrame f{};
            f.mode = Mode::fault;
            f.fault = Fault::invalidState;
            return f;
        }();
        return frame;
    }
    // The mock keeps the first fault of the epoch, so a precise earlier reason is never overwritten.
    bool trip(Ns now, Fault why = Fault::invalidState) {
        failed_ = true;
        end_ = 0;
        if (state_)
            state_->sink_.inhibit(now, healthy, why);
        return false;
    }

  public:
    Replay(const Binding& b, ConfigSnapshot config, TierASolver solver, Admit admit = nullptr)
        : state_(create(b, config, solver, admit)), failed_(!state_) {}
    Replay(const Replay&) = delete;
    Replay& operator=(const Replay&) = delete;
    Ns deadline() const { return end_; }
    // Read-only diagnostics. fault() is the first recorded reason of this epoch, none while healthy.
    Fault fault() const noexcept { return state_ ? state_->sink_.frame().fault : Fault::invalidState; }
    const FfbFrame& frame() const noexcept { return state_ ? state_->sink_.frame() : refused(); }
    bool begin(Ns now, offline::ModelV1 rates, View axes, View samples) {
        if (used_ || failed_)
            return trip(now);
        used_ = true;
        auto& [binding_, config_, solver_, sink_, monitor_, actions_, in_, tel_] = *state_;
        auto in = input(axes, binding_, now);
        auto t = telemetry(samples, binding_, now);
        if (!in || !t)
            return trip(now);
        // AUD-03: a structurally valid denial frame is decoded, then refused here whatever the context.
        if (const auto denial = lifecycleDenial(t->frame); denial != Fault::none)
            return trip(now, denial);
        if (t->frame.header.seq != 1 || t->frame.physicsSeq != 1 ||
            binding_.policy.tier != Tier::A || binding_.policy.context != Context::benchMock ||
            binding_.domain != Domain::NORMALIZED || binding_.session.clock != 1 ||
            !offline::eligible(solver_.config(), config_.get(), rates) ||
            t->frame.nativePeriod != second / rates.telemetryHz || !actions_.accept(*in) ||
            !monitor_.begin(binding_.session.epoch) ||
            monitor_.observe(binding_.session.epoch, in->frame.header.sampled, in->frame.velocity) !=
                offline::Trip::clear ||
            !sink_.arm(now, healthy, binding_.session, binding_.caps, binding_.policy, in->frame, t->frame))
            return trip(now);
        in_ = *in;
        tel_ = *t;
        last_ = now;
        end_ = std::min({in_.until, tel_.until, sink_.validUntil()});
        return end_ > now || trip(now);
    }
    // Absence of a new packet explicitly means Hold. An empty packet is malformed.
    std::optional<Batch> step(Ns now, std::optional<View> axes, std::optional<View> samples) {
        auto reject = [&]() -> std::optional<Batch> {
            trip(now);
            return {};
        };
        if (!used_ || failed_ || now <= last_ || now >= end_)
            return reject();
        auto& [binding_, config_, solver_, sink_, monitor_, actions_, in_, tel_] = *state_;
        Batch batch{};
        if (axes) {
            auto next = input(*axes, binding_, now);
            if (!next)
                return reject();
            auto events = actions_.accept(*next);
            if (!events || monitor_.observe(binding_.session.epoch, next->frame.header.sampled,
                                            next->frame.velocity) != offline::Trip::clear)
                return reject();
            in_ = *next;
            batch = *events;
        }
        if (samples) {
            auto next = telemetry(*samples, binding_, now);
            if (!next)
                return reject();
            // A denial is never accepted, held or used to renew the lease. Recovery needs a new epoch.
            if (const auto denial = lifecycleDenial(next->frame); denial != Fault::none) {
                trip(now, denial);
                return {};
            }
            if (next->frame.header.seq != tel_.frame.header.seq + 1 ||
                next->frame.physicsSeq != tel_.frame.physicsSeq + 1)
                return reject();
            tel_ = *next;
        }
        auto c = solver_.candidate(now, binding_.session, in_.frame, tel_.frame);
        if (c.fault != Fault::none ||
            !sink_.submit(now, healthy, Hold{!axes, !samples}, in_.frame, tel_.frame, c.command,
                          c.list()) ||
            !sink_.frame().observations.demand || !offline::effective(c, sink_.frame()))
            return reject();
        last_ = now;
        end_ = std::min({in_.until, tel_.until, sink_.validUntil()});
        if (now >= end_)
            return reject();
        return batch;
    }
};
} // namespace rd::bridge
