// Isolated AUv2 validation. AudioComponentRegister is process-local.
// Some execution sandboxes deny registration; fail explicitly rather than skip.
#include <AudioToolbox/AudioToolbox.h>
#include <CoreFoundation/CoreFoundation.h>
#include <array>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <fstream>
#include <filesystem>
#include <stdexcept>
#include <vector>

void check(bool ok, const char *text) {
    if (!ok)
        throw std::runtime_error(text);
}
void status(OSStatus code, const char *text) {
    if (code) {
        std::cerr << text << ": " << code << '\n';
        throw std::runtime_error(text);
    }
}
struct Unit {
    AudioUnit value{};
    double nextFrame{};
    ~Unit() {
        if (value) {
            AudioUnitUninitialize(value);
            AudioComponentInstanceDispose(value);
        }
    }
};
OSStatus input(void *, AudioUnitRenderActionFlags *, const AudioTimeStamp *, UInt32, UInt32 frames,
               AudioBufferList *buffers) {
    for (UInt32 c = 0; c < buffers->mNumberBuffers; ++c) {
        if (!buffers->mBuffers[c].mData)
            return kAudio_ParamError;
        std::fill_n(static_cast<float *>(buffers->mBuffers[c].mData), frames, .25f);
    }
    return noErr;
}
void configure(AudioUnit unit, double rate) {
    AudioStreamBasicDescription fmt{};
    fmt.mSampleRate = rate;
    fmt.mFormatID = kAudioFormatLinearPCM;
    fmt.mFormatFlags =
        kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagIsNonInterleaved;
    fmt.mBytesPerPacket = fmt.mBytesPerFrame = sizeof(float);
    fmt.mFramesPerPacket = 1;
    fmt.mChannelsPerFrame = 2;
    fmt.mBitsPerChannel = 32;
    status(AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0,
                                &fmt, sizeof(fmt)),
           "input format");
    status(AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0,
                                &fmt, sizeof(fmt)),
           "output format");
    UInt32 max = 128;
    status(AudioUnitSetProperty(unit, kAudioUnitProperty_MaximumFramesPerSlice,
                                kAudioUnitScope_Global, 0, &max, sizeof(max)),
           "max frames");
    AURenderCallbackStruct callback{input, nullptr};
    status(AudioUnitSetProperty(unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input,
                                0, &callback, sizeof(callback)),
           "input callback");
}
void render(Unit &instance, float expected, bool settle = false) {
    auto unit = instance.value;
    struct Buffers {
        UInt32 count = 2;
        AudioBuffer channel[2];
    } buffers;
    std::array<std::array<float, 128>, 2> data{};
    for (int c = 0; c < 2; ++c)
        buffers.channel[c] = {1, 128 * sizeof(float), data[c].data()};
    for (int pass = 0; pass < 3; ++pass) {
        AudioUnitRenderActionFlags flags = 0;
        AudioTimeStamp time{};
        time.mFlags = kAudioTimeStampSampleTimeValid;
        time.mSampleTime = instance.nextFrame;
        instance.nextFrame += 128;
        status(AudioUnitRender(unit, &flags, &time, 0, 128,
                               reinterpret_cast<AudioBufferList *>(&buffers)),
               "render");
        if (!settle || pass > 0)
            for (const auto &channel : data)
                for (auto sample : channel)
                    check(std::abs(sample - expected) <= 1e-6, "first/settled audio samples");
    }
}
AudioUnitParameterID parameter(AudioUnit unit) {
    UInt32 size = 0;
    Boolean writable = false;
    status(AudioUnitGetPropertyInfo(unit, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global,
                                    0, &size, &writable),
           "parameter list size");
    std::vector<AudioUnitParameterID> ids(size / sizeof(AudioUnitParameterID));
    status(AudioUnitGetProperty(unit, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0,
                                ids.data(), &size),
           "parameter list");
    for (auto id : ids) {
        AudioUnitParameterInfo info{};
        size = sizeof(info);
        status(AudioUnitGetProperty(unit, kAudioUnitProperty_ParameterInfo, kAudioUnitScope_Global,
                                    id, &info, &size),
               "parameter info");
        bool found = std::string(info.name) == "Host Slot 001";
        if (info.flags & kAudioUnitParameterFlag_HasCFNameString) {
            found =
                CFStringCompare(info.cfNameString, CFSTR("Host Slot 001"), 0) == kCFCompareEqualTo;
            if (info.flags & kAudioUnitParameterFlag_CFNameRelease)
                CFRelease(info.cfNameString);
        }
        if (found)
            return id;
    }
    throw std::runtime_error("gain parameter not found");
}
void exportPreset(AudioUnit unit, const char *path) {
    check(!std::filesystem::exists(path), "refuse existing preset");
    CFPropertyListRef state = nullptr;
    UInt32 size = sizeof(state);
    status(AudioUnitGetProperty(unit, kAudioUnitProperty_ClassInfo,
                                kAudioUnitScope_Global, 0, &state, &size), "export class info");
    check(state, "export state");
    auto data = CFPropertyListCreateData(nullptr, state, kCFPropertyListXMLFormat_v1_0, 0, nullptr);
    CFRelease(state);
    check(data, "encode native preset");
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char *>(CFDataGetBytePtr(data)), CFDataGetLength(data));
    file.close();
    CFRelease(data);
    check(bool(file), "write native preset");
}
int main(int argc, char **argv) {
    try {
        check(argc == 4, "bundle/unity-preset/half-preset arguments");
        auto url = CFURLCreateFromFileSystemRepresentation(
            nullptr, reinterpret_cast<const UInt8 *>(argv[1]),
            std::char_traits<char>::length(argv[1]), true);
        auto bundle = CFBundleCreate(nullptr, url);
        CFRelease(url);
        check(bundle, "bundle");
        check(CFBundleLoadExecutable(bundle), "load executable");
        auto factory = reinterpret_cast<AudioComponentFactoryFunction>(
            CFBundleGetFunctionPointerForName(bundle, CFSTR("BESSEL_DevelopmentAUFactory")));
        check(factory, "factory export");
        AudioComponentDescription desc{kAudioUnitType_Effect, 'Bssl', 'Hnkl', 0, 0};
        auto component =
            AudioComponentRegister(&desc, CFSTR("HANKEL DSP: BESSEL Development"), 0x100, factory);
        check(component, "process-local register");
        Unit source;
        status(AudioComponentInstanceNew(component, &source.value), "source instance");
        configure(source.value, 48000);
        status(AudioUnitInitialize(source.value), "source initialize");
        render(source, .25f);
        exportPreset(source.value, argv[2]);
        auto id = parameter(source.value);
        float normalized = .515625f;
        AudioUnitParameterStringFromValue text{id, &normalized, nullptr};
        UInt32 textSize = sizeof(text);
        status(AudioUnitGetProperty(source.value, kAudioUnitProperty_ParameterStringFromValue,
                                    kAudioUnitScope_Global, 0, &text, &textSize),
               "parameter display text");
        const bool nonempty = text.outString && CFStringGetLength(text.outString) > 0;
        check(nonempty, "parameter display text must not be blank");
        AudioUnitParameterValueFromString parsed{id, text.outString, 0};
        UInt32 parsedSize = sizeof(parsed);
        status(AudioUnitGetProperty(source.value, kAudioUnitProperty_ParameterValueFromString,
                                    kAudioUnitScope_Global, 0, &parsed, &parsedSize),
               "parameter value from display text");
        if (text.outString)
            CFRelease(text.outString);
        check(std::abs(parsed.outValue - .515625f) <= 1e-8,
              "parameter text round trip must preserve normalized gain");
        status(AudioUnitSetParameter(source.value, id, kAudioUnitScope_Global, 0,
                                     parsed.outValue, 0),
               "set gain from display text");
        render(source, .125f, true);
        exportPreset(source.value, argv[3]);
        CFPropertyListRef state = nullptr;
        UInt32 size = sizeof(state);
        status(AudioUnitGetProperty(source.value, kAudioUnitProperty_ClassInfo,
                                    kAudioUnitScope_Global, 0, &state, &size),
               "save state");
        check(state, "state");
        Unit restored;
        status(AudioComponentInstanceNew(component, &restored.value), "restored instance");
        configure(restored.value, 96000);
        status(AudioUnitSetProperty(restored.value, kAudioUnitProperty_ClassInfo,
                                    kAudioUnitScope_Global, 0, &state, sizeof(state)),
               "restore state");
        status(AudioUnitInitialize(restored.value), "restored initialize");
        render(restored, .125f);
        float value{};
        status(AudioUnitGetParameter(restored.value, parameter(restored.value),
                                     kAudioUnitScope_Global, 0, &value),
               "read gain");
        check(std::abs(value - .515625f) < 1e-7, "restored parameter");
        // Offline AU hosts can initialize first, then apply the project state.
        Unit late;
        status(AudioComponentInstanceNew(component, &late.value), "late restore instance");
        configure(late.value, 48000);
        UInt32 offline = 1;
        status(AudioUnitSetProperty(late.value, kAudioUnitProperty_OfflineRender,
                                    kAudioUnitScope_Global, 0, &offline, sizeof(offline)),
               "offline mode");
        status(AudioUnitInitialize(late.value), "late restore initialize");
        status(AudioUnitSetProperty(late.value, kAudioUnitProperty_ClassInfo,
                                    kAudioUnitScope_Global, 0, &state, sizeof(state)),
               "late offline restore");
        CFRelease(state);
        render(late, .125f);
        // The process-local registrar retains the factory for this process's
        // lifetime. Do not unload its containing bundle before instance cleanup.
        std::cout
            << "PASS actual AU: process-local factory, audio, gain, 48k save / 96k fresh restore\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL " << error.what() << '\n';
        return 1;
    }
}
