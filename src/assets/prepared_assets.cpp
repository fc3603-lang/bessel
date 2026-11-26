#include "bessel/engine/bypass.hpp"
#include "bessel/engine/rate_adapter.hpp"
#include "bessel/assets/prepared_assets.hpp"
#include "bessel/modules/effects.hpp"
#if BESSEL_ENABLE_NAM
#include "bessel/modules/nam_amp.hpp"
#include "bessel/modules/nam_wavenet.hpp"
#endif
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <fstream>
#include <map>
#include <optional>
#include <memory>
#include <stdexcept>

namespace bessel {
namespace {
constexpr std::size_t fileBudget = 16 * 1024 * 1024, totalBudget = 64 * 1024 * 1024;
void require(bool condition, const char *message) {
    if (!condition) throw std::invalid_argument(message);
}
std::uint32_t little(std::string_view bytes, std::size_t offset, unsigned width) {
    require(offset <= bytes.size() && width <= bytes.size() - offset, "truncated WAV field");
    std::uint32_t value = 0;
    for (unsigned i = 0; i < width; ++i)
        value |= std::uint32_t(static_cast<unsigned char>(bytes[offset + i])) << (i * 8);
    return value;
}
std::string readBounded(const std::string &path, std::size_t &total) {
    std::ifstream file(path, std::ios::binary);
    require(bool(file), "asset is not readable");
    std::string bytes;
    std::array<char, 16384> buffer{};
    while (file) {
        file.read(buffer.data(), buffer.size());
        const auto count = static_cast<std::size_t>(file.gcount());
        require(count <= fileBudget - bytes.size(), "asset exceeds 16 MiB file budget");
        require(count <= totalBudget - total, "assets exceed 64 MiB total budget");
        bytes.append(buffer.data(), count);
        total += count;
    }
    require(file.eof() && !file.bad(), "asset read failure");
    return bytes;
}
} // namespace

CabImpulse decodeCabWav(std::string_view bytes) {
    require(bytes.size() >= 12 && bytes.substr(0, 4) == "RIFF" && bytes.substr(8, 4) == "WAVE",
            "Cab requires a little-endian RIFF/WAVE file");
    require(little(bytes, 4, 4) == bytes.size() - 8, "WAV RIFF length mismatch");
    std::string_view fmt, data;
    bool haveFmt = false, haveData = false;
    for (std::size_t offset = 12; offset < bytes.size();) {
        require(bytes.size() - offset >= 8, "truncated WAV chunk header");
        const auto id = bytes.substr(offset, 4);
        const std::size_t size = little(bytes, offset + 4, 4);
        offset += 8;
        require(size <= bytes.size() - offset, "truncated WAV chunk");
        const auto payload = bytes.substr(offset, size);
        if (id == "fmt ") {
            require(!haveFmt, "duplicate WAV fmt chunk");
            fmt = payload; haveFmt = true;
        } else if (id == "data") {
            require(!haveData, "duplicate WAV data chunk");
            data = payload; haveData = true;
        }
        offset += size;
        if (size % 2) {
            require(offset < bytes.size(), "missing WAV odd-chunk pad byte");
            ++offset;
        }
    }
    require(haveFmt && haveData, "WAV requires fmt and data chunks");
    require(fmt.size() >= 16, "truncated WAV fmt");
    const auto format = little(fmt, 0, 2), channels = little(fmt, 2, 2);
    const auto rate = little(fmt, 4, 4), byteRate = little(fmt, 8, 4);
    const auto alignment = little(fmt, 12, 2), bits = little(fmt, 14, 2);
    require(format != 0xfffe, "WAVE_FORMAT_EXTENSIBLE is not supported");
    require(format == 1 || format == 3, "WAV requires PCM or IEEE float encoding");
    require(fmt.size() == 16 || (fmt.size() == 18 && little(fmt, 16, 2) == 0),
            "unsupported WAV fmt extension");
    require(channels == 1 || channels == 2, "WAV IR requires mono or stereo");
    require(rate > 0 && rate <= 768000, "unsupported WAV sample rate");
    require((format == 1 && (bits == 16 || bits == 24 || bits == 32)) ||
                (format == 3 && bits == 32), "unsupported WAV sample bit depth");
    const auto sampleBytes = bits / 8;
    require(alignment == channels * sampleBytes && byteRate == rate * alignment,
            "WAV block alignment or byte rate mismatch");
    require(!data.empty() && data.size() % alignment == 0, "empty or incomplete WAV frames");
    const auto frames = data.size() / alignment;
    require(frames <= 65536, "WAV IR exceeds 65536 frames");
    CabImpulse result;
    result.sampleRate = rate;
    result.channels.assign(channels, std::vector<float>(frames));
    for (std::size_t f = 0; f < frames; ++f) {
        for (std::size_t c = 0; c < channels; ++c) {
            const auto raw = little(data, f * alignment + c * sampleBytes, sampleBytes);
            float value;
            if (format == 3) {
                value = std::bit_cast<float>(raw);
                require(std::isfinite(value), "non-finite WAV IR sample");
            } else {
                const auto signedValue = (raw & (std::uint32_t{1} << (bits - 1)))
                    ? static_cast<std::int64_t>(raw) - (std::int64_t{1} << bits)
                    : static_cast<std::int64_t>(raw);
                value = static_cast<float>(static_cast<double>(signedValue) /
                                          static_cast<double>(std::uint64_t{1} << (bits - 1)));
            }
            result.channels[c][f] = value;
        }
    }
    return result;
}

CodecResult<ModuleRegistry> preparePresetRegistry(const RigPreset &preset) {
    std::string currentNode;
    try {
        auto checked = validatePreset(preset);
        if (!checked) return {std::nullopt, std::move(checked.diagnostics)};
        const auto &p = *checked.value;
        auto registry = makeBuiltinRegistry();
        std::map<std::string, std::shared_ptr<const CabImpulse>, std::less<>> cabs, micsB, players;
#if BESSEL_ENABLE_NAM
        using NamModel = decltype(decodeNamLstm(std::string_view{}));
        std::map<std::string, std::shared_ptr<const NamModel>, std::less<>> amps;
        using WaveModel = decltype(decodeNamWaveNet(std::string_view{}));
        std::map<std::string, std::shared_ptr<const WaveModel>, std::less<>> waves;
#endif
        for (const auto &node : p.graph.nodes) {
            currentNode = node.instanceId;
            if (node.typeId == "cab.ir" || node.typeId == "ir.player" || node.typeId == "amp.nam.lstm" ||
                node.typeId == "amp.nam.wavenet") {
                const auto count = std::count_if(p.assets.begin(), p.assets.end(),
                    [&](const auto &a) { return a.nodeId == node.instanceId && a.role.empty(); });
                require(count == 1, "Cab/Amp node requires exactly one asset");
                // Only a Cab takes a second file: its microphone B.
                require(node.typeId == "cab.ir" || std::none_of(p.assets.begin(), p.assets.end(), [&](const auto &a) {
                            return a.nodeId == node.instanceId && !a.role.empty();
                        }), "only a Cab takes a second (microphone B) file");
            }
        }
        std::size_t total = 0;
        for (const auto &asset : p.assets) {
            currentNode = asset.nodeId;
            // The bytes checked by SHA256 are exactly those passed to the decoder.
            // No later pathname access is captured by the module factories.
            auto bytes = readBounded(asset.path, total);
            require(sha256(bytes) == asset.sha256, "asset SHA256 mismatch");
            const auto node = std::find_if(p.graph.nodes.begin(), p.graph.nodes.end(),
                [&](const auto &n) { return n.instanceId == asset.nodeId; });
            if (node->typeId == "cab.ir") // Each microphone's file at unit energy.
                (asset.role.empty() ? cabs : micsB)
                    .emplace(asset.nodeId, std::make_shared<const CabImpulse>(normalizeCabImpulse(decodeCabWav(bytes))));
            else if (node->typeId == "ir.player") // As the file holds it: no normalising.
                players.emplace(asset.nodeId, std::make_shared<const CabImpulse>(decodeCabWav(bytes)));
            else if (node->typeId == "amp.nam.lstm" || node->typeId == "amp.nam.wavenet") {
#if BESSEL_ENABLE_NAM
                if (node->typeId == "amp.nam.lstm")
                    amps.emplace(asset.nodeId, std::make_shared<const NamModel>(decodeNamLstm(bytes)));
                else
                    waves.emplace(asset.nodeId, std::make_shared<const WaveModel>(decodeNamWaveNet(bytes)));
#else
                throw std::invalid_argument("NAM backend is disabled (BESSEL_ENABLE_NAM=OFF)");
#endif
            }
        }
        registry.add("ir.player", [players](const NodeSpec &node, const ProcessSpec &spec) {
            const auto found = players.find(node.instanceId);
            require(found != players.end(), "IR Player file was not prepared for this node");
            return makeBypassable(node.channels, spec,
                makeIrPlayerModule(node, spec, resampleCabImpulse(*found->second, spec.sampleRate)));
        }, [players](const NodeSpec &node, const ProcessSpec &spec) {
            const auto found = players.find(node.instanceId);
            require(found != players.end(), "IR Player file was not prepared for this node");
            return irPlayerStateSamples(node, resampleCabImpulse(*found->second, spec.sampleRate)) +
                bypassStateSamples(node.channels, spec, 0);
        });
        registry.add("cab.ir", [cabs, micsB](const NodeSpec &node, const ProcessSpec &spec) {
            const auto found = cabs.find(node.instanceId);
            require(found != cabs.end(), "Cab asset was not prepared for this node");
            // A response recorded at another rate is converted here, off the
            // audio thread; the file and its hash are unchanged.
            const auto b = micsB.find(node.instanceId);
            std::optional<ModuleDefinition> micB;
            if (b != micsB.end()) micB = makeCabModule(node, spec, resampleCabImpulse(*b->second, spec.sampleRate));
            return makeBypassable(node.channels, spec, makeCabControls(node.channels, spec,
                makeCabModule(node, spec, resampleCabImpulse(*found->second, spec.sampleRate)), std::move(micB)));
        }, [cabs, micsB](const NodeSpec &node, const ProcessSpec &spec) {
            const auto found = cabs.find(node.instanceId);
            require(found != cabs.end(), "Cab asset was not prepared for this node");
            const auto b = micsB.find(node.instanceId);
            return cabStateSamples(node, resampleCabImpulse(*found->second, spec.sampleRate)) +
                (b == micsB.end() ? 0 : cabStateSamples(node, resampleCabImpulse(*b->second, spec.sampleRate))) +
                cabControlsStateSamples(node.channels, spec) + bypassStateSamples(node.channels, spec, 0);
        });
#if BESSEL_ENABLE_NAM
        registry.add("amp.nam.lstm", [amps](const NodeSpec &node, const ProcessSpec &spec) {
            const auto found = amps.find(node.instanceId);
            require(found != amps.end(), "Amp asset was not prepared for this node");
            // A model runs at its own sample rate; at any other processing
            // rate it is wrapped in a band-limited converter with a fixed,
            // reported delay.
            const auto &model = *found->second;
            return makeBypassable(node.channels, spec, makeAmpPanel(node.channels, spec,
                makeRateAdaptedModule(node.channels, spec, model.sampleRate,
                    [&](const ProcessSpec &inner) { return makeNamLstmModule(node, inner, model); })));
        }, [amps](const NodeSpec &node, const ProcessSpec &spec) -> std::uint64_t {
            const auto found = amps.find(node.instanceId);
            require(found != amps.end(), "Amp asset was not prepared for this node");
            const auto &model = *found->second;
            const auto inner = rateAdaptedSpec(spec, model.sampleRate);
            return std::uint64_t(node.channels) * (4 * model.weights.size() +
                64ull * model.numLayers * model.hiddenSize + 65536 + 2ull * inner.maxBlockFrames) +
                rateAdapterStateSamples(node.channels, spec, model.sampleRate) + ampPanelStateSamples(node.channels, spec) +
                bypassStateSamples(node.channels, spec, rateAdapterLatencyFrames(spec, model.sampleRate));
        });
        registry.add("amp.nam.wavenet", [waves](const NodeSpec &node, const ProcessSpec &spec) {
            const auto found = waves.find(node.instanceId);
            require(found != waves.end(), "WaveNet asset was not prepared for this node");
            const auto &model = *found->second;
            return makeBypassable(node.channels, spec, makeAmpPanel(node.channels, spec,
                makeRateAdaptedModule(node.channels, spec, model.sampleRate,
                    [&](const ProcessSpec &inner) { return makeNamWaveNetModule(node, inner, model); })));
        }, [waves](const NodeSpec &node, const ProcessSpec &spec) -> std::uint64_t {
            const auto found = waves.find(node.instanceId);
            require(found != waves.end(), "WaveNet asset was not prepared for this node");
            // Fixed validated 8-channel, RF 6347 shape only; new shapes need a new estimate.
            return 2097152ull * node.channels +
                rateAdapterStateSamples(node.channels, spec, found->second->sampleRate) +
                ampPanelStateSamples(node.channels, spec) +
                bypassStateSamples(node.channels, spec,
                                   rateAdapterLatencyFrames(spec, found->second->sampleRate));
        });
#endif
        return {std::move(registry), {}};
    } catch (const std::exception &e) {
        return {std::nullopt, {{"asset.prepare", currentNode, {}, e.what()}}};
    } catch (...) {
        return {std::nullopt, {{"asset.prepare", currentNode, {}, "unknown asset preparation failure"}}};
    }
}

CompileResult compilePreset(const RigPreset &preset, const DeviceProfile &profile, const ProcessSpec &spec,
                            const RegistryExtension &extend) {
    try {
        auto registry = preparePresetRegistry(preset);
        if (!registry) return {nullptr, std::move(registry.diagnostics)};
        if (extend) extend(*registry.value);
        return compileRig(preset.graph, profile, spec, *registry.value);
    } catch (const std::exception &e) {
        return {nullptr, {{"asset.compile", {}, {}, e.what()}}};
    } catch (...) {
        return {nullptr, {{"asset.compile", {}, {}, "unknown preset compilation failure"}}};
    }
}
} // namespace bessel
