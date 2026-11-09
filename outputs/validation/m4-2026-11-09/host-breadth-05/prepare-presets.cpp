// Validation-only: current codec -> native AU ClassInfo -> actual offline samples.
// No device, persistent registration, installation, or production source change.
#include "HostState.hpp"
#include <AudioToolbox/AudioToolbox.h>
#include <CoreFoundation/CoreFoundation.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>
using namespace bessel;
using namespace bessel::desktop;
namespace fs = std::filesystem;
void require(bool ok, const char* what) { if (!ok) throw std::runtime_error(what); }
void status(OSStatus code, const char* what) {
    if (code) throw std::runtime_error(std::string(what) + ": " + std::to_string(code));
}
CFPropertyListRef readPlist(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::string bytes{std::istreambuf_iterator<char>(file), {}};
    require(!bytes.empty(), "read template");
    auto data = CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(bytes.data()), bytes.size());
    auto result = CFPropertyListCreateWithData(nullptr, data, kCFPropertyListImmutable, nullptr, nullptr);
    CFRelease(data);
    require(result && CFGetTypeID(result) == CFDictionaryGetTypeID(), "parse template plist");
    return result;
}
RigPreset rig(const std::string& kind) {
    const unsigned channels = kind == "mono" ? 1 : 2;
    RigPreset p;
    p.graph.rigId = "bessel.validation.host-breadth-05." + kind;
    p.graph.nodes = {{"in", "utility.input", channels}, {"g", "utility.gain", channels},
                     {"out", "utility.output", channels}};
    p.graph.connections = {{"in", "out", "g", "in"}, {"g", "out", "out", "in"}};
    p.controls.baseValues = {{{"g", "gain"}, kind == "zero" ? 0.0f : 1.0f}};
    p.controls.hostSlots = {{0, {"g", "gain"}, kind == "zero" ? .5f : .53125f}};
    if (kind == "aux") {
        p.graph.nodes.push_back({"aux", "utility.input", 2, 2});
        p.graph.nodes.push_back({"mix", "utility.merge", 2});
        p.graph.nodes.back().mixGains = {2, -1};
        p.graph.connections = {{"in", "out", "g", "in"}, {"g", "out", "mix", "a"},
                               {"aux", "out", "mix", "b"}, {"mix", "out", "out", "in"}};
    }
    if (kind == "latency") {
        p.graph.nodes.push_back({"delay", "utility.latency", 2});
        p.graph.nodes.back().algorithmLatencyFrames = 128;
        p.graph.connections = {{"in", "out", "g", "in"}, {"g", "out", "delay", "in"},
                               {"delay", "out", "out", "in"}};
    }
    return p;
}
struct Input { bool aux{}, impulse{}; unsigned pulls{}; };
OSStatus input(void* context, AudioUnitRenderActionFlags*, const AudioTimeStamp* time,
               UInt32, UInt32 frames, AudioBufferList* buffers) {
    auto& source = *static_cast<Input*>(context);
    ++source.pulls;
    for (UInt32 c = 0; c < buffers->mNumberBuffers; ++c) {
        if (!buffers->mBuffers[c].mData) return kAudio_ParamError;
        auto* samples = static_cast<float*>(buffers->mBuffers[c].mData);
        for (UInt32 f = 0; f < frames; ++f) {
            const auto absolute = static_cast<long long>(time->mSampleTime) + f;
            samples[f] = source.impulse ? (absolute == c ? (c == 0 ? .5f : -.25f) : 0.0f)
                         : source.aux ? (c == 0 ? .0625f : -.125f) : .25f;
        }
    }
    return noErr;
}
struct Unit {
    AudioUnit value{};
    ~Unit() { if (value) { AudioUnitUninitialize(value); AudioComponentInstanceDispose(value); } }
};
void format(AudioUnit unit, AudioUnitScope scope, unsigned bus, unsigned channels) {
    AudioStreamBasicDescription value{};
    value.mSampleRate = 96000;
    value.mFormatID = kAudioFormatLinearPCM;
    value.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagIsNonInterleaved;
    value.mBytesPerFrame = value.mBytesPerPacket = 4;
    value.mFramesPerPacket = 1;
    value.mChannelsPerFrame = channels;
    value.mBitsPerChannel = 32;
    status(AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, scope, bus, &value, sizeof(value)), "format");
}
void verify(AudioComponent component, CFDictionaryRef preset, const std::string& kind,
            bool forceEarly) {
    Unit unit;
    Input main{false, kind == "latency"}, aux{true, false};
    status(AudioComponentInstanceNew(component, &unit.value), "instantiate");
    const unsigned channels = kind == "mono" ? 1 : 2;
    format(unit.value, kAudioUnitScope_Input, 0, channels);
    format(unit.value, kAudioUnitScope_Output, 0, channels);
    AURenderCallbackStruct callback{input, &main};
    status(AudioUnitSetProperty(unit.value, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &callback, sizeof(callback)), "main callback");
    if (kind == "aux") {
        format(unit.value, kAudioUnitScope_Input, 1, 2);
        callback.inputProcRefCon = &aux;
        status(AudioUnitSetProperty(unit.value, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 1, &callback, sizeof(callback)), "aux callback");
    }
    UInt32 maxFrames = 128, offline = 1;
    status(AudioUnitSetProperty(unit.value, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, &maxFrames, sizeof(maxFrames)), "max frames");
    status(AudioUnitSetProperty(unit.value, kAudioUnitProperty_OfflineRender, kAudioUnitScope_Global, 0, &offline, sizeof(offline)), "offline");
    // The AU wrapper applies negotiated mono/aux layouts during initialize.
    // Load those explicit-layout presets after initialize, as a Logic preset action.
    // Latency changes are intentionally rejected live, so set that stereo Rig first.
    const bool lateRestore = kind != "latency" && !forceEarly;
    if (lateRestore) status(AudioUnitInitialize(unit.value), "initialize before preset");
    CFPropertyListRef state = preset;
    status(AudioUnitSetProperty(unit.value, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &state, sizeof(state)), "restore");
    if (!lateRestore) status(AudioUnitInitialize(unit.value), "initialize after state");
    Float64 latency = -1;
    UInt32 size = sizeof(latency);
    status(AudioUnitGetProperty(unit.value, kAudioUnitProperty_Latency, kAudioUnitScope_Global, 0, &latency, &size), "latency property");
    require(std::abs(latency - (kind == "latency" ? 128.0 / 96000 : 0)) < 1e-12, "reported latency");
    struct Buffers { UInt32 count; AudioBuffer values[2]; } buffers{channels, {}};
    std::array<std::array<float, 128>, 2> data{};
    double maxError = 0;
    for (unsigned block = 0; block < 3; ++block) {
        for (unsigned c = 0; c < channels; ++c) {
            data[c].fill(99);
            buffers.values[c] = {1, 128 * sizeof(float), data[c].data()};
        }
        AudioTimeStamp time{};
        time.mFlags = kAudioTimeStampSampleTimeValid;
        time.mSampleTime = block * 128;
        AudioUnitRenderActionFlags flags = 0;
        status(AudioUnitRender(unit.value, &flags, &time, 0, 128, reinterpret_cast<AudioBufferList*>(&buffers)), "render");
        for (unsigned c = 0; c < channels; ++c)
            for (unsigned f = 0; f < 128; ++f) {
                const unsigned absolute = block * 128 + f;
                const float expected = kind == "latency" ? (absolute == 128 + c ? (c == 0 ? .5f : -.25f) : 0.0f)
                                     : kind == "aux" ? (c == 0 ? .4375f : .625f)
                                     : kind == "zero" ? 0.0f : .25f;
                require(std::isfinite(data[c][f]), "finite output");
                maxError = std::max(maxError, std::abs(double(data[c][f]) - expected));
            }
    }
    require(maxError <= 1e-6, "actual samples");
    require(main.pulls == 3 && (kind != "aux" || aux.pulls == 3), "actual input pulls");
    CFPropertyListRef saved = nullptr;
    size = sizeof(saved);
    status(AudioUnitGetProperty(unit.value, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &saved, &size), "save readback");
    auto bytes = static_cast<CFDataRef>(CFDictionaryGetValue(static_cast<CFDictionaryRef>(saved), CFSTR("jucePluginState")));
    require(bytes && CFGetTypeID(bytes) == CFDataGetTypeID(), "saved plugin data");
    auto decoded = decodeHostState({reinterpret_cast<const char*>(CFDataGetBytePtr(bytes)), static_cast<std::size_t>(CFDataGetLength(bytes))});
    require(bool(decoded), "decode saved state");
    const auto* daw = std::get_if<DawState>(&decoded.value->core);
    std::cerr << "READBACK " << kind << " variant=" << decoded.value->core.index()
              << " rig=" << (daw ? daw->committed.graph.rigId : std::get<RigPreset>(decoded.value->core).graph.rigId)
              << " pulls=" << main.pulls << " maxAbsError=" << maxError << '\n';
    require(daw && daw->committed.graph.rigId == rig(kind).graph.rigId, "applied Rig readback");
    CFRelease(saved);
    std::cout << "PASS " << kind << " channels=" << channels << " auxPulls=" << aux.pulls
              << " maxAbsError=" << maxError << " reportedLatencySeconds=" << latency << '\n';
}
int main(int argc, char** argv) {
    try {
        require(argc == 5, "mode[prepare|verify|verify-early] template bundle output arguments");
        const bool preparation = std::string(argv[1]) == "prepare";
        const bool early = std::string(argv[1]) == "verify-early";
        require(preparation || std::string(argv[1]) == "verify" || early, "mode");
        AudioComponent component = nullptr;
        if (!preparation) {
            auto url = CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8*>(argv[3]), std::char_traits<char>::length(argv[3]), true);
            auto bundle = CFBundleCreate(nullptr, url);
            CFRelease(url);
            require(bundle && CFBundleLoadExecutable(bundle), "load exact AU");
            auto factory = reinterpret_cast<AudioComponentFactoryFunction>(CFBundleGetFunctionPointerForName(bundle, CFSTR("BESSEL_DevelopmentAUFactory")));
            require(factory, "factory");
            AudioComponentDescription description{kAudioUnitType_Effect, 'Bssl', 'Hnkl', 0, 0};
            component = AudioComponentRegister(&description, CFSTR("HANKEL DSP: BESSEL Development"), 0x100, factory);
            require(component, "process-local registration");
            // Keep bundle loaded until process exit; its factory remains registered.
        }
        auto original = readPlist(argv[2]);
        for (const std::string kind : {"mono", "zero", "aux", "latency"}) {
            const fs::path output = fs::path(argv[4]) / ("BESSEL-Validation-" + kind + ".aupreset");
            if (preparation) {
                require(!fs::exists(output), "refuse preset overwrite");
                auto encoded = encodeHostState(HostState{rig(kind)});
                require(bool(encoded) && bool(decodeHostState(*encoded.value)), "codec roundtrip");
                auto dictionary = CFDictionaryCreateMutableCopy(nullptr, 0, static_cast<CFDictionaryRef>(original));
                CFDictionaryRemoveValue(dictionary, CFSTR("data"));
                auto data = CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(encoded.value->data()), encoded.value->size());
                CFDictionarySetValue(dictionary, CFSTR("jucePluginState"), data);
                CFRelease(data);
                auto name = CFStringCreateWithCString(nullptr, ("BESSEL validation " + kind).c_str(), kCFStringEncodingUTF8);
                CFDictionarySetValue(dictionary, CFSTR("name"), name);
                CFRelease(name);
                auto xml = CFPropertyListCreateData(nullptr, dictionary, kCFPropertyListXMLFormat_v1_0, 0, nullptr);
                require(xml, "encode ClassInfo");
                std::ofstream file(output, std::ios::binary);
                file.write(reinterpret_cast<const char*>(CFDataGetBytePtr(xml)), CFDataGetLength(xml));
                file.close();
                require(bool(file), "write ClassInfo");
                CFRelease(xml);
                CFRelease(dictionary);
                std::cout << "PREPARED " << output.filename() << '\n';
            } else {
                auto preset = readPlist(output);
                verify(component, static_cast<CFDictionaryRef>(preset), kind, early);
                CFRelease(preset);
            }
        }
        CFRelease(original);
        return 0;
    } catch (const std::exception& error) { std::cerr << "FAIL " << error.what() << '\n'; return 1; }
}
