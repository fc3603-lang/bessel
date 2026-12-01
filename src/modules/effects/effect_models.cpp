// Generated tables: one row per effect model (07 catalogue). Voicings are design targets on each
// module's own structure; none is an emulation of, or compared with, any particular unit. Type IDs
// never change; only the selected rows are kept.
#include "bessel/modules/effect_models.hpp"

namespace bessel {
namespace {
// Fields: typeId, title, group, base, line scale, early scale, diffusion, damping scale, decay s,
// pre-delay ms, damping %, early dB, low cut Hz, mix %, high cut Hz, echo ms, echo dB.
constexpr std::array<ReverbModel, 15> reverbTable{{
    {"reverb.m049", "01 Ambience", 0, 0, 0.951f, 1.08f, 0.6f, 1.0f, 0.4f, 8.0f, 45.0f, -4.0f, 100.0f, 20.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m057", "02 Studio Room A", 0, 0, 0.931f, 0.954f, 0.6f, 1.0f, 0.64f, 8.0f, 50.0f, -8.0f, 100.0f, 20.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m053", "03 Large Room", 0, 0, 0.972f, 1.113f, 0.6f, 1.0f, 0.92f, 8.0f, 45.0f, -8.0f, 100.0f, 20.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m003", "04 Medium Chamber", 1, 0, 1.074f, 0.93f, 0.7f, 1.0f, 1.36f, 12.0f, 40.0f, -10.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m001", "05 Deep Chamber", 1, 0, 1.336f, 1.531f, 0.7f, 1.0f, 1.92f, 12.0f, 52.0f, -10.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m027", "06 Small Hall", 2, 1, 1.202f, 1.085f, 0.6f, 1.0f, 1.82f, 22.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m017", "07 Concert Hall", 2, 1, 1.896f, 1.662f, 0.6f, 1.0f, 2.8f, 22.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m029", "08 Grand Cathedral", 2, 1, 2.213f, 1.639f, 0.6f, 1.0f, 4.48f, 37.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m046", "09 Small Plate", 4, 2, 0.462f, 0.237f, 0.75f, 0.5f, 1.3f, 10.0f, 30.0f, -18.0f, 120.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m042", "10 Gold Plate", 4, 2, 0.688f, 0.379f, 0.75f, 0.5f, 2.0f, 10.0f, 15.0f, -18.0f, 120.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m071", "11 Dlxe Spring", 5, 3, 0.431f, 0.459f, 0.6f, 1.0f, 2.0f, 4.0f, 45.0f, -20.0f, 150.0f, 25.0f, 4500.0f, 0.0f, 0.0f},
    {"reverb.m077", "12 Tube Spring", 5, 3, 0.415f, 0.493f, 0.6f, 1.0f, 2.0f, 4.0f, 57.0f, -20.0f, 150.0f, 25.0f, 4500.0f, 0.0f, 0.0f},
    {"reverb.m005", "13 Cloud Wash", 6, 1, 2.053f, 2.101f, 0.8f, 1.0f, 7.0f, 60.0f, 30.0f, -30.0f, 150.0f, 30.0f, 7000.0f, 0.0f, 0.0f},
    {"reverb.m036", "14 Deep Space", 3, 1, 3.039f, 2.451f, 0.7f, 1.0f, 7.2f, 30.0f, 47.0f, -14.0f, 120.0f, 25.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m009", "15 Echo Hall", 7, 1, 1.518f, 1.431f, 0.6f, 1.0f, 2.4f, 20.0f, 40.0f, -14.0f, 120.0f, 25.0f, 0.0f, 260.0f, -8.0f},
}};
} // namespace

std::span<const ReverbModel> reverbModels() { return reverbTable; }
const ReverbModel *findReverbModel(std::string_view typeId) {
    if (typeId.rfind("reverb.m", 0) != 0) return nullptr;
    for (const auto &m : reverbTable) if (m.typeId == typeId) return &m;
    return nullptr;
}
namespace {
// Fields: typeId, title, group, time ms, feedback %, high cut Hz, mix %, right ratio, ping-pong, tap 2 ratio,
// tap 2 gain, low cut Hz, drive, bits, mod rate Hz, mod depth ms, diffusion, sweep rate Hz, trem rate Hz,
// trem depth, trem phase, duck.
constexpr std::array<DelayModel, 14> delayTable{{
    {"delay.m001", "01 Digital Mono", 0, 375.0f, 30.0f, 12000.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m002", "02 Digital Stereo", 3, 375.0f, 30.0f, 12000.0f, 20.0f, 1.25f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m020", "03 Vintage Digital", 0, 375.0f, 30.0f, 7000.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 100.0f, 0.0f, 10.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m006", "04 Stereo BBD", 1, 375.0f, 30.0f, 3100.0f, 20.0f, 1.18f, false, 0.0f, 0.0f, 80.0f, 1.5f, 0.0f, 0.5f, 0.2f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m027", "05 MKR Crbn Analog", 1, 375.0f, 30.0f, 2000.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 0.0f, 2.5f, 0.0f, 0.4f, 0.2f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m028", "06 Boz DN-2 Analog", 1, 375.0f, 30.0f, 2800.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 60.0f, 2.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m008", "07 Stereo Tape", 2, 375.0f, 30.0f, 4600.0f, 20.0f, 1.15f, false, 0.0f, 0.0f, 120.0f, 2.5f, 0.0f, 0.8f, 0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m011", "08 Dual Head Tape", 2, 375.0f, 30.0f, 4000.0f, 20.0f, 1.0f, false, 0.5f, 0.7f, 120.0f, 2.5f, 0.0f, 0.8f, 0.4f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m012", "09 Ping-Pong", 3, 375.0f, 40.0f, 12000.0f, 20.0f, 1.0f, true, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m021", "10 TCE 2291 Mod Echo", 4, 375.0f, 30.0f, 9000.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.5f, 0.3f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m025", "11 EHK Mmry Mn Dlx", 4, 375.0f, 30.0f, 2500.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 0.0f, 2.0f, 0.0f, 3.0f, 0.4f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m019", "12 Ducking Delay", 6, 375.0f, 35.0f, 12000.0f, 30.0f, 1.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.8f},
    {"delay.m022", "13 Ambient Stereo", 5, 375.0f, 45.0f, 12000.0f, 30.0f, 1.3f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.6f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m018", "14 Sweep Delay", 6, 375.0f, 30.0f, 8000.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.3f, 0.0f, 0.0f, 0.0f, 0.0f},
}};
} // namespace

std::span<const DelayModel> delayModels() { return delayTable; }
const DelayModel *findDelayModel(std::string_view typeId) {
    if (typeId.rfind("delay.m", 0) != 0) return nullptr;
    for (const auto &m : delayTable) if (m.typeId == typeId) return &m;
    return nullptr;
}
namespace {
// Fields: typeId, title, group, kind, waveform, voices, rate Hz, depth %, phase deg, mix %, delay ms, feedback %,
// tone Hz, low keep Hz, drive, thru-zero.
constexpr std::array<ModulationModel, 12> chorusTable{{
    {"modulation.chorus.m002", "01 Digital Stereo", 0, 0, 0, 2.0f, 0.8f, 30.0f, 90.0f, 40.0f, 7.0f, 0.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m004", "02 80's Rack Chorus", 0, 0, 0, 2.0f, 1.2f, 40.0f, 180.0f, 35.0f, 7.0f, 0.0f, 9000.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m008", "03 Analog Stereo", 1, 0, 1, 2.0f, 0.6f, 25.0f, 90.0f, 35.0f, 7.0f, 0.0f, 4000.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m010", "04 8-Voice Analog", 2, 0, 1, 8.0f, 0.6f, 18.0f, 90.0f, 35.0f, 7.0f, 0.0f, 4000.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m012", "05 Tape Chorus", 3, 0, 3, 2.0f, 0.3f, 20.0f, 90.0f, 35.0f, 7.0f, 0.0f, 6000.0f, 0.0f, 1.0f, false},
    {"modulation.chorus.m014", "06 Pitch Vibrato", 3, 2, 0, 1.0f, 5.0f, 35.0f, 0.0f, 100.0f, 7.0f, 0.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m015", "07 Boz KE-1 Ensemble", 4, 0, 0, 2.0f, 0.7f, 40.0f, 90.0f, 35.0f, 7.0f, 0.0f, 4500.0f, 0.0f, 0.5f, false},
    {"modulation.chorus.m017", "08 Boz KE-2 Chorus", 5, 0, 0, 1.0f, 0.9f, 45.0f, 0.0f, 50.0f, 7.0f, 0.0f, 4000.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m018", "09 Boz KE-2B Bass", 5, 0, 0, 1.0f, 0.7f, 40.0f, 0.0f, 50.0f, 7.0f, 0.0f, 4000.0f, 200.0f, 0.0f, false},
    {"modulation.chorus.m022", "10 EHK Sml Cln", 5, 0, 1, 1.0f, 1.1f, 60.0f, 0.0f, 50.0f, 7.0f, 0.0f, 3500.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m024", "11 Rolnd Dmnsn D1", 4, 0, 0, 2.0f, 0.25f, 12.0f, 180.0f, 50.0f, 7.0f, 0.0f, 8000.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m027", "12 Dytr Tri-Chorus", 4, 0, 0, 3.0f, 0.7f, 30.0f, 120.0f, 45.0f, 7.0f, 0.0f, 9000.0f, 0.0f, 0.0f, false},
}};
constexpr std::array<ModulationModel, 11> flangerTable{{
    {"modulation.flanger.m001", "01 Analog Mono", 0, 1, 1, 1.0f, 0.2f, 40.0f, 0.0f, 50.0f, 3.0f, 25.0f, 5000.0f, 0.0f, 0.5f, false},
    {"modulation.flanger.m002", "02 Analog Stereo", 1, 1, 1, 1.0f, 0.2f, 40.0f, 90.0f, 50.0f, 3.0f, 25.0f, 5000.0f, 0.0f, 0.5f, false},
    {"modulation.flanger.m011", "03 Digital Stereo", 1, 1, 1, 1.0f, 0.2f, 40.0f, 90.0f, 50.0f, 3.0f, 25.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m031", "04 80's Rack Flange", 0, 1, 1, 1.0f, 0.3f, 50.0f, 0.0f, 50.0f, 3.0f, 55.0f, 9000.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m026", "05 Thru-Zero Tape", 2, 1, 1, 1.0f, 0.15f, 90.0f, 0.0f, 50.0f, 2.0f, 20.0f, 0.0f, 0.0f, 0.0f, true},
    {"modulation.flanger.m025", "06 Stereo Jet", 1, 1, 1, 1.0f, 0.15f, 80.0f, 180.0f, 50.0f, 1.5f, 70.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m003", "07 Boz BV-2 Flange", 4, 1, 1, 1.0f, 0.3f, 60.0f, 0.0f, 50.0f, 2.5f, 55.0f, 5000.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m008", "08 AdA Sweep", 4, 1, 1, 1.0f, 0.15f, 90.0f, 0.0f, 50.0f, 1.5f, 80.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m012", "09 EHK Mstrs Flange", 4, 1, 1, 1.0f, 0.08f, 75.0f, 0.0f, 50.0f, 2.0f, 55.0f, 4000.0f, 0.0f, 0.5f, false},
    {"modulation.flanger.m019", "10 MKR M118 Flange", 4, 1, 1, 1.0f, 0.2f, 65.0f, 0.0f, 50.0f, 2.0f, 60.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m024", "11 Step Flanger", 5, 1, 2, 1.0f, 0.5f, 60.0f, 0.0f, 50.0f, 3.0f, 50.0f, 0.0f, 0.0f, 0.0f, false},
}};
// Fields: typeId, title, group, waveform, stages, rate Hz, centre Hz, depth %, feedback %, mix %, spread deg,
// tone Hz, staggered.
constexpr std::array<PhaserModel, 9> phaserTable{{
    {"modulation.phaser.m001", "01 Digital Mono", 0, 0, 1.0f, 0.4f, 800.0f, 60.0f, 20.0f, 50.0f, 0.0f, 0.0f, false},
    {"modulation.phaser.m002", "02 Digital Stereo", 2, 0, 1.0f, 0.4f, 800.0f, 60.0f, 20.0f, 50.0f, 90.0f, 0.0f, false},
    {"modulation.phaser.m003", "03 MKR Scrpt Phs 46", 0, 0, 0.0f, 0.5f, 600.0f, 70.0f, 0.0f, 50.0f, 0.0f, 0.0f, false},
    {"modulation.phaser.m004", "04 MKR Scrpt Phs 91", 0, 0, 1.0f, 0.5f, 650.0f, 70.0f, 0.0f, 50.0f, 0.0f, 0.0f, false},
    {"modulation.phaser.m005", "05 MKR Blok Phs 91", 0, 0, 1.0f, 0.5f, 700.0f, 70.0f, 25.0f, 50.0f, 0.0f, 0.0f, false},
    {"modulation.phaser.m007", "06 Stereo 8-Stage", 2, 0, 3.0f, 0.4f, 800.0f, 60.0f, 30.0f, 50.0f, 180.0f, 0.0f, false},
    {"modulation.phaser.m006", "07 Shn Uni-Plse Clsc", 1, 2, 1.0f, 3.0f, 500.0f, 55.0f, 0.0f, 50.0f, 0.0f, 6000.0f, true},
    {"modulation.phaser.m017", "08 Shn Uni-Plse Mod", 1, 2, 1.0f, 3.5f, 600.0f, 60.0f, 15.0f, 50.0f, 0.0f, 0.0f, true},
    {"modulation.phaser.m008", "09 Barber Pole", 3, 3, 3.0f, 0.2f, 800.0f, 80.0f, 40.0f, 50.0f, 0.0f, 0.0f, false},
}};
} // namespace

std::span<const ModulationModel> chorusModels() { return chorusTable; }
std::span<const ModulationModel> flangerModels() { return flangerTable; }
const ModulationModel *findModulationModel(std::string_view typeId) {
    if (typeId.rfind("modulation.", 0) != 0) return nullptr;
    for (const auto &m : chorusTable) if (m.typeId == typeId) return &m;
    for (const auto &m : flangerTable) if (m.typeId == typeId) return &m;
    return nullptr;
}
std::span<const PhaserModel> phaserModels() { return phaserTable; }
const PhaserModel *findPhaserModel(std::string_view typeId) {
    if (typeId.rfind("modulation.phaser.m", 0) != 0) return nullptr;
    for (const auto &m : phaserTable) if (m.typeId == typeId) return &m;
    return nullptr;
}
namespace {
constexpr std::array<PresetValue, 3> preset1{{{"heel", 400.0f}, {"toe", 1700.0f}, {"q", 6.0f}}};
constexpr std::array<PresetValue, 3> preset2{{{"heel", 350.0f}, {"toe", 2200.0f}, {"q", 5.0f}}};
constexpr std::array<PresetValue, 3> preset3{{{"heel", 420.0f}, {"toe", 1900.0f}, {"q", 5.5f}}};
constexpr std::array<PresetValue, 3> preset4{{{"heel", 300.0f}, {"toe", 2500.0f}, {"q", 3.0f}}};
constexpr std::array<PresetValue, 3> preset5{{{"heel", 380.0f}, {"toe", 2000.0f}, {"q", 7.0f}}};
constexpr std::array<PresetValue, 3> preset6{{{"heel", 500.0f}, {"toe", 2600.0f}, {"q", 3.0f}}};
constexpr std::array<PresetValue, 3> preset8{{{"heel", 250.0f}, {"toe", 3000.0f}, {"q", 8.0f}}};
constexpr std::array<PresetValue, 5> preset9{{{"threshold", -20.0f}, {"ratio", 4.0f}, {"attack", 10.0f}, {"release", 120.0f}, {"makeup", 4.0f}}};
constexpr std::array<PresetValue, 5> preset13{{{"threshold", -32.0f}, {"ratio", 12.0f}, {"attack", 15.0f}, {"release", 500.0f}, {"makeup", 12.0f}}};
constexpr std::array<PresetValue, 5> preset14{{{"threshold", -14.0f}, {"ratio", 2.0f}, {"attack", 30.0f}, {"release", 300.0f}, {"makeup", 2.0f}}};
constexpr std::array<PresetValue, 5> preset16{{{"threshold", -26.0f}, {"ratio", 3.0f}, {"attack", 2.0f}, {"release", 80.0f}, {"makeup", 6.0f}}};
constexpr std::array<PresetValue, 5> preset17{{{"threshold", -35.0f}, {"ratio", 20.0f}, {"attack", 3.0f}, {"release", 600.0f}, {"makeup", 14.0f}}};
constexpr std::array<PresetValue, 5> preset22{{{"threshold", -20.0f}, {"ratio", 8.0f}, {"attack", 0.5f}, {"release", 60.0f}, {"makeup", 6.0f}}};
constexpr std::array<PresetValue, 5> preset23{{{"threshold", -28.0f}, {"ratio", 6.0f}, {"attack", 6.0f}, {"release", 350.0f}, {"makeup", 8.0f}}};
constexpr std::array<PresetValue, 5> preset24{{{"threshold", -20.0f}, {"ratio", 4.0f}, {"attack", 10.0f}, {"release", 800.0f}, {"makeup", 4.0f}}};
constexpr std::array<PresetValue, 5> preset25{{{"threshold", -18.0f}, {"ratio", 3.0f}, {"attack", 25.0f}, {"release", 900.0f}, {"makeup", 4.0f}}};
constexpr std::array<PresetValue, 5> preset27{{{"threshold", -30.0f}, {"ratio", 8.0f}, {"attack", 10.0f}, {"release", 250.0f}, {"makeup", 9.0f}}};
constexpr std::array<PresetValue, 5> preset28{{{"mode", 0.0f}, {"rate", 3.5f}, {"waveform", 0.0f}, {"depth", 55.0f}, {"phase", 0.0f}}};
constexpr std::array<PresetValue, 5> preset29{{{"mode", 0.0f}, {"rate", 5.0f}, {"waveform", 0.0f}, {"depth", 40.0f}, {"phase", 0.0f}}};
constexpr std::array<PresetValue, 5> preset30{{{"mode", 0.0f}, {"rate", 3.5f}, {"waveform", 1.0f}, {"depth", 60.0f}, {"phase", 180.0f}}};
constexpr std::array<PresetValue, 5> preset31{{{"mode", 1.0f}, {"rate", 1.0f}, {"waveform", 0.0f}, {"depth", 80.0f}, {"phase", 0.0f}}};
constexpr std::array<PresetValue, 5> preset32{{{"mode", 0.0f}, {"rate", 4.5f}, {"waveform", 1.0f}, {"depth", 60.0f}, {"phase", 0.0f}}};
constexpr std::array<PresetValue, 5> preset33{{{"mode", 0.0f}, {"rate", 6.0f}, {"waveform", 2.0f}, {"depth", 50.0f}, {"phase", 0.0f}}};
constexpr std::array<PresetValue, 5> preset34{{{"mode", 0.0f}, {"rate", 5.0f}, {"waveform", 2.0f}, {"depth", 70.0f}, {"phase", 0.0f}}};
constexpr std::array<PresetValue, 6> preset35{{{"mode", 0.0f}, {"threshold", -50.0f}, {"ratio", 20.0f}, {"attack", 1.0f}, {"hold", 20.0f}, {"release", 100.0f}}};
constexpr std::array<PresetValue, 6> preset36{{{"mode", 0.0f}, {"threshold", -60.0f}, {"ratio", 20.0f}, {"attack", 0.5f}, {"hold", 50.0f}, {"release", 60.0f}}};
constexpr std::array<PresetValue, 6> preset37{{{"mode", 1.0f}, {"threshold", -55.0f}, {"ratio", 2.0f}, {"attack", 2.0f}, {"hold", 40.0f}, {"release", 200.0f}}};
constexpr std::array<PresetValue, 6> preset38{{{"mode", 1.0f}, {"threshold", -65.0f}, {"ratio", 4.0f}, {"attack", 1.0f}, {"hold", 20.0f}, {"release", 150.0f}}};
constexpr std::array<PresetValue, 2> preset39{{{"width", 140.0f}, {"mix", 100.0f}}};
constexpr std::array<PresetValue, 2> preset40{{{"width", 120.0f}, {"mix", 80.0f}}};
constexpr std::array<PresetValue, 2> preset41{{{"width", 200.0f}, {"mix", 100.0f}}};
constexpr std::array<PresetValue, 22> preset42{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 205.1f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 358.6f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 551.7f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 902.1f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset43{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 283.3f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 20.0f}, {"t2_on", 1.0f}, {"t2_time", 483.6f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 20.0f}, {"t3_on", 1.0f}, {"t3_time", 614.3f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 20.0f}, {"t4_on", 1.0f}, {"t4_time", 947.1f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 20.0f}}};
constexpr std::array<PresetValue, 22> preset44{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 273.3f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 418.4f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 676.8f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 956.7f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 45.0f}}};
constexpr std::array<PresetValue, 22> preset45{{{"sync", 0.0f}, {"mix", 35.0f}, {"t1_on", 1.0f}, {"t1_time", 36.6f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 50.0f}, {"t2_on", 1.0f}, {"t2_time", 55.8f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 50.0f}, {"t3_on", 1.0f}, {"t3_time", 81.5f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 50.0f}, {"t4_on", 1.0f}, {"t4_time", 119.9f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 50.0f}}};
constexpr std::array<PresetValue, 22> preset46{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 280.9f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 35.0f}, {"t2_on", 1.0f}, {"t2_time", 354.3f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 570.1f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 839.1f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset53{{{"sync", 0.0f}, {"mix", 40.0f}, {"t1_on", 1.0f}, {"t1_time", 384.8f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 40.0f}, {"t2_on", 1.0f}, {"t2_time", 669.3f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 958.4f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 1253.5f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset61{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 195.9f}, {"t1_level", -6.0f}, {"t1_pan", -100.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 341.3f}, {"t2_level", -8.0f}, {"t2_pan", -33.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 459.1f}, {"t3_level", -10.0f}, {"t3_pan", 33.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 798.5f}, {"t4_level", -12.0f}, {"t4_pan", 100.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset62{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 3.4f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 70.0f}, {"t2_on", 1.0f}, {"t2_time", 5.6f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 7.8f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 12.3f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset63{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 157.5f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 35.0f}, {"t2_on", 1.0f}, {"t2_time", 450.4f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 556.9f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 732.6f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset66{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 168.7f}, {"t1_level", -6.0f}, {"t1_pan", -100.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 381.2f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 639.4f}, {"t3_level", -10.0f}, {"t3_pan", 100.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 877.8f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset73{{{"sync", 0.0f}, {"mix", 50.0f}, {"t1_on", 1.0f}, {"t1_time", 13.3f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 18.9f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 25.5f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 32.2f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset75{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 173.1f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 430.2f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 16.0f}, {"t3_on", 1.0f}, {"t3_time", 535.7f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 773.1f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 9> preset81{{{"time", 400.0f}, {"ratio_2", 55.0f}, {"ratio_3", 97.0f}, {"ratio_4", 112.0f}, {"diffusion", 10.0f}, {"feedback", 40.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset82{{{"time", 251.0f}, {"ratio_2", 52.0f}, {"ratio_3", 87.0f}, {"ratio_4", 115.0f}, {"diffusion", 50.0f}, {"feedback", 40.0f}, {"pitch", 0.23f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset83{{{"time", 393.0f}, {"ratio_2", 51.0f}, {"ratio_3", 89.0f}, {"ratio_4", 129.0f}, {"diffusion", 35.0f}, {"feedback", 40.0f}, {"pitch", 7.0f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset84{{{"time", 122.0f}, {"ratio_2", 77.0f}, {"ratio_3", 87.0f}, {"ratio_4", 139.0f}, {"diffusion", 80.0f}, {"feedback", 60.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 9> preset85{{{"time", 104.0f}, {"ratio_2", 63.0f}, {"ratio_3", 97.0f}, {"ratio_4", 135.0f}, {"diffusion", 70.0f}, {"feedback", 70.0f}, {"pitch", 12.0f}, {"high_cut", 9000.0f}, {"mix", 35.0f}}};
constexpr std::array<PresetValue, 9> preset86{{{"time", 111.0f}, {"ratio_2", 57.0f}, {"ratio_3", 90.0f}, {"ratio_4", 106.0f}, {"diffusion", 80.0f}, {"feedback", 60.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 9> preset92{{{"time", 497.0f}, {"ratio_2", 56.0f}, {"ratio_3", 97.0f}, {"ratio_4", 128.0f}, {"diffusion", 90.0f}, {"feedback", 40.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 40.0f}}};
constexpr std::array<PresetValue, 9> preset94{{{"time", 169.0f}, {"ratio_2", 80.0f}, {"ratio_3", 88.0f}, {"ratio_4", 108.0f}, {"diffusion", 50.0f}, {"feedback", 60.0f}, {"pitch", 0.29f}, {"high_cut", 8000.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 9> preset96{{{"time", 476.0f}, {"ratio_2", 50.0f}, {"ratio_3", 100.0f}, {"ratio_4", 150.0f}, {"diffusion", 0.0f}, {"feedback", 40.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset108{{{"time", 203.0f}, {"ratio_2", 56.0f}, {"ratio_3", 90.0f}, {"ratio_4", 124.0f}, {"diffusion", 70.0f}, {"feedback", 70.0f}, {"pitch", 12.0f}, {"high_cut", 6000.0f}, {"mix", 35.0f}}};
constexpr std::array<PresetValue, 9> preset117{{{"time", 442.0f}, {"ratio_2", 68.0f}, {"ratio_3", 98.0f}, {"ratio_4", 129.0f}, {"diffusion", 10.0f}, {"feedback", 40.0f}, {"pitch", 0.0f}, {"high_cut", 4000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset124{{{"time", 316.0f}, {"ratio_2", 61.0f}, {"ratio_3", 90.0f}, {"ratio_4", 122.0f}, {"diffusion", 70.0f}, {"feedback", 70.0f}, {"pitch", -12.0f}, {"high_cut", 9000.0f}, {"mix", 35.0f}}};
constexpr std::array<PresetValue, 6> preset126{{{"taps", 12.0f}, {"span", 700.0f}, {"spacing", 2.0f}, {"last", -6.0f}, {"width", 50.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 6> preset128{{{"taps", 64.0f}, {"span", 665.0f}, {"spacing", 1.0f}, {"last", -40.0f}, {"width", 80.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 6> preset131{{{"taps", 17.0f}, {"span", 268.0f}, {"spacing", 0.0f}, {"last", -18.0f}, {"width", 100.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 6> preset134{{{"taps", 48.0f}, {"span", 250.0f}, {"spacing", 0.0f}, {"last", 0.0f}, {"width", 80.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 6> preset135{{{"taps", 25.0f}, {"span", 402.0f}, {"spacing", 2.0f}, {"last", 0.0f}, {"width", 50.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 6> preset137{{{"taps", 64.0f}, {"span", 780.0f}, {"spacing", 1.0f}, {"last", -40.0f}, {"width", 80.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 6> preset140{{{"taps", 64.0f}, {"span", 517.0f}, {"spacing", 2.0f}, {"last", 0.0f}, {"width", 80.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 6> preset143{{{"taps", 8.0f}, {"span", 400.0f}, {"spacing", 0.0f}, {"last", -18.0f}, {"width", 100.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 6> preset147{{{"taps", 5.0f}, {"span", 1000.0f}, {"spacing", 0.0f}, {"last", -9.0f}, {"width", 50.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 5> preset148{{{"mode", 1.0f}, {"semitones", 0.0f}, {"cents", 12.0f}, {"interval", 2.0f}, {"mix", 50.0f}}};
constexpr std::array<PresetValue, 5> preset149{{{"mode", 0.0f}, {"semitones", 7.0f}, {"cents", 0.0f}, {"interval", 2.0f}, {"mix", 50.0f}}};
constexpr std::array<PresetValue, 5> preset150{{{"mode", 2.0f}, {"semitones", 0.0f}, {"cents", 0.0f}, {"interval", 2.0f}, {"mix", 50.0f}}};
constexpr std::array<PresetValue, 5> preset151{{{"mode", 0.0f}, {"semitones", -12.0f}, {"cents", 0.0f}, {"interval", 2.0f}, {"mix", 50.0f}}};
constexpr std::array<PresetValue, 5> preset152{{{"mode", 0.0f}, {"semitones", 5.0f}, {"cents", 0.0f}, {"interval", 2.0f}, {"mix", 50.0f}}};
constexpr std::array<PresetValue, 5> preset153{{{"mode", 0.0f}, {"semitones", 2.0f}, {"cents", 0.0f}, {"interval", 2.0f}, {"mix", 100.0f}}};
constexpr std::array<PresetModel, 70> presetTable{{
    {"filter.wah.m003", "01 Dnlp KryBby Clsc", "filter.wah", 0, preset2},
    {"filter.wah.m002", "02 Voks Klyd McKoy", "filter.wah", 0, preset1},
    {"filter.wah.m004", "03 Voks V848 HW", "filter.wah", 0, preset3},
    {"filter.wah.m005", "04 Klrsnd Sweep Wah", "filter.wah", 0, preset4},
    {"filter.wah.m006", "05 Funk Shaft Wah", "filter.wah", 0, preset5},
    {"filter.wah.m007", "06 Mrlie Optical Wah", "filter.wah", 0, preset6},
    {"filter.wah.m009", "07 PrPdl Deep Wah", "filter.wah", 0, preset8},
    {"dynamics.compressor.m001", "01 Modern VCA Studio", "dynamics.compressor", 0, preset9},
    {"dynamics.compressor.m006", "02 VCA Bus Glue", "dynamics.compressor", 0, preset14},
    {"dynamics.compressor.m008", "03 Fast Compander", "dynamics.compressor", 0, preset16},
    {"dynamics.compressor.m014", "04 Urei 1177 FET", "dynamics.compressor", 3, preset22},
    {"dynamics.compressor.m016", "05 Opto LA-2B Studio", "dynamics.compressor", 3, preset24},
    {"dynamics.compressor.m017", "06 Altk 437 Tube", "dynamics.compressor", 3, preset25},
    {"dynamics.compressor.m009", "07 MKR Dyno Cmp Vint", "dynamics.compressor", 2, preset17},
    {"dynamics.compressor.m015", "08 JFET Pedal Comp", "dynamics.compressor", 2, preset23},
    {"dynamics.compressor.m019", "09 DnArm Orng Sqz", "dynamics.compressor", 2, preset27},
    {"dynamics.compressor.m005", "10 Analog Sustainer", "dynamics.compressor", 1, preset13},
    {"modulation.tremolo.m001", "01 Classic Tremolo", "modulation.tremolo", 0, preset28},
    {"modulation.tremolo.m002", "02 Bias Tremolo", "modulation.tremolo", 0, preset29},
    {"modulation.tremolo.m003", "03 Harmonic Tremolo", "modulation.tremolo", 1, preset30},
    {"modulation.tremolo.m004", "04 Stereo Auto-Panner", "modulation.tremolo", 2, preset31},
    {"modulation.tremolo.m005", "05 Optical Trem 1", "modulation.tremolo", 1, preset32},
    {"modulation.tremolo.m006", "06 Optical Trem 2", "modulation.tremolo", 1, preset33},
    {"modulation.tremolo.m007", "07 Neon Chop Trem", "modulation.tremolo", 1, preset34},
    {"dynamics.gate.m001", "01 Classic Gate", "dynamics.gate", 0, preset35},
    {"dynamics.gate.m002", "02 Modern Gate", "dynamics.gate", 0, preset36},
    {"dynamics.gate.m003", "03 Classic Expander", "dynamics.gate", 1, preset37},
    {"dynamics.gate.m004", "04 Modern Expander", "dynamics.gate", 1, preset38},
    {"stereo.enhancer.m001", "01 Modern Enhancer", "stereo.enhancer", 0, preset39},
    {"stereo.enhancer.m002", "02 Classic Enhancer", "stereo.enhancer", 0, preset40},
    {"stereo.enhancer.m003", "03 Stereoizer", "stereo.enhancer", 0, preset41},
    {"delay.multitap.m001", "01 Quad-Tap Delay", "delay.multitap", 0, preset42},
    {"delay.multitap.m002", "02 Quad Parallel", "delay.multitap", 0, preset43},
    {"delay.multitap.m003", "03 Quad Series", "delay.multitap", 0, preset44},
    {"delay.multitap.m005", "04 Quad Tape Delay", "delay.multitap", 1, preset46},
    {"delay.multitap.m020", "05 Circular Pan", "delay.multitap", 1, preset61},
    {"delay.multitap.m025", "06 L-C-R-C Pan", "delay.multitap", 1, preset66},
    {"delay.multitap.m022", "07 Dub Echo", "delay.multitap", 1, preset63},
    {"delay.multitap.m004", "08 Quad Diffusor", "delay.multitap", 2, preset45},
    {"delay.multitap.m032", "09 Quad Chorus", "delay.multitap", 2, preset73},
    {"delay.multitap.m021", "10 Comb Filter Tap", "delay.multitap", 3, preset62},
    {"delay.multitap.m012", "11 Swell Long", "delay.multitap", 0, preset53},
    {"delay.multitap.m034", "12 Shdws Multi-Tap", "delay.multitap", 4, preset75},
    {"delay.matrix.m001", "01 Plex Delay", "delay.matrix", 0, preset81},
    {"delay.matrix.m012", "02 Delay Swell", "delay.matrix", 0, preset92},
    {"delay.matrix.m016", "03 Discrete Echoes", "delay.matrix", 0, preset96},
    {"delay.matrix.m037", "04 Plex Tape Echo", "delay.matrix", 0, preset117},
    {"delay.matrix.m002", "05 Plex Detune", "delay.matrix", 3, preset82},
    {"delay.matrix.m014", "06 Detuned Space", "delay.matrix", 3, preset94},
    {"delay.matrix.m004", "07 Plex Verb", "delay.matrix", 1, preset84},
    {"delay.matrix.m006", "08 Ambient Depths", "delay.matrix", 1, preset86},
    {"delay.matrix.m003", "09 Plex 5th Shift", "delay.matrix", 2, preset83},
    {"delay.matrix.m005", "10 Shimmer Verb", "delay.matrix", 2, preset85},
    {"delay.matrix.m044", "11 Subtone Shimmer", "delay.matrix", 2, preset124},
    {"delay.matrix.m028", "12 Warm Shimmer", "delay.matrix", 2, preset108},
    {"delay.dense.m001", "01 Bounce Rhythm", "delay.dense", 0, preset126},
    {"delay.dense.m006", "02 Diffused Ping-Pong", "delay.dense", 0, preset131},
    {"delay.dense.m018", "03 Staccato Spread", "delay.dense", 0, preset143},
    {"delay.dense.m022", "04 Take Five Taps", "delay.dense", 0, preset147},
    {"delay.dense.m003", "05 Dense Hall", "delay.dense", 1, preset128},
    {"delay.dense.m009", "06 Gated Reverb", "delay.dense", 1, preset134},
    {"delay.dense.m012", "07 Megaverb", "delay.dense", 1, preset137},
    {"delay.dense.m010", "08 Late Bloomer", "delay.dense", 2, preset135},
    {"delay.dense.m015", "09 Reverb Pre-Swell", "delay.dense", 2, preset140},
    {"pitch.shifter.m001", "01 Mono Detune", "pitch.shifter", 0, preset148},
    {"pitch.shifter.m004", "02 Chromatic 5th", "pitch.shifter", 0, preset149},
    {"pitch.shifter.m007", "03 Diatonic Harmony", "pitch.shifter", 0, preset150},
    {"pitch.shifter.m012", "04 Octave Divider", "pitch.shifter", 1, preset151},
    {"pitch.shifter.m015", "05 Custom 4th Shift", "pitch.shifter", 0, preset152},
    {"pitch.shifter.m016", "06 Virtual Capo", "pitch.shifter", 1, preset153},
}};
constexpr std::array<std::string_view, 1> groups_filter_wah{"Wah"};
constexpr std::array<std::string_view, 4> groups_dynamics_compressor{"Studio", "Sustainer", "Pedal", "Vintage"};
constexpr std::array<std::string_view, 3> groups_modulation_tremolo{"Tremolo", "Optical", "Panner"};
constexpr std::array<std::string_view, 2> groups_dynamics_gate{"Gate", "Expander"};
constexpr std::array<std::string_view, 1> groups_stereo_enhancer{"Enhancer"};
constexpr std::array<std::string_view, 5> groups_delay_multitap{"Quad", "Tape & pan", "Chorus & diffusion", "Comb & bands", "Scenes"};
constexpr std::array<std::string_view, 5> groups_delay_matrix{"Delay", "Verb", "Shimmer & shift", "Detune", "Strange"};
constexpr std::array<std::string_view, 4> groups_delay_dense{"Rhythm", "Reverb", "Swell", "Effects"};
constexpr std::array<std::string_view, 2> groups_pitch_shifter{"Shift", "Octave & capo"};
constexpr std::array<PresetFamily, 9> familyTable{{
    {"filter.wah", "08 Wah", "Wah model", "Wah", groups_filter_wah},
    {"dynamics.compressor", "11 Compressor", "Compressor model", "Compressor", groups_dynamics_compressor},
    {"modulation.tremolo", "08 Tremolo", "Tremolo model", "Tremolo", groups_modulation_tremolo},
    {"dynamics.gate", "05 Noise Gate", "Gate model", "Noise Gate", groups_dynamics_gate},
    {"stereo.enhancer", "04 Stereo Enhancer", "Enhancer model", "Stereo Enhancer", groups_stereo_enhancer},
    {"delay.multitap", "13 Multitap Delay", "Multitap model", "Multitap", groups_delay_multitap},
    {"delay.matrix", "13 Matrix Delay", "Matrix model", "Matrix", groups_delay_matrix},
    {"delay.dense", "10 Dense Multitap", "Dense model", "Dense", groups_delay_dense},
    {"pitch.shifter", "07 Pitch", "Pitch model", "Pitch", groups_pitch_shifter},
}};
} // namespace

std::span<const PresetModel> presetModels() { return presetTable; }
std::span<const PresetFamily> presetFamilies() { return familyTable; }
const PresetModel *findPresetModel(std::string_view typeId) {
    if (typeId.find(".m") == std::string_view::npos) return nullptr;
    for (const auto &m : presetTable) if (m.typeId == typeId) return &m;
    return nullptr;
}
const PresetFamily *findPresetFamily(std::string_view base) {
    for (const auto &f : familyTable) if (f.base == base) return &f;
    return nullptr;
}

namespace {
// Dropped catalogue models (never reused) and the kept model a saved preset naming one opens as:
// the same parameters (same module and kind of voicing), the same group or style when one is
// kept, nearest catalogue number (retired_models.hpp).
constexpr std::array<RetiredModel, 208> retiredTable{{
    {"reverb.m002", "reverb.m001", ""},
    {"reverb.m004", "reverb.m003", ""},
    {"reverb.m006", "reverb.m005", ""},
    {"reverb.m007", "reverb.m005", ""},
    {"reverb.m008", "reverb.m005", ""},
    {"reverb.m010", "reverb.m009", ""},
    {"reverb.m011", "reverb.m009", ""},
    {"reverb.m012", "reverb.m009", ""},
    {"reverb.m013", "reverb.m009", ""},
    {"reverb.m014", "reverb.m017", ""},
    {"reverb.m015", "reverb.m017", ""},
    {"reverb.m016", "reverb.m017", ""},
    {"reverb.m018", "reverb.m017", ""},
    {"reverb.m019", "reverb.m017", ""},
    {"reverb.m020", "reverb.m017", ""},
    {"reverb.m021", "reverb.m017", ""},
    {"reverb.m022", "reverb.m017", ""},
    {"reverb.m023", "reverb.m027", ""},
    {"reverb.m024", "reverb.m027", ""},
    {"reverb.m025", "reverb.m027", ""},
    {"reverb.m026", "reverb.m027", ""},
    {"reverb.m028", "reverb.m027", ""},
    {"reverb.m030", "reverb.m029", ""},
    {"reverb.m031", "reverb.m029", ""},
    {"reverb.m032", "reverb.m029", ""},
    {"reverb.m033", "reverb.m029", ""},
    {"reverb.m034", "reverb.m029", ""},
    {"reverb.m035", "reverb.m036", ""},
    {"reverb.m037", "reverb.m036", ""},
    {"reverb.m038", "reverb.m036", ""},
    {"reverb.m039", "reverb.m036", ""},
    {"reverb.m040", "reverb.m036", ""},
    {"reverb.m041", "reverb.m036", ""},
    {"reverb.m043", "reverb.m042", ""},
    {"reverb.m044", "reverb.m042", ""},
    {"reverb.m045", "reverb.m046", ""},
    {"reverb.m047", "reverb.m046", ""},
    {"reverb.m048", "reverb.m046", ""},
    {"reverb.m050", "reverb.m049", ""},
    {"reverb.m051", "reverb.m049", ""},
    {"reverb.m052", "reverb.m053", ""},
    {"reverb.m054", "reverb.m053", ""},
    {"reverb.m055", "reverb.m053", ""},
    {"reverb.m056", "reverb.m057", ""},
    {"reverb.m058", "reverb.m057", ""},
    {"reverb.m059", "reverb.m057", ""},
    {"reverb.m060", "reverb.m057", ""},
    {"reverb.m061", "reverb.m057", ""},
    {"reverb.m062", "reverb.m057", ""},
    {"reverb.m063", "reverb.m057", ""},
    {"reverb.m064", "reverb.m057", ""},
    {"reverb.m065", "reverb.m071", ""},
    {"reverb.m066", "reverb.m071", ""},
    {"reverb.m067", "reverb.m071", ""},
    {"reverb.m068", "reverb.m071", ""},
    {"reverb.m069", "reverb.m071", ""},
    {"reverb.m070", "reverb.m071", ""},
    {"reverb.m072", "reverb.m071", ""},
    {"reverb.m073", "reverb.m071", ""},
    {"reverb.m074", "reverb.m071", ""},
    {"reverb.m075", "reverb.m077", ""},
    {"reverb.m076", "reverb.m077", ""},
    {"reverb.m078", "reverb.m077", ""},
    {"reverb.m079", "reverb.m077", ""},
    {"delay.m003", "delay.m006", ""},
    {"delay.m004", "delay.m006", ""},
    {"delay.m005", "delay.m006", ""},
    {"delay.m007", "delay.m008", ""},
    {"delay.m009", "delay.m008", ""},
    {"delay.m010", "delay.m011", ""},
    {"delay.m013", "delay.m012", ""},
    {"delay.m014", "delay.m012", ""},
    {"delay.m015", "delay.m012", ""},
    {"delay.m016", "delay.m012", ""},
    {"delay.m023", "delay.m022", ""},
    {"delay.m024", "delay.m022", ""},
    {"delay.m026", "delay.m025", ""},
    {"delay.m029", "delay.m019", ""},
    {"modulation.chorus.m001", "modulation.chorus.m002", "modulation.chorus.m002"},
    {"modulation.chorus.m003", "modulation.chorus.m002", "modulation.chorus.m002"},
    {"modulation.chorus.m005", "modulation.chorus.m004", "modulation.chorus.m002"},
    {"modulation.chorus.m006", "modulation.chorus.m010", "modulation.chorus.m002"},
    {"modulation.chorus.m007", "modulation.chorus.m008", "modulation.chorus.m002"},
    {"modulation.chorus.m009", "modulation.chorus.m010", "modulation.chorus.m002"},
    {"modulation.chorus.m011", "modulation.chorus.m010", "modulation.chorus.m002"},
    {"modulation.chorus.m013", "modulation.flanger.m012", "modulation.flanger.m001"},
    {"modulation.chorus.m016", "modulation.chorus.m014", "modulation.chorus.m014"},
    {"modulation.chorus.m019", "modulation.chorus.m018", "modulation.chorus.m002"},
    {"modulation.chorus.m020", "modulation.chorus.m018", "modulation.chorus.m002"},
    {"modulation.chorus.m021", "modulation.chorus.m022", "modulation.chorus.m002"},
    {"modulation.chorus.m023", "modulation.chorus.m022", "modulation.chorus.m002"},
    {"modulation.chorus.m025", "modulation.chorus.m024", "modulation.chorus.m002"},
    {"modulation.chorus.m026", "modulation.chorus.m027", "modulation.chorus.m002"},
    {"modulation.flanger.m004", "modulation.flanger.m024", "modulation.flanger.m001"},
    {"modulation.flanger.m005", "modulation.flanger.m003", "modulation.flanger.m001"},
    {"modulation.flanger.m006", "modulation.flanger.m008", "modulation.flanger.m001"},
    {"modulation.flanger.m007", "modulation.flanger.m008", "modulation.flanger.m001"},
    {"modulation.flanger.m009", "modulation.flanger.m008", "modulation.flanger.m001"},
    {"modulation.flanger.m010", "modulation.flanger.m001", "modulation.flanger.m001"},
    {"modulation.flanger.m013", "modulation.flanger.m001", "modulation.flanger.m001"},
    {"modulation.flanger.m014", "modulation.flanger.m024", "modulation.flanger.m001"},
    {"modulation.flanger.m015", "modulation.flanger.m012", "modulation.flanger.m001"},
    {"modulation.flanger.m016", "modulation.flanger.m024", "modulation.flanger.m001"},
    {"modulation.flanger.m017", "modulation.flanger.m026", "modulation.flanger.m001"},
    {"modulation.flanger.m018", "modulation.flanger.m024", "modulation.flanger.m001"},
    {"modulation.flanger.m020", "modulation.flanger.m031", "modulation.flanger.m001"},
    {"modulation.flanger.m021", "modulation.flanger.m025", "modulation.flanger.m001"},
    {"modulation.flanger.m022", "modulation.flanger.m019", "modulation.flanger.m001"},
    {"modulation.flanger.m023", "modulation.flanger.m019", "modulation.flanger.m001"},
    {"modulation.flanger.m027", "modulation.flanger.m024", "modulation.flanger.m001"},
    {"modulation.flanger.m028", "modulation.flanger.m024", "modulation.flanger.m001"},
    {"modulation.flanger.m029", "modulation.flanger.m024", "modulation.flanger.m001"},
    {"modulation.flanger.m030", "modulation.flanger.m026", "modulation.flanger.m001"},
    {"modulation.flanger.m032", "modulation.flanger.m031", "modulation.flanger.m001"},
    {"modulation.phaser.m009", "modulation.phaser.m005", ""},
    {"modulation.phaser.m010", "modulation.phaser.m008", ""},
    {"modulation.phaser.m011", "modulation.phaser.m006", ""},
    {"modulation.phaser.m012", "modulation.phaser.m008", ""},
    {"modulation.phaser.m013", "modulation.phaser.m008", ""},
    {"modulation.phaser.m014", "modulation.phaser.m008", ""},
    {"modulation.phaser.m015", "modulation.phaser.m008", ""},
    {"modulation.phaser.m016", "modulation.phaser.m007", ""},
    {"modulation.phaser.m018", "modulation.phaser.m017", ""},
    {"modulation.phaser.m019", "modulation.phaser.m017", ""},
    {"filter.wah.m001", "filter.wah.m002", ""},
    {"filter.wah.m008", "filter.wah.m007", ""},
    {"dynamics.compressor.m002", "dynamics.compressor.m001", ""},
    {"dynamics.compressor.m003", "dynamics.compressor.m005", ""},
    {"dynamics.compressor.m004", "dynamics.compressor.m005", ""},
    {"dynamics.compressor.m007", "dynamics.compressor.m014", ""},
    {"dynamics.compressor.m010", "dynamics.compressor.m009", ""},
    {"dynamics.compressor.m011", "dynamics.compressor.m009", ""},
    {"dynamics.compressor.m012", "dynamics.compressor.m009", ""},
    {"dynamics.compressor.m013", "dynamics.compressor.m008", ""},
    {"dynamics.compressor.m018", "dynamics.compressor.m019", ""},
    {"delay.multitap.m006", "delay.multitap.m021", ""},
    {"delay.multitap.m007", "delay.multitap.m034", ""},
    {"delay.multitap.m008", "delay.multitap.m012", ""},
    {"delay.multitap.m009", "delay.multitap.m012", ""},
    {"delay.multitap.m010", "delay.multitap.m012", ""},
    {"delay.multitap.m011", "delay.multitap.m012", ""},
    {"delay.multitap.m013", "delay.multitap.m012", ""},
    {"delay.multitap.m014", "delay.multitap.m004", ""},
    {"delay.multitap.m015", "delay.multitap.m020", ""},
    {"delay.multitap.m016", "delay.multitap.m020", ""},
    {"delay.multitap.m017", "delay.multitap.m034", ""},
    {"delay.multitap.m018", "delay.multitap.m034", ""},
    {"delay.multitap.m019", "delay.multitap.m034", ""},
    {"delay.multitap.m023", "delay.multitap.m021", ""},
    {"delay.multitap.m024", "delay.multitap.m034", ""},
    {"delay.multitap.m026", "delay.multitap.m034", ""},
    {"delay.multitap.m027", "delay.multitap.m032", ""},
    {"delay.multitap.m028", "delay.multitap.m032", ""},
    {"delay.multitap.m029", "delay.multitap.m025", ""},
    {"delay.multitap.m030", "delay.multitap.m025", ""},
    {"delay.multitap.m031", "delay.multitap.m034", ""},
    {"delay.multitap.m033", "delay.multitap.m021", ""},
    {"delay.multitap.m035", "delay.multitap.m025", ""},
    {"delay.multitap.m036", "delay.multitap.m034", ""},
    {"delay.multitap.m037", "delay.multitap.m034", ""},
    {"delay.multitap.m038", "delay.multitap.m025", ""},
    {"delay.multitap.m039", "delay.multitap.m034", ""},
    {"delay.matrix.m007", "delay.matrix.m005", ""},
    {"delay.matrix.m008", "delay.matrix.m006", ""},
    {"delay.matrix.m009", "delay.matrix.m005", ""},
    {"delay.matrix.m010", "delay.matrix.m012", ""},
    {"delay.matrix.m011", "delay.matrix.m014", ""},
    {"delay.matrix.m013", "delay.matrix.m012", ""},
    {"delay.matrix.m015", "delay.matrix.m014", ""},
    {"delay.matrix.m017", "delay.matrix.m016", ""},
    {"delay.matrix.m018", "delay.matrix.m006", ""},
    {"delay.matrix.m019", "delay.matrix.m028", ""},
    {"delay.matrix.m020", "delay.matrix.m028", ""},
    {"delay.matrix.m021", "delay.matrix.m006", ""},
    {"delay.matrix.m022", "delay.matrix.m028", ""},
    {"delay.matrix.m023", "delay.matrix.m028", ""},
    {"delay.matrix.m024", "delay.matrix.m016", ""},
    {"delay.matrix.m025", "delay.matrix.m014", ""},
    {"delay.matrix.m026", "delay.matrix.m028", ""},
    {"delay.matrix.m027", "delay.matrix.m028", ""},
    {"delay.matrix.m029", "delay.matrix.m028", ""},
    {"delay.matrix.m030", "delay.matrix.m028", ""},
    {"delay.matrix.m031", "delay.matrix.m028", ""},
    {"delay.matrix.m032", "delay.matrix.m037", ""},
    {"delay.matrix.m033", "delay.matrix.m006", ""},
    {"delay.matrix.m034", "delay.matrix.m006", ""},
    {"delay.matrix.m035", "delay.matrix.m006", ""},
    {"delay.matrix.m036", "delay.matrix.m037", ""},
    {"delay.matrix.m038", "delay.matrix.m037", ""},
    {"delay.matrix.m039", "delay.matrix.m037", ""},
    {"delay.matrix.m040", "delay.matrix.m037", ""},
    {"delay.matrix.m041", "delay.matrix.m044", ""},
    {"delay.matrix.m042", "delay.matrix.m006", ""},
    {"delay.matrix.m043", "delay.matrix.m006", ""},
    {"delay.matrix.m045", "delay.matrix.m006", ""},
    {"delay.dense.m002", "delay.dense.m003", ""},
    {"delay.dense.m004", "delay.dense.m003", ""},
    {"delay.dense.m005", "delay.dense.m006", ""},
    {"delay.dense.m007", "delay.dense.m006", ""},
    {"delay.dense.m008", "delay.dense.m009", ""},
    {"delay.dense.m011", "delay.dense.m010", ""},
    {"delay.dense.m013", "delay.dense.m018", ""},
    {"delay.dense.m014", "delay.dense.m012", ""},
    {"delay.dense.m016", "delay.dense.m015", ""},
    {"delay.dense.m017", "delay.dense.m015", ""},
    {"delay.dense.m019", "delay.dense.m012", ""},
    {"delay.dense.m020", "delay.dense.m018", ""},
    {"delay.dense.m021", "delay.dense.m012", ""},
}};
} // namespace
std::span<const RetiredModel> retiredEffectModels() { return retiredTable; }

} // namespace bessel
