#include "bessel/application/rig_service.hpp"
#include "bessel/persistence/state_codec.hpp"
#if BESSEL_ENABLE_NAM
#include "bessel/modules/nam_amp.hpp"
#include "bessel/modules/nam_wavenet.hpp"
#endif
#include "number.hpp"
#include "wav.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>

namespace {
class StagedFile {
  public:
    explicit StagedFile(const std::filesystem::path &destination) {
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned attempt = 0; attempt < 32; ++attempt) {
            auto candidate = destination.parent_path() /
                (".bessel-render-" + std::to_string(nonce) + "-" + std::to_string(attempt));
            if (std::filesystem::create_directory(candidate)) { directory_ = std::move(candidate); return; }
        }
        throw std::runtime_error("cannot reserve an exclusive staging directory");
    }
    ~StagedFile() { std::error_code ignored; std::filesystem::remove_all(directory_, ignored); }
    std::filesystem::path path() const { return directory_ / "payload"; }
    void publish(const std::filesystem::path &destination) const {
        // Same-filesystem link creation atomically fails if a competing file
        // appeared. Never rename/truncate over a user's existing destination.
        std::filesystem::create_hard_link(path(), destination);
    }
  private:
    std::filesystem::path directory_;
};
std::string readBytes(const std::filesystem::path &path, std::size_t maximum) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw std::runtime_error("cannot read: " + path.string());
    std::string result;
    char buffer[16384];
    while (stream) {
        stream.read(buffer, sizeof(buffer));
        const auto size = static_cast<std::size_t>(stream.gcount());
        if (size > maximum - result.size()) throw std::runtime_error("file size limit exceeded");
        result.append(buffer, size);
    }
    if (!stream.eof() || stream.bad()) throw std::runtime_error("file read failed");
    return result;
}
std::string quote(std::string_view value) {
    std::ostringstream out;
    out << '"';
    for (unsigned char c : value) {
        if (c == '"' || c == '\\') out << '\\' << char(c);
        else if (c < 32) out << "\\u" << std::hex << std::setfill('0') << std::setw(4) << unsigned(c);
        else out << char(c);
    }
    return out.str() + '"';
}
std::string diagnostics(const std::vector<bessel::Diagnostic> &errors) {
    if (errors.empty()) return "preparation did not publish a plan";
    const auto &d = errors.front();
    return d.code + " [" + d.nodeId + "]: " + d.message;
}
}

int main(int argc, char **argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "help") {
            std::cout << "bessel_model_render --amp MODEL.nam|- --ir CAB.wav|- --input INPUT.wav "
                         "--output OUTPUT.wav --report REPORT.json [--block-size 128]\n"
                         "Offline only. NAM LSTM and the vetted full WaveNet configuration require BESSEL_ENABLE_NAM=ON and the model's exact sample rate. "
                         "Use '-' to omit Amp or Cab; at least one is required. No normalization/resampling, "
                         "no extra tail frames, no existing output/report overwrite.\n";
            return 0;
        }
        std::map<std::string, std::string> args;
        for (int n = 1; n < argc; n += 2) {
            const std::string key = argv[n];
            if (n + 1 >= argc || (key != "--amp" && key != "--ir" && key != "--input" &&
                key != "--output" && key != "--report" && key != "--block-size") || args.contains(key))
                throw std::runtime_error("unknown, duplicate or incomplete option");
            args[key] = argv[n + 1];
        }
        for (const auto key : {"--amp", "--ir", "--input", "--output", "--report"})
            if (!args.contains(key) || args[key].empty()) throw std::runtime_error(std::string("missing ") + key);
        const auto parsed = offline::parseNumber<std::uint32_t>(args.contains("--block-size") ? args["--block-size"] : "128");
        if (!parsed || !*parsed || *parsed > 4096) throw std::runtime_error("block size must be 1..4096");
        if (args["--amp"] == "-" && args["--ir"] == "-") throw std::runtime_error("an Amp or Cab asset is required");
        const auto destination = std::filesystem::weakly_canonical(args["--output"]);
        const auto reportPath = std::filesystem::weakly_canonical(args["--report"]);
        if (destination == reportPath || std::filesystem::exists(destination) || std::filesystem::exists(reportPath))
            throw std::runtime_error("output/report must be distinct new files");
        const auto inputBytes = readBytes(args["--input"], 512 * 1024 * 1024);
        const auto input = offline::decodeWav(inputBytes);
        if (input.channels != 1 && input.channels != 2) throw std::runtime_error("model renderer requires mono or stereo input");
        bessel::RigPreset preset;
        preset.graph.rigId = "bessel.m5.offline";
        preset.graph.nodes = {{"input", "utility.input", input.channels}};
        std::string previous = "input", ampHash, irHash, ampType;
        for (const auto &[key, id, type] : {
                 std::tuple{"--amp", "amp", "amp.nam.lstm"}, std::tuple{"--ir", "cab", "cab.ir"}}) {
            if (args[key] == "-") continue;
            const auto path = std::filesystem::absolute(args[key]).string();
            const auto bytes = readBytes(path, 16 * 1024 * 1024);
            const auto hash = bessel::sha256(bytes);
            std::string moduleType = type;
#if BESSEL_ENABLE_NAM
            if (std::string_view(id) == "amp") {
                try { (void)bessel::decodeNamLstm(bytes); }
                catch (const std::invalid_argument &) {
                    (void)bessel::decodeNamWaveNet(bytes);
                    moduleType = "amp.nam.wavenet";
                }
            }
#endif
            preset.graph.nodes.push_back({id, moduleType, input.channels});
            preset.graph.connections.push_back({previous, "out", id, "in"});
            preset.assets.push_back({id, path, hash});
            (std::string_view(id) == "amp" ? ampHash : irHash) = hash;
            if (std::string_view(id) == "amp") ampType = moduleType;
            previous = id;
        }
        preset.graph.nodes.push_back({"output", "utility.output", input.channels});
        preset.graph.connections.push_back({previous, "out", "output", "in"});
        bessel::ProcessSpec spec{double(input.sampleRate), *parsed, input.channels};
        bessel::DeviceProfile profile;
        profile.inputChannels = profile.outputChannels = input.channels;
        bessel::RealtimeEngine engine(spec);
        bessel::RigService::Task preparation;
        bessel::RigService service(engine, [&](auto task) { preparation = std::move(task); });
        const auto accepted = service.beginPreset(preset, profile, 1);
        if (accepted.outcome != bessel::RequestOutcome::accepted || !preparation)
            throw std::runtime_error("asset preparation request was not accepted");
        preparation();
        const auto receipt = service.readRequest(accepted.ticket);
        if (receipt.state != bessel::RequestState::commitQueued)
            throw std::runtime_error(diagnostics(receipt.diagnostics));
        offline::Wav output{input.sampleRate, input.channels, std::vector<float>(input.samples.size())};
        std::vector<std::vector<float>> in(input.channels, std::vector<float>(*parsed));
        std::vector<std::vector<float>> out(input.channels, std::vector<float>(*parsed));
        std::array<const float *, 2> inputs{}; std::array<float *, 2> outputs{};
        for (unsigned c = 0; c < input.channels; ++c) { inputs[c] = in[c].data(); outputs[c] = out[c].data(); }
        float peak = 0;
        for (std::uint64_t at = 0; at < input.frames();) {
            const auto count = static_cast<std::uint32_t>(std::min<std::uint64_t>(*parsed, input.frames() - at));
            for (unsigned c = 0; c < input.channels; ++c)
                for (unsigned f = 0; f < count; ++f) in[c][f] = input.samples[(at + f) * input.channels + c];
            engine.process({{inputs.data(), input.channels}, {outputs.data(), input.channels}, count});
            for (unsigned c = 0; c < input.channels; ++c)
                for (unsigned f = 0; f < count; ++f) {
                    const auto value = out[c][f];
                    if (!std::isfinite(value)) throw std::runtime_error("non-finite rendered output");
                    output.samples[(at + f) * input.channels + c] = value;
                    peak = std::max(peak, std::abs(value));
                }
            at += count;
        }
        if (engine.readApplied().ticket != accepted.ticket || engine.stats().nonFiniteOutputSamples)
            throw std::runtime_error("plan not applied or non-finite output sanitized");
        const auto snapshot = engine.readApplied();
        StagedFile stagedOutput(destination), stagedReport(reportPath);
        offline::writeWav(stagedOutput.path(), output);
        const auto outputBytes = readBytes(stagedOutput.path(), 512 * 1024 * 1024);
        const auto readback = offline::decodeWav(outputBytes);
        if (readback.samples != output.samples) throw std::runtime_error("output readback mismatch");
        std::ostringstream report;
        report << "{\n  \"schemaVersion\":1,\n  \"sampleRate\":" << input.sampleRate
               << ",\n  \"channels\":" << input.channels << ",\n  \"frames\":" << input.frames()
               << ",\n  \"blockFrames\":" << *parsed << ",\n  \"latencyFrames\":" << snapshot.latencyFrames
               << ",\n  \"tailFrames\":" << snapshot.tailFrames << ",\n  \"peak\":" << std::setprecision(9) << peak
               << ",\n  \"ampModuleType\":" << quote(ampType)
               << ",\n  \"quality\":" << quote(ampType == "amp.nam.wavenet" ? "full" : "fixed")
               << ",\n  \"ampSha256\":" << quote(ampHash) << ",\n  \"irSha256\":" << quote(irHash)
               << ",\n  \"inputSha256\":" << quote(bessel::sha256(inputBytes))
               << ",\n  \"outputSha256\":" << quote(bessel::sha256(outputBytes))
               << ",\n  \"devicesOpened\":false\n}\n";
        {
            std::ofstream stream(stagedReport.path(), std::ios::binary);
            const auto bytes = report.str();
            stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            stream.close();
            if (!stream) throw std::runtime_error("report staging write failed");
        }
        if (readBytes(stagedReport.path(), 1024 * 1024) != report.str())
            throw std::runtime_error("report readback mismatch");
        stagedOutput.publish(destination);
        try { stagedReport.publish(reportPath); }
        catch (const std::exception &error) {
            // Keep the valid new WAV; rolling back its pathname could delete a
            // concurrent replacement. A partial publication is an error.
            throw std::runtime_error(std::string("WAV published; report was not published: ") + error.what());
        }
        std::cout << "PASS offline asset render: " << input.frames() << " frames; peak=" << peak << '\n';
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL " << error.what() << '\n';
        return 1;
    }
}
