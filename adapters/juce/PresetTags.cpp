#include "PresetTags.hpp"

namespace bessel::desktop {
namespace {
constexpr int tagsFormat = 1;
constexpr int presetFileFormat = 1;
std::string firstMessage(const std::vector<Diagnostic> &d) { return d.empty() ? std::string("failed") : d.front().message; }
} // namespace
const std::array<PresetTagGroup, 3> &presetTagGroups() {
    static const std::array<PresetTagGroup, 3> groups{{
        {"Character", {"Clean", "Crunch", "Rhythm", "Lead", "Vintage", "Modern"}},
        {"Instrument", {"Guitar", "Bass", "Vocal"}},
        {"Genre", {"Rock", "Blues", "Metal", "Pop", "Jazz", "Funk", "Country", "Ambient", "Indie"}},
    }};
    return groups;
}
int presetTagCount() {
    int n = 0;
    for (const auto &g : presetTagGroups()) n += static_cast<int>(g.tags.size());
    return n;
}
std::string_view presetTagName(int bit) {
    for (const auto &g : presetTagGroups()) {
        if (bit < static_cast<int>(g.tags.size())) return bit >= 0 ? g.tags[static_cast<std::size_t>(bit)] : std::string_view{};
        bit -= static_cast<int>(g.tags.size());
    }
    return {};
}
int presetTagGroup(int bit) {
    int group = 0;
    for (const auto &g : presetTagGroups()) {
        if (bit < static_cast<int>(g.tags.size())) return group;
        bit -= static_cast<int>(g.tags.size());
        ++group;
    }
    return -1;
}
std::vector<std::string> tagNames(TagMask mask) {
    std::vector<std::string> names;
    for (int bit = 0; bit < presetTagCount(); ++bit)
        if (mask & (TagMask{1} << bit)) names.emplace_back(presetTagName(bit));
    return names;
}
TagMask tagMaskOf(const std::vector<std::string> &names) {
    TagMask mask{};
    for (const auto &name : names)
        for (int bit = 0; bit < presetTagCount(); ++bit)
            if (presetTagName(bit) == name) mask |= TagMask{1} << bit;
    return mask;
}
std::string encodePresetTags(const PresetTagSet &set) {
    auto *root = new juce::DynamicObject;
    const juce::var keep(root);
    root->setProperty("format", tagsFormat);
    auto *slots = new juce::DynamicObject;
    root->setProperty("slots", juce::var(slots));
    for (std::uint32_t slot = 0; slot < presetBankSlotCount; ++slot) {
        if (!set.slots[slot]) continue;
        juce::Array<juce::var> names;
        for (const auto &n : tagNames(set.slots[slot])) names.add(juce::String(n));
        slots->setProperty(juce::String(slot + 1).paddedLeft('0', 3), names);
    }
    return juce::JSON::toString(keep).toStdString();
}
std::optional<PresetTagSet> decodePresetTags(std::string_view bytes, std::string *why) {
    PresetTagSet set;
    if (bytes.empty()) return set;
    const auto root = juce::JSON::parse(juce::String::fromUTF8(bytes.data(), static_cast<int>(bytes.size())));
    if (!root.isObject() || !root["format"].isInt() || static_cast<int>(root["format"]) != tagsFormat ||
        !root["slots"].isObject()) {
        if (why) *why = "the preset tags file cannot be read";
        return std::nullopt;
    }
    for (const auto &property : root["slots"].getDynamicObject()->getProperties()) {
        const auto key = property.name.toString();
        const int number = key.getIntValue();
        if (!key.containsOnly("0123456789") || number < 1 || number > static_cast<int>(presetBankSlotCount)) continue;
        std::vector<std::string> names;
        if (const auto *list = property.value.getArray())
            for (const auto &n : *list) names.push_back(n.toString().toStdString());
        set.slots[static_cast<std::size_t>(number - 1)] = tagMaskOf(names);
    }
    return set;
}
std::optional<PresetTagSet> readPresetTags(const std::filesystem::path &root, std::string *why) {
    auto bytes = PresetBank(root).readExtra(presetTagsFile);
    if (!bytes) {
        if (why) *why = firstMessage(bytes.diagnostics);
        return std::nullopt;
    }
    return decodePresetTags(*bytes.value, why);
}
std::optional<PresetTagSet> storePresetTags(const std::filesystem::path &root, std::uint32_t slot, TagMask mask,
                                            std::string *why, TagMask affected) {
    if (slot >= presetBankSlotCount) {
        if (why) *why = "no such position";
        return std::nullopt;
    }
    PresetBank bank(root);
    for (int attempt = 0; attempt < 3; ++attempt) {
        auto bytes = bank.readExtra(presetTagsFile);
        if (!bytes) {
            if (why) *why = firstMessage(bytes.diagnostics);
            return std::nullopt;
        }
        auto set = decodePresetTags(*bytes.value, why);
        if (!set) return std::nullopt; // Damaged: left as it is.
        const TagMask next = (set->slots[slot] & ~affected) | (mask & affected);
        if (set->slots[slot] == next) return set;
        set->slots[slot] = next;
        const auto diagnostics = bank.replaceExtra(presetTagsFile, *bytes.value, encodePresetTags(*set));
        if (diagnostics.empty()) return set;
        if (diagnostics.front().code != "bank.conflict") {
            if (why) *why = firstMessage(diagnostics);
            return std::nullopt;
        }
    }
    if (why) *why = "the preset tags file kept changing; try again";
    return std::nullopt;
}
bool presetMatches(const PresetFilter &filter, const PresetRow &row) {
    using Side = PresetFilter::Side;
    if (filter.side == Side::factory && !row.factory) return false;
    if (filter.side == Side::user && row.factory) return false;
    if (row.empty() && filter.side != Side::user) return false;
    if (filter.favorites && !row.favorite) return false;
    // Tags: within a group any of those chosen, across groups every group with a choice.
    const auto &groups = presetTagGroups();
    int first = 0;
    for (const auto &g : groups) {
        TagMask groupMask{};
        for (std::size_t i = 0; i < g.tags.size(); ++i) groupMask |= TagMask{1} << (first + static_cast<int>(i));
        first += static_cast<int>(g.tags.size());
        if ((filter.tags & groupMask) && !(row.tags & filter.tags & groupMask)) return false;
    }
    const auto search = filter.search.trim();
    if (search.isEmpty()) return true;
    if (search.containsOnly("0123456789") && search.getIntValue() == static_cast<int>(row.slot) + 1) return true;
    return row.name.containsIgnoreCase(search);
}
bool writePresetFile(const juce::File &file, const PresetFileContents &contents, std::string *why) {
    const auto encoded = encodePreset(contents.preset);
    if (!encoded) {
        if (why) *why = firstMessage(encoded.diagnostics);
        return false;
    }
    auto *root = new juce::DynamicObject;
    const juce::var keep(root);
    root->setProperty("format", "bessel-preset");
    root->setProperty("version", presetFileFormat);
    root->setProperty("name", juce::String(contents.name));
    juce::Array<juce::var> names;
    for (const auto &n : tagNames(contents.tags)) names.add(juce::String(n));
    root->setProperty("tags", names);
    root->setProperty("preset", juce::Base64::toBase64(encoded.value->data(), encoded.value->size()));
    if (!file.replaceWithText(juce::JSON::toString(keep))) {
        if (why) *why = "the file cannot be written";
        return false;
    }
    return true;
}
std::optional<PresetFileContents> readPresetFile(const juce::File &file, std::string *why) {
    const auto fail = [&](const std::string &reason) -> std::optional<PresetFileContents> {
        if (why) *why = reason;
        return std::nullopt;
    };
    if (file.getSize() > 16 * 1024 * 1024) return fail("the file is too large for a preset");
    const auto root = juce::JSON::parse(file.loadFileAsString());
    if (!root.isObject() || root["format"].toString() != "bessel-preset" || !root["version"].isInt())
        return fail("not a BESSEL preset file");
    if (static_cast<int>(root["version"]) != presetFileFormat) return fail("a preset file of another version");
    juce::MemoryOutputStream bytes;
    if (!juce::Base64::convertFromBase64(bytes, root["preset"].toString())) return fail("the preset in the file is damaged");
    auto preset = decodePreset(std::string_view(static_cast<const char *>(bytes.getData()), bytes.getDataSize()));
    if (!preset) return fail("the preset cannot be read: " + firstMessage(preset.diagnostics));
    PresetFileContents contents;
    contents.name = root["name"].toString().trim().toStdString();
    if (contents.name.empty()) contents.name = file.getFileNameWithoutExtension().toStdString();
    std::vector<std::string> names;
    if (const auto *list = root["tags"].getArray())
        for (const auto &n : *list) names.push_back(n.toString().toStdString());
    contents.tags = tagMaskOf(names);
    contents.preset = std::move(*preset.value);
    return contents;
}
} // namespace bessel::desktop
