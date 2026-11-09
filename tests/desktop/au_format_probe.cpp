// Isolated AUv2 validation. AudioComponentRegister is process-local.
// Some execution sandboxes deny registration; fail explicitly rather than skip.
#include <AudioToolbox/AudioToolbox.h>
#include <CoreFoundation/CoreFoundation.h>
#include <array>
#include <algorithm>
#include <cmath>
#include <iostream>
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
float inputLevel = .25f;
OSStatus input(void *, AudioUnitRenderActionFlags *, const AudioTimeStamp *, UInt32, UInt32 frames,
               AudioBufferList *buffers) {
    for (UInt32 c = 0; c < buffers->mNumberBuffers; ++c) {
        if (!buffers->mBuffers[c].mData)
            return kAudio_ParamError;
        std::fill_n(static_cast<float *>(buffers->mBuffers[c].mData), frames, inputLevel);
    }
    return noErr;
}
void configure(AudioUnit unit, double rate, UInt32 channels = 2) {
    AudioStreamBasicDescription fmt{};
    fmt.mSampleRate = rate;
    fmt.mFormatID = kAudioFormatLinearPCM;
    fmt.mFormatFlags =
        kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagIsNonInterleaved;
    fmt.mBytesPerPacket = fmt.mBytesPerFrame = sizeof(float);
    fmt.mFramesPerPacket = 1;
    fmt.mChannelsPerFrame = channels;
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
void render(Unit &instance, float expected, bool settle = false, int passes = 3,
            UInt32 channels = 2) {
    auto unit = instance.value;
    struct Buffers {
        UInt32 count = 2;
        AudioBuffer channel[2];
    } buffers;
    buffers.count = channels;
    std::array<std::array<float, 128>, 2> data{};
    for (UInt32 c = 0; c < channels; ++c)
        buffers.channel[c] = {1, 128 * sizeof(float), data[c].data()};
    for (int pass = 0; pass < passes; ++pass) {
        AudioUnitRenderActionFlags flags = 0;
        AudioTimeStamp time{};
        time.mFlags = kAudioTimeStampSampleTimeValid;
        time.mSampleTime = instance.nextFrame;
        instance.nextFrame += 128;
        status(AudioUnitRender(unit, &flags, &time, 0, 128,
                               reinterpret_cast<AudioBufferList *>(&buffers)),
               "render");
        if (!settle || pass > 0)
            for (UInt32 c = 0; c < channels; ++c)
                for (auto sample : data[c])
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
int main(int argc, char **argv) {
    try {
        check(argc == 2, "bundle argument");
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
        status(
            AudioUnitSetParameter(source.value, id, kAudioUnitScope_Global, 0, parsed.outValue, 0),
            "set gain from display text");
        render(source, .125f, true);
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
        // A stopped live callback and a fresh offline pass can both start at
        // sample time zero. Changing mode starts a new rendering epoch.
        Unit repeated;
        status(AudioComponentInstanceNew(component, &repeated.value), "repeat instance");
        configure(repeated.value, 48000);
        status(AudioUnitInitialize(repeated.value), "repeat initialize");
        inputLevel = 0;
        render(repeated, 0, false, 1);
        status(AudioUnitSetProperty(repeated.value, kAudioUnitProperty_OfflineRender,
                                    kAudioUnitScope_Global, 0, &offline, sizeof(offline)),
               "repeat offline mode");
        inputLevel = .25f;
        repeated.nextFrame = 0;
        render(repeated, .25f, false, 1);
        for (auto [mode, sample] : {std::pair{UInt32{0}, -.125f}, std::pair{UInt32{1}, .375f},
                                    std::pair{UInt32{0}, -.125f}}) {
            status(AudioUnitSetProperty(repeated.value, kAudioUnitProperty_OfflineRender,
                                        kAudioUnitScope_Global, 0, &mode, sizeof(mode)),
                   "repeat live/offline boundary");
            inputLevel = sample;
            repeated.nextFrame = 0;
            render(repeated, sample, false, 1);
        }
        // A saved mono state must be restored against the negotiated AU layout,
        // including when ClassInfo arrives before the fresh unit is initialized.
        // Ignoring this state audibly returns unity (.25), instead of half (.125).
        inputLevel = .25f;
        Unit mono;
        status(AudioComponentInstanceNew(component, &mono.value), "mono instance");
        configure(mono.value, 48000, 1);
        status(AudioUnitInitialize(mono.value), "mono initialize");
        render(mono, .25f, false, 3, 1);
        status(AudioUnitSetParameter(mono.value, parameter(mono.value), kAudioUnitScope_Global,
                                     0, .515625f, 0),
               "mono half gain");
        render(mono, .125f, true, 3, 1);
        CFPropertyListRef monoState = nullptr;
        size = sizeof(monoState);
        status(AudioUnitGetProperty(mono.value, kAudioUnitProperty_ClassInfo,
                                    kAudioUnitScope_Global, 0, &monoState, &size),
               "save mono state");
        check(monoState, "mono state");
        Unit monoRestored;
        status(AudioComponentInstanceNew(component, &monoRestored.value), "fresh mono instance");
        configure(monoRestored.value, 96000, 1);
        status(AudioUnitSetProperty(monoRestored.value, kAudioUnitProperty_ClassInfo,
                                    kAudioUnitScope_Global, 0, &monoState, sizeof(monoState)),
               "restore mono before initialize");
        status(AudioUnitInitialize(monoRestored.value), "fresh mono initialize");
        std::cout << "CHECK fresh mono 48k save / 96k pre-initialize restore first block\n";
        render(monoRestored, .125f, false, 3, 1);
        // The new synchronization must not make unavailable explicit endpoints
        // acceptable in an already initialized stereo processor.
        status(AudioUnitSetProperty(restored.value, kAudioUnitProperty_ClassInfo,
                                    kAudioUnitScope_Global, 0, &monoState, sizeof(monoState)),
               "reject mono Rig in running stereo unit");
        CFRelease(monoState);
        render(restored, .125f);
        // The process-local registrar retains the factory for this process's
        // lifetime. Do not unload its containing bundle before instance cleanup.
        std::cout
            << "PASS actual AU: process-local factory, audio, gain, stereo/mono 48k save / 96k fresh restore\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL " << error.what() << '\n';
        return 1;
    }
}
