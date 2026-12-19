// SPDX-License-Identifier: GPL-3.0-only
#include "wire.hpp"
#include <bit>
#include <cmath>
#include <limits>

namespace rd::bridge {
static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);
static_assert(inputBytes == 80 + 8 + 56 + 128 + 16 + 4 && telemetryBytes == 80 + 8 + 128 + 49 * 4 * 48 + 4);
static_assert(fieldCount == 49 && schema == 2 && unsigned(Code::end) == 12);
std::uint32_t crc(View v) {
    static constexpr auto table = [] {
        std::array<std::uint32_t, 256> a{};
        for (unsigned n = 0; n < a.size(); n++) {
            auto r = n;
            for (unsigned k = 0; k < 8; k++)
                r = (r >> 1) ^ ((r & 1) ? 0xedb88320U : 0U);
            a[n] = r;
        }
        return a;
    }();
    auto sum = 0xffffffffU;
    for (auto b : v)
        sum = (sum >> 8) ^ table[(sum ^ b) & 255];
    return ~sum;
}
namespace {
// Common field order, distinct reader and writer operations. No type punning on packet bytes.
struct Writer {
    std::span<Byte> bytes;
    size_t pos{};
    bool ok{true};
    Id word(Id value, unsigned width = 8) {
        if (width > 8 || width > bytes.size() - pos) {
            ok = false;
            return 0;
        }
        for (unsigned i = 0; i < width; ++i)
            bytes[pos++] = Byte(value >> (8 * i));
        return value;
    }
};
struct Reader {
    View bytes;
    size_t pos{};
    bool ok{true};
    Id word(Id, unsigned width = 8) {
        if (width > 8 || width > bytes.size() - pos) {
            ok = false;
            return 0;
        }
        Id result = 0;
        for (unsigned i = 0; i < width; ++i)
            result |= Id(bytes[pos++]) << (8 * i);
        return result;
    }
};
using U = std::uint32_t;
template <class IO> bool prefix(IO& io, Header& h, Id& key, Ns& until, Source source, size_t length) {
    if (io.word(0x31424452, 4) != 0x31424452 || io.word(1, 2) != 1 ||
        io.word(unsigned(source), 1) != unsigned(source) || io.word(1, 1) != 1 ||
        io.word(length, 4) != length || io.word(0, 4))
        return false;
    if constexpr (std::is_same_v<IO, Reader>) {
        h.version = schema;
        h.source = source;
        h.frame = Frame::vehicle;
        h.sign = Sign::left;
    }
    for (auto p : {&h.epoch, &h.seq, &h.sampled, &h.captured, &h.clock, &h.config, &key, &until})
        *p = io.word(*p);
    const auto maxAge = source == Source::input ? limits.input : limits.telemetry;
    return sequence(key) && sequence(until) && h.captured < until && until - h.sampled <= maxAge &&
           h.sampled <= h.captured &&
           validate(h, source, {h.epoch, h.clock, h.config}, h.captured) == Fault::none;
}
template <class IO> bool finish(IO& io) {
    if (!io.ok || io.bytes.size() - io.pos != 4)
        return false;
    const U sum = crc(View(io.bytes).first(io.pos));
    return io.word(sum, 4) == sum && io.ok;
}
template <class IO> double real(IO& io, double x) {
    return std::bit_cast<double>(io.word(std::bit_cast<Id>(x)));
}
constexpr U neutral = 0xffffffffU, absent = 0xfffffffeU;
template <class IO> bool controls(IO& io, Input& r) {
    auto& f = r.frame;
    if (!prefix(io, f.header, r.device, r.until, Source::input, inputBytes))
        return false;
    if (unsigned(r.status) > 12)
        return false;
    r.status = Code(io.word(unsigned(r.status), 1));
    r.supported = Byte(io.word(r.supported, 1));
    r.present = Byte(io.word(r.present, 1));
    r.valid = Byte(io.word(r.valid, 1));
    auto saturated = io.word(r.saturated, 1);
    r.saturated = saturated == 1;
    r.left = Byte(io.word(r.left, 1));
    r.right = Byte(io.word(r.right, 1));
    if (io.word(0, 1) || saturated > 1 || unsigned(r.status) > 12 || (r.supported & 128) ||
        (r.present & ~r.supported) || (r.valid & ~r.present))
        return false;
    const bool usable = r.status == Code::ok && (r.valid & 63) == 63 && r.valid == r.supported;
    if constexpr (std::is_same_v<IO, Writer>) {
        if (f.valid != usable || f.clutch.has_value() != bool(r.present & 64))
            return false;
    }
    f.valid = usable;
    double clutch = f.clutch.value_or(0);
    unsigned bit = 1;
    for (double* v : {&f.steering, &f.rimRad, &f.velocity, &f.yaw, &f.accelerator, &f.brake, &clutch}) {
        *v = real(io, *v);
        if (!std::isfinite(*v) || (!(r.present & bit) && std::bit_cast<Id>(*v)) ||
            (bit >= 16 && (*v < 0 || *v > 1)))
            return false;
        bit <<= 1;
    }
    if (r.present & 64)
        f.clutch = clutch;
    if (std::abs(f.steering) > 1 || (usable && (!validInput(f) || (f.steering < 0) != (f.rimRad < 0) ||
                                                (f.steering > 0) != (f.rimRad > 0))))
        return false;
    for (auto& b : r.buttons) {
        auto x = io.word(b ? 1U + unsigned(*b) : 0U, 1);
        if (x > 2)
            return false;
        if (x)
            b = x == 2;
    }
    for (auto& hat : r.hats) {
        if (hat && *hat == absent)
            return false;
        auto x = U(io.word(hat.value_or(absent), 4));
        if (x != absent) {
            if (x != neutral && x >= 36000)
                return false;
            hat = x;
        }
    }
    auto mapped = [&](Byte slot) { return slot == 255 || (slot < 128 && r.buttons[slot].has_value()); };
    return mapped(r.left) && mapped(r.right) && (r.left == 255 || r.left != r.right) && finish(io);
}
// V1 uses a frozen mapping. Lock all alternatives against reordering.
static_assert(std::is_same_v<Payload, std::variant<std::monostate, double, Vector, Dimensions, bool, Damage,
                                                   Material, Id, Ownership, Vehicle, Build>>);
template <class IO> bool lane(IO& io, Sample& s) {
    if (s.value.valueless_by_exception())
        return false;
    const auto type = io.word(s.value.index(), 1);
    if (unsigned(s.quality) > 2 || unsigned(s.provenance) > 1)
        return false;
    s.quality = ffb::Quality(io.word(unsigned(s.quality), 1));
    s.provenance = Provenance(io.word(unsigned(s.provenance), 1));
    // AUD-04: the tag bytes as read are checked here, before any later use. A present lane needs a quality.
    if (io.word(0, 5) || unsigned(s.quality) > 2 || unsigned(s.provenance) > 1 || (type && !unsigned(s.quality)))
        return false;
    s.sampled = io.word(s.sampled);
    s.evidence = io.word(s.evidence);
    Id a = 0, b = 0, c = 0;
    if constexpr (std::is_same_v<IO, Writer>) {
        std::visit(
            [&]<class T>(const T& v) {
                if constexpr (std::is_same_v<T, double>)
                    a = std::bit_cast<Id>(v);
                else if constexpr (std::is_same_v<T, Vector>) {
                    a = std::bit_cast<Id>(v.x);
                    b = std::bit_cast<Id>(v.y);
                    c = std::bit_cast<Id>(v.z);
                } else if constexpr (std::is_same_v<T, Dimensions>) {
                    a = std::bit_cast<Id>(v.wheelbase);
                    b = std::bit_cast<Id>(v.track);
                } else if constexpr (std::is_same_v<T, Ownership>) {
                    a = v.vehicle;
                    b = v.player;
                } else if constexpr (std::is_same_v<T, Build>) {
                    a = v.fingerprint;
                    b = v.supported;
                } else if constexpr (!std::is_same_v<T, std::monostate>)
                    a = Id(v);
            },
            s.value);
    }
    a = io.word(a);
    b = io.word(b);
    c = io.word(c);
    if ((type != 2 && c) || (type != 2 && type != 3 && type != 8 && type != 10 && b))
        return false;
    switch (type) {
    case 0:
        return !a && s == Sample{};
    case 1:
        s.value = std::bit_cast<double>(a);
        break;
    case 2:
        s.value = Vector{std::bit_cast<double>(a), std::bit_cast<double>(b), std::bit_cast<double>(c)};
        break;
    case 3:
        s.value = Dimensions{std::bit_cast<double>(a), std::bit_cast<double>(b)};
        break;
    case 4:
        if (a > 1)
            return false;
        s.value = bool(a);
        break;
    case 5:
        if (a > 3)
            return false;
        s.value = Damage(a);
        break;
    case 6:
        if (a > 3)
            return false;
        s.value = Material(a);
        break;
    case 7:
        s.value = a;
        break;
    case 8:
        if (b > 1)
            return false;
        s.value = Ownership{a, bool(b)};
        break;
    case 9:
        if (a > 2)
            return false;
        s.value = Vehicle(a);
        break;
    case 10:
        s.value = Build{a, b};
        break;
    default:
        return false;
    }
    return s.provenance == Provenance::SYNTHETIC;
}
// AUD-03: wire validity only. The policy, tier and lifecycle are never consulted here.
template <class IO> Reason fields(IO& io, Telemetry& r, const Binding& bind, Ns now) {
    auto& t = r.frame;
    if (!prefix(io, t.header, r.stream, r.until, Source::telemetry, telemetryBytes))
        return {Wire::format};
    if (r.stream != bind.stream || bind.caps.provenance != Provenance::SYNTHETIC)
        return {Wire::binding};
    if (now >= r.until)
        return {Wire::lease};
    if (io.word(unsigned(bind.domain), 1) != unsigned(bind.domain))
        return {Wire::binding};
    if (io.word(unsigned(t.layout), 1) != 1 || io.word(0, 6))
        return {Wire::format};
    t.layout = Layout::fourFrontSteer;
    for (auto p : {&t.capabilityRevision, &t.adapter, &t.build, &t.physicsSeq})
        *p = io.word(*p);
    t.stepSeconds = real(io, t.stepSeconds);
    for (auto p : {&t.nativePeriod, &t.present, &t.valid})
        *p = io.word(*p);
    for (auto& v : t.wheelPresent)
        v = io.word(v);
    for (auto& v : t.wheelValid)
        v = io.word(v);
    for (auto& row : t.fields)
        for (auto& v : row)
            if (!lane(io, v))
                return {Wire::format};
    if (!finish(io))
        return {Wire::format};
    if (const auto fault = structure(t, bind.caps, bind.session, now, limits); fault != Fault::none)
        return {Wire::structure, fault};
    return {};
}
} // namespace
std::optional<InputBytes> encode(const Input& src) {
    Input r = src;
    InputBytes data{};
    Writer w{data};
    if (!controls(w, r))
        return {};
    return data;
}
std::optional<Input> input(View data, const Binding& bind, Ns now) {
    if (data.size() != inputBytes)
        return {};
    Reader io{data};
    Input r{};
    if (!controls(io, r) || bind.device != r.device || now >= r.until ||
        validate(r.frame.header, Source::input, bind.session, now) != Fault::none)
        return {};
    return r;
}
std::optional<TelemetryBytes> encode(const Telemetry& src, const Binding& bind, Reason* why) {
    Telemetry r = src;
    std::optional<TelemetryBytes> data{std::in_place};
    Writer w{*data};
    const Reason result = r.frame.layout != Layout::fourFrontSteer ? Reason{Wire::format}
                                                                   : fields(w, r, bind, r.frame.header.captured);
    if (why)
        *why = result;
    if (result.wire != Wire::ok)
        data.reset();
    return data;
}
std::optional<Telemetry> telemetry(View data, const Binding& bind, Ns now, Reason* why) {
    std::optional<Telemetry> out;
    Reason result{Wire::format};
    if (data.size() == telemetryBytes) {
        Reader io{data};
        result = fields(io, out.emplace(), bind, now);
        if (result.wire != Wire::ok)
            out.reset(); // Failure produces no substitute or partial record.
    }
    if (why)
        *why = result;
    return out;
}
Fault lifecycleDenial(const TelemetryFrame& t) noexcept {
    const auto present = [&](unsigned n) -> const Payload* {
        return (t.present & tel(n)) ? &t.fields[n - 1][0].value : nullptr;
    };
    if (const auto* v = present(45)) {
        const auto* focused = std::get_if<bool>(v);
        if (!focused)
            return Fault::payload;
        if (!*focused)
            return Fault::focus;
    }
    if (const auto* v = present(44)) {
        const auto* paused = std::get_if<bool>(v);
        if (!paused)
            return Fault::payload;
        if (*paused)
            return Fault::pause;
    }
    if (const auto* v = present(43)) {
        const auto* owner = std::get_if<Ownership>(v);
        if (!owner)
            return Fault::payload;
        if (!owner->player)
            return Fault::ownership;
    }
    if (const auto* v = present(48)) {
        const auto* vehicle = std::get_if<Vehicle>(v);
        if (!vehicle)
            return Fault::payload;
        if (*vehicle != Vehicle::car)
            return Fault::layout;
    }
    return Fault::none;
}
Fault eligibility(const Telemetry& r, const Binding& bind, Ns now) noexcept {
    if (r.stream != bind.stream)
        return Fault::source;
    if (bind.caps.provenance != Provenance::SYNTHETIC)
        return Fault::capabilities; // RDB1 v1 admits only a synthetic binding
    if (now >= r.until)
        return Fault::expired;
    const auto e = inspect(r.frame, bind.caps, bind.session, now, limits, bind.policy, bind.domain, 0, false);
    return e.fault != Fault::none ? e.fault : lifecycleDenial(r.frame);
}
std::optional<Batch> Actions::accept(const Input& next) {
    if (lost_)
        return {};
    lost_ = true;
    const auto& h = next.frame.header;
    if (!next.frame.valid || next.status != Code::ok || !validInput(next.frame))
        return {};
    Batch out{};
    if (!prior_) {
        if (h.seq != 1)
            return {};
        out.baseline = true;
    } else {
        const auto& old = *prior_;
        const auto& p = old.frame.header;
        if (next.device != old.device || next.supported != old.supported || next.left != old.left ||
            next.right != old.right || h.seq != p.seq + 1 ||
            validate(h, Source::input, {p.epoch, p.clock, p.config}, h.captured, &p) != Fault::none)
            return {};
        auto compare = [&](const auto& before, const auto& after, unsigned offset) {
            for (unsigned j = 0; j < after.size(); j++) {
                if (before[j].has_value() != after[j].has_value())
                    return false;
                if (before[j] != after[j])
                    out.events[out.count++] = {h.seq, h.sampled, offset + j, U(*after[j])};
            }
            return true;
        };
        if (!compare(old.buttons, next.buttons, 0) || !compare(old.hats, next.hats, 128))
            return {};
    }
    prior_ = next;
    lost_ = false;
    return out;
}
} // namespace rd::bridge
