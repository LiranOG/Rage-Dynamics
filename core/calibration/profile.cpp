#include "profile.hpp"
#include <windows.h>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace rd {
CalibrationProfile fixtureProfile(const DeviceCapabilities& caps) {
    CalibrationProfile p;
    p.device = caps.identity;
    p.provenance = "fixture-v1";
    p.steering = {2, -900, 900, false};
    p.centre = 100;
    p.accelerator = {0, 0, 1000, false};
    p.brake = {3, 0, 1000, true};
    if (caps.has(Kind::axis, 1))
        p.clutch = {1, 0, 1000, false};
    p.left = 1;
    p.right = 2;
    p.validated = true;
    return p;
}
static constexpr Status bad{Code::configuration, "invalid calibration"};
Status validate(const CalibrationProfile& p, const DeviceCapabilities* caps) {
    const auto& id = p.device;
    const bool legacy = p.version == 1;
    const bool captured = p.provenance == "median-v2";
    const auto& q = p.quality;
    if (!p.validated || (!legacy && p.version != 2) || id.instance.empty() || id.fingerprint.empty() ||
        id.vendor.value_or(0) > 65535 || id.product.value_or(0) > 65535 || (caps && id != caps->identity) ||
        (legacy && (id.backend == Backend::mock ? p.provenance != "fixture-v1"
                                                 : p.provenance != "manual-v1")) ||
        (!legacy && !captured && p.provenance != "migrated-v1"))
        return bad;
    if (captured && (q.windowMs < 40 || q.windowMs > 2000 ||
                     q.poses != (p.clutch.slot < 0 ? 7u : 9u) ||
                     q.minAccepted < 5 || q.minAccepted > (q.windowMs + 3) / 4 ||
                     !(q.minFraction >= 0.8 && q.minFraction <= 1) ||
                     !(q.maxSpreadFraction >= 0 && q.maxSpreadFraction <= 0.002)))
        return bad;
    if (!captured && q != Quality{})
        return bad;
    if (!(p.deadzone >= 0 && p.deadzone < 1) ||
        !(p.centre > p.steering.low && p.centre < p.steering.high) ||
        (p.rotationRad && (!std::isfinite(*p.rotationRad) || *p.rotationRad <= 0)))
        return bad;
    const double centreFraction = (p.centre - p.steering.low) / (p.steering.high - p.steering.low);
    if (!(centreFraction >= 0.4 && centreFraction <= 0.6))
        return {Code::configuration, "implausible centre"};
    bool used[8]{};
    for (const Mapping* m : {&p.steering, &p.accelerator, &p.brake, &p.clutch}) {
        if (m == &p.clutch && *m == Mapping{})
            continue;
        if (m->slot < 0 || m->slot >= 8 || used[m->slot] ||
            !(m->low >= INT32_MIN && m->low < m->high && m->high <= INT32_MAX) ||
            (caps && !caps->has(Kind::axis, m->slot)))
            return bad;
        if (caps || !legacy) {
            auto r = caps ? advertised(*caps, m->slot) : std::optional{p.ranges[m->slot]};
            if (!r || (!legacy && *r != p.ranges[m->slot]) || r->minimum >= r->maximum ||
                m->low < r->minimum || m->high > r->maximum ||
                m->high - m->low < 0.5 * (double(r->maximum) - r->minimum))
                return {Code::configuration, "axis bounds or span"};
        }
        used[m->slot] = true;
    }
    for (int b : {p.left, p.right})
        if (b < -1 || b >= 128 || (b >= 0 && caps && !caps->has(Kind::button, b)))
            return bad;
    if (p.left >= 0 && p.left == p.right)
        return bad;
    return {};
}

Status migrate(CalibrationProfile& p, const DeviceCapabilities& caps) {
    auto check = validate(p, &caps);
    if (!check || p.version == 2)
        return check;
    auto candidate = p;
    candidate.version = 2;
    candidate.provenance = "migrated-v1";
    for (const auto m : {p.steering, p.accelerator, p.brake, p.clutch})
        if (m.slot >= 0)
            candidate.ranges[m.slot] = *advertised(caps, m.slot);
    check = validate(candidate, &caps);
    if (check)
        p = std::move(candidate);
    return check;
}

static void encode(std::ostream& out, const CalibrationProfile& p) {
    const auto& d = p.device;
    out << std::setprecision(17) << "RD_PROFILE " << p.version << " validated " << p.provenance
        << "\nidentity " << static_cast<int>(d.backend) << ' ' << d.vendor.value_or(65536) << ' '
        << d.product.value_or(65536) << ' ' << std::quoted(d.instance) << ' ' << std::quoted(d.productName)
        << ' ' << std::quoted(d.fingerprint) << '\n';
    auto axis = [&](const char* key, Mapping m) {
        out << key << ' ' << m.slot << ' ' << m.low << ' ' << m.high << ' ' << m.invert << '\n';
    };
    axis("steer", p.steering);
    axis("accelerator", p.accelerator);
    axis("brake", p.brake);
    axis("clutch", p.clutch);
    out << "centre " << p.centre << "\ndeadzone " << p.deadzone << "\nrotation_rad "
        << p.rotationRad.has_value() << ' ' << p.rotationRad.value_or(0) << "\npaddles " << p.left << ' '
        << p.right << '\n';
    if (p.version == 2) {
        out << "ranges";
        for (const auto& r : p.ranges)
            out << ' ' << r.minimum << ' ' << r.maximum;
        const auto& q = p.quality;
        out << "\nquality " << q.windowMs << ' ' << q.poses << ' ' << q.minAccepted << ' '
            << q.minFraction << ' ' << q.maxSpreadFraction << '\n';
    }
}
Status loadProfile(const std::filesystem::path& path, CalibrationProfile& result) {
    result = {};
    std::error_code ec;
    if (std::filesystem::file_size(path, ec) > 16384 || ec)
        return {Code::configuration, "profile missing or too large"};
    std::ifstream in(path, std::ios::binary);
    CalibrationProfile p;
    auto& d = p.device;
    auto key = [&](const char* expected) {
        std::string token;
        return (in >> token) && token == expected;
    };
    auto axis = [&](const char* label, Mapping& m) {
        return key(label) && (in >> m.slot >> m.low >> m.high >> m.invert);
    };
    int backend{}, vendor{}, product{};
    bool rotation{};
    double angle{};
    if (!key("RD_PROFILE") || !(in >> p.version) || !key("validated") || !(in >> p.provenance) ||
        !key("identity") ||
        !(in >> backend >> vendor >> product >> std::quoted(d.instance) >> std::quoted(d.productName) >>
          std::quoted(d.fingerprint)) ||
        backend < 0 || backend > 1 || vendor < 0 || vendor > 65536 || product < 0 || product > 65536 ||
        !axis("steer", p.steering) || !axis("accelerator", p.accelerator) || !axis("brake", p.brake) ||
        !axis("clutch", p.clutch) || !key("centre") || !(in >> p.centre) || !key("deadzone") ||
        !(in >> p.deadzone) || !key("rotation_rad") || !(in >> rotation >> angle) ||
        (!rotation && angle != 0) || !key("paddles") || !(in >> p.left >> p.right))
        return bad;
    if (p.version == 2) {
        if (!key("ranges"))
            return bad;
        for (auto& r : p.ranges)
            if (!(in >> r.minimum >> r.maximum))
                return bad;
        auto& q = p.quality;
        if (!key("quality") || !(in >> q.windowMs >> q.poses >> q.minAccepted >>
                                  q.minFraction >> q.maxSpreadFraction))
            return bad;
    }
    if (!(in >> std::ws).eof() || in.bad())
        return bad;
    if (rotation)
        p.rotationRad = angle;
    d.backend = static_cast<Backend>(backend);
    if (vendor != 65536)
        d.vendor = vendor;
    if (product != 65536)
        d.product = product;
    p.validated = true;
    if (!validate(p))
        return bad;
    result = p;
    return {};
}
Status saveProfile(const std::filesystem::path& path, const CalibrationProfile& p,
                   const DeviceCapabilities* caps, const std::atomic_bool* cancelled) {
    const bool legacyFixture = p.device.backend == Backend::mock && p.version == 1;
    if ((!legacyFixture && (!caps || p.version != 2)) || !validate(p, caps) ||
        path.extension() != (legacyFixture ? L".rdp1" : L".rdp2") || (cancelled && *cancelled))
        return bad;
    const auto temp = path.wstring() + L".tmp", backup = path.wstring() + L".bak";
    // One writer. Never truncate a pending recovery file or replace an unrelated profile.
    const bool exists = std::filesystem::exists(path);
    if (exists && !legacyFixture)
        return {Code::configuration, "use a new v2 profile name"};
    CalibrationProfile old;
    if (std::filesystem::exists(temp) ||
        (exists && (std::filesystem::exists(backup) || !loadProfile(path, old) || old.device != p.device)))
        return {Code::configuration, "profile conflict"};
    std::ostringstream encoded;
    encode(encoded, p);
    auto data = encoded.str();
    if (data.size() > 16384)
        return bad;
    FILE* file{};
    if (_wfopen_s(&file, temp.c_str(), L"wbx") != 0)
        return {Code::api, "profile create"};
    const auto written = std::fwrite(data.data(), 1, data.size(), file);
    if (std::fclose(file) != 0 || written != data.size())
        return {Code::api, "profile write"};
    CalibrationProfile check;
    if (!loadProfile(temp, check) || check != p)
        return {Code::configuration, "profile read-back"};
    if (cancelled && *cancelled)
        return {Code::configuration, "cancelled before commit"};
    BOOL ok = exists ? ReplaceFileW(path.c_str(), temp.c_str(), backup.c_str(), 0, nullptr, nullptr)
                     : MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH);
    if (!ok)
        return {Code::api, "profile commit", HRESULT_FROM_WIN32(GetLastError())};
    return {};
}
} // namespace rd
