#include "bessel/engine/engine.hpp"
#include "rig_io.hpp"
#include "test_modules.hpp"
#include "text.hpp"
#include "wav.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <numbers>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
namespace fs = std::filesystem;
namespace {
using Args = std::map<std::string, std::string>;
constexpr const char *help = R"(BESSEL offline renderer (no audio device or plugin initialization)
  bessel_render help
  bessel_render generate --signal impulse|sine|sweep|silence|noise --output PATH --sample-rate N --channels N --frames N [--seed N] [--frequency HZ]
  bessel_render render --rig PATH --input WAV --output WAV --report JSON [--block-size N] [--tail-frames N] [--enable-test-modules]
  bessel_render compare --actual WAV --reference WAV [--max-error E] [--spec JSON]
Defaults: block-size 128, tail-frames 0, sine frequency 440 Hz (amplitude 0.25), compare max-error 1e-6.
WAV: little-endian RIFF, IEEE float32 format 3 or PCM16 format 1; output float32. No RF64/compression. 1..8 channels, 8..384 kHz, at most 16777216 samples / 512 MiB input.
Noise: uint32 LCG state = state*1664525+1013904223 (mod 2^32), default seed 1; each interleaved sample = ((state>>8)/8388608 - 1)*0.25.
Sweep: linear 20 Hz to min(20000 Hz, sampleRate*0.45), amplitude 0.25; phase is integrated analytically across requested duration.
Rig format: first line 'bessel-rig 1'; rig ID; io INPUT_CHANNELS OUTPUT_CHANNELS; node ID TYPE [key=value ...]; connect SRC:PORT DST:PORT [sidechain]. Full-line # comments allowed.
Test module test.square requires --enable-test-modules. Errors go to stderr with nonzero exit status; compare prints JSON metrics.
)";
Args parse(int argc, char **argv, int from, const std::set<std::string> &allowed) {
    Args a;
    for (int i = from; i < argc; ++i) {
        std::string k = argv[i];
        if (!allowed.contains(k) || a.contains(k))
            throw std::runtime_error("unknown or duplicate option: " + k);
        if (k == "--enable-test-modules")
            a[k] = "true";
        else {
            if (i + 1 == argc)
                throw std::runtime_error("missing value for " + k);
            a[k] = argv[++i];
            if (a[k].empty())
                throw std::runtime_error("empty option value: " + k);
        }
    }
    return a;
}
const std::string &required(const Args &a, const std::string &k) {
    auto p = a.find(k);
    if (p == a.end())
        throw std::runtime_error("missing required option " + k);
    return p->second;
}
std::string get(const Args &a, const std::string &k, const std::string &fallback) {
    auto p = a.find(k);
    return p == a.end() ? fallback : p->second;
}
template <class T> T number(const std::string &s) {
    T x{};
    auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), x);
    if (ec != std::errc{} || end != s.data() + s.size())
        throw std::runtime_error("invalid numeric argument: " + s);
    if constexpr (std::is_floating_point_v<T>)
        if (!std::isfinite(x))
            throw std::runtime_error("non-finite numeric argument");
    return x;
}
std::string quote(const std::string &s) {
    offline::requireUtf8(s, "JSON string");
    std::ostringstream o;
    o << '"';
    for (unsigned char c : s) {
        switch (c) {
        case '"':
            o << "\\\"";
            break;
        case '\\':
            o << "\\\\";
            break;
        case '\n':
            o << "\\n";
            break;
        case '\r':
            o << "\\r";
            break;
        case '\t':
            o << "\\t";
            break;
        default:
            if (c < 32)
                o << "\\u" << std::hex << std::setw(4) << std::setfill('0') << int(c) << std::dec;
            else
                o << c;
        }
    }
    o << '"';
    return o.str();
}
fs::path normalizedPath(const fs::path &path) {
    if (path.empty())
        throw std::runtime_error("empty path");
    return fs::weakly_canonical(fs::absolute(path));
}
void distinct(std::initializer_list<fs::path> paths) {
    std::vector<fs::path> seen;
    for (const auto &path : paths) {
        auto c = normalizedPath(path);
        for (const auto &prev : seen)
            if (c == prev || (fs::exists(c) && fs::exists(prev) && fs::equivalent(c, prev)))
                throw std::runtime_error("input/rig/output/report paths must be distinct");
        seen.push_back(c);
    }
}
// Stage all files beside their destination. No destination is touched during DSP,
// encoding, or report generation. A rename is atomic for each individual file.
class Staged {
    fs::path destination_, temporary_, backup_;
    bool hadOriginal_{false};
    bool published_{false};
    bool preserveBackup_{false};

  public:
    explicit Staged(fs::path destination) : destination_(std::move(destination)) {
        static std::atomic<unsigned> serial{};
        if (!fs::is_directory(destination_.parent_path().empty() ? fs::path(".")
                                                                 : destination_.parent_path()))
            throw std::runtime_error("output parent directory does not exist");
        if (fs::exists(destination_) && !fs::is_regular_file(destination_))
            throw std::runtime_error("output must be a regular file");
        auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned i = 0; i < 100; ++i) {
            temporary_ = destination_;
            temporary_ += ".bessel-tmp-" + std::to_string(stamp) + "-" + std::to_string(serial++);
            backup_ = temporary_;
            backup_ += ".backup";
            if (!fs::exists(temporary_) && !fs::exists(backup_))
                return;
        }
        throw std::runtime_error("cannot choose output staging path");
    }
    ~Staged() {
        std::error_code ec;
        fs::remove(temporary_, ec);
        if (!preserveBackup_)
            fs::remove(backup_, ec);
    }
    const fs::path &path() const { return temporary_; }
    void backupOriginal() {
        if (!fs::exists(destination_))
            return;
        // Copy bytes without inheriting immutable flags from the destination.
        // Both snapshots finish before either destination is replaced.
        std::ifstream in(destination_, std::ios::binary);
        std::ofstream out(backup_, std::ios::binary | std::ios::trunc);
        if (!in || !out)
            throw std::runtime_error("cannot back up output: " + destination_.string());
        std::array<char, 65536> buffer{};
        while (in) {
            in.read(buffer.data(), buffer.size());
            if (in.gcount())
                out.write(buffer.data(), in.gcount());
        }
        if (!in.eof() || in.bad() || !out)
            throw std::runtime_error("output backup failed: " + destination_.string());
        out.close();
        if (!out)
            throw std::runtime_error("output backup close failed: " + destination_.string());
        hadOriginal_ = true;
    }
    void commit() {
        fs::rename(temporary_, destination_);
        published_ = true;
    }
    std::string rollback() {
        if (!published_)
            return {};
        std::error_code ec;
        if (hadOriginal_)
            fs::rename(backup_, destination_, ec);
        else
            fs::remove(destination_, ec);
        if (!ec) {
            published_ = false;
            return {};
        }
        preserveBackup_ = hadOriginal_;
        return "\nrollback failed for " + destination_.string() + ": " + ec.message() +
               (hadOriginal_ ? "; original bytes retained at backup: " + backup_.string()
                             : "; no original file existed; new file remains at destination");
    }
};
void commitPair(Staged &audio, Staged &report) {
    audio.backupOriginal();
    report.backupOriginal();
    try {
        audio.commit();
        report.commit();
    } catch (const std::exception &e) {
        const auto reportRecovery = report.rollback();
        const auto audioRecovery = audio.rollback();
        throw std::runtime_error(std::string("output publication failed: ") + e.what() +
                                 reportRecovery + audioRecovery);
    }
}
void textFile(const fs::path &path, const std::string &text) {
    std::ofstream out(path, std::ios::binary);
    if (!out || !(out << text))
        throw std::runtime_error("report write failed");
    out.close();
    if (!out)
        throw std::runtime_error("report close failed");
}
void generate(const Args &a) {
    auto signal = required(a, "--signal");
    if (signal != "impulse" && signal != "sine" && signal != "sweep" && signal != "silence" &&
        signal != "noise")
        throw std::runtime_error("unknown signal: " + signal);
    auto rate = number<std::uint32_t>(required(a, "--sample-rate")),
         ch = number<std::uint32_t>(required(a, "--channels"));
    auto frames = number<std::uint64_t>(required(a, "--frames"));
    if (rate < 8000 || rate > 384000 || ch < 1 || ch > 8 || frames > offline::maxSamples / ch)
        throw std::runtime_error(
            "generation specification exceeds supported rate/channel/sample limits");
    auto frequency = number<double>(get(a, "--frequency", "440"));
    if (frequency <= 0 || frequency >= rate * .5)
        throw std::runtime_error("frequency must be positive and below Nyquist");
    auto state = number<std::uint32_t>(get(a, "--seed", "1"));
    offline::Wav wav{rate, ch, std::vector<float>(static_cast<std::size_t>(frames * ch))};
    const auto duration = double(frames) / rate, end = std::min(20000., rate * .45);
    for (std::uint64_t f = 0; f < frames; ++f)
        for (std::uint32_t c = 0; c < ch; ++c) {
            double x = 0, t = double(f) / rate;
            if (signal == "impulse")
                x = f == 0 ? 1 : 0;
            else if (signal == "sine")
                x = .25 * std::sin(2 * std::numbers::pi * frequency * t);
            else if (signal == "sweep")
                x = .25 *
                    std::sin(2 * std::numbers::pi * (20 * t + (end - 20) * t * t / (2 * duration)));
            else if (signal == "noise") {
                state = state * 1664525u + 1013904223u;
                x = (double(state >> 8) / 8388608. - 1) * .25;
            }
            wav.samples[static_cast<std::size_t>(f * ch + c)] = static_cast<float>(x);
        }
    Staged staged(required(a, "--output"));
    offline::writeWav(staged.path(), wav);
    staged.commit();
}
void render(const Args &a) {
    fs::path input = required(a, "--input"), rigPath = required(a, "--rig"),
             output = required(a, "--output"), reportPath = required(a, "--report");
    distinct({input, rigPath, output, reportPath});
    auto block = number<std::uint32_t>(get(a, "--block-size", "128"));
    auto tail = number<std::uint64_t>(get(a, "--tail-frames", "0"));
    if (!block || block > 1'048'576)
        throw std::runtime_error("block-size must be 1..1048576");
    auto rig = offline::readRig(rigPath);
    auto in = offline::readWav(input);
    if (in.channels != rig.profile.inputChannels)
        throw std::runtime_error("input WAV channels do not match rig io");
    const auto frames = in.frames();
    if (tail > offline::maxSamples / rig.profile.outputChannels ||
        frames > offline::maxSamples / rig.profile.outputChannels - tail)
        throw std::runtime_error("render exceeds output sample limit");
    bessel::ProcessSpec spec{double(in.sampleRate), block, 8};
    auto registry = bessel::makeBuiltinRegistry();
    if (a.contains("--enable-test-modules"))
        offline::addTestModules(registry);
    bessel::Engine engine;
    engine.prepare(spec);
    const auto diagnostics = engine.loadRig(rig.document, rig.profile, registry);
    if (!diagnostics.empty()) {
        std::ostringstream message;
        message << "rig compilation failed";
        for (const auto &d : diagnostics)
            message << "\n"
                    << d.code << " node=" << d.nodeId << " port=" << d.portId << ": " << d.message;
        throw std::runtime_error(message.str());
    }
    offline::Wav out{
        in.sampleRate, rig.profile.outputChannels,
        std::vector<float>(static_cast<std::size_t>((frames + tail) * rig.profile.outputChannels))};
    std::vector<std::vector<float>> ins(in.channels, std::vector<float>(block)),
        outs(out.channels, std::vector<float>(block));
    std::vector<const float *> ip(in.channels);
    std::vector<float *> op(out.channels);
    for (std::size_t c = 0; c < ip.size(); ++c)
        ip[c] = ins[c].data();
    for (std::size_t c = 0; c < op.size(); ++c)
        op[c] = outs[c].data();
    for (std::uint64_t start = 0; start < frames + tail; start += block) {
        auto n = static_cast<std::uint32_t>(std::min<std::uint64_t>(block, frames + tail - start));
        for (std::uint32_t c = 0; c < in.channels; ++c)
            for (std::uint32_t f = 0; f < n; ++f)
                ins[c][f] =
                    start + f < frames
                        ? in.samples[static_cast<std::size_t>((start + f) * in.channels + c)]
                        : 0.f;
        engine.process({ip, op, n}, {}, {start, 120, true});
        for (std::uint32_t c = 0; c < out.channels; ++c)
            for (std::uint32_t f = 0; f < n; ++f)
                out.samples[static_cast<std::size_t>((start + f) * out.channels + c)] = outs[c][f];
    }
    double peak = 0, sum = 0;
    for (float x : out.samples) {
        if (!std::isfinite(x))
            throw std::runtime_error("non-finite rendered output");
        peak = std::max(peak, std::abs(double(x)));
        sum += double(x) * x;
    }
    if (engine.stats().nonFiniteOutputSamples || engine.stats().invalidBlocks)
        throw std::runtime_error("engine reported non-finite output or invalid block");
    auto rms = out.samples.empty() ? 0 : std::sqrt(sum / out.samples.size());
    if (!std::isfinite(rms))
        throw std::runtime_error("non-finite render metrics");
    std::ostringstream report;
    report << std::setprecision(17)
           << "{\"schemaVersion\":1,\"rigId\":" << quote(rig.document.rigId)
           << ",\"inputPath\":" << quote(input.string())
           << ",\"outputPath\":" << quote(output.string()) << ",\"inputFrames\":" << frames
           << ",\"outputFrames\":" << out.frames() << ",\"inputChannels\":" << in.channels
           << ",\"outputChannels\":" << out.channels << ",\"sampleRate\":" << in.sampleRate
           << ",\"blockSize\":" << block << ",\"latencyFrames\":" << engine.latencyFrames()
           << ",\"tailFrames\":" << tail << ",\"declaredTailFrames\":" << engine.tailFrames()
           << ",\"inputSanitized\":" << engine.stats().sanitizedInputSamples
           << ",\"nonFiniteOutput\":" << engine.stats().nonFiniteOutputSamples
           << ",\"peak\":" << peak << ",\"rms\":" << rms << "}\n";
    Staged audioStage(output), reportStage(reportPath);
    offline::writeWav(audioStage.path(), out);
    textFile(reportStage.path(), report.str());
    commitPair(audioStage, reportStage);
}
void compare(const Args &a) {
    auto limit = number<double>(get(a, "--max-error", "0.000001"));
    if (limit < 0)
        throw std::runtime_error("max-error must be nonnegative");
    if (a.contains("--spec")) {
        std::ifstream in(a.at("--spec"));
        if (!in || fs::file_size(a.at("--spec")) > 4096)
            throw std::runtime_error("cannot read compare spec (maximum 4096 bytes)");
        std::string text((std::istreambuf_iterator<char>(in)), {});
        static const std::regex pattern(
            R"(^\s*\{\s*"maxAbsError"\s*:\s*(-?(?:0|[1-9][0-9]*)(?:\.[0-9]+)?(?:[eE][+-]?[0-9]+)?)\s*\}\s*$)");
        std::smatch match;
        if (!std::regex_match(text, match, pattern))
            throw std::runtime_error("spec must contain exactly one numeric maxAbsError field");
        limit = number<double>(match[1].str());
        if (limit < 0)
            throw std::runtime_error("negative spec maxAbsError");
    }
    auto actual = offline::readWav(required(a, "--actual")),
         reference = offline::readWav(required(a, "--reference"));
    if (actual.channels != reference.channels || actual.sampleRate != reference.sampleRate ||
        actual.frames() != reference.frames())
        throw std::runtime_error("WAV specifications or frame counts differ");
    double max = 0, sum = 0;
    for (std::size_t i = 0; i < actual.samples.size(); ++i) {
        double x = actual.samples[i], y = reference.samples[i];
        if (!std::isfinite(x) || !std::isfinite(y))
            throw std::runtime_error("non-finite comparison input");
        auto err = std::abs(x - y);
        max = std::max(max, err);
        sum += err * err;
    }
    double rms = actual.samples.empty() ? 0 : std::sqrt(sum / actual.samples.size());
    if (!std::isfinite(max) || !std::isfinite(rms))
        throw std::runtime_error("non-finite comparison metrics");
    std::cout << std::setprecision(17) << "{\"schemaVersion\":1,\"frames\":" << actual.frames()
              << ",\"channels\":" << actual.channels << ",\"sampleRate\":" << actual.sampleRate
              << ",\"maxAbsError\":" << max << ",\"rmsError\":" << rms << ",\"threshold\":" << limit
              << ",\"passed\":" << (max <= limit ? "true" : "false") << "}\n";
    if (max > limit)
        throw std::runtime_error("comparison exceeds maxAbsError");
}
} // namespace
int main(int argc, char **argv) {
    try {
        for (int i = 1; i < argc; ++i)
            offline::requireUtf8(argv[i], "command-line argument");
        if (argc < 2)
            throw std::runtime_error("missing command; use bessel_render help");
        std::string command = argv[1];
        if (command == "help" || command == "--help" || command == "-h") {
            if (argc != 2)
                throw std::runtime_error("help takes no options");
            std::cout << help;
        } else if (command == "generate")
            generate(parse(argc, argv, 2,
                           {"--signal", "--output", "--sample-rate", "--channels", "--frames",
                            "--seed", "--frequency"}));
        else if (command == "render")
            render(parse(argc, argv, 2,
                         {"--rig", "--input", "--output", "--report", "--block-size",
                          "--tail-frames", "--enable-test-modules"}));
        else if (command == "compare")
            compare(parse(argc, argv, 2, {"--actual", "--reference", "--max-error", "--spec"}));
        else
            throw std::runtime_error("unknown command: " + command);
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "bessel_render: " << e.what() << '\n';
        return 1;
    }
}
