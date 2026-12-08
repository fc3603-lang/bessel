#pragma once
#include <array>
#include <optional>
#include "bessel/engine/engine.hpp"
#include "bessel/modules/drive_models.hpp"
#include "bessel/modules/effect_models.hpp"
#include "bessel/modules/head_models.hpp"

#include <memory>
#include <span>
#include <string_view>
#include <vector>

// Built-in effect modules without external assets. Every effect has plain
// "in"/"out" ports at the node's channel width, zero algorithmic latency and a
// click-free "bypass" parameter. All state is allocated when the module is
// created; process never allocates, locks or touches files.
namespace bessel {

struct EffectTypeInfo {
    // caption: short upper-case label for a grid cell; its lower-case form
    // names new instances ("delay", "delay2", ...).
    std::string_view typeId, title, category, caption;
};
// Effects a user can add, in menu order.
[[nodiscard]] std::span<const EffectTypeInfo> effectTypes();

// routing.crossover: a change of slope crossfades over this time once heard.
inline constexpr double crossoverSlopeFadeMs = 20;
// routing.send / routing.return: a level at this bottom is silent.
inline constexpr float sendMuteDb = -80;
inline constexpr std::uint32_t internalBusPairFadeFrames = 1024; // A change of pair crossfades.
// routing.mixer: an input level at this bottom is silent.
inline constexpr float mixerMuteDb = -80;

// analysis.rta (28): passes its input on unchanged and, given a tap, writes it there for the
// editor's analyser (the editor's registry gives each module the tap of its instance ID).
// Its parameters (channel, axis, floor, averaging, peak hold) are the display's: the module
// takes them and changes nothing. Without a tap (the core registry) it only passes audio.
class SignalTap;
struct LooperStatus;
struct ToneMatchStatus;
[[nodiscard]] ModuleDefinition makeToneMatchModule(const NodeSpec &, const ProcessSpec &, std::shared_ptr<ToneMatchStatus>);
// tool.looper (17): its loop (at most looperMaximumFrames, with as much again for undo) and,
// given one, the status it publishes for the editor. Fades of looperFadeMs on start and stop.
inline constexpr std::uint32_t looperMaximumFrames = 1'440'000; // 30 s at 48 kHz.
inline constexpr double looperFadeMs = 5;
[[nodiscard]] ModuleDefinition makeLooperModule(const NodeSpec &, const ProcessSpec &, std::shared_ptr<LooperStatus>);
[[nodiscard]] ModuleDefinition makeRtaModule(const NodeSpec &, const ProcessSpec &, std::shared_ptr<SignalTap>);

// pitch.shifter (26): the shifter's window (two read heads) and the glide of a new shift.
inline constexpr double pitchShiftWindowMs = 40, pitchShiftGlideMs = 30;
inline constexpr std::uint32_t syncShiftGlideFrames = 4800; // A new window length glides in.
// pitch.synth (35): voices (the spec does not say how many), the bottom of a voice level
// (silent), the glide of a new pitch, the input level follower and the level it must pass.
// pitch.vocoder (39): the band range, the envelopes' rise, the crossfade of a band-count change.
inline constexpr double vocoderLowHz = 100, vocoderHighHz = 8000, vocoderAttackMs = 5, vocoderBandFadeMs = 30;
// The wet gain at 8 bands and its growth with the count, so a broad carrier and modulator come
// out about at the carrier's level at 8, 16 or 24 bands.
inline constexpr double vocoderGain8 = 43, vocoderGainSlope = .8;
inline constexpr std::size_t synthVoices = 3;
inline constexpr float synthMuteDb = -80, synthGateLevel = 1e-3f;
inline constexpr double synthGlideMs = 10, synthFollowMs = 50;
inline constexpr double synthWaveFadeMs = 10; // A waveform change crossfades.

// eq.tonematch (37): 31 one-third-octave peaking bands (ISO centres) apply a stored curve
// (parameters c_0 .. c_30, -18..+18 dB) within the correction limit, times the match amount.
// toneMatchCurve makes the curve from the two captured band energies (reference and local,
// mean squares): their dB difference less its mean (brightness, not loudness), smoothed
// (0: one third of an octave, 1: one octave), then corrected for the overlap of the peaks
// against their own response at the band centres. Bands with too little energy on either
// side (toneMatchFloor) take no correction.
inline constexpr std::size_t toneMatchBands = 31;
inline constexpr std::array<double, toneMatchBands> toneMatchCentresHz{
    20, 25, 31.5, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630,
    800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500, 16000, 20000};
inline constexpr double toneMatchQ = 4.32, toneMatchFloor = 1e-10, toneMatchMinimumSeconds = 1;
// A band more than 60 dB below that side's loudest takes no correction; a gain change glides.
inline constexpr double toneMatchRelativeFloor = 1e-6, toneMatchGlideMs = 30;
[[nodiscard]] std::array<float, toneMatchBands> toneMatchCurve(const std::array<double, toneMatchBands> &reference,
                                                               const std::array<double, toneMatchBands> &local,
                                                               int smoothing, double sampleRate);

// Audio ports of a module type, in descriptor order: {"in"} / {"out"} for every single-path
// effect; the routing modules (step 9) have several. The single source for descriptors, the
// graph edits that draw cables to a port and the editor.
struct EffectPorts {
    std::span<const std::string_view> inputs, outputs;
};
[[nodiscard]] EffectPorts effectPorts(std::string_view typeId);
[[nodiscard]] bool hasPlainPorts(std::string_view typeId); // Exactly "in" -> "out".
// Removing a module with several ports leaves a shunt carrying what its bypass passes: a
// mixer's inputs all (summed), any other's first cabled input and first cabled output.
[[nodiscard]] bool sumsInputsWhenRemoved(std::string_view typeId);

// Parameter definitions of a built-in effect type (and of the input endpoint,
// "utility.input") in display order; empty for any other type. The single
// source for module descriptors and editors.
[[nodiscard]] std::vector<ParameterDefinition> effectParameters(std::string_view typeId);

// Names of the values 0, 1, ... of a discrete parameter that is a choice
// rather than a number or a switch; empty for every other parameter.
[[nodiscard]] std::span<const std::string_view> effectParameterChoices(std::string_view typeId,
                                                                      std::string_view parameterId);

// delay.digital "division" (used when "mode" is Sync): the delay is this many
// beats of the host tempo (quarter note = 1 beat), limited to delayMaximumMs.
// 1/16, 1/8, 1/8 dotted, 1/4, 1/2, 1/8 triplet.
inline constexpr std::array<double, 6> delayDivisionBeats{0.25, 0.5, 0.75, 1.0, 2.0, 1.0 / 3.0};
// delay.digital "high_cut" at this top value leaves the repeats unfiltered.
inline constexpr double delayHighCutOffHz = 20000.0;

// Drive models: emphasis above 1.5 kHz in the hard clipper (times, +20 dB in
// all); the fuzz stage rests at fuzzBias, close to its lower limit (-fuzzFloor)
// and far from its upper one (1), so the lower half of a wave clips first.
inline constexpr float hardClipEmphasis = 9.f, fuzzBias = -.2f, fuzzFloor = .35f;
// Phaser: frames between corner updates. Flanger: longest base delay (the
// sweep can double it).
inline constexpr std::uint32_t phaserUpdateFrames = 16;
inline constexpr double flangerMaximumMs = 15.0;
// eq.parametric: five bands; their starting frequencies (Hz).
inline constexpr std::size_t peqBands = 5;
inline constexpr std::array<float, peqBands> peqDefaultHz{80, 250, 800, 2500, 8000};
// One eq.parametric band as its parameters set it (type: Peak, Low shelf, High shelf, High-pass,
// Low-pass; slope: 12 or 24 dB/oct, pass filters only), and the response in dB at hz of the
// filters the module designs from it: the same coefficients, so an editor's curve is the sound.
struct PeqBand {
    bool on{true};
    int type{}, slope{};
    double hz{1000}, q{1}, gainDb{};
};
[[nodiscard]] double peqBandResponseDb(const PeqBand &, double sampleRate, double hz);
[[nodiscard]] double peqResponseDb(std::span<const PeqBand>, double sampleRate, double hz); // Bands in series.
// A Parametric EQ that also writes what its bands make (before its bypass crossfade) to tap, for
// a spectrum behind an editor's curve. Without a tap it is the registered eq.parametric.
[[nodiscard]] ModuleDefinition makeParametricEqModule(const NodeSpec &, const ProcessSpec &, std::shared_ptr<SignalTap> tap);
// eq.graphic: the ten fixed centres (Hz), their parameter IDs, and the Q of
// every band (sqrt(2): one octave between the -3 dB points of a full boost).
inline constexpr std::size_t geqBands = 10;
inline constexpr std::array<double, geqBands> geqCentresHz{31.5, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
inline constexpr std::array<std::string_view, geqBands> geqIds{"band_31", "band_63", "band_125", "band_250", "band_500",
                                                              "band_1k", "band_2k", "band_4k", "band_8k", "band_16k"};
inline constexpr double geqQ = 1.4142135623730951;
// volume.pan: the bottom of its volume, heel and toe levels, which is silence.
inline constexpr float volumeMuteDb = -80.f;
// volume.pan, Log curve: a silent heel or toe counts as this level along the travel (the
// bottom of the manual's -60..+12 dB), so the pedal is silent only at that very end.
inline constexpr float volumeCurveFloorDb = -60.f;
// dynamics.multiband: how long (ms) a crossover change glides (on a log scale).
inline constexpr double multibandGlideMs = 100.0;
// delay.multitap: the longest tap time (ms), and each tap's starting time (ms) and note value
// (an index into delayDivisionBeats: 1/8, 1/8 dotted, 1/4, 1/2).
inline constexpr double multitapMaximumMs = 2000.0;
inline constexpr std::array<float, 4> multitapDefaultMs{250, 375, 500, 750};
inline constexpr std::array<int, 4> multitapDefaultDivision{1, 2, 3, 4};
// delay.tentap / delay.dense: the longest line (ms): ten taps of 500 ms; the longest span.
inline constexpr double tenTapMaximumMs = 5000.0, denseMaximumMs = 4000.0;
// delay.matrix: the longest base time (ms; the lines reach 1.5 x it), its default ratios,
// the pitch shifter's window (ms) and each line's two all-pass diffuser times (ms).
inline constexpr double matrixMaximumMs = 1500.0, matrixPitchWindowMs = 40.0;
inline constexpr std::array<double, 4> matrixDefaultRatio{1.0, .75, .9, 1.1};
inline constexpr float matrixDiffuserGain = .6f;
inline constexpr std::array<std::array<double, 2>, 4> matrixDiffuserMs{{{4.7, 11.3}, {5.9, 13.7}, {7.1, 17.1}, {8.3, 19.9}}};
// modulation.rotary: the horn's delay (ms) and how far its Doppler swings it (ms), and how
// deep the horn's and the drum's level move with their turning (0..1).
inline constexpr double rotaryHornDelayMs = 1.5, rotaryHornSwingMs = .6;
inline constexpr double rotaryHornDepth = .5, rotaryDrumDepth = .3;
// filter.resonator: four voices; each one's starting frequency (Hz) and note (semitones above
// A1: A3, E4, A4, C#5).
inline constexpr std::size_t resonatorVoices = 4;
inline constexpr std::array<float, resonatorVoices> resonatorDefaultHz{220, 329.63f, 440, 554.37f};
inline constexpr std::array<int, resonatorVoices> resonatorDefaultNote{24, 31, 36, 40};
// filter.resonator: how long (ms) a pitch change glides (on a log scale).
inline constexpr double resonatorGlideMs = 20.0;
// filter.wah: the crossfade (ms) of its auto-engage.
inline constexpr double wahFadeMs = 10.0;
// filter.formant: formants of a sung bass voice (Csound's vowel table):
// centres (Hz), levels (dB) and bandwidths (Hz) of the first three, for A, E, I, O, U.
struct FormantVowel {
    std::array<double, 3> hz, db, width;
};
inline constexpr std::array<FormantVowel, 5> formantVowels{{
    {{600, 1040, 2250}, {0, -7, -9}, {60, 70, 110}},
    {{400, 1620, 2400}, {0, -12, -9}, {40, 80, 100}},
    {{250, 1750, 2600}, {0, -30, -16}, {60, 90, 100}},
    {{400, 750, 2400}, {0, -11, -21}, {40, 80, 100}},
    {{350, 600, 2400}, {0, -20, -32}, {40, 80, 100}},
}};
// delay.digital: longest delay time and the frames a time change crossfades over.
inline constexpr double delayMaximumMs = 4000.0;
inline constexpr std::uint32_t delayCrossfadeFrames = 1024;

// drive.overdrive: fixed bass cut before the clipper and its oversampling factor.
inline constexpr double driveBassCutHz = 120.0;
// drive.overdrive: fixed gain ahead of the clipper, so that the drive knob
// works where a guitar's own level is (peaks around -30 to -12 dBFS); the
// knob (0-10) adds 0..36 dB on top.
inline constexpr float overdriveInputDb = 20.f, overdriveDbPerStep = 3.6f;
// All drive models: the level range, and the "low_cut" bottom that switches it off.
inline constexpr float driveLevelMinimumDb = -60.f, driveLevelMaximumDb = 24.f;
inline constexpr double driveLowCutOffHz = 20.0;
// All drive models: the output is scaled so that a 1 kHz sine of this peak
// (about -26 dBFS, a typical guitar peak) leaves the clipper at the same peak
// whatever the drive setting. The drive knob then changes the distortion far
// more than the loudness, and an engaged drive at level 0 dB sounds about as
// loud as bypassed. Worked out on the static clipping curve; of the filters
// only the hard clipper's fixed emphasis is counted (its gain at 1 kHz).
inline constexpr float driveReferencePeak = .05f;
// All drive models, Input = Line: for a drive placed after an amp, where the
// signal runs about this much above a guitar's own level. The input is
// lowered and the output raised by it, so the drive treats the line signal
// as it would a guitar and leaves at about line level. Input = Instrument
// (the default) changes nothing.
inline constexpr float driveLineDb = 20.f;
inline constexpr double driveReferenceHz = 1000.0;
inline constexpr std::uint32_t driveOversampling = 4;
// modulation.chorus: the delay the LFO swings around, and the swing at depth 100 %.
inline constexpr double chorusCentreMs = 7.0;
inline constexpr float chorusDepthMs = 5.f;
// modulation.phaser "stages" choices.
inline constexpr std::array<std::uint32_t, 5> phaserStageCounts{2, 4, 6, 8, 12};
// reverb.room: longest pre-delay; the damping corner at 0 % and 100 %; the
// bottoms of "early" and "low_cut", which switch those off.
inline constexpr double reverbPredelayMaximumMs = 250.0;
inline constexpr double reverbDampingTopHz = 20000.0, reverbDampingBottomHz = 1000.0;
inline constexpr float reverbEarlyOffDb = -60.f;
inline constexpr double reverbLowCutOffHz = 20.0;
// utility.input (01 Input): "channel" picks from the endpoint's channel and
// the next one (for the endpoints the editor makes, at even channels, the
// interface pair): Left, Right, Average of the two, or Stereo (the
// pair as it is; on a one-channel endpoint its own channel). "threshold" in
// dBFS gates the input, off at its -90 bottom. The gate opens at once on a
// peak at or above the threshold and closes after it has fallen below for the
// hold time, with these fixed attack and release times.
inline constexpr float inputGateOffDb = -90.f, inputGateTopDb = -20.f;
inline constexpr double inputGateAttackMs = 1.0, inputGateHoldMs = 50.0, inputGateReleaseMs = 100.0;
// The output endpoint (utility.output): channel Stereo (0) or Mono (1, the half-sum on both
// jacks of a two-channel OUT) and mute (0 / 1), ramped over this long. The defaults pass the
// signal exactly as it is.
inline constexpr double outputMuteRampMs = 5.0;

// Cab (03) controls around its convolution: microphone A's level (dB), pan (balance), polarity
// (ramped through zero over cabFadeMs) and delay (0-20 ms, crossfaded over cabDelayFadeFrames),
// then the low and high cuts (12 dB/oct; Off at cabLowCutOffHz / cabHighCutOffHz, the ends of
// their ranges). Stages are skipped until first used: a Cab at its defaults is unchanged.
inline constexpr double cabDelayMaximumMs = 20, cabFadeMs = 20, cabLowCutOffHz = 20, cabHighCutOffHz = 20000;
inline constexpr std::uint32_t cabDelayFadeFrames = 1024;
// Microphone B (dual pickup, "mode" Dual): its own level (initially cabMicBDefaultDb), pan,
// polarity and delay, summed with A before the cuts. Its convolution always runs when it has a
// file, so Single <-> Dual only fades its gain; without a file it is silent.
inline constexpr float cabMicBDefaultDb = -6;
[[nodiscard]] ModuleDefinition makeCabControls(std::uint32_t channels, const ProcessSpec &, ModuleDefinition mic,
                                               std::optional<ModuleDefinition> micB = std::nullopt);
[[nodiscard]] std::uint64_t cabControlsStateSamples(std::uint32_t channels, const ProcessSpec &);

// Amp heads (02): one structure (see effects.cpp) voiced by a HeadModel (head_models.hpp):
// "head.clean", "head.edge", "head.high_gain" and the selected catalogue models ("head.m###")
// Per preamp voice: stages; preamp gain in dB = baseDb (+ the model's offset) + Gain x dbPerStep,
// shared by the stages; each stage's bias (asymmetry, even harmonics); the style template's
// defaults for Gain, Master, Sag and Speaker (spec 02 footnote 1: Gain 2 / 4 / 6, Master 5 / 5 / 3,
// Sag 30 / 45 / 20 %, Speaker open / open / closed back; a model's own defaults come first).
// Voices 0-2 are the clean, edge and high-gain styles; 3 is crunch (two hotter stages), 4 is
// mid gain (three gentler stages). Speaker: 0 flat, 1 open back, 2 closed back.
struct HeadStyle {
    std::uint32_t stages;
    float baseDb, dbPerStep, stageBias, gain, master, sag;
    int speaker;
};
inline constexpr std::array<HeadStyle, 5> headStyles{{{1, 0, 3.f, .1f, 2, 5, 30, 1},
                                                      {2, 6, 3.6f, .15f, 4, 5, 45, 1},
                                                      {3, 10, 4.6f, .2f, 6, 3, 20, 2},
                                                      {2, 8, 3.6f, .17f, 5, 5, 40, 1},
                                                      {3, 6, 4.2f, .18f, 5, 4, 30, 2}}};
inline constexpr std::uint32_t headOversampling = 4;
inline constexpr double headCouplingHz = 30; // Interstage and top low-pass: per model (head_models.hpp).
inline constexpr double headBrightHz = 2500, headBassHz = 100, headMidHz = 700, headMidQ = .7,
                        headTrebleHz = 2500, headPresenceHz = 3500, headDepthHz = 90;
inline constexpr float headBrightDb = 6, headToneDbPerStep = 2.4f; // Tone controls: (value - 5) x this.
inline constexpr float headPowerBaseDb = -6, headPowerDbPerStep = 3.6f, headFeedbackDepth = 2;
inline constexpr float headBiasRange = .6f, headSagDepth = 1.f, headLevelTrimDb = -6;
inline constexpr double headSagAttackMs = 30, headSagReleaseMs = 200, headPowerFadeMs = 20, headToneGlideMs = 30;
inline constexpr double headDcBlockHz = 5;
inline constexpr double headSpeakerPeakHz = 90, headSpeakerPeakQ = 1.3, headSpeakerShelfHz = 3500;
inline constexpr std::array<float, 3> headSpeakerPeakDb{0, 4, 6}, headSpeakerShelfDb{0, 3, 4};

void registerEffects(ModuleRegistry &);

// NAM panel (23) around a captured model (amp.nam.*): input trim and gain (dB) -> Tight (a
// low-frequency cut that grows from nothing at 0 %: at 100 % the input minus its one-pole low
// pass at ampTightHz, a high-pass there) -> the model -> Bass (low shelf), Mid (peak), Treble
// (high shelf), Presence (high shelf) -> output level. Every stage at its neutral value is
// skipped, so a model sounds as it did before the panel existed. Its parameters are those
// effectParameters gives for the NAM types; the inner module keeps its latency and warm-up.
inline constexpr double ampTightHz = 300.0, ampBassHz = 120.0, ampMidHz = 750.0, ampMidQ = .7,
                        ampTrebleHz = 3000.0, ampPresenceHz = 5000.0, ampToneGlideMs = 30.0;
[[nodiscard]] ModuleDefinition makeAmpPanel(std::uint32_t channels, const ProcessSpec &, ModuleDefinition inner);
[[nodiscard]] std::uint64_t ampPanelStateSamples(std::uint32_t channels, const ProcessSpec &);

} // namespace bessel
