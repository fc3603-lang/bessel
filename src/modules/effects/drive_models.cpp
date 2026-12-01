// Generated table: one row per drive model (08 Drive). Voicings are design targets set from the
// catalogue family and channel words; none is an emulation of, or compared with, any particular
// pedal. Type IDs never change; only the selected rows are kept.
// Fields: typeId, title, family, group, clip, pre high-pass Hz, pre peak Hz, dB, gain dB at drive 0, 10,
// bias, blend, tone Hz at 0, 100 %, post peak Hz, dB, Drive, Tone, Level.
#include "bessel/modules/drive_models.hpp"

namespace bessel {
namespace {
constexpr std::array<DriveModel, 20> table{{
    {"drive.m019", "01 Xotk RK Clean", 0, 0, 0, 41.0f, 1040.0f, 0.0f, 0.0f, 22.603f, 0.0f, 0.0f, 3000.0f, 16728.0f, 1000.0f, 0.0f, 3.0f, 60.0f, 0.0f},
    {"drive.m080", "02 Rang Treble Boost", 0, 0, 0, 820.0f, 1016.0f, 0.0f, 0.0f, 25.151f, 0.0f, 0.0f, 3000.0f, 17920.0f, 1000.0f, 0.0f, 3.0f, 60.0f, 0.0f},
    {"drive.m037", "03 Kln Cntr Gold", 1, 1, 0, 124.0f, 817.0f, 2.0f, 12.0f, 40.0f, 0.05f, 0.0f, 900.0f, 9099.0f, 800.0f, 0.0f, 4.0f, 50.0f, 0.0f},
    {"drive.m008", "04 Brit Blzbrkr OD", 1, 1, 0, 126.0f, 815.0f, 2.0f, 12.0f, 40.0f, 0.05f, 0.0f, 900.0f, 9016.0f, 800.0f, 0.0f, 4.0f, 50.0f, 0.0f},
    {"drive.m076", "05 Timy Open OD", 1, 1, 0, 112.0f, 968.0f, 2.0f, 12.0f, 40.0f, 0.05f, 0.0f, 900.0f, 10858.0f, 800.0f, 0.0f, 4.0f, 50.0f, 0.0f},
    {"drive.m074", "06 Ibnz TS-809 Scrmr", 2, 2, 1, 695.0f, 1084.0f, 3.0f, 21.0f, 41.0f, 0.0f, 1.0f, 720.0f, 3383.0f, 1000.0f, 0.0f, 5.0f, 50.0f, 0.0f},
    {"drive.m071", "07 Boz SZ-1 Asym OD", 2, 2, 1, 697.0f, 1001.0f, 3.0f, 21.0f, 41.0f, 0.12f, 1.0f, 720.0f, 2980.0f, 1000.0f, 0.0f, 5.0f, 50.0f, 0.0f},
    {"drive.m034", "08 Hrzn Prcsn Tight", 2, 2, 1, 725.0f, 1061.0f, 3.0f, 21.0f, 41.0f, 0.0f, 1.0f, 720.0f, 3338.0f, 1000.0f, 0.0f, 5.0f, 50.0f, 0.0f},
    {"drive.m083", "09 Btlr Tube Drvr 3", 3, 1, 0, 94.0f, 769.0f, 1.5f, 12.0f, 42.0f, 0.2f, 0.0f, 1500.0f, 9535.0f, 700.0f, 0.0f, 5.0f, 50.0f, 0.0f},
    {"drive.m015", "10 Boz DZ-1 Orange", 4, 3, 2, 60.0f, 1559.0f, 6.0f, 20.0f, 60.0f, 0.0f, 0.0f, 475.0f, 12162.0f, 1000.0f, 0.0f, 6.0f, 50.0f, 0.0f},
    {"drive.m059", "11 ProK Ratt Dist", 4, 3, 2, 64.0f, 1552.0f, 6.0f, 20.0f, 60.0f, 0.0f, 0.0f, 475.0f, 11681.0f, 1000.0f, 0.0f, 6.0f, 50.0f, 0.0f},
    {"drive.m013", "12 Fltn OCK Peak", 4, 3, 2, 57.0f, 1606.0f, 6.0f, 20.0f, 63.0f, 0.0f, 0.0f, 475.0f, 14778.0f, 1000.0f, 0.0f, 6.0f, 50.0f, 0.0f},
    {"drive.m072", "13 Boz HN-2 Swedish", 4, 3, 2, 57.0f, 111.0f, 6.0f, 20.0f, 60.0f, 0.0f, 0.0f, 475.0f, 12157.0f, 1800.0f, 6.0f, 6.0f, 50.0f, 0.0f},
    {"drive.m021", "14 Dlas Fuz Fc", 5, 4, 3, 29.0f, 1034.0f, 0.0f, 20.0f, 60.0f, 0.35f, 0.0f, 1000.0f, 10555.0f, 1000.0f, 0.0f, 7.0f, 50.0f, 0.0f},
    {"drive.m053", "15 EHK Muf P1", 6, 4, 2, 98.0f, 956.0f, 0.0f, 30.0f, 66.0f, 0.0f, 0.0f, 600.0f, 5868.0f, 1000.0f, -8.0f, 7.0f, 50.0f, 0.0f},
    {"drive.m048", "16 Tyko Octva Fuzz", 7, 4, 4, 191.0f, 1187.0f, 2.0f, 20.0f, 50.0f, 0.0f, 0.0f, 1500.0f, 7367.0f, 1000.0f, 0.0f, 7.0f, 50.0f, 0.0f},
    {"drive.m007", "17 Drkgls B8K Bass", 8, 5, 1, 240.0f, 853.0f, 2.0f, 6.0f, 40.0f, 0.0f, 0.8f, 1500.0f, 10683.0f, 500.0f, -3.0f, 4.0f, 50.0f, 0.0f},
    {"drive.m045", "18 Tek22 SnsBs DI", 8, 5, 1, 237.0f, 848.0f, 2.0f, 6.0f, 40.0f, 0.0f, 0.8f, 1500.0f, 10357.0f, 500.0f, -5.0f, 4.0f, 50.0f, 0.0f},
    {"drive.m075", "19 Reel Tape Drive", 9, 6, 0, 39.0f, 1043.0f, 0.0f, 6.0f, 30.0f, 0.2f, 0.0f, 1500.0f, 6133.0f, 1000.0f, 0.0f, 4.0f, 50.0f, 0.0f},
    {"drive.m006", "20 Bit Crusher", 9, 6, 5, 37.0f, 1028.0f, 0.0f, 6.0f, 30.0f, 0.0f, 0.0f, 2000.0f, 8526.0f, 1000.0f, 0.0f, 4.0f, 50.0f, 0.0f},
}};
// The four original drives (their own structures; only their place in the browser here).
constexpr std::array<DriveModel, 4> legacy{{
    {"drive.overdrive", "21 Overdrive", 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 50, 0},
    {"drive.mid_boost", "22 Mid Boost Overdrive", 2, 2, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5, 50, 0},
    {"drive.hard_clip", "23 Hard Clip Distortion", 4, 3, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 6, 50, 0},
    {"drive.fuzz", "24 Fuzz", 5, 4, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7, 50, 0},
}};
} // namespace

std::span<const DriveModel> driveModels() { return table; }
std::span<const DriveModel> legacyDriveModels() { return legacy; }
const DriveModel *findDriveModel(std::string_view typeId) {
    if (typeId.rfind("drive.", 0) != 0) return nullptr;
    for (const auto &m : legacy) if (m.typeId == typeId) return &m;
    for (const auto &m : table) if (m.typeId == typeId) return &m;
    return nullptr;
}

namespace {
// Dropped catalogue models (never reused) and the kept model a saved preset naming one opens as:
// the same parameters (same module and kind of voicing), the same group or style when one is
// kept, nearest catalogue number (retired_models.hpp).
constexpr std::array<RetiredModel, 67> retiredTable{{
    {"drive.m001", "drive.m034", ""},
    {"drive.m002", "drive.m013", ""},
    {"drive.m003", "drive.m008", ""},
    {"drive.m004", "drive.m008", ""},
    {"drive.m005", "drive.m021", ""},
    {"drive.m009", "drive.m019", ""},
    {"drive.m010", "drive.m013", ""},
    {"drive.m011", "drive.m019", ""},
    {"drive.m012", "drive.m008", ""},
    {"drive.m014", "drive.m013", ""},
    {"drive.m016", "drive.m015", ""},
    {"drive.m017", "drive.m008", ""},
    {"drive.m018", "drive.m007", ""},
    {"drive.m020", "drive.m034", ""},
    {"drive.m022", "drive.m019", ""},
    {"drive.m023", "drive.m037", ""},
    {"drive.m024", "drive.m015", ""},
    {"drive.m025", "drive.m019", ""},
    {"drive.m026", "drive.m019", ""},
    {"drive.m027", "drive.m034", ""},
    {"drive.m028", "drive.m037", ""},
    {"drive.m029", "drive.m037", ""},
    {"drive.m030", "drive.m037", ""},
    {"drive.m031", "drive.m021", ""},
    {"drive.m032", "drive.m037", ""},
    {"drive.m033", "drive.m037", ""},
    {"drive.m035", "drive.m019", ""},
    {"drive.m036", "drive.m037", ""},
    {"drive.m038", "drive.m059", ""},
    {"drive.m039", "drive.m021", ""},
    {"drive.m040", "drive.m034", ""},
    {"drive.m041", "drive.m059", ""},
    {"drive.m042", "drive.m019", ""},
    {"drive.m043", "drive.m034", ""},
    {"drive.m044", "drive.m059", ""},
    {"drive.m046", "drive.m045", ""},
    {"drive.m047", "drive.m037", ""},
    {"drive.m049", "drive.m037", ""},
    {"drive.m050", "drive.m037", ""},
    {"drive.m051", "drive.m034", ""},
    {"drive.m052", "drive.m037", ""},
    {"drive.m054", "drive.m053", ""},
    {"drive.m055", "drive.m053", ""},
    {"drive.m056", "drive.m053", ""},
    {"drive.m057", "drive.m053", ""},
    {"drive.m058", "drive.m059", ""},
    {"drive.m060", "drive.m045", ""},
    {"drive.m061", "drive.m080", ""},
    {"drive.m062", "drive.m080", ""},
    {"drive.m063", "drive.m059", ""},
    {"drive.m064", "drive.m059", ""},
    {"drive.m065", "drive.m059", ""},
    {"drive.m066", "drive.m072", ""},
    {"drive.m067", "drive.m072", ""},
    {"drive.m068", "drive.m076", ""},
    {"drive.m069", "drive.m076", ""},
    {"drive.m070", "drive.m021", ""},
    {"drive.m073", "drive.m074", ""},
    {"drive.m077", "drive.m076", ""},
    {"drive.m078", "drive.m076", ""},
    {"drive.m079", "drive.m076", ""},
    {"drive.m081", "drive.m074", ""},
    {"drive.m082", "drive.m074", ""},
    {"drive.m084", "drive.m083", ""},
    {"drive.m085", "drive.m083", ""},
    {"drive.m086", "drive.m074", ""},
    {"drive.m087", "drive.m076", ""},
}};
} // namespace
std::span<const RetiredModel> retiredDriveModels() { return retiredTable; }

} // namespace bessel
