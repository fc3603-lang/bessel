#include <juce_audio_processors_headless/juce_audio_processors_headless.h>
#include "support/test_harness.hpp"
#include <iostream>
#include <cstdlib>

using namespace bessel::test;

namespace {
juce::AudioProcessorParameter *gainSlot(juce::AudioProcessor &processor) {
    for (auto *parameter : processor.getParameters())
        if (parameter->getName(64) == "Host Slot 001")
            return parameter;
    return nullptr;
}
void render(juce::AudioProcessor &processor, float expected) {
    juce::AudioBuffer<float> audio(2, 128);
    juce::MidiBuffer midi;
    for (int pass = 0; pass < 2; ++pass) {
        for (int c = 0; c < 2; ++c)
            std::fill_n(audio.getWritePointer(c), 128, .25f);
        processor.processBlock(audio, midi);
    }
    for (int c = 0; c < 2; ++c)
        for (int f = 0; f < 128; ++f)
            CHECK_NEAR(audio.getSample(c, f), expected, 1e-6);
}
juce::PluginDescription describeBundle(juce::VST3PluginFormatHeadless &format) {
    juce::OwnedArray<juce::PluginDescription> types;
    const auto *path = std::getenv("BESSEL_VST3_TEST_PATH");
    const juce::File bundle(path ? path : BESSEL_TEST_VST3_PATH);
    CHECK(bundle.isDirectory());
    format.findAllTypesForFile(types, bundle.getFullPathName());
    CHECK(types.size() == 1);
    return *types[0];
}
} // namespace

BESSEL_TEST(vst3_actual_bundle_editorless_audio_and_state_roundtrip, "format_vst3") {
    std::cerr << "stage: runtime" << std::endl;
    juce::ScopedJuceInitialiser_GUI juceRuntime;
    juce::VST3PluginFormatHeadless format;
    juce::OwnedArray<juce::PluginDescription> types;
    const auto *stagedPath = std::getenv("BESSEL_VST3_TEST_PATH");
    const juce::File bundle(stagedPath ? stagedPath : BESSEL_TEST_VST3_PATH);
    CHECK(bundle.isDirectory());
    std::cerr << "stage: discover" << std::endl;
    format.findAllTypesForFile(types, bundle.getFullPathName());
    std::cerr << "stage: discovered " << types.size() << std::endl;
    CHECK(types.size() == 1);
    CHECK(types[0]->name == "BESSEL Development");
    juce::String error;
    std::cerr << "stage: create source" << std::endl;
    auto source = format.createInstanceFromDescription(*types[0], 48000, 128, error);
    std::cerr << "stage: prepare source" << std::endl;
    CHECK(source);
    CHECK(error.isEmpty());
    CHECK(source->getParameters().size() >= 128);
    CHECK(source->acceptsMidi()); // The VST3 takes MIDI for the Control Map.
    CHECK(source->producesMidi()); // And sends Scene MIDI.
    source->prepareToPlay(48000, 128);
    render(*source, .25f);
    auto *parameter = gainSlot(*source);
    CHECK(parameter);
    parameter->setValueNotifyingHost(.515625f);
    render(*source, .125f);
    juce::MemoryBlock state;
    source->getStateInformation(state);
    std::cerr << "stage: create restored" << std::endl;
    CHECK(state.getSize() > 0);
    auto restored = format.createInstanceFromDescription(*types[0], 96000, 128, error);
    CHECK(restored);
    CHECK(error.isEmpty());
    std::cerr << "stage: set state" << std::endl;
    restored->setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    restored->prepareToPlay(96000, 128);
    render(*restored, .125f);
    auto *restoredParameter = gainSlot(*restored);
    CHECK(restoredParameter);
    CHECK_NEAR(restoredParameter->getValue(), .515625f, 1e-7);
    std::cerr << "stage: release" << std::endl;
    source->releaseResources();
    restored->releaseResources();
    restored.reset();
    source.reset();
    std::cerr << "stage: complete" << std::endl;
}

BESSEL_TEST(vst3_actual_bus_layouts_variable_blocks_and_reprepare, "format_vst3") {
    juce::ScopedJuceInitialiser_GUI runtime;
    juce::VST3PluginFormatHeadless format;
    const auto description = describeBundle(format);
    juce::String error;
    auto processor = format.createInstanceFromDescription(description, 48000, 128, error);
    CHECK(processor);
    CHECK(error.isEmpty());
    CHECK(processor->getBusCount(true) == 2);
    CHECK(processor->getBusCount(false) == 1);
    for (auto main : {std::pair{1, 1}, std::pair{1, 2}, std::pair{2, 2}}) {
        for (int aux : {0, 1, 2}) {
            auto layout = processor->getBusesLayout();
            layout.inputBuses.set(0, juce::AudioChannelSet::canonicalChannelSet(main.first));
            layout.inputBuses.set(1, juce::AudioChannelSet::canonicalChannelSet(aux));
            layout.outputBuses.set(0, juce::AudioChannelSet::canonicalChannelSet(main.second));
            CHECK(processor->setBusesLayout(layout));
            CHECK(processor->getTotalNumInputChannels() == main.first + aux);
            CHECK(processor->getTotalNumOutputChannels() == main.second);
            for (double rate : {48000., 96000.}) {
                processor->prepareToPlay(rate, 128);
                for (int frames : {0, 1, 17, 64, 128}) {
                    juce::AudioBuffer<float> audio(std::max(main.first + aux, main.second), frames);
                    for (int c = 0; c < audio.getNumChannels(); ++c)
                        std::fill_n(audio.getWritePointer(c), frames, c == 0 ? .25f : -.375f);
                    juce::MidiBuffer midi;
                    processor->processBlock(audio, midi);
                    for (int c = 0; c < main.second; ++c)
                        for (int f = 0; f < frames; ++f)
                            CHECK_NEAR(audio.getSample(c, f),
                                       main.first == 1 || c == 0 ? .25f : -.375f, 1e-6);
                }
                processor->releaseResources();
            }
        }
    }
    auto invalid = processor->getBusesLayout();
    invalid.outputBuses.set(0, juce::AudioChannelSet::mono());
    CHECK(!processor->setBusesLayout(invalid));
    CHECK(processor->getTotalNumOutputChannels() == 2);
}

BESSEL_TEST(vst3_actual_instances_do_not_share_parameters_or_restore_state, "format_vst3") {
    juce::ScopedJuceInitialiser_GUI runtime;
    juce::VST3PluginFormatHeadless format;
    const auto description = describeBundle(format);
    juce::String error;
    auto first = format.createInstanceFromDescription(description, 48000, 128, error);
    CHECK(first);
    auto second = format.createInstanceFromDescription(description, 48000, 128, error);
    CHECK(second);
    first->prepareToPlay(48000, 128);
    second->prepareToPlay(48000, 128);
    auto *firstGain = gainSlot(*first);
    auto *secondGain = gainSlot(*second);
    CHECK(firstGain);
    CHECK(secondGain);
    firstGain->setValueNotifyingHost(.515625f);
    render(*first, .125f);
    render(*second, .25f);
    CHECK_NEAR(secondGain->getValue(), .53125f, 1e-7);
    juce::MemoryBlock halfState, unityState;
    first->getStateInformation(halfState);
    second->getStateInformation(unityState);
    CHECK(halfState != unityState);
    second->setStateInformation(halfState.getData(), static_cast<int>(halfState.getSize()));
    render(*second, .125f);
    first->setStateInformation(unityState.getData(), static_cast<int>(unityState.getSize()));
    render(*first, .25f);
    render(*second, .125f);
    first->releaseResources();
    second->releaseResources();
}
