#include "report.hpp"
#include <iomanip>
#include <ostream>
#include <sstream>
namespace rd {
namespace {
std::string quote(std::string_view s) {
    std::ostringstream out;
    out << '"';
    for (unsigned char c : s) {
        if (c < 32)
            out << "\\u00" << std::hex << std::setw(2) << std::setfill('0') << int(c);
        else {
            if (c == '"' || c == '\\')
                out << '\\';
            out << c;
        }
    }
    out << '"';
    return out.str();
}
template <class T> void optional(std::ostream& o, std::optional<T> value) {
    if (value)
        o << *value;
    else
        o << "null";
}
template <class T> void sparse(std::ostream& o, const T& slots) {
    o << '{';
    bool first = true;
    for (std::size_t i = 0; i < slots.size(); ++i)
        if (slots[i]) {
            if (!first)
                o << ',';
            o << '"' << i << "\":" << *slots[i];
            first = false;
        }
    o << '}';
}
void stats(std::ostream& o, const std::vector<Tick>& v) {
    const auto s = statistics(v);
    if (!s) {
        o << "{\"count\":0}";
        return;
    }
    o << "{\"count\":" << s->count << ",\"min\":" << s->minimum << ",\"max\":" << s->maximum
      << ",\"mean\":" << s->mean << ",\"p50\":" << s->p50 << ",\"p95\":" << s->p95 << ",\"p99\":" << s->p99
      << ",\"jitter\":" << s->jitter << '}';
}
void capabilities(std::ostream& o, const DeviceCapabilities& d) {
    const auto& id = d.identity;
    o << "{\"backend\":" << quote(id.backend == Backend::mock ? "mock" : "directinput8")
      << ",\"instance\":" << quote(id.instance) << ",\"name\":" << quote(id.productName) << ",\"vid\":";
    optional(o, id.vendor);
    o << ",\"pid\":";
    optional(o, id.product);
    o << ",\"fingerprint\":" << quote(id.fingerprint) << ",\"device_ref\":\"" << reference(id)
      << "\",\"advertised_ff\":";
    optional(o, d.advertisedFF);
    o << ",\"ff_verified\":false,\"objects_valid\":" << d.objectsValid
      << ",\"mapping_complete\":" << d.mappingComplete << ",\"counts_valid\":" << d.countsValid
      << ",\"counts\":";
    if (d.countsValid)
        o << "{\"axes\":" << d.axes << ",\"buttons\":" << d.buttons << ",\"povs\":" << d.hats << '}';
    else
        o << "null";
    o << ",\"objects\":[";
    bool first = true;
    for (const auto& obj : d.objects) {
        if (!first)
            o << ',';
        first = false;
        const char* kind = obj.kind == Kind::axis ? "axis" : obj.kind == Kind::button ? "button" : "pov";
        o << "{\"kind\":" << quote(kind) << ",\"label\":" << quote(obj.label) << ",\"id\":" << obj.id
          << ",\"actuator\":" << obj.actuator << ",\"native_offset\":";
        optional(o, obj.nativeOffset);
        o << ",\"format_offset\":";
        optional(o, obj.formatOffset);
        o << ",\"slot\":";
        optional(o, obj.slot);
        o << ",\"min\":";
        optional(o, obj.minimum);
        o << ",\"max\":";
        optional(o, obj.maximum);
        o << '}';
    }
    o << "],\"diagnostics\":[";
    first = true;
    for (auto e : d.diagnostics) {
        if (!first)
            o << ',';
        diagnostic(o, e);
        first = false;
    }
    o << "]}";
}
void normalized(std::ostream& o, const InputState& s) {
    o << "{\"status\":" << quote(name(s.status.code)) << ",\"steering\":";
    optional(o, s.steering);
    o << ",\"steering_rad\":";
    optional(o, s.steeringRad);
    o << ",\"accelerator\":";
    optional(o, s.accelerator);
    o << ",\"brake\":";
    optional(o, s.brake);
    o << ",\"clutch\":";
    optional(o, s.clutch);
    o << ",\"left\":";
    optional(o, s.left);
    o << ",\"right\":";
    optional(o, s.right);
    o << ",\"saturated\":" << s.saturated << '}';
}
void errors(std::ostream& o, const RawDeviceSample& s) {
    if (s.primary) {
        o << ",\"primary\":";
        diagnostic(o, *s.primary);
    }
    if (s.recovery) {
        o << ",\"recovery\":";
        diagnostic(o, *s.recovery);
    }
}
void events(std::ostream& o, const Row& row, const CalibrationProfile* p) {
    auto next = row.edges.first;
    const auto& s = row.raw;
    o << ",\"event_baseline\":" << row.edges.baseline << ",\"events\":[";
    auto emit = [&](int slot, const char* kind, auto value) {
        if (next != row.edges.first)
            o << ',';
        o << "{\"seq\":" << next++ << ",\"ts_ns\":" << s.timestamp << ",\"kind\":" << quote(kind)
          << ",\"slot\":" << slot << ",\"value\":" << value << '}';
    };
    for (int i = 0; i < 128; ++i)
        if (row.edges.buttons[i])
            emit(i, p && i == p->left ? "left_paddle" : p && i == p->right ? "right_paddle" : "button",
                 *s.fields.buttons[i]);
    for (int i = 0; i < 4; ++i)
        if (row.edges.pov[i])
            emit(i, "pov", *s.fields.pov[i]);
    o << ']';
}
} // namespace
void diagnostic(std::ostream& o, Status e) {
    o << "{\"code\":" << quote(name(e.code)) << ",\"operation\":" << quote(e.operation) << ",\"hr\":";
    optional(o, e.hr);
    o << '}';
}
void inventory(std::ostream& o, const Devices& devices) {
    o << std::boolalpha << "{\"v\":1,\"devices\":[";
    bool first = true;
    for (const auto& d : devices) {
        if (!first)
            o << ',';
        capabilities(o, d);
        first = false;
    }
    o << "]}\n";
}
void report(std::ostream& o, const DeviceCapabilities& d, const std::vector<Row>& rows, Status shutdown,
            const RunStats& run, const CalibrationProfile* p) {
    Observations obs;
    std::vector<Tick> interval, read, norm, processing, recording, lateness, residual, postRead;
    std::size_t missed{}, skipped{}, edgeCount{};
    std::size_t invalidInputs{};
    Tick prev{};
    const auto begin = now();
    o << std::boolalpha << std::setprecision(17) << "{\"v\":1,\"event\":\"opened\",\"device\":";
    capabilities(o, d);
    o << ",\"profile\":";
    if (p)
        o << "{\"source\":" << quote(p->provenance) << ",\"steer\":" << p->steering.slot
          << ",\"gas\":" << p->accelerator.slot << ",\"brake\":" << p->brake.slot
          << ",\"clutch\":" << p->clutch.slot << ",\"left\":" << p->left << ",\"right\":" << p->right
          << '}';
    else
        o << "null";
    o << "}\n";
    for (const auto& row : rows) {
        const auto& s = row.raw;
        if (prev)
            interval.push_back(row.pollStart - prev);
        prev = row.pollStart;
        read.push_back(row.read);
        if (row.input) {
            norm.push_back(row.normalization);
            if (!row.input->status)
                ++invalidInputs;
        }
        processing.push_back(row.processing);
        recording.push_back(row.recording);
        const bool same = valid(s) && obs.previous && *obs.previous == s.fields;
        obs.observe(s);
        o << "{\"v\":1,\"event\":"
          << quote(s.status                              ? "sample"
                   : s.connection == State::disconnected ? "disconnect"
                                                         : "read_error")
          << ",\"host_start_ns\":" << row.pollStart << ",\"state\":" << quote(name(s.connection))
          << ",\"status\":";
        diagnostic(o, s.status);
        errors(o, s);
        if (row.slot) {
            const auto& slot = *row.slot;
            skipped += slot.skipped;
            missed += row.deadlineMiss;
            lateness.push_back(row.pollStart - slot.target);
            residual.push_back(row.pollStart - slot.due);
            o << ",\"target_ns\":" << slot.target << ",\"slot_ns\":" << slot.due
              << ",\"late_ns\":" << lateness.back() << ",\"skipped_slots\":" << slot.skipped
              << ",\"deadline_ns\":" << slot.deadline << ",\"deadline_miss\":" << row.deadlineMiss;
        }
        postRead.push_back(row.processing - row.read - (row.readBegin - row.pollStart));
        if (s.status) {
            events(o, row, p);
            edgeCount += row.edges.buttons.count() + row.edges.pov.count();
        }
        if (s.status) {
            o << ",\"device_ref\":\"" << s.device << "\",\"seq\":" << s.sequence
              << ",\"ts_ns\":" << s.timestamp << ",\"duplicate\":" << same << ",\"axes\":";
            sparse(o, s.fields.axes);
            o << ",\"buttons\":";
            sparse(o, s.fields.buttons);
            o << ",\"pov\":";
            sparse(o, s.fields.pov);
            o << ",\"input\":";
            if (row.input)
                normalized(o, *row.input);
            else
                o << "null";
        }
        o << ",\"read_begin_ns\":" << row.readBegin << ",\"read_ns\":" << row.read << ",\"process_ns\":" << row.processing
          << ",\"buffer_ns\":" << row.recording << ",\"normalize_ns\":";
        if (row.input)
            o << row.normalization;
        else
            o << "null";
        o << "}\n";
    }
    o << "{\"v\":1,\"event\":\"closed\",\"status\":";
    diagnostic(o, shutdown);
    o << ",\"interrupted\":" << run.interrupted << "}\n";
    o.flush();
    auto elapsed = now() - begin;
    o << "{\"v\":1,\"event\":\"summary\",\"attempts\":" << rows.size()
      << ",\"samples\":" << rows.size() - obs.failed << ",\"failed_reads\":" << obs.failed
      << ",\"invalid_inputs\":" << invalidInputs << ",\"duplicates\":" << obs.duplicates
      << ",\"changes\":" << obs.changes << ",\"missed_deadlines\":" << missed
      << ",\"skipped_slots\":" << skipped << ",\"unpolled_tail\":" << run.remaining
      << ",\"termination\":" << quote(run.reason) << ",\"timer\":" << quote(run.timer)
      << ",\"event_count\":" << edgeCount << ",\"debounce_ms\":" << run.debounceMs
      << ",\"warmup_pending_reads\":" << run.warmup << ",\"warmup_ns\":" << run.warmupNs;
    if (run.initializationError) {
        o << ",\"initialization_error\":";
        diagnostic(o, run.initializationError->status);
        errors(o, *run.initializationError);
    }
    if (run.hz) {
        o << ",\"requested_hz\":" << run.hz << ",\"target_ms\":" << run.ms
          << ",\"elapsed_ns\":" << run.elapsed << ",\"cpu_ns\":" << run.cpu
          << ",\"process_cycles\":" << run.cycles << ",\"achieved_hz\":";
        if (run.elapsed > 0)
            o << double(rows.size()) * 1e9 / double(run.elapsed)
              << ",\"cpu_one_core_pct\":" << 100. * double(run.cpu) / double(run.elapsed);
        else
            o << "null,\"cpu_one_core_pct\":null";
    }
    o
      << ",\"log_batch_ns\":" << elapsed << ",\"timing_ns\":{\"poll_interval\":";
    stats(o, interval);
    o << ",\"wake_lateness\":";
    stats(o, lateness);
    o << ",\"slot_lateness\":";
    stats(o, residual);
    o << ",\"post_read\":";
    stats(o, postRead);
    o << ",\"read\":";
    stats(o, read);
    o << ",\"normalize\":";
    stats(o, norm);
    o << ",\"process\":";
    stats(o, processing);
    o << ",\"buffer\":";
    stats(o, recording);
    o << ",\"change_interval\":";
    stats(o, obs.changeIntervals);
    o << "},\"usb_rate_hz\":null,\"end_to_end_ns\":null}\n";
    o.flush();
}
} // namespace rd
