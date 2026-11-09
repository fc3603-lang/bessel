// Isolated AUv2 validation. AudioComponentRegister is process-local.
// Some execution sandboxes deny registration; fail explicitly rather than skip.
#include <AudioToolbox/AudioToolbox.h>
#include <CoreFoundation/CoreFoundation.h>
#include <array>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <atomic>
#include <dispatch/dispatch.h>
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
std::atomic<float> inputLevel{.25f};
std::atomic<unsigned> inputPullCount{};
OSStatus input(void *, AudioUnitRenderActionFlags *, const AudioTimeStamp *, UInt32, UInt32 frames,
               AudioBufferList *buffers) {
    inputPullCount.fetch_add(1, std::memory_order_relaxed);
    for (UInt32 c = 0; c < buffers->mNumberBuffers; ++c) {
        if (!buffers->mBuffers[c].mData)
            return kAudio_ParamError;
        std::fill_n(static_cast<float *>(buffers->mBuffers[c].mData), frames, inputLevel.load(std::memory_order_acquire));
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
void render(Unit &instance, float expected, bool settle = false, int passes = 3) {
    auto unit = instance.value;
    struct Buffers {
        UInt32 count = 2;
        AudioBuffer channel[2];
    } buffers;
    std::array<std::array<float, 128>, 2> data{};
    for (int c = 0; c < 2; ++c)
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
        std::cout << "RENDER sampleTime=" << time.mSampleTime << " expected=" << expected << " actual=" << data[0][0] << " inputPulls=" << inputPullCount.load() << std::endl;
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
bool remoteRequested = false;
OSStatus instantiate(AudioComponent component, AudioUnit *destination) {
    auto semaphore = dispatch_semaphore_create(0);
    __block AudioUnit result = nullptr;
    __block OSStatus error = -1;
    AudioComponentInstantiate(component,
        remoteRequested ? kAudioComponentInstantiation_LoadOutOfProcess
                        : kAudioComponentInstantiation_LoadInProcess,
        ^(AudioComponentInstance instance, OSStatus code) {
            result = instance;
            error = code;
            dispatch_semaphore_signal(semaphore);
        });
    check(dispatch_semaphore_wait(semaphore, dispatch_time(DISPATCH_TIME_NOW, 10LL * NSEC_PER_SEC)) == 0,
          "asynchronous instantiate within 10 seconds");
    dispatch_release(semaphore);
    if (error) return error;
    *destination = result;
    UInt32 remote = 99;
    UInt32 size = sizeof(remote);
    status(AudioUnitGetProperty(result, kAudioUnitProperty_LoadedOutOfProcess,
                                kAudioUnitScope_Global, 0, &remote, &size), "read actual process mode");
    check(bool(remote) == remoteRequested, "requested process mode actually established");
    std::cout << "INSTANCE loadedOutOfProcess=" << remote << std::endl;
    return noErr;
}
int main(int argc, char **argv) {
 try {
  check(argc==4,"local|remote bessel|apple none|reset|reinitialize");
  remoteRequested=std::string(argv[1])=="remote";
  check(remoteRequested || std::string(argv[1])=="local","mode");
  bool apple=std::string(argv[2])=="apple";
  check(apple || std::string(argv[2])=="bessel","component");
  std::string lifecycle=argv[3];
  check(lifecycle=="none" || lifecycle=="reset" || lifecycle=="reinitialize","lifecycle");
  AudioComponentDescription desc=apple
   ?AudioComponentDescription{kAudioUnitType_Effect,kAudioUnitSubType_SampleDelay,kAudioUnitManufacturer_Apple,0,0}
   :AudioComponentDescription{kAudioUnitType_Effect,'Bssl','Hnkl',0,0};
  auto component=AudioComponentFindNext(nullptr,&desc);check(component,"find exact control component");
  Unit unit;status(instantiate(component,&unit.value),"instantiate control");
  configure(unit.value,48000);
  if(apple)status(AudioUnitSetParameter(unit.value,kSampleDelayParam_DelayFrames,kAudioUnitScope_Global,0,0,0),"zero sample delay");
  status(AudioUnitInitialize(unit.value),"initialize control");
  inputLevel=0;render(unit,0,false,1);
  if(lifecycle=="reinitialize")status(AudioUnitUninitialize(unit.value),"stop old epoch");
  UInt32 offline=1;
  if(!apple)status(AudioUnitSetProperty(unit.value,kAudioUnitProperty_OfflineRender,kAudioUnitScope_Global,0,&offline,sizeof(offline)),"start offline epoch");
  if(lifecycle=="reinitialize")status(AudioUnitInitialize(unit.value),"start new epoch");
  if(lifecycle=="reset")status(AudioUnitReset(unit.value,kAudioUnitScope_Global,0),"reset control");
  inputLevel=.25f;unit.nextFrame=0;render(unit,.25f,false,1);
  std::cout<<"PASS exact "<<(apple?"Apple SampleDelay":"BESSEL")<<" control, lifecycle="<<lifecycle<<std::endl;
  return 0;
 }catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<std::endl;return 1;}
}
