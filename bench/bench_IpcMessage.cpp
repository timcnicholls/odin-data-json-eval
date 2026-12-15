/*
 * bench_IpcMessage.cpp - serialise/deserialise speed comparison of IpcMessage implementations
 *
 * The same source is compiled once per implementation (RapidJSON original, and the nlohmann/json,
 * Boost.JSON and ParamTree prototypes); the implementation is selected by include path, and its name is
 * passed in as BENCH_IMPL. Only the API subset common to all three is used: construction,
 * set_param / get_param<T> with slash-delimited paths, "[]" array append and encode().
 *
 * Usage: bench_<impl> [--csv] [--time-ms N] [--repeats N] [--dump DIR] [--input DIR]
 *   --dump DIR   write each fixture's encoded message to DIR/<fixture>.json and exit
 *   --input DIR  parse fixture messages from DIR instead of this implementation's own encoding,
 *                so that every implementation is timed parsing byte-identical input
 */

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "IpcMessage.h"

#ifndef BENCH_IMPL
#error "BENCH_IMPL must be defined"
#endif
#define BENCH_STR2(x) #x
#define BENCH_STR(x) BENCH_STR2(x)

using OdinData::IpcMessage;

namespace {

// ---------------------------------------------------------------------------------------------
// Optimisation barriers
// ---------------------------------------------------------------------------------------------

template <typename T> inline void do_not_optimize(const T& value)
{
    asm volatile("" : : "r,m"(value) : "memory");
}

// encode() returns const char* (RapidJSON) or std::string (prototypes); consume either in a single
// full expression so a temporary std::string is still alive.
inline void consume(std::string_view sv)
{
    std::size_t n = sv.size();
    char c = n ? sv[0] : 0;
    do_not_optimize(n);
    do_not_optimize(c);
}

// ---------------------------------------------------------------------------------------------
// Fixtures
// ---------------------------------------------------------------------------------------------

using Value = std::variant<int, uint64_t, double, bool, std::string>;

struct Leaf {
    std::string path;
    Value value;
};

struct ArrayLeaf {
    std::string path; // without the trailing "[]"
    std::vector<int> values;
};

struct Fixture {
    std::string name;
    IpcMessage::MsgType type;
    IpcMessage::MsgVal val;
    std::vector<Leaf> leaves;
    std::vector<ArrayLeaf> arrays;
};

// Per-frame notification exchanged between frameReceiver and frameProcessor
// (FrameReceiverRxThread.cpp frame_ready, SharedBufferFrame.cpp frame_release).
Fixture make_frame_ready()
{
    Fixture f { "frame_ready", IpcMessage::MsgTypeNotify, IpcMessage::MsgValNotifyFrameReady, {}, {} };
    f.leaves = {
        { "frame", uint64_t(123456789) },
        { "buffer_id", 17 },
    };
    return f;
}

// A frameProcessor plugin configure command: ~30 nested parameters plus a couple of arrays.
Fixture make_configure()
{
    Fixture f { "configure", IpcMessage::MsgTypeCmd, IpcMessage::MsgValCmdConfigure, {}, {} };
    f.leaves = {
        { "hdf/file/path", std::string("/data/visit/2026/cm12345-1/raw") },
        { "hdf/file/prefix", std::string("scan_000123") },
        { "hdf/file/extension", std::string("h5") },
        { "hdf/frames", 100000 },
        { "hdf/acquisition_id", std::string("acq_20261214_103000") },
        { "hdf/master", std::string("data") },
        { "hdf/write", true },
        { "hdf/timeout_timer_period", 5000 },
        { "hdf/process/number", 4 },
        { "hdf/process/rank", 2 },
        { "hdf/process/blocks_per_file", 1000 },
        { "hdf/process/earliest_version", false },
        { "hdf/process/alignment_threshold", 1 },
        { "hdf/process/alignment_value", 4096 },
        { "hdf/dataset/data/datatype", std::string("uint16") },
        { "hdf/dataset/data/compression", std::string("blosc") },
        { "hdf/dataset/data/blosc_compressor", 1 },
        { "hdf/dataset/data/blosc_level", 4 },
        { "hdf/dataset/data/blosc_shuffle", 2 },
        { "hdf/dataset/data/indexes", true },
        { "hdf/dataset/data/fill_value", 0 },
        { "offset/offset", uint64_t(0) },
        { "offset/frame_offset_adjustment", -3 },
        { "live/frame_frequency", 50 },
        { "live/per_second", 2 },
        { "live/live_view_socket_addr", std::string("tcp://0.0.0.0:5020") },
        { "live/dataset_name", std::string("data") },
        { "gain/threshold_low", 12.5 },
        { "gain/threshold_high", 4096.75 },
        { "gain/enabled", true },
    };
    f.arrays = {
        { "hdf/dataset/data/dims", { 2048, 2048 } },
        { "hdf/dataset/data/chunks", { 1, 512, 512, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 } },
    };
    return f;
}

// A frameProcessor status reply: 10 plugins x 20 nested parameters (~200 leaves).
Fixture make_status()
{
    Fixture f { "status", IpcMessage::MsgTypeAck, IpcMessage::MsgValCmdStatus, {}, {} };
    const char* plugin_names[] = { "fr",     "hdf",    "live",   "offset", "gain",
                                   "kafka",  "sum",    "gapfill", "param",  "blosc" };
    for (int p = 0; p < 10; ++p) {
        std::string base = plugin_names[p];
        auto add = [&](const std::string& name, Value v) { f.leaves.push_back({ base + "/" + name, std::move(v) }); };
        add("name", base + "_plugin");
        add("enabled", p % 3 != 0);
        add("frames_received", uint64_t(1000000 + 12345 * p));
        add("frames_processed", uint64_t(999000 + 12345 * p));
        add("frames_dropped", p);
        add("frames_timed_out", 0);
        add("rate", 1234.5 + p);
        add("queue/size", 64);
        add("queue/high_water", 12 + p);
        add("queue/current", p % 4);
        add("timing/last_process", 105 + p);
        add("timing/max_process", 9876 + p);
        add("timing/mean_process", 210.25 + p);
        add("timing/last_frame", uint64_t(987654 + p));
        add("error/count", 0);
        add("error/last", std::string("none"));
        add("config/mode", std::string("normal"));
        add("config/threads", 4);
        add("config/debug", false);
        add("config/version", std::string("1.12.0-42-gabcdef0"));
    }
    return f;
}

// ---------------------------------------------------------------------------------------------
// Fixture <-> IpcMessage
// ---------------------------------------------------------------------------------------------

void build(IpcMessage& msg, const Fixture& f)
{
    for (const auto& leaf : f.leaves) {
        std::visit([&](const auto& v) { msg.set_param(leaf.path, v); }, leaf.value);
    }
    for (const auto& arr : f.arrays) {
        const std::string path = arr.path + "[]";
        for (int v : arr.values) {
            msg.set_param(path, v);
        }
    }
}

// Read every scalar leaf (arrays are not readable through the common API subset)
void access_all(IpcMessage& msg, const Fixture& f)
{
    for (const auto& leaf : f.leaves) {
        std::visit(
            [&](const auto& v) {
                using T = std::decay_t<decltype(v)>;
                T got = msg.get_param<T>(leaf.path);
                do_not_optimize(got);
            },
            leaf.value
        );
    }
}

// Verify a parsed message holds exactly the fixture's leaf values; exits on mismatch
void verify(IpcMessage& msg, const Fixture& f, const std::string& context)
{
    if (msg.get_msg_type() != f.type || msg.get_msg_val() != f.val) {
        std::cerr << "VERIFY FAILED [" << context << "] " << f.name << ": wrong msg_type/msg_val\n";
        std::exit(2);
    }
    for (const auto& leaf : f.leaves) {
        bool ok = std::visit(
            [&](const auto& v) {
                using T = std::decay_t<decltype(v)>;
                return msg.get_param<T>(leaf.path) == v;
            },
            leaf.value
        );
        if (!ok) {
            std::cerr << "VERIFY FAILED [" << context << "] " << f.name << ": " << leaf.path << "\n";
            std::exit(2);
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Timing
// ---------------------------------------------------------------------------------------------

using Clock = std::chrono::steady_clock;

struct Result {
    double median_ns;
    double min_ns;
};

double time_iters(const std::function<void()>& op, std::size_t iters)
{
    auto start = Clock::now();
    for (std::size_t i = 0; i < iters; ++i) {
        op();
    }
    return std::chrono::duration<double, std::nano>(Clock::now() - start).count();
}

Result run_benchmark(const std::function<void()>& op, double target_ms, int repeats)
{
    // Warm up and calibrate: double iterations until a batch takes >= 20 ms
    std::size_t iters = 16;
    double ns = 0;
    while (true) {
        ns = time_iters(op, iters);
        if (ns >= 20e6) {
            break;
        }
        iters *= 2;
    }
    const double per_op = ns / iters;
    iters = std::max<std::size_t>(1, static_cast<std::size_t>(target_ms * 1e6 / per_op));

    std::vector<double> samples;
    samples.reserve(repeats);
    for (int r = 0; r < repeats; ++r) {
        samples.push_back(time_iters(op, iters) / iters);
    }
    std::sort(samples.begin(), samples.end());
    return { samples[samples.size() / 2], samples.front() };
}

std::string read_file(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        std::cerr << "Cannot read " << path << "\n";
        std::exit(1);
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

} // namespace

int main(int argc, char** argv)
{
    bool csv = false;
    double target_ms = 200;
    int repeats = 7;
    std::string dump_dir, input_dir;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) {
                std::cerr << "Missing value for " << arg << "\n";
                std::exit(1);
            }
            return argv[++i];
        };
        if (arg == "--csv") {
            csv = true;
        } else if (arg == "--time-ms") {
            target_ms = std::stod(next());
        } else if (arg == "--repeats") {
            repeats = std::stoi(next());
        } else if (arg == "--dump") {
            dump_dir = next();
        } else if (arg == "--input") {
            input_dir = next();
        } else {
            std::cerr << "Unknown argument " << arg << "\n";
            return 1;
        }
    }

    const std::string impl = BENCH_STR(BENCH_IMPL);
    const std::vector<Fixture> fixtures = { make_frame_ready(), make_configure(), make_status() };

    if (!dump_dir.empty()) {
        for (const auto& f : fixtures) {
            IpcMessage msg(f.type, f.val);
            build(msg, f);
            std::ofstream out(dump_dir + "/" + f.name + ".json", std::ios::binary);
            out << std::string_view(msg.encode());
        }
        return 0;
    }

    if (!csv) {
        std::cout << "Implementation: " << impl << "  (" << repeats << " repeats x ~" << target_ms
                  << " ms, median/min per op)\n";
        std::cout << std::left << std::setw(12) << "fixture" << std::setw(14) << "op" << std::right
                  << std::setw(8) << "bytes" << std::setw(14) << "median ns" << std::setw(14) << "min ns"
                  << std::setw(14) << "kops/s" << "\n";
    }

    for (const auto& f : fixtures) {
        // Message prebuilt with this implementation, used by encode-only and round-trip
        IpcMessage prebuilt(f.type, f.val);
        build(prebuilt, f);

        // Input text for parse benchmarks: shared canonical file if given, else own encoding
        std::string text = input_dir.empty() ? std::string(std::string_view(prebuilt.encode()))
                                             : read_file(input_dir + "/" + f.name + ".json");
        const char* text_c = text.c_str();

        // Correctness checks before timing anything
        {
            IpcMessage parsed(text_c);
            verify(parsed, f, input_dir.empty() ? "own encoding" : "canonical input");
            IpcMessage round_trip(std::string(std::string_view(prebuilt.encode())).c_str());
            verify(round_trip, f, "round trip");
        }

        struct Op {
            const char* name;
            std::function<void()> fn;
        };
        const std::vector<Op> ops = {
            { "build+encode",
              [&] {
                  IpcMessage msg(f.type, f.val);
                  build(msg, f);
                  consume(msg.encode());
              } },
            { "encode", [&] { consume(prebuilt.encode()); } },
            { "parse",
              [&] {
                  IpcMessage msg(text_c);
                  do_not_optimize(msg.get_msg_type());
              } },
            { "parse+access",
              [&] {
                  IpcMessage msg(text_c);
                  access_all(msg, f);
              } },
            { "round_trip",
              [&] {
                  IpcMessage msg(prebuilt.encode());
                  do_not_optimize(msg.get_msg_type());
              } },
        };

        for (const auto& op : ops) {
            Result r = run_benchmark(op.fn, target_ms, repeats);
            if (csv) {
                std::cout << impl << "," << f.name << "," << op.name << "," << text.size() << "," << std::fixed
                          << std::setprecision(1) << r.median_ns << "," << r.min_ns << "\n";
            } else {
                std::cout << std::left << std::setw(12) << f.name << std::setw(14) << op.name << std::right
                          << std::setw(8) << text.size() << std::fixed << std::setprecision(1) << std::setw(14)
                          << r.median_ns << std::setw(14) << r.min_ns << std::setw(14) << 1e6 / r.median_ns
                          << "\n";
            }
        }
    }
    return 0;
}
