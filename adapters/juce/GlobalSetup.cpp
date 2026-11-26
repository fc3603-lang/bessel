#include "GlobalSetup.hpp"
#include "AssetLibrary.hpp"
#include <algorithm>
#include <cmath>

namespace bessel::desktop {
namespace {
float number(const juce::var &v, float fallback, float low, float high) {
    if (!v.isDouble() && !v.isInt() && !v.isInt64()) return fallback;
    const auto value = static_cast<float>(static_cast<double>(v));
    return std::isfinite(value) ? std::clamp(value, low, high) : fallback;
}
juce::var parse(const juce::File &file) {
    if (!file.existsAsFile()) return {};
    return juce::JSON::parse(file);
}
} // namespace

juce::File GlobalSetup::defaultFile() {
    const auto own = juce::SystemStats::getEnvironmentVariable("BESSEL_GLOBAL_SETUP", {});
    if (own.isNotEmpty()) return juce::File(own);
    return AssetLibrary::defaultIndex().getSiblingFile("Global Setup.json");
}

GlobalSetup::GlobalSetup(juce::File file) : file_(std::move(file)) {}

GlobalSettings GlobalSetup::read() const {
    GlobalSettings s;
    const auto root = parse(file_);
    if (!root.isObject()) return s;
    s.tunerReference = number(root["tunerReference"], 440, 430, 450);
    if (root["tunerMutes"].isBool()) s.tunerMutes = root["tunerMutes"];
    if (const auto &d = root["device"]; d.isObject()) {
        DeviceSettings device;
        device.inputName = d["input"].toString().toStdString();
        device.outputName = d["output"].toString().toStdString();
        device.midiInputName = d["midiInput"].toString().toStdString();
        device.midiOutputName = d["midiOutput"].toString().toStdString();
        const auto rate = static_cast<double>(number(d["sampleRate"], 48000, 0, 1e6));
        device.sampleRate = rate == 44100 || rate == 48000 || rate == 96000 ? rate : 48000;
        const auto frames = static_cast<std::uint32_t>(number(d["bufferFrames"], 128, 0, 4096));
        device.bufferFrames = frames == 64 || frames == 128 || frames == 256 || frames == 512 ? frames : 128;
        device.inputChannels = number(d["inputChannels"], 2, 1, 2) == 1 ? 1 : 2;
        device.outputChannels = number(d["outputChannels"], 2, 1, 2) == 1 ? 1 : 2;
        if (device.inputChannels == 2) device.outputChannels = 2; // 2 in 1 out is not a choice.
        const auto starts = [&](const juce::var &list, auto &into) {
            if (const auto *a = list.getArray(); a && a->size() == static_cast<int>(devicePairs))
                for (std::size_t i = 0; i < devicePairs; ++i)
                    into[i] = static_cast<std::int32_t>(
                        number((*a)[static_cast<int>(i)], -1, -1, static_cast<float>(deviceChannelLimit)));
        };
        starts(d["inputStarts"], device.inputStarts);
        starts(d["outputStarts"], device.outputStarts);
        s.device = std::move(device);
    }
    if (const auto *trims = root["inputTrimDb"].getArray(); trims && trims->size() == static_cast<int>(devicePairs))
        for (std::size_t i = 0; i < devicePairs; ++i)
            s.inputTrimDb[i] = number((*trims)[static_cast<int>(i)], 0, -inputTrimLimitDb, inputTrimLimitDb);
    if (root["monitorEqOn"].isBool()) s.monitorEqOn = root["monitorEqOn"];
    if (const auto scale = static_cast<int>(number(root["displayScale"], 100, 0, 1000)); scale == 125 || scale == 150)
        s.displayScale = scale;
    if (root["smallTuner"].isBool()) s.smallTuner = root["smallTuner"];
    const auto appearance = root["appearance"].toString();
    if (appearance == "day") s.appearance = Appearance::day;
    else if (appearance == "system") s.appearance = Appearance::system;
    else if (appearance == "custom") s.appearance = Appearance::custom;
    if (const auto &c = root["customAppearance"]; c.isObject()) {
        s.customLight = c["base"].toString() == "light";
        if (const auto accent = c["accent"].toString(); accent.length() == 7 && accent.startsWithChar('#') &&
                                                        accent.substring(1).containsOnly("0123456789abcdefABCDEF"))
            s.customAccent = 0xff000000u | static_cast<std::uint32_t>(accent.substring(1).getHexValue32());
        s.customTintHue = static_cast<int>(number(c["tintHue"], 210, 0, 359));
        s.customTint = static_cast<int>(number(c["tint"], 0, 0, 100));
    }
    if (const auto *bands = root["monitorEq"].getArray(); bands && bands->size() == static_cast<int>(monitorBands))
        for (std::size_t i = 0; i < monitorBands; ++i) {
            const auto &b = (*bands)[static_cast<int>(i)];
            auto &into = s.monitorEq[i];
            into.frequencyHz = number(b["frequency"], into.frequencyHz, 20, 20000);
            into.gainDb = number(b["gain"], 0, -monitorGainLimitDb, monitorGainLimitDb);
            into.q = number(b["q"], into.q, 0.1f, 10);
        }
    return s;
}

bool GlobalSetup::write(const GlobalSettings &s) const {
    // A file that exists but cannot be read is left for the user to repair.
    if (file_.exists() && !parse(file_).isObject()) return false;
    auto *root = new juce::DynamicObject;
    const juce::var keep(root);
    root->setProperty("format", 1);
    root->setProperty("tunerReference", s.tunerReference);
    root->setProperty("tunerMutes", s.tunerMutes);
    if (s.device) {
        auto *d = new juce::DynamicObject;
        root->setProperty("device", juce::var(d));
        d->setProperty("input", juce::String(s.device->inputName));
        d->setProperty("output", juce::String(s.device->outputName));
        d->setProperty("midiInput", juce::String(s.device->midiInputName));
        d->setProperty("midiOutput", juce::String(s.device->midiOutputName));
        d->setProperty("sampleRate", s.device->sampleRate);
        d->setProperty("bufferFrames", static_cast<int>(s.device->bufferFrames));
        d->setProperty("inputChannels", static_cast<int>(s.device->inputChannels));
        d->setProperty("outputChannels", static_cast<int>(s.device->outputChannels));
        const auto list = [](const auto &starts) {
            juce::Array<juce::var> a;
            for (auto v : starts) a.add(static_cast<int>(v));
            return a;
        };
        d->setProperty("inputStarts", list(s.device->inputStarts));
        d->setProperty("outputStarts", list(s.device->outputStarts));
    }
    juce::Array<juce::var> trims;
    for (auto v : s.inputTrimDb) trims.add(v);
    root->setProperty("inputTrimDb", trims);
    root->setProperty("monitorEqOn", s.monitorEqOn);
    juce::Array<juce::var> bands;
    for (const auto &b : s.monitorEq) {
        auto *o = new juce::DynamicObject;
        o->setProperty("frequency", b.frequencyHz);
        o->setProperty("gain", b.gainDb);
        o->setProperty("q", b.q);
        bands.add(juce::var(o));
    }
    root->setProperty("monitorEq", bands);
    root->setProperty("displayScale", s.displayScale);
    root->setProperty("smallTuner", s.smallTuner);
    root->setProperty("appearance", s.appearance == Appearance::day      ? "day"
                                    : s.appearance == Appearance::system ? "system"
                                    : s.appearance == Appearance::custom ? "custom"
                                                                         : "night");
    auto *custom = new juce::DynamicObject;
    root->setProperty("customAppearance", juce::var(custom));
    custom->setProperty("base", s.customLight ? "light" : "dark");
    custom->setProperty("accent", "#" + juce::String::toHexString(static_cast<int>(s.customAccent & 0xffffffu)).paddedLeft('0', 6));
    custom->setProperty("tintHue", juce::jlimit(0, 359, s.customTintHue));
    custom->setProperty("tint", juce::jlimit(0, 100, s.customTint));
    if (!file_.getParentDirectory().createDirectory()) return false;
    juce::TemporaryFile temporary(file_);
    if (!temporary.getFile().replaceWithText(juce::JSON::toString(keep))) return false;
    return temporary.overwriteTargetFileWithTemporary();
}
} // namespace bessel::desktop
