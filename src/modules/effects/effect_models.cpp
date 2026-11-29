// Generated tables: one row per effect model (07 catalogue). Voicings are design targets on each
// module's own structure; none is an emulation of, or compared with, any particular unit. Rows are
// never renumbered: the type ID names the row.
#include "bessel/modules/effect_models.hpp"

namespace bessel {
namespace {
// Fields: typeId, title, group, base, line scale, early scale, diffusion, damping scale, decay s,
// pre-delay ms, damping %, early dB, low cut Hz, mix %, high cut Hz, echo ms, echo dB.
constexpr std::array<ReverbModel, 79> reverbTable{{
    {"reverb.m001", "001 Deep Chamber", 1, 0, 1.336f, 1.531f, 0.7f, 1.0f, 1.92f, 12.0f, 52.0f, -10.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m002", "002 Large Chamber", 1, 0, 1.31f, 1.424f, 0.7f, 1.0f, 1.84f, 12.0f, 40.0f, -10.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m003", "003 Medium Chamber", 1, 0, 1.074f, 0.93f, 0.7f, 1.0f, 1.36f, 12.0f, 40.0f, -10.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m004", "004 Small Chamber", 1, 0, 0.81f, 0.744f, 0.7f, 1.0f, 1.04f, 12.0f, 40.0f, -10.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m005", "005 Cirrocumulus", 6, 1, 2.053f, 2.101f, 0.8f, 1.0f, 7.0f, 60.0f, 30.0f, -30.0f, 150.0f, 30.0f, 7000.0f, 0.0f, 0.0f},
    {"reverb.m006", "006 Cumulonimbus", 6, 1, 2.028f, 2.199f, 0.8f, 1.0f, 7.0f, 60.0f, 30.0f, -30.0f, 150.0f, 30.0f, 7000.0f, 0.0f, 0.0f},
    {"reverb.m007", "007 Nimbostratus", 6, 1, 2.12f, 1.942f, 0.8f, 1.0f, 7.0f, 60.0f, 30.0f, -30.0f, 150.0f, 30.0f, 7000.0f, 0.0f, 0.0f},
    {"reverb.m008", "008 Stratocumulus", 6, 1, 2.186f, 2.177f, 0.8f, 1.0f, 7.0f, 60.0f, 30.0f, -30.0f, 150.0f, 30.0f, 7000.0f, 0.0f, 0.0f},
    {"reverb.m009", "009 Echo Hall", 7, 1, 1.518f, 1.431f, 0.6f, 1.0f, 2.4f, 20.0f, 40.0f, -14.0f, 120.0f, 25.0f, 0.0f, 260.0f, -8.0f},
    {"reverb.m010", "010 Echo Pitch Plate", 7, 2, 0.777f, 0.398f, 0.75f, 0.5f, 2.4f, 20.0f, 40.0f, -14.0f, 120.0f, 25.0f, 9000.0f, 260.0f, -8.0f},
    {"reverb.m011", "011 Echo Plate", 7, 2, 0.754f, 0.43f, 0.75f, 0.5f, 2.4f, 20.0f, 40.0f, -14.0f, 120.0f, 25.0f, 0.0f, 260.0f, -8.0f},
    {"reverb.m012", "012 Echo Room", 7, 0, 1.026f, 1.013f, 0.6f, 1.0f, 2.4f, 20.0f, 40.0f, -14.0f, 120.0f, 25.0f, 0.0f, 260.0f, -8.0f},
    {"reverb.m013", "013 Fields Of Pyrite", 7, 1, 1.66f, 1.372f, 0.6f, 1.0f, 2.4f, 20.0f, 40.0f, -14.0f, 120.0f, 25.0f, 0.0f, 260.0f, -8.0f},
    {"reverb.m014", "014 Asylum", 2, 1, 1.921f, 1.797f, 0.6f, 1.0f, 2.8f, 22.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m015", "015 Chorus Hall", 2, 1, 2.035f, 1.732f, 0.8f, 1.0f, 2.8f, 22.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m016", "016 Colosseum", 2, 1, 2.068f, 1.628f, 0.6f, 1.0f, 4.48f, 37.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m017", "017 Concert Hall", 2, 1, 1.896f, 1.662f, 0.6f, 1.0f, 2.8f, 22.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m018", "018 Large Deep Hall", 2, 1, 2.603f, 2.559f, 0.6f, 1.0f, 3.86f, 22.0f, 52.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m019", "019 Large Hall", 2, 1, 2.118f, 2.039f, 0.6f, 1.0f, 3.22f, 22.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m020", "020 Marble Hall", 2, 1, 1.87f, 1.651f, 0.6f, 1.0f, 2.8f, 22.0f, 25.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m021", "021 Mechanic’s Hall", 2, 1, 1.91f, 1.828f, 0.6f, 1.0f, 2.8f, 22.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m022", "022 Medium Hall", 2, 1, 1.549f, 1.497f, 0.6f, 1.0f, 2.38f, 22.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m023", "023 Music Hall", 2, 1, 1.76f, 1.834f, 0.6f, 1.0f, 2.8f, 22.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m024", "024 Nashville Church", 2, 1, 2.348f, 1.731f, 0.6f, 1.0f, 4.48f, 37.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m025", "025 North Church", 2, 1, 2.088f, 1.658f, 0.6f, 1.0f, 4.48f, 37.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m026", "026 Opera House", 2, 1, 1.846f, 1.611f, 0.6f, 1.0f, 2.8f, 22.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m027", "027 Small Hall", 2, 1, 1.202f, 1.085f, 0.6f, 1.0f, 1.82f, 22.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m028", "028 South Church", 2, 1, 2.116f, 1.787f, 0.6f, 1.0f, 4.48f, 37.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m029", "029 St. Albans Cathedral", 2, 1, 2.213f, 1.639f, 0.6f, 1.0f, 4.48f, 37.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m030", "030 St. George’s Church", 2, 1, 2.235f, 1.55f, 0.6f, 1.0f, 4.48f, 37.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m031", "031 Symphony Hall", 2, 1, 1.936f, 1.593f, 0.6f, 1.0f, 2.8f, 22.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m032", "032 Tunnel", 2, 1, 1.886f, 0.995f, 0.45f, 1.0f, 2.8f, 22.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m033", "033 Wide Hall", 2, 1, 2.186f, 1.937f, 0.6f, 1.0f, 3.08f, 22.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m034", "034 York Minster Cathedral", 2, 1, 2.142f, 1.601f, 0.6f, 1.0f, 4.48f, 37.0f, 40.0f, -12.0f, 100.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m035", "035 Cavern", 3, 1, 2.737f, 2.123f, 0.7f, 1.0f, 9.6f, 45.0f, 35.0f, -14.0f, 120.0f, 25.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m036", "036 Deep Space", 3, 1, 3.039f, 2.451f, 0.7f, 1.0f, 7.2f, 30.0f, 47.0f, -14.0f, 120.0f, 25.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m037", "037 Gymnasium", 3, 1, 2.278f, 2.297f, 0.7f, 1.0f, 6.0f, 30.0f, 35.0f, -14.0f, 120.0f, 25.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m038", "038 Ice Castle", 3, 1, 2.211f, 2.258f, 0.7f, 1.0f, 6.0f, 30.0f, 20.0f, -14.0f, 120.0f, 25.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m039", "039 Mausoleum", 3, 1, 2.935f, 2.364f, 0.7f, 1.0f, 9.6f, 45.0f, 35.0f, -14.0f, 120.0f, 25.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m040", "040 Stone Quarry", 3, 1, 2.797f, 2.096f, 0.7f, 1.0f, 9.6f, 45.0f, 20.0f, -14.0f, 120.0f, 25.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m041", "041 Warehouse", 3, 1, 2.299f, 2.213f, 0.7f, 1.0f, 6.0f, 30.0f, 35.0f, -14.0f, 120.0f, 25.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m042", "042 Gold Plate", 4, 2, 0.688f, 0.379f, 0.75f, 0.5f, 2.0f, 10.0f, 15.0f, -18.0f, 120.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m043", "043 Large Plate", 4, 2, 0.775f, 0.439f, 0.75f, 0.5f, 2.3f, 10.0f, 30.0f, -18.0f, 120.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m044", "044 London Plate", 4, 2, 0.664f, 0.328f, 0.75f, 0.5f, 2.0f, 10.0f, 30.0f, -18.0f, 120.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m045", "045 Medium Plate", 4, 2, 0.573f, 0.287f, 0.75f, 0.5f, 1.7f, 10.0f, 30.0f, -18.0f, 120.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m046", "046 Small Plate", 4, 2, 0.462f, 0.237f, 0.75f, 0.5f, 1.3f, 10.0f, 30.0f, -18.0f, 120.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m047", "047 Sun Plate", 4, 2, 0.707f, 0.327f, 0.75f, 0.5f, 2.0f, 10.0f, 30.0f, -18.0f, 120.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m048", "048 Vocal Plate", 4, 2, 0.661f, 0.322f, 0.75f, 0.5f, 2.0f, 10.0f, 35.0f, -18.0f, 200.0f, 22.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m049", "049 Ambience", 0, 0, 0.951f, 1.08f, 0.6f, 1.0f, 0.4f, 8.0f, 45.0f, -4.0f, 100.0f, 20.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m050", "050 Drum Room", 0, 0, 0.962f, 0.91f, 0.6f, 1.0f, 0.56f, 8.0f, 45.0f, -8.0f, 100.0f, 20.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m051", "051 Hallway", 0, 0, 0.971f, 0.657f, 0.45f, 1.0f, 0.8f, 8.0f, 45.0f, -8.0f, 100.0f, 20.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m052", "052 Huge Room", 0, 0, 1.438f, 1.475f, 0.6f, 1.0f, 1.2f, 8.0f, 45.0f, -8.0f, 100.0f, 20.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m053", "053 Large Room", 0, 0, 0.972f, 1.113f, 0.6f, 1.0f, 0.92f, 8.0f, 45.0f, -8.0f, 100.0f, 20.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m054", "054 Large Tiled Room", 0, 0, 1.01f, 1.073f, 0.6f, 1.0f, 0.92f, 8.0f, 30.0f, -8.0f, 100.0f, 20.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m055", "055 Large Wooden Room", 0, 0, 1.113f, 1.138f, 0.6f, 1.0f, 0.92f, 8.0f, 57.0f, -8.0f, 100.0f, 20.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m056", "056 Medium Room", 0, 0, 0.729f, 0.85f, 0.6f, 1.0f, 0.68f, 8.0f, 45.0f, -8.0f, 100.0f, 20.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m057", "057 Recording Studio A", 0, 0, 0.931f, 0.954f, 0.6f, 1.0f, 0.64f, 8.0f, 50.0f, -8.0f, 100.0f, 20.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m058", "058 Recording Studio C", 0, 0, 0.888f, 1.051f, 0.6f, 1.0f, 0.64f, 8.0f, 50.0f, -8.0f, 100.0f, 20.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m059", "059 Small Room", 0, 0, 0.568f, 0.645f, 0.6f, 1.0f, 0.52f, 8.0f, 45.0f, -8.0f, 100.0f, 20.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m060", "060 Studio", 0, 0, 0.846f, 0.995f, 0.6f, 1.0f, 0.64f, 8.0f, 50.0f, -8.0f, 100.0f, 20.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m061", "061 Andromeda", 8, 1, 1.982f, 1.959f, 0.75f, 0.8f, 3.01f, 40.0f, 36.0f, -20.0f, 150.0f, 30.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m062", "062 Aquarius", 8, 1, 1.891f, 1.741f, 0.75f, 0.8f, 3.71f, 40.0f, 39.0f, -20.0f, 150.0f, 30.0f, 6000.0f, 0.0f, 0.0f},
    {"reverb.m063", "063 Capricorn", 8, 1, 1.964f, 1.713f, 0.75f, 0.8f, 6.44f, 40.0f, 43.0f, -20.0f, 150.0f, 30.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m064", "064 Centaurus", 8, 1, 1.977f, 1.714f, 0.75f, 0.8f, 6.29f, 40.0f, 49.0f, -20.0f, 150.0f, 30.0f, 6000.0f, 0.0f, 0.0f},
    {"reverb.m065", "065 Gemini", 8, 1, 2.122f, 1.967f, 0.75f, 0.8f, 6.83f, 40.0f, 47.0f, -20.0f, 150.0f, 30.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m066", "066 Pegasus", 8, 1, 2.13f, 1.961f, 0.75f, 0.8f, 3.93f, 40.0f, 28.0f, -20.0f, 150.0f, 30.0f, 6000.0f, 0.0f, 0.0f},
    {"reverb.m067", "067 Pleiades", 8, 1, 1.986f, 1.77f, 0.75f, 0.8f, 6.41f, 40.0f, 19.0f, -20.0f, 150.0f, 30.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m068", "068 Sagittarius", 8, 1, 1.937f, 1.838f, 0.75f, 0.8f, 2.91f, 40.0f, 40.0f, -20.0f, 150.0f, 30.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m069", "069 Ursa Major", 8, 1, 2.124f, 1.835f, 0.75f, 0.8f, 5.4f, 40.0f, 44.0f, -20.0f, 150.0f, 30.0f, 0.0f, 0.0f, 0.0f},
    {"reverb.m070", "070 British Spring", 5, 3, 0.442f, 0.531f, 0.6f, 1.0f, 2.0f, 4.0f, 57.0f, -20.0f, 150.0f, 25.0f, 4500.0f, 0.0f, 0.0f},
    {"reverb.m071", "071 Dlx Spring", 5, 3, 0.431f, 0.459f, 0.6f, 1.0f, 2.0f, 4.0f, 45.0f, -20.0f, 150.0f, 25.0f, 4500.0f, 0.0f, 0.0f},
    {"reverb.m072", "072 Large Spring", 5, 3, 0.488f, 0.618f, 0.6f, 1.0f, 2.3f, 4.0f, 45.0f, -20.0f, 150.0f, 25.0f, 4500.0f, 0.0f, 0.0f},
    {"reverb.m073", "073 Lush Spring", 5, 3, 0.43f, 0.458f, 0.75f, 1.0f, 2.6f, 4.0f, 45.0f, -20.0f, 150.0f, 25.0f, 4500.0f, 0.0f, 0.0f},
    {"reverb.m074", "074 Medium Spring", 5, 3, 0.408f, 0.405f, 0.6f, 1.0f, 1.7f, 4.0f, 45.0f, -20.0f, 150.0f, 25.0f, 4500.0f, 0.0f, 0.0f},
    {"reverb.m075", "075 Small Spring", 5, 3, 0.312f, 0.329f, 0.6f, 1.0f, 1.3f, 4.0f, 45.0f, -20.0f, 150.0f, 25.0f, 4500.0f, 0.0f, 0.0f},
    {"reverb.m076", "076 Studio Spring", 5, 3, 0.482f, 0.475f, 0.6f, 1.0f, 1.6f, 4.0f, 50.0f, -20.0f, 150.0f, 25.0f, 4500.0f, 0.0f, 0.0f},
    {"reverb.m077", "077 Tube Spring", 5, 3, 0.415f, 0.493f, 0.6f, 1.0f, 2.0f, 4.0f, 57.0f, -20.0f, 150.0f, 25.0f, 4500.0f, 0.0f, 0.0f},
    {"reverb.m078", "078 Vbr King", 5, 3, 0.468f, 0.475f, 0.6f, 1.0f, 2.4f, 4.0f, 45.0f, -20.0f, 150.0f, 25.0f, 5000.0f, 0.0f, 0.0f},
    {"reverb.m079", "079 Vbr King Custom", 5, 3, 0.458f, 0.508f, 0.6f, 1.0f, 2.4f, 4.0f, 45.0f, -20.0f, 150.0f, 25.0f, 5000.0f, 0.0f, 0.0f},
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
constexpr std::array<DelayModel, 28> delayTable{{
    {"delay.m001", "001 Digital Mono", 0, 375.0f, 30.0f, 12000.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m002", "002 Digital Stereo", 3, 375.0f, 30.0f, 12000.0f, 20.0f, 1.25f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m003", "003 Analog Mono", 1, 375.0f, 30.0f, 2500.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 0.0f, 2.0f, 0.0f, 0.3f, 0.15f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m004", "004 Analog Stereo", 1, 375.0f, 30.0f, 2600.0f, 20.0f, 1.2f, false, 0.0f, 0.0f, 0.0f, 2.0f, 0.0f, 0.3f, 0.15f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m005", "005 Mono BBD", 1, 375.0f, 30.0f, 3000.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 80.0f, 1.5f, 0.0f, 0.5f, 0.2f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m006", "006 Stereo BBD", 1, 375.0f, 30.0f, 3100.0f, 20.0f, 1.18f, false, 0.0f, 0.0f, 80.0f, 1.5f, 0.0f, 0.5f, 0.2f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m007", "007 Mono Tape", 2, 375.0f, 30.0f, 4500.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 120.0f, 2.5f, 0.0f, 0.8f, 0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m008", "008 Stereo Tape", 2, 375.0f, 30.0f, 4600.0f, 20.0f, 1.15f, false, 0.0f, 0.0f, 120.0f, 2.5f, 0.0f, 0.8f, 0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m009", "009 Lo-Fi Tape", 2, 375.0f, 30.0f, 2500.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 300.0f, 4.0f, 8.0f, 1.2f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m010", "010 Worn Tape", 2, 375.0f, 30.0f, 3000.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 150.0f, 3.0f, 0.0f, 0.6f, 1.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m011", "011 Dual Head Tape", 2, 375.0f, 30.0f, 4000.0f, 20.0f, 1.0f, false, 0.5f, 0.7f, 120.0f, 2.5f, 0.0f, 0.8f, 0.4f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m012", "012 Ping-Pong", 3, 375.0f, 40.0f, 12000.0f, 20.0f, 1.0f, true, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m013", "013 Pan Delay", 3, 375.0f, 30.0f, 12000.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.5f, 1.0f, 180.0f, 0.0f},
    {"delay.m014", "014 Wandering Delays", 3, 375.0f, 30.0f, 12000.0f, 20.0f, 1.0f, true, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.2f, 3.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m015", "015 Surround Delay", 3, 375.0f, 30.0f, 12000.0f, 20.0f, 1.5f, true, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.3f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m016", "016 Dual Delay", 3, 375.0f, 30.0f, 12000.0f, 20.0f, 0.75f, false, 1.5f, 0.8f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m018", "018 Sweep Delay", 6, 375.0f, 30.0f, 8000.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.3f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m019", "019 Ducking Delay", 6, 375.0f, 35.0f, 12000.0f, 30.0f, 1.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.8f},
    {"delay.m020", "020 Vintage Digital", 0, 375.0f, 30.0f, 7000.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 100.0f, 0.0f, 10.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m021", "021 2290 Mod Echo", 4, 375.0f, 30.0f, 9000.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.5f, 0.3f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m022", "022 Ambient Stereo", 5, 375.0f, 45.0f, 12000.0f, 30.0f, 1.3f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.6f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m023", "023 Diffused Delay", 5, 375.0f, 40.0f, 12000.0f, 25.0f, 1.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.7f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m024", "024 Zephyr", 5, 375.0f, 45.0f, 12000.0f, 30.0f, 1.0f, true, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.3f, 1.0f, 0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m025", "025 Mmry Mn Dlx", 4, 375.0f, 30.0f, 2500.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 0.0f, 2.0f, 0.0f, 3.0f, 0.4f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m026", "026 Mmry Mn Stereo", 4, 375.0f, 30.0f, 2500.0f, 20.0f, 1.2f, false, 0.0f, 0.0f, 0.0f, 2.0f, 0.0f, 3.0f, 0.4f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m027", "027 Crbn Analog Echo", 1, 375.0f, 30.0f, 2000.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 0.0f, 2.5f, 0.0f, 0.4f, 0.2f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m028", "028 DM-2 Analog", 1, 375.0f, 30.0f, 2800.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 60.0f, 2.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
    {"delay.m029", "029 Stereo Trem Delay", 6, 375.0f, 30.0f, 12000.0f, 20.0f, 1.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 4.0f, 0.8f, 0.0f, 0.0f},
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
constexpr std::array<ModulationModel, 27> chorusTable{{
    {"modulation.chorus.m001", "001 Digital Mono", 0, 0, 0, 1.0f, 0.8f, 30.0f, 0.0f, 40.0f, 7.0f, 0.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m002", "002 Digital Stereo", 0, 0, 0, 2.0f, 0.8f, 30.0f, 90.0f, 40.0f, 7.0f, 0.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m003", "003 Warm Stereo", 0, 0, 0, 2.0f, 0.6f, 35.0f, 90.0f, 35.0f, 7.0f, 0.0f, 5000.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m004", "004 80's Style", 0, 0, 0, 2.0f, 1.2f, 40.0f, 180.0f, 35.0f, 7.0f, 0.0f, 9000.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m005", "005 Triangle Chorus", 0, 0, 1, 2.0f, 0.6f, 30.0f, 90.0f, 35.0f, 7.0f, 0.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m006", "006 8-Voice Stereo", 2, 0, 0, 8.0f, 0.4f, 20.0f, 90.0f, 35.0f, 7.0f, 0.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m007", "007 Analog Mono", 1, 0, 1, 1.0f, 0.6f, 25.0f, 0.0f, 35.0f, 7.0f, 0.0f, 4000.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m008", "008 Analog Stereo", 1, 0, 1, 2.0f, 0.6f, 25.0f, 90.0f, 35.0f, 7.0f, 0.0f, 4000.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m009", "009 4-Voice Analog", 2, 0, 1, 4.0f, 0.6f, 22.0f, 90.0f, 35.0f, 7.0f, 0.0f, 4000.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m010", "010 8-Voice Analog", 2, 0, 1, 8.0f, 0.6f, 18.0f, 90.0f, 35.0f, 7.0f, 0.0f, 4000.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m011", "011 Dual Chorus", 2, 0, 0, 2.0f, 0.5f, 30.0f, 180.0f, 35.0f, 7.0f, 0.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m012", "012 Tape Chorus", 3, 0, 3, 2.0f, 0.3f, 20.0f, 90.0f, 35.0f, 7.0f, 0.0f, 6000.0f, 0.0f, 1.0f, false},
    {"modulation.chorus.m013", "013 Tape Flanger", 3, 1, 0, 1.0f, 0.15f, 60.0f, 90.0f, 50.0f, 2.0f, 40.0f, 6000.0f, 0.0f, 1.0f, false},
    {"modulation.chorus.m014", "014 Vibrato", 3, 2, 0, 1.0f, 5.0f, 35.0f, 0.0f, 100.0f, 7.0f, 0.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m015", "015 CE-1 Ensemble", 4, 0, 0, 2.0f, 0.7f, 40.0f, 90.0f, 35.0f, 7.0f, 0.0f, 4500.0f, 0.0f, 0.5f, false},
    {"modulation.chorus.m016", "016 CE-1 Vibrato", 4, 2, 0, 1.0f, 5.5f, 40.0f, 0.0f, 100.0f, 7.0f, 0.0f, 4500.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m017", "017 CE-2 Chorus", 5, 0, 0, 1.0f, 0.9f, 45.0f, 0.0f, 50.0f, 7.0f, 0.0f, 4000.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m018", "018 CE-2 Bass", 5, 0, 0, 1.0f, 0.7f, 40.0f, 0.0f, 50.0f, 7.0f, 0.0f, 4000.0f, 200.0f, 0.0f, false},
    {"modulation.chorus.m019", "019 CH-1 Super", 5, 0, 0, 2.0f, 1.0f, 40.0f, 90.0f, 45.0f, 7.0f, 0.0f, 7000.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m020", "020 M234 Analog", 5, 0, 1, 1.0f, 0.8f, 50.0f, 0.0f, 50.0f, 7.0f, 0.0f, 3500.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m021", "021 M134 Stereo", 5, 0, 1, 2.0f, 0.6f, 45.0f, 180.0f, 50.0f, 7.0f, 0.0f, 3800.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m022", "022 Sml Cln Chorus", 5, 0, 1, 1.0f, 1.1f, 60.0f, 0.0f, 50.0f, 7.0f, 0.0f, 3500.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m023", "023 X-100 Chorus", 5, 0, 0, 2.0f, 0.9f, 35.0f, 180.0f, 45.0f, 7.0f, 0.0f, 6500.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m024", "024 Dmnsn D I", 4, 0, 0, 2.0f, 0.25f, 12.0f, 180.0f, 50.0f, 7.0f, 0.0f, 8000.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m025", "025 Dmnsn D II", 4, 0, 0, 2.0f, 0.5f, 16.0f, 180.0f, 50.0f, 7.0f, 0.0f, 8000.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m026", "026 Dmnsn D III", 4, 0, 0, 2.0f, 0.5f, 22.0f, 180.0f, 50.0f, 7.0f, 0.0f, 8000.0f, 0.0f, 0.0f, false},
    {"modulation.chorus.m027", "027 Sngbrd Tri Chorus", 4, 0, 0, 3.0f, 0.7f, 30.0f, 120.0f, 45.0f, 7.0f, 0.0f, 9000.0f, 0.0f, 0.0f, false},
}};
constexpr std::array<ModulationModel, 32> flangerTable{{
    {"modulation.flanger.m001", "001 Analog Mono", 0, 1, 1, 1.0f, 0.2f, 40.0f, 0.0f, 50.0f, 3.0f, 25.0f, 5000.0f, 0.0f, 0.5f, false},
    {"modulation.flanger.m002", "002 Analog Stereo", 1, 1, 1, 1.0f, 0.2f, 40.0f, 90.0f, 50.0f, 3.0f, 25.0f, 5000.0f, 0.0f, 0.5f, false},
    {"modulation.flanger.m003", "003 BF-2 Flange", 4, 1, 1, 1.0f, 0.3f, 60.0f, 0.0f, 50.0f, 2.5f, 55.0f, 5000.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m004", "004 Binary Flange", 5, 1, 2, 1.0f, 1.0f, 70.0f, 0.0f, 50.0f, 3.0f, 40.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m005", "005 Cancel Flange", 3, 1, 1, 1.0f, 0.2f, 50.0f, 0.0f, 50.0f, 2.0f, -60.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m006", "006 Tuscany Flange", 4, 1, 1, 1.0f, 0.12f, 80.0f, 0.0f, 50.0f, 1.5f, 60.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m007", "007 Barracuda Flange", 4, 1, 0, 1.0f, 6.0f, 25.0f, 0.0f, 50.0f, 1.2f, 45.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m008", "008 Ayda Sweep", 4, 1, 1, 1.0f, 0.15f, 90.0f, 0.0f, 50.0f, 1.5f, 80.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m009", "009 Mstrs Dlx Sweep", 4, 1, 1, 1.0f, 0.1f, 70.0f, 0.0f, 50.0f, 2.0f, 50.0f, 4500.0f, 0.0f, 0.5f, false},
    {"modulation.flanger.m010", "010 Digital Mono", 0, 1, 1, 1.0f, 0.2f, 40.0f, 0.0f, 50.0f, 3.0f, 25.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m011", "011 Digital Stereo", 1, 1, 1, 1.0f, 0.2f, 40.0f, 90.0f, 50.0f, 3.0f, 25.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m012", "012 Mstrs Elctrc Sweep", 4, 1, 1, 1.0f, 0.08f, 75.0f, 0.0f, 50.0f, 2.0f, 55.0f, 4000.0f, 0.0f, 0.5f, false},
    {"modulation.flanger.m013", "013 Phas Flanger", 0, 1, 1, 1.0f, 0.25f, 55.0f, 0.0f, 50.0f, 2.5f, 50.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m014", "014 Harmonoflange", 5, 1, 1, 1.0f, 0.1f, 30.0f, 0.0f, 50.0f, 4.0f, 85.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m015", "015 Hemispheres Sweep", 4, 1, 1, 1.0f, 0.18f, 70.0f, 0.0f, 50.0f, 1.8f, 65.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m016", "016 Lofty Flange", 5, 1, 1, 1.0f, 0.05f, 90.0f, 0.0f, 50.0f, 5.0f, 50.0f, 7000.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m017", "017 Manual Thru-Zero", 2, 1, 1, 1.0f, 0.05f, 95.0f, 0.0f, 50.0f, 2.0f, 0.0f, 0.0f, 0.0f, 0.0f, true},
    {"modulation.flanger.m018", "018 Melodic Flange", 5, 1, 1, 1.0f, 0.15f, 35.0f, 0.0f, 50.0f, 6.0f, 75.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m019", "019 M117 Sweep", 4, 1, 1, 1.0f, 0.2f, 65.0f, 0.0f, 50.0f, 2.0f, 60.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m020", "020 Pop Flanger", 0, 1, 1, 1.0f, 0.5f, 45.0f, 0.0f, 50.0f, 3.0f, 35.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m021", "021 Scion Stereo Flange", 1, 1, 1, 1.0f, 0.3f, 55.0f, 180.0f, 50.0f, 3.0f, 45.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m022", "022 Radio Spirit Sweep", 4, 1, 1, 1.0f, 0.25f, 70.0f, 0.0f, 50.0f, 1.6f, 60.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m023", "023 Trooper Sweep", 4, 1, 1, 1.0f, 0.1f, 85.0f, 0.0f, 50.0f, 1.4f, 70.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m024", "024 Step Flanger", 5, 1, 2, 1.0f, 0.5f, 60.0f, 0.0f, 50.0f, 3.0f, 50.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m025", "025 Stereo Jet", 1, 1, 1, 1.0f, 0.15f, 80.0f, 180.0f, 50.0f, 1.5f, 70.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m026", "026 Thru-Zero", 2, 1, 1, 1.0f, 0.15f, 90.0f, 0.0f, 50.0f, 2.0f, 20.0f, 0.0f, 0.0f, 0.0f, true},
    {"modulation.flanger.m027", "027 Trippy Flanger", 5, 1, 3, 1.0f, 0.8f, 70.0f, 0.0f, 50.0f, 3.0f, 50.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m028", "028 Tubular", 5, 1, 1, 1.0f, 0.2f, 30.0f, 0.0f, 50.0f, 5.0f, -80.0f, 0.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m029", "029 Vowel Flanger", 5, 1, 1, 1.0f, 0.4f, 50.0f, 0.0f, 50.0f, 1.0f, 70.0f, 3000.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m030", "030 Zero Flanger", 2, 1, 1, 1.0f, 0.1f, 80.0f, 0.0f, 50.0f, 2.0f, -30.0f, 0.0f, 0.0f, 0.0f, true},
    {"modulation.flanger.m031", "031 80's Rack Flanger", 0, 1, 1, 1.0f, 0.3f, 50.0f, 0.0f, 50.0f, 3.0f, 55.0f, 9000.0f, 0.0f, 0.0f, false},
    {"modulation.flanger.m032", "032 Manual Cancel Flanger", 3, 1, 1, 1.0f, 0.05f, 60.0f, 0.0f, 50.0f, 2.0f, -75.0f, 0.0f, 0.0f, 0.0f, false},
}};
// Fields: typeId, title, group, waveform, stages, rate Hz, centre Hz, depth %, feedback %, mix %, spread deg,
// tone Hz, staggered.
constexpr std::array<PhaserModel, 19> phaserTable{{
    {"modulation.phaser.m001", "001 Digital Mono", 0, 0, 1.0f, 0.4f, 800.0f, 60.0f, 20.0f, 50.0f, 0.0f, 0.0f, false},
    {"modulation.phaser.m002", "002 Digital Stereo", 2, 0, 1.0f, 0.4f, 800.0f, 60.0f, 20.0f, 50.0f, 90.0f, 0.0f, false},
    {"modulation.phaser.m003", "003 Script Phs 45", 0, 0, 0.0f, 0.5f, 600.0f, 70.0f, 0.0f, 50.0f, 0.0f, 0.0f, false},
    {"modulation.phaser.m004", "004 Script Phs 90", 0, 0, 1.0f, 0.5f, 650.0f, 70.0f, 0.0f, 50.0f, 0.0f, 0.0f, false},
    {"modulation.phaser.m005", "005 Block Phs 90", 0, 0, 1.0f, 0.5f, 700.0f, 70.0f, 25.0f, 50.0f, 0.0f, 0.0f, false},
    {"modulation.phaser.m006", "006 Uni Pulse Classic", 1, 2, 1.0f, 3.0f, 500.0f, 55.0f, 0.0f, 50.0f, 0.0f, 6000.0f, true},
    {"modulation.phaser.m007", "007 Stereo 8-Stage", 2, 0, 3.0f, 0.4f, 800.0f, 60.0f, 30.0f, 50.0f, 180.0f, 0.0f, false},
    {"modulation.phaser.m008", "008 Barber Pole", 3, 3, 3.0f, 0.2f, 800.0f, 80.0f, 40.0f, 50.0f, 0.0f, 0.0f, false},
    {"modulation.phaser.m009", "009 Stripe Phs 90", 0, 0, 1.0f, 0.45f, 700.0f, 75.0f, 35.0f, 50.0f, 0.0f, 0.0f, false},
    {"modulation.phaser.m010", "010 Naughty Rock", 3, 0, 2.0f, 0.3f, 900.0f, 80.0f, 60.0f, 50.0f, 0.0f, 0.0f, false},
    {"modulation.phaser.m011", "011 Uni Pulse Custom", 1, 2, 1.0f, 2.5f, 550.0f, 65.0f, 10.0f, 50.0f, 0.0f, 7000.0f, true},
    {"modulation.phaser.m012", "012 Treadle Phaser", 3, 0, 2.0f, 0.1f, 700.0f, 90.0f, 50.0f, 50.0f, 0.0f, 0.0f, false},
    {"modulation.phaser.m013", "013 Virtuoso Phaser", 3, 0, 4.0f, 0.6f, 800.0f, 70.0f, 55.0f, 50.0f, 0.0f, 0.0f, false},
    {"modulation.phaser.m014", "014 Borg Phaser", 3, 0, 4.0f, 0.25f, 1200.0f, 85.0f, -75.0f, 50.0f, 0.0f, 0.0f, false},
    {"modulation.phaser.m015", "015 Ultra-Super-Mega Phaser", 3, 0, 4.0f, 0.15f, 800.0f, 95.0f, 80.0f, 50.0f, 0.0f, 0.0f, false},
    {"modulation.phaser.m016", "016 Mutated Twin-Phaser", 2, 0, 2.0f, 0.35f, 800.0f, 75.0f, -50.0f, 50.0f, 180.0f, 0.0f, false},
    {"modulation.phaser.m017", "017 Uni Pulse Modern", 1, 2, 1.0f, 3.5f, 600.0f, 60.0f, 15.0f, 50.0f, 0.0f, 0.0f, true},
    {"modulation.phaser.m018", "018 Uni Pulse Hoodoo", 1, 2, 1.0f, 2.8f, 480.0f, 70.0f, 5.0f, 50.0f, 0.0f, 5000.0f, true},
    {"modulation.phaser.m019", "019 Uni Pulse RT", 1, 1, 1.0f, 3.2f, 520.0f, 60.0f, 0.0f, 50.0f, 0.0f, 6500.0f, true},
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
constexpr std::array<PresetValue, 3> preset0{{{"heel", 400.0f}, {"toe", 2000.0f}, {"q", 4.0f}}};
constexpr std::array<PresetValue, 3> preset1{{{"heel", 400.0f}, {"toe", 1700.0f}, {"q", 6.0f}}};
constexpr std::array<PresetValue, 3> preset2{{{"heel", 350.0f}, {"toe", 2200.0f}, {"q", 5.0f}}};
constexpr std::array<PresetValue, 3> preset3{{{"heel", 420.0f}, {"toe", 1900.0f}, {"q", 5.5f}}};
constexpr std::array<PresetValue, 3> preset4{{{"heel", 300.0f}, {"toe", 2500.0f}, {"q", 3.0f}}};
constexpr std::array<PresetValue, 3> preset5{{{"heel", 380.0f}, {"toe", 2000.0f}, {"q", 7.0f}}};
constexpr std::array<PresetValue, 3> preset6{{{"heel", 500.0f}, {"toe", 2600.0f}, {"q", 3.0f}}};
constexpr std::array<PresetValue, 3> preset7{{{"heel", 470.0f}, {"toe", 1800.0f}, {"q", 3.5f}}};
constexpr std::array<PresetValue, 3> preset8{{{"heel", 250.0f}, {"toe", 3000.0f}, {"q", 8.0f}}};
constexpr std::array<PresetValue, 5> preset9{{{"threshold", -20.0f}, {"ratio", 4.0f}, {"attack", 10.0f}, {"release", 120.0f}, {"makeup", 4.0f}}};
constexpr std::array<PresetValue, 5> preset10{{{"threshold", -18.0f}, {"ratio", 3.0f}, {"attack", 20.0f}, {"release", 200.0f}, {"makeup", 3.0f}}};
constexpr std::array<PresetValue, 5> preset11{{{"threshold", -30.0f}, {"ratio", 10.0f}, {"attack", 5.0f}, {"release", 300.0f}, {"makeup", 10.0f}}};
constexpr std::array<PresetValue, 5> preset12{{{"threshold", -28.0f}, {"ratio", 8.0f}, {"attack", 8.0f}, {"release", 400.0f}, {"makeup", 9.0f}}};
constexpr std::array<PresetValue, 5> preset13{{{"threshold", -32.0f}, {"ratio", 12.0f}, {"attack", 15.0f}, {"release", 500.0f}, {"makeup", 12.0f}}};
constexpr std::array<PresetValue, 5> preset14{{{"threshold", -14.0f}, {"ratio", 2.0f}, {"attack", 30.0f}, {"release", 300.0f}, {"makeup", 2.0f}}};
constexpr std::array<PresetValue, 5> preset15{{{"threshold", -22.0f}, {"ratio", 4.0f}, {"attack", 15.0f}, {"release", 250.0f}, {"makeup", 5.0f}}};
constexpr std::array<PresetValue, 5> preset16{{{"threshold", -26.0f}, {"ratio", 3.0f}, {"attack", 2.0f}, {"release", 80.0f}, {"makeup", 6.0f}}};
constexpr std::array<PresetValue, 5> preset17{{{"threshold", -35.0f}, {"ratio", 20.0f}, {"attack", 3.0f}, {"release", 600.0f}, {"makeup", 14.0f}}};
constexpr std::array<PresetValue, 5> preset18{{{"threshold", -32.0f}, {"ratio", 15.0f}, {"attack", 4.0f}, {"release", 450.0f}, {"makeup", 12.0f}}};
constexpr std::array<PresetValue, 5> preset19{{{"threshold", -30.0f}, {"ratio", 6.0f}, {"attack", 6.0f}, {"release", 400.0f}, {"makeup", 10.0f}}};
constexpr std::array<PresetValue, 5> preset20{{{"threshold", -24.0f}, {"ratio", 4.0f}, {"attack", 8.0f}, {"release", 300.0f}, {"makeup", 6.0f}}};
constexpr std::array<PresetValue, 5> preset21{{{"threshold", -24.0f}, {"ratio", 5.0f}, {"attack", 5.0f}, {"release", 150.0f}, {"makeup", 5.0f}}};
constexpr std::array<PresetValue, 5> preset22{{{"threshold", -20.0f}, {"ratio", 8.0f}, {"attack", 0.5f}, {"release", 60.0f}, {"makeup", 6.0f}}};
constexpr std::array<PresetValue, 5> preset23{{{"threshold", -28.0f}, {"ratio", 6.0f}, {"attack", 6.0f}, {"release", 350.0f}, {"makeup", 8.0f}}};
constexpr std::array<PresetValue, 5> preset24{{{"threshold", -20.0f}, {"ratio", 4.0f}, {"attack", 10.0f}, {"release", 800.0f}, {"makeup", 4.0f}}};
constexpr std::array<PresetValue, 5> preset25{{{"threshold", -18.0f}, {"ratio", 3.0f}, {"attack", 25.0f}, {"release", 900.0f}, {"makeup", 4.0f}}};
constexpr std::array<PresetValue, 5> preset26{{{"threshold", -34.0f}, {"ratio", 10.0f}, {"attack", 4.0f}, {"release", 500.0f}, {"makeup", 10.0f}}};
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
constexpr std::array<PresetValue, 22> preset47{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 248.4f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 322.1f}, {"t2_level", -12.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 666.7f}, {"t3_level", -6.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 833.3f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset48{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 235.2f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 397.9f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 18.0f}, {"t3_on", 1.0f}, {"t3_time", 582.2f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 810.8f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset49{{{"sync", 0.0f}, {"mix", 20.0f}, {"t1_on", 1.0f}, {"t1_time", 435.0f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 666.5f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 920.1f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 1041.4f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset50{{{"sync", 0.0f}, {"mix", 20.0f}, {"t1_on", 1.0f}, {"t1_time", 162.3f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 231.6f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 381.1f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 385.7f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset51{{{"sync", 0.0f}, {"mix", 30.0f}, {"t1_on", 1.0f}, {"t1_time", 292.6f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 30.0f}, {"t2_on", 1.0f}, {"t2_time", 607.6f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 855.7f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 1360.9f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset52{{{"sync", 0.0f}, {"mix", 30.0f}, {"t1_on", 1.0f}, {"t1_time", 160.7f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 30.0f}, {"t2_on", 1.0f}, {"t2_time", 229.5f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 365.2f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 513.3f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset53{{{"sync", 0.0f}, {"mix", 40.0f}, {"t1_on", 1.0f}, {"t1_time", 384.8f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 40.0f}, {"t2_on", 1.0f}, {"t2_time", 669.3f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 958.4f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 1253.5f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset54{{{"sync", 0.0f}, {"mix", 40.0f}, {"t1_on", 1.0f}, {"t1_time", 113.2f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 40.0f}, {"t2_on", 1.0f}, {"t2_time", 244.9f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 307.1f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 526.0f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset55{{{"sync", 0.0f}, {"mix", 35.0f}, {"t1_on", 1.0f}, {"t1_time", 48.9f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 50.0f}, {"t2_on", 1.0f}, {"t2_time", 74.6f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 50.0f}, {"t3_on", 1.0f}, {"t3_time", 108.8f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 50.0f}, {"t4_on", 1.0f}, {"t4_time", 160.2f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 50.0f}}};
constexpr std::array<PresetValue, 22> preset56{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 285.3f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 35.0f}, {"t2_on", 1.0f}, {"t2_time", 311.4f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 650.0f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 862.5f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset57{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 284.2f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 35.0f}, {"t2_on", 1.0f}, {"t2_time", 391.4f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 527.9f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 900.4f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset58{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 279.4f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 424.9f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 16.0f}, {"t3_on", 1.0f}, {"t3_time", 591.6f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 783.2f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset59{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 292.1f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 414.6f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 17.0f}, {"t3_on", 1.0f}, {"t3_time", 647.4f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 789.0f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset60{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 265.1f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 367.9f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 34.0f}, {"t3_on", 1.0f}, {"t3_time", 505.4f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 858.3f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset61{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 195.9f}, {"t1_level", -6.0f}, {"t1_pan", -100.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 341.3f}, {"t2_level", -8.0f}, {"t2_pan", -33.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 459.1f}, {"t3_level", -10.0f}, {"t3_pan", 33.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 798.5f}, {"t4_level", -12.0f}, {"t4_pan", 100.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset62{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 3.4f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 70.0f}, {"t2_on", 1.0f}, {"t2_time", 5.6f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 7.8f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 12.3f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset63{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 157.5f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 35.0f}, {"t2_on", 1.0f}, {"t2_time", 450.4f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 556.9f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 732.6f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset64{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 292.4f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 395.7f}, {"t2_level", -12.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 453.4f}, {"t3_level", -6.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 902.5f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset65{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 267.6f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 315.1f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 27.0f}, {"t3_on", 1.0f}, {"t3_time", 516.7f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 810.0f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset66{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 168.7f}, {"t1_level", -6.0f}, {"t1_pan", -100.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 381.2f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 639.4f}, {"t3_level", -10.0f}, {"t3_pan", 100.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 877.8f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset67{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 223.6f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 375.0f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 37.0f}, {"t3_on", 1.0f}, {"t3_time", 459.8f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 693.1f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset68{{{"sync", 0.0f}, {"mix", 50.0f}, {"t1_on", 1.0f}, {"t1_time", 9.9f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 14.1f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 19.0f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 24.0f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset69{{{"sync", 0.0f}, {"mix", 35.0f}, {"t1_on", 1.0f}, {"t1_time", 46.8f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 50.0f}, {"t2_on", 1.0f}, {"t2_time", 71.4f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 50.0f}, {"t3_on", 1.0f}, {"t3_time", 104.2f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 50.0f}, {"t4_on", 1.0f}, {"t4_time", 153.4f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 50.0f}}};
constexpr std::array<PresetValue, 22> preset70{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 247.7f}, {"t1_level", -6.0f}, {"t1_pan", -100.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 462.0f}, {"t2_level", -8.0f}, {"t2_pan", -33.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 547.4f}, {"t3_level", -10.0f}, {"t3_pan", 33.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 702.6f}, {"t4_level", -12.0f}, {"t4_pan", 100.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset71{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 188.2f}, {"t1_level", -6.0f}, {"t1_pan", -100.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 420.3f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 574.8f}, {"t3_level", -10.0f}, {"t3_pan", 100.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 837.9f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset72{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 233.7f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 367.9f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 28.0f}, {"t3_on", 1.0f}, {"t3_time", 640.9f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 806.4f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset73{{{"sync", 0.0f}, {"mix", 50.0f}, {"t1_on", 1.0f}, {"t1_time", 13.3f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 18.9f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 25.5f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 32.2f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset74{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 272.5f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 311.6f}, {"t2_level", -12.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 596.2f}, {"t3_level", -6.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 661.6f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset75{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 173.1f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 430.2f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 16.0f}, {"t3_on", 1.0f}, {"t3_time", 535.7f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 773.1f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset76{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 289.8f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 35.0f}, {"t2_on", 1.0f}, {"t2_time", 460.0f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 602.6f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 840.5f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset77{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 212.9f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 422.9f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 15.0f}, {"t3_on", 1.0f}, {"t3_time", 597.8f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 657.8f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset78{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 195.5f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 396.4f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 34.0f}, {"t3_on", 1.0f}, {"t3_time", 693.5f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 849.2f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset79{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 176.9f}, {"t1_level", -6.0f}, {"t1_pan", -100.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 389.1f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 0.0f}, {"t3_on", 1.0f}, {"t3_time", 610.1f}, {"t3_level", -10.0f}, {"t3_pan", 100.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 844.3f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 22> preset80{{{"sync", 0.0f}, {"mix", 25.0f}, {"t1_on", 1.0f}, {"t1_time", 271.5f}, {"t1_level", -6.0f}, {"t1_pan", 0.0f}, {"t1_feedback", 0.0f}, {"t2_on", 1.0f}, {"t2_time", 329.0f}, {"t2_level", -8.0f}, {"t2_pan", 0.0f}, {"t2_feedback", 33.0f}, {"t3_on", 1.0f}, {"t3_time", 591.5f}, {"t3_level", -10.0f}, {"t3_pan", 0.0f}, {"t3_feedback", 0.0f}, {"t4_on", 1.0f}, {"t4_time", 673.4f}, {"t4_level", -12.0f}, {"t4_pan", 0.0f}, {"t4_feedback", 0.0f}}};
constexpr std::array<PresetValue, 9> preset81{{{"time", 400.0f}, {"ratio_2", 55.0f}, {"ratio_3", 97.0f}, {"ratio_4", 112.0f}, {"diffusion", 10.0f}, {"feedback", 40.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset82{{{"time", 251.0f}, {"ratio_2", 52.0f}, {"ratio_3", 87.0f}, {"ratio_4", 115.0f}, {"diffusion", 50.0f}, {"feedback", 40.0f}, {"pitch", 0.23f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset83{{{"time", 393.0f}, {"ratio_2", 51.0f}, {"ratio_3", 89.0f}, {"ratio_4", 129.0f}, {"diffusion", 35.0f}, {"feedback", 40.0f}, {"pitch", 7.0f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset84{{{"time", 122.0f}, {"ratio_2", 77.0f}, {"ratio_3", 87.0f}, {"ratio_4", 139.0f}, {"diffusion", 80.0f}, {"feedback", 60.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 9> preset85{{{"time", 104.0f}, {"ratio_2", 63.0f}, {"ratio_3", 97.0f}, {"ratio_4", 135.0f}, {"diffusion", 70.0f}, {"feedback", 70.0f}, {"pitch", 12.0f}, {"high_cut", 9000.0f}, {"mix", 35.0f}}};
constexpr std::array<PresetValue, 9> preset86{{{"time", 111.0f}, {"ratio_2", 57.0f}, {"ratio_3", 90.0f}, {"ratio_4", 106.0f}, {"diffusion", 80.0f}, {"feedback", 60.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 9> preset87{{{"time", 246.0f}, {"ratio_2", 57.0f}, {"ratio_3", 96.0f}, {"ratio_4", 126.0f}, {"diffusion", 35.0f}, {"feedback", 65.0f}, {"pitch", 7.0f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset88{{{"time", 436.0f}, {"ratio_2", 27.0f}, {"ratio_3", 96.0f}, {"ratio_4", 107.0f}, {"diffusion", 35.0f}, {"feedback", 55.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset89{{{"time", 434.0f}, {"ratio_2", 58.0f}, {"ratio_3", 92.0f}, {"ratio_4", 133.0f}, {"diffusion", 70.0f}, {"feedback", 70.0f}, {"pitch", 12.0f}, {"high_cut", 9000.0f}, {"mix", 35.0f}}};
constexpr std::array<PresetValue, 9> preset90{{{"time", 327.0f}, {"ratio_2", 27.0f}, {"ratio_3", 89.0f}, {"ratio_4", 131.0f}, {"diffusion", 35.0f}, {"feedback", 55.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset91{{{"time", 299.0f}, {"ratio_2", 76.0f}, {"ratio_3", 91.0f}, {"ratio_4", 107.0f}, {"diffusion", 50.0f}, {"feedback", 40.0f}, {"pitch", 0.09f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset92{{{"time", 497.0f}, {"ratio_2", 56.0f}, {"ratio_3", 97.0f}, {"ratio_4", 128.0f}, {"diffusion", 90.0f}, {"feedback", 40.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 40.0f}}};
constexpr std::array<PresetValue, 9> preset93{{{"time", 63.0f}, {"ratio_2", 50.0f}, {"ratio_3", 75.0f}, {"ratio_4", 100.0f}, {"diffusion", 10.0f}, {"feedback", 40.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset94{{{"time", 169.0f}, {"ratio_2", 80.0f}, {"ratio_3", 88.0f}, {"ratio_4", 108.0f}, {"diffusion", 50.0f}, {"feedback", 60.0f}, {"pitch", 0.29f}, {"high_cut", 8000.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 9> preset95{{{"time", 132.0f}, {"ratio_2", 72.0f}, {"ratio_3", 93.0f}, {"ratio_4", 128.0f}, {"diffusion", 50.0f}, {"feedback", 60.0f}, {"pitch", -0.11f}, {"high_cut", 8000.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 9> preset96{{{"time", 476.0f}, {"ratio_2", 50.0f}, {"ratio_3", 100.0f}, {"ratio_4", 150.0f}, {"diffusion", 0.0f}, {"feedback", 40.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset97{{{"time", 125.0f}, {"ratio_2", 50.0f}, {"ratio_3", 75.0f}, {"ratio_4", 100.0f}, {"diffusion", 90.0f}, {"feedback", 40.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 40.0f}}};
constexpr std::array<PresetValue, 9> preset98{{{"time", 177.0f}, {"ratio_2", 75.0f}, {"ratio_3", 85.0f}, {"ratio_4", 106.0f}, {"diffusion", 80.0f}, {"feedback", 60.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 9> preset99{{{"time", 241.0f}, {"ratio_2", 72.0f}, {"ratio_3", 88.0f}, {"ratio_4", 134.0f}, {"diffusion", 70.0f}, {"feedback", 70.0f}, {"pitch", 12.0f}, {"high_cut", 9000.0f}, {"mix", 35.0f}}};
constexpr std::array<PresetValue, 9> preset100{{{"time", 317.0f}, {"ratio_2", 67.0f}, {"ratio_3", 88.0f}, {"ratio_4", 109.0f}, {"diffusion", 70.0f}, {"feedback", 70.0f}, {"pitch", 12.0f}, {"high_cut", 9000.0f}, {"mix", 35.0f}}};
constexpr std::array<PresetValue, 9> preset101{{{"time", 90.0f}, {"ratio_2", 60.0f}, {"ratio_3", 99.0f}, {"ratio_4", 123.0f}, {"diffusion", 80.0f}, {"feedback", 60.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 9> preset102{{{"time", 435.0f}, {"ratio_2", 60.0f}, {"ratio_3", 89.0f}, {"ratio_4", 116.0f}, {"diffusion", 35.0f}, {"feedback", 40.0f}, {"pitch", 5.0f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset103{{{"time", 476.0f}, {"ratio_2", 62.0f}, {"ratio_3", 81.0f}, {"ratio_4", 131.0f}, {"diffusion", 35.0f}, {"feedback", 65.0f}, {"pitch", 12.0f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset104{{{"time", 481.0f}, {"ratio_2", 62.0f}, {"ratio_3", 81.0f}, {"ratio_4", 131.0f}, {"diffusion", 10.0f}, {"feedback", 40.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset105{{{"time", 331.0f}, {"ratio_2", 62.0f}, {"ratio_3", 81.0f}, {"ratio_4", 131.0f}, {"diffusion", 50.0f}, {"feedback", 40.0f}, {"pitch", 0.06f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset106{{{"time", 256.0f}, {"ratio_2", 62.0f}, {"ratio_3", 81.0f}, {"ratio_4", 131.0f}, {"diffusion", 70.0f}, {"feedback", 70.0f}, {"pitch", 12.0f}, {"high_cut", 9000.0f}, {"mix", 35.0f}}};
constexpr std::array<PresetValue, 9> preset107{{{"time", 478.0f}, {"ratio_2", 27.0f}, {"ratio_3", 100.0f}, {"ratio_4", 138.0f}, {"diffusion", 10.0f}, {"feedback", 55.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset108{{{"time", 203.0f}, {"ratio_2", 56.0f}, {"ratio_3", 90.0f}, {"ratio_4", 124.0f}, {"diffusion", 70.0f}, {"feedback", 70.0f}, {"pitch", 12.0f}, {"high_cut", 6000.0f}, {"mix", 35.0f}}};
constexpr std::array<PresetValue, 9> preset109{{{"time", 280.0f}, {"ratio_2", 68.0f}, {"ratio_3", 92.0f}, {"ratio_4", 135.0f}, {"diffusion", 70.0f}, {"feedback", 80.0f}, {"pitch", 12.0f}, {"high_cut", 9000.0f}, {"mix", 35.0f}}};
constexpr std::array<PresetValue, 9> preset110{{{"time", 238.0f}, {"ratio_2", 27.0f}, {"ratio_3", 98.0f}, {"ratio_4", 120.0f}, {"diffusion", 35.0f}, {"feedback", 55.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset111{{{"time", 422.0f}, {"ratio_2", 27.0f}, {"ratio_3", 98.0f}, {"ratio_4", 127.0f}, {"diffusion", 50.0f}, {"feedback", 55.0f}, {"pitch", 0.24f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset112{{{"time", 203.0f}, {"ratio_2", 69.0f}, {"ratio_3", 98.0f}, {"ratio_4", 128.0f}, {"diffusion", 90.0f}, {"feedback", 40.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 40.0f}}};
constexpr std::array<PresetValue, 9> preset113{{{"time", 120.0f}, {"ratio_2", 67.0f}, {"ratio_3", 91.0f}, {"ratio_4", 122.0f}, {"diffusion", 80.0f}, {"feedback", 60.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 9> preset114{{{"time", 153.0f}, {"ratio_2", 79.0f}, {"ratio_3", 96.0f}, {"ratio_4", 117.0f}, {"diffusion", 80.0f}, {"feedback", 60.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 9> preset115{{{"time", 146.0f}, {"ratio_2", 55.0f}, {"ratio_3", 99.0f}, {"ratio_4", 131.0f}, {"diffusion", 80.0f}, {"feedback", 60.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 9> preset116{{{"time", 374.0f}, {"ratio_2", 54.0f}, {"ratio_3", 91.0f}, {"ratio_4", 119.0f}, {"diffusion", 60.0f}, {"feedback", 55.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset117{{{"time", 442.0f}, {"ratio_2", 68.0f}, {"ratio_3", 98.0f}, {"ratio_4", 129.0f}, {"diffusion", 10.0f}, {"feedback", 40.0f}, {"pitch", 0.0f}, {"high_cut", 4000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset118{{{"time", 226.0f}, {"ratio_2", 60.0f}, {"ratio_3", 97.0f}, {"ratio_4", 139.0f}, {"diffusion", 60.0f}, {"feedback", 55.0f}, {"pitch", -12.0f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset119{{{"time", 475.0f}, {"ratio_2", 77.0f}, {"ratio_3", 88.0f}, {"ratio_4", 139.0f}, {"diffusion", 60.0f}, {"feedback", 55.0f}, {"pitch", 12.0f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset120{{{"time", 268.0f}, {"ratio_2", 68.0f}, {"ratio_3", 89.0f}, {"ratio_4", 116.0f}, {"diffusion", 60.0f}, {"feedback", 55.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset121{{{"time", 361.0f}, {"ratio_2", 27.0f}, {"ratio_3", 89.0f}, {"ratio_4", 112.0f}, {"diffusion", 10.0f}, {"feedback", 55.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 9> preset122{{{"time", 163.0f}, {"ratio_2", 69.0f}, {"ratio_3", 89.0f}, {"ratio_4", 127.0f}, {"diffusion", 80.0f}, {"feedback", 60.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 9> preset123{{{"time", 159.0f}, {"ratio_2", 63.0f}, {"ratio_3", 97.0f}, {"ratio_4", 126.0f}, {"diffusion", 80.0f}, {"feedback", 60.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 9> preset124{{{"time", 316.0f}, {"ratio_2", 61.0f}, {"ratio_3", 90.0f}, {"ratio_4", 122.0f}, {"diffusion", 70.0f}, {"feedback", 70.0f}, {"pitch", -12.0f}, {"high_cut", 9000.0f}, {"mix", 35.0f}}};
constexpr std::array<PresetValue, 9> preset125{{{"time", 161.0f}, {"ratio_2", 78.0f}, {"ratio_3", 99.0f}, {"ratio_4", 111.0f}, {"diffusion", 80.0f}, {"feedback", 60.0f}, {"pitch", 0.0f}, {"high_cut", 8000.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 6> preset126{{{"taps", 12.0f}, {"span", 700.0f}, {"spacing", 2.0f}, {"last", -6.0f}, {"width", 50.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 6> preset127{{{"taps", 12.0f}, {"span", 619.0f}, {"spacing", 2.0f}, {"last", -6.0f}, {"width", 80.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 6> preset128{{{"taps", 64.0f}, {"span", 665.0f}, {"spacing", 1.0f}, {"last", -40.0f}, {"width", 80.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 6> preset129{{{"taps", 30.0f}, {"span", 682.0f}, {"spacing", 0.0f}, {"last", -18.0f}, {"width", 50.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 6> preset130{{{"taps", 27.0f}, {"span", 367.0f}, {"spacing", 0.0f}, {"last", -18.0f}, {"width", 50.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 6> preset131{{{"taps", 17.0f}, {"span", 268.0f}, {"spacing", 0.0f}, {"last", -18.0f}, {"width", 100.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 6> preset132{{{"taps", 16.0f}, {"span", 409.0f}, {"spacing", 0.0f}, {"last", -18.0f}, {"width", 50.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 6> preset133{{{"taps", 64.0f}, {"span", 623.0f}, {"spacing", 1.0f}, {"last", -40.0f}, {"width", 80.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 6> preset134{{{"taps", 48.0f}, {"span", 250.0f}, {"spacing", 0.0f}, {"last", 0.0f}, {"width", 80.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 6> preset135{{{"taps", 25.0f}, {"span", 402.0f}, {"spacing", 2.0f}, {"last", 0.0f}, {"width", 50.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 6> preset136{{{"taps", 32.0f}, {"span", 60.0f}, {"spacing", 2.0f}, {"last", -18.0f}, {"width", 50.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 6> preset137{{{"taps", 64.0f}, {"span", 780.0f}, {"spacing", 1.0f}, {"last", -40.0f}, {"width", 80.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 6> preset138{{{"taps", 23.0f}, {"span", 205.0f}, {"spacing", 0.0f}, {"last", -18.0f}, {"width", 100.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 6> preset139{{{"taps", 64.0f}, {"span", 462.0f}, {"spacing", 1.0f}, {"last", -40.0f}, {"width", 100.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 6> preset140{{{"taps", 64.0f}, {"span", 517.0f}, {"spacing", 2.0f}, {"last", 0.0f}, {"width", 80.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 6> preset141{{{"taps", 64.0f}, {"span", 795.0f}, {"spacing", 1.0f}, {"last", -40.0f}, {"width", 80.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 6> preset142{{{"taps", 16.0f}, {"span", 543.0f}, {"spacing", 2.0f}, {"last", 0.0f}, {"width", 100.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 6> preset143{{{"taps", 8.0f}, {"span", 400.0f}, {"spacing", 0.0f}, {"last", -18.0f}, {"width", 100.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 6> preset144{{{"taps", 64.0f}, {"span", 436.0f}, {"spacing", 1.0f}, {"last", -40.0f}, {"width", 80.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 6> preset145{{{"taps", 64.0f}, {"span", 435.0f}, {"spacing", 1.0f}, {"last", -40.0f}, {"width", 80.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 6> preset146{{{"taps", 64.0f}, {"span", 822.0f}, {"spacing", 1.0f}, {"last", -40.0f}, {"width", 80.0f}, {"mix", 30.0f}}};
constexpr std::array<PresetValue, 6> preset147{{{"taps", 5.0f}, {"span", 1000.0f}, {"spacing", 0.0f}, {"last", -9.0f}, {"width", 50.0f}, {"mix", 25.0f}}};
constexpr std::array<PresetValue, 5> preset148{{{"mode", 1.0f}, {"semitones", 0.0f}, {"cents", 12.0f}, {"interval", 2.0f}, {"mix", 50.0f}}};
constexpr std::array<PresetValue, 5> preset149{{{"mode", 0.0f}, {"semitones", 7.0f}, {"cents", 0.0f}, {"interval", 2.0f}, {"mix", 50.0f}}};
constexpr std::array<PresetValue, 5> preset150{{{"mode", 2.0f}, {"semitones", 0.0f}, {"cents", 0.0f}, {"interval", 2.0f}, {"mix", 50.0f}}};
constexpr std::array<PresetValue, 5> preset151{{{"mode", 0.0f}, {"semitones", -12.0f}, {"cents", 0.0f}, {"interval", 2.0f}, {"mix", 50.0f}}};
constexpr std::array<PresetValue, 5> preset152{{{"mode", 0.0f}, {"semitones", 5.0f}, {"cents", 0.0f}, {"interval", 2.0f}, {"mix", 50.0f}}};
constexpr std::array<PresetValue, 5> preset153{{{"mode", 0.0f}, {"semitones", 2.0f}, {"cents", 0.0f}, {"interval", 2.0f}, {"mix", 100.0f}}};
constexpr std::array<PresetModel, 154> presetTable{{
    {"filter.wah.m001", "001 Phas Wah", "filter.wah", 0, preset0},
    {"filter.wah.m002", "002 Clyd Mccoi Wah", "filter.wah", 0, preset1},
    {"filter.wah.m003", "003 Cry Bby Classic", "filter.wah", 0, preset2},
    {"filter.wah.m004", "004 846 Handwired Wah", "filter.wah", 0, preset3},
    {"filter.wah.m005", "005 Kolor Sweep Wah", "filter.wah", 0, preset4},
    {"filter.wah.m006", "006 Shaft Sweep", "filter.wah", 0, preset5},
    {"filter.wah.m007", "007 Morlee Sweep", "filter.wah", 0, preset6},
    {"filter.wah.m008", "008 845 Classic Wah", "filter.wah", 0, preset7},
    {"filter.wah.m009", "009 Pra Pdl Wah", "filter.wah", 0, preset8},
    {"dynamics.compressor.m001", "001 Modern VCA Compressor", "dynamics.compressor", 0, preset9},
    {"dynamics.compressor.m002", "002 Classic VCA Compressor", "dynamics.compressor", 0, preset10},
    {"dynamics.compressor.m003", "003 VCA FF Sustainer", "dynamics.compressor", 1, preset11},
    {"dynamics.compressor.m004", "004 VCA FB Sustainer", "dynamics.compressor", 1, preset12},
    {"dynamics.compressor.m005", "005 Analog Sustainer", "dynamics.compressor", 1, preset13},
    {"dynamics.compressor.m006", "006 VCA Bus Compressor", "dynamics.compressor", 0, preset14},
    {"dynamics.compressor.m007", "007 Analog Compressor", "dynamics.compressor", 3, preset15},
    {"dynamics.compressor.m008", "008 Compander", "dynamics.compressor", 0, preset16},
    {"dynamics.compressor.m009", "009 Dyna Cmp Vintage", "dynamics.compressor", 2, preset17},
    {"dynamics.compressor.m010", "010 Dyna Cmp Modern", "dynamics.compressor", 2, preset18},
    {"dynamics.compressor.m011", "011 Dyna Cmp Soft Knee", "dynamics.compressor", 2, preset19},
    {"dynamics.compressor.m012", "012 Dyna Cmp Light", "dynamics.compressor", 2, preset20},
    {"dynamics.compressor.m013", "013 Dynamics Processor", "dynamics.compressor", 0, preset21},
    {"dynamics.compressor.m014", "014 FET 1176 Studio", "dynamics.compressor", 3, preset22},
    {"dynamics.compressor.m015", "015 JFET Pedal Compressor", "dynamics.compressor", 2, preset23},
    {"dynamics.compressor.m016", "016 Optical Compressor", "dynamics.compressor", 3, preset24},
    {"dynamics.compressor.m017", "017 436 Tube Comp", "dynamics.compressor", 3, preset25},
    {"dynamics.compressor.m018", "018 Rokman Rack Comp", "dynamics.compressor", 2, preset26},
    {"dynamics.compressor.m019", "019 Orng Sqz Comp", "dynamics.compressor", 2, preset27},
    {"modulation.tremolo.m001", "001 Tremolo", "modulation.tremolo", 0, preset28},
    {"modulation.tremolo.m002", "002 Bias Trem", "modulation.tremolo", 0, preset29},
    {"modulation.tremolo.m003", "003 Harmonic Trem", "modulation.tremolo", 1, preset30},
    {"modulation.tremolo.m004", "004 Panner", "modulation.tremolo", 2, preset31},
    {"modulation.tremolo.m005", "005 Optical Trem 1", "modulation.tremolo", 1, preset32},
    {"modulation.tremolo.m006", "006 Optical Trem 2", "modulation.tremolo", 1, preset33},
    {"modulation.tremolo.m007", "007 Neon Trem", "modulation.tremolo", 1, preset34},
    {"dynamics.gate.m001", "001 Classic Gate", "dynamics.gate", 0, preset35},
    {"dynamics.gate.m002", "002 Modern Gate", "dynamics.gate", 0, preset36},
    {"dynamics.gate.m003", "003 Classic Expander", "dynamics.gate", 1, preset37},
    {"dynamics.gate.m004", "004 Modern Expander", "dynamics.gate", 1, preset38},
    {"stereo.enhancer.m001", "001 Modern Enhancer", "stereo.enhancer", 0, preset39},
    {"stereo.enhancer.m002", "002 Classic Enhancer", "stereo.enhancer", 0, preset40},
    {"stereo.enhancer.m003", "003 Stereoizer", "stereo.enhancer", 0, preset41},
    {"delay.multitap.m001", "001 Quad-Tap Delay", "delay.multitap", 0, preset42},
    {"delay.multitap.m002", "002 Quad Parallel Delay", "delay.multitap", 0, preset43},
    {"delay.multitap.m003", "003 Quad Series Delay", "delay.multitap", 0, preset44},
    {"delay.multitap.m004", "004 Quad Diffusor", "delay.multitap", 2, preset45},
    {"delay.multitap.m005", "005 Quad Tape Delay", "delay.multitap", 1, preset46},
    {"delay.multitap.m006", "006 Quad Tap Band Delay", "delay.multitap", 3, preset47},
    {"delay.multitap.m007", "007 1210", "delay.multitap", 4, preset48},
    {"delay.multitap.m008", "008 A.H. Clean Long", "delay.multitap", 0, preset49},
    {"delay.multitap.m009", "009 A.H. Clean Short", "delay.multitap", 0, preset50},
    {"delay.multitap.m010", "010 A.H. Lead Long", "delay.multitap", 0, preset51},
    {"delay.multitap.m011", "011 A.H. Lead Short", "delay.multitap", 0, preset52},
    {"delay.multitap.m012", "012 A.H. Swell Long", "delay.multitap", 0, preset53},
    {"delay.multitap.m013", "013 A.H. Swell Short", "delay.multitap", 0, preset54},
    {"delay.multitap.m014", "014 Aerosol", "delay.multitap", 2, preset55},
    {"delay.multitap.m015", "015 Ambient Quad Tape", "delay.multitap", 1, preset56},
    {"delay.multitap.m016", "016 Ambient Tape Delay", "delay.multitap", 1, preset57},
    {"delay.multitap.m017", "017 Aurora Delay", "delay.multitap", 4, preset58},
    {"delay.multitap.m018", "018 Camera Obscura", "delay.multitap", 4, preset59},
    {"delay.multitap.m019", "019 Centaurus X-3", "delay.multitap", 4, preset60},
    {"delay.multitap.m020", "020 Circular Delays", "delay.multitap", 1, preset61},
    {"delay.multitap.m021", "021 Comb Filter Delay", "delay.multitap", 3, preset62},
    {"delay.multitap.m022", "022 Dub Echo", "delay.multitap", 1, preset63},
    {"delay.multitap.m023", "023 Filtered Mod Band Dly", "delay.multitap", 3, preset64},
    {"delay.multitap.m024", "024 Kilimanjaro", "delay.multitap", 4, preset65},
    {"delay.multitap.m025", "025 L-C-R-C", "delay.multitap", 1, preset66},
    {"delay.multitap.m026", "026 Matterhorn", "delay.multitap", 4, preset67},
    {"delay.multitap.m027", "027 MD Chorus", "delay.multitap", 2, preset68},
    {"delay.multitap.m028", "028 Mono Diffuser", "delay.multitap", 2, preset69},
    {"delay.multitap.m029", "029 PCM Circular", "delay.multitap", 1, preset70},
    {"delay.multitap.m030", "030 PCM Pan", "delay.multitap", 1, preset71},
    {"delay.multitap.m031", "031 Pealing Bells", "delay.multitap", 4, preset72},
    {"delay.multitap.m032", "032 Quad Chorus", "delay.multitap", 2, preset73},
    {"delay.multitap.m033", "033 Rhythmic Bands", "delay.multitap", 3, preset74},
    {"delay.multitap.m034", "034 Shadows Taps", "delay.multitap", 4, preset75},
    {"delay.multitap.m035", "035 Space Tape", "delay.multitap", 1, preset76},
    {"delay.multitap.m036", "036 Stereo Shadows", "delay.multitap", 4, preset77},
    {"delay.multitap.m037", "037 Strange Things", "delay.multitap", 4, preset78},
    {"delay.multitap.m038", "038 Swing Ping", "delay.multitap", 1, preset79},
    {"delay.multitap.m039", "039 Ya-Ya Delay", "delay.multitap", 4, preset80},
    {"delay.matrix.m001", "001 Plex Delay", "delay.matrix", 0, preset81},
    {"delay.matrix.m002", "002 Plex Detune", "delay.matrix", 3, preset82},
    {"delay.matrix.m003", "003 Plex Shift", "delay.matrix", 2, preset83},
    {"delay.matrix.m004", "004 Plex Verb", "delay.matrix", 1, preset84},
    {"delay.matrix.m005", "005 Shimmer Verb", "delay.matrix", 2, preset85},
    {"delay.matrix.m006", "006 Ambient Depths", "delay.matrix", 1, preset86},
    {"delay.matrix.m007", "007 Bronze Harps", "delay.matrix", 2, preset87},
    {"delay.matrix.m008", "008 Cacophonizer", "delay.matrix", 4, preset88},
    {"delay.matrix.m009", "009 Celestial Shimmer", "delay.matrix", 2, preset89},
    {"delay.matrix.m010", "010 Critters", "delay.matrix", 4, preset90},
    {"delay.matrix.m011", "011 Dancing Detune", "delay.matrix", 3, preset91},
    {"delay.matrix.m012", "012 Delay Swell", "delay.matrix", 0, preset92},
    {"delay.matrix.m013", "013 Demi-Semi Delay", "delay.matrix", 0, preset93},
    {"delay.matrix.m014", "014 Detuned Space", "delay.matrix", 3, preset94},
    {"delay.matrix.m015", "015 Detuned Space 2", "delay.matrix", 3, preset95},
    {"delay.matrix.m016", "016 Discrete Echoes", "delay.matrix", 0, preset96},
    {"delay.matrix.m017", "017 Dissolving 16ths", "delay.matrix", 0, preset97},
    {"delay.matrix.m018", "018 Echo Hall", "delay.matrix", 1, preset98},
    {"delay.matrix.m019", "019 Econo Shimmer", "delay.matrix", 2, preset99},
    {"delay.matrix.m020", "020 Econo Shimmer 2", "delay.matrix", 2, preset100},
    {"delay.matrix.m021", "021 Ganymede", "delay.matrix", 1, preset101},
    {"delay.matrix.m022", "022 Gnome Shifter", "delay.matrix", 2, preset102},
    {"delay.matrix.m023", "023 Gold Harps", "delay.matrix", 2, preset103},
    {"delay.matrix.m024", "024 Golden Delay", "delay.matrix", 0, preset104},
    {"delay.matrix.m025", "025 Golden Detune", "delay.matrix", 3, preset105},
    {"delay.matrix.m026", "026 Golden Shimmer", "delay.matrix", 2, preset106},
    {"delay.matrix.m027", "027 Granular Echoes", "delay.matrix", 4, preset107},
    {"delay.matrix.m028", "028 Gritty Shimmer", "delay.matrix", 2, preset108},
    {"delay.matrix.m029", "029 Helium Shimmer", "delay.matrix", 2, preset109},
    {"delay.matrix.m030", "030 Intrigue", "delay.matrix", 4, preset110},
    {"delay.matrix.m031", "031 Lunar Detuner", "delay.matrix", 4, preset111},
    {"delay.matrix.m032", "032 Melting Delays", "delay.matrix", 0, preset112},
    {"delay.matrix.m033", "033 Mod Wash", "delay.matrix", 1, preset113},
    {"delay.matrix.m034", "034 Occult Verb 1", "delay.matrix", 1, preset114},
    {"delay.matrix.m035", "035 Occult Verb 2", "delay.matrix", 1, preset115},
    {"delay.matrix.m036", "036 Ping-Pong Reverse", "delay.matrix", 4, preset116},
    {"delay.matrix.m037", "037 Plex Tape Echoes", "delay.matrix", 0, preset117},
    {"delay.matrix.m038", "038 Reverse Oct 4", "delay.matrix", 4, preset118},
    {"delay.matrix.m039", "039 Reverse Oct 8", "delay.matrix", 4, preset119},
    {"delay.matrix.m040", "040 Reverse Plex", "delay.matrix", 4, preset120},
    {"delay.matrix.m041", "041 Sample/Hold Delay", "delay.matrix", 4, preset121},
    {"delay.matrix.m042", "042 Scintillation", "delay.matrix", 1, preset122},
    {"delay.matrix.m043", "043 Sirocco", "delay.matrix", 1, preset123},
    {"delay.matrix.m044", "044 Subtone Shimmer", "delay.matrix", 2, preset124},
    {"delay.matrix.m045", "045 The Cytherians", "delay.matrix", 1, preset125},
    {"delay.dense.m001", "001 Bounce", "delay.dense", 0, preset126},
    {"delay.dense.m002", "002 Bounce Reverb", "delay.dense", 1, preset127},
    {"delay.dense.m003", "003 Brute Force Reverb", "delay.dense", 1, preset128},
    {"delay.dense.m004", "004 Creaky", "delay.dense", 3, preset129},
    {"delay.dense.m005", "005 Deceptions", "delay.dense", 3, preset130},
    {"delay.dense.m006", "006 Diffused Ping-Pong Echo", "delay.dense", 0, preset131},
    {"delay.dense.m007", "007 Diffusion Swirl", "delay.dense", 0, preset132},
    {"delay.dense.m008", "008 Echo Room", "delay.dense", 1, preset133},
    {"delay.dense.m009", "009 Gated Reverb", "delay.dense", 1, preset134},
    {"delay.dense.m010", "010 Late Bloomer", "delay.dense", 2, preset135},
    {"delay.dense.m011", "011 Lazer Zaps", "delay.dense", 3, preset136},
    {"delay.dense.m012", "012 Megaverb", "delay.dense", 1, preset137},
    {"delay.dense.m013", "013 Motion Echoes", "delay.dense", 0, preset138},
    {"delay.dense.m014", "014 Ping-Pong Echo Verb", "delay.dense", 1, preset139},
    {"delay.dense.m015", "015 Reverb Pre-Swell", "delay.dense", 2, preset140},
    {"delay.dense.m016", "016 Reverse Reverb Echo", "delay.dense", 3, preset141},
    {"delay.dense.m017", "017 Serpentine Swells", "delay.dense", 2, preset142},
    {"delay.dense.m018", "018 Staccato Spread", "delay.dense", 0, preset143},
    {"delay.dense.m019", "019 Tank Taps", "delay.dense", 1, preset144},
    {"delay.dense.m020", "020 Tap Verb Grit", "delay.dense", 3, preset145},
    {"delay.dense.m021", "021 Tap Verb Plush", "delay.dense", 1, preset146},
    {"delay.dense.m022", "022 Take Five", "delay.dense", 0, preset147},
    {"pitch.shifter.m001", "001 Dual Detune", "pitch.shifter", 0, preset148},
    {"pitch.shifter.m004", "004 Dual Chromatic", "pitch.shifter", 0, preset149},
    {"pitch.shifter.m007", "007 Dual Diatonic", "pitch.shifter", 0, preset150},
    {"pitch.shifter.m012", "012 Octave Divider", "pitch.shifter", 1, preset151},
    {"pitch.shifter.m015", "015 Custom Shifter", "pitch.shifter", 0, preset152},
    {"pitch.shifter.m016", "016 Virtual Capo", "pitch.shifter", 1, preset153},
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
    {"filter.wah", "010 Wah", "Wah model", "Wah", groups_filter_wah},
    {"dynamics.compressor", "020 Compressor", "Compressor model", "Compressor", groups_dynamics_compressor},
    {"modulation.tremolo", "008 Tremolo", "Tremolo model", "Tremolo", groups_modulation_tremolo},
    {"dynamics.gate", "005 Noise Gate", "Gate model", "Noise Gate", groups_dynamics_gate},
    {"stereo.enhancer", "004 Stereo Enhancer", "Enhancer model", "Stereo Enhancer", groups_stereo_enhancer},
    {"delay.multitap", "040 Multitap Delay", "Multitap model", "Multitap", groups_delay_multitap},
    {"delay.matrix", "046 Matrix Delay", "Matrix model", "Matrix", groups_delay_matrix},
    {"delay.dense", "023 Dense Multitap", "Dense model", "Dense", groups_delay_dense},
    {"pitch.shifter", "017 Pitch", "Pitch model", "Pitch", groups_pitch_shifter},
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

} // namespace bessel
