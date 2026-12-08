#include "AssetLibrary.hpp"
#include <algorithm>

namespace bessel::desktop {
namespace {
const char *keyOf(AssetLibrary::Kind kind) { return kind == AssetLibrary::Kind::nam ? "nam" : "ir"; }
} // namespace

juce::File AssetLibrary::defaultIndex() {
    const auto override = juce::SystemStats::getEnvironmentVariable("BESSEL_ASSET_LIBRARY", {});
    if (override.isNotEmpty()) return juce::File(override);
    auto data = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
#if JUCE_MAC
    data = data.getChildFile("Application Support"); // JUCE's "application data" is ~/Library there.
#endif
    return data.getChildFile("HANKEL DSP").getChildFile("BESSEL").getChildFile("Asset Library.json");
}

AssetLibrary::AssetLibrary(juce::File index) : index_(std::move(index)) {}

juce::var AssetLibrary::read() const {
    if (!index_.existsAsFile()) return {};
    return juce::JSON::parse(index_);
}

bool AssetLibrary::write(const juce::var &root) const {
    if (!index_.getParentDirectory().createDirectory()) return false;
    // Whole file replaced at once: a failed write leaves the previous index.
    juce::TemporaryFile temporary(index_);
    if (!temporary.getFile().replaceWithText(juce::JSON::toString(root))) return false;
    return temporary.overwriteTargetFileWithTemporary();
}

bool AssetLibrary::writeKey(const char *key, const juce::var &value) const {
    auto root = read(); // Every other key is kept as it is.
    // An index that exists but cannot be read is never replaced: it may be a
    // whole library with one bad character, to be repaired, not lost.
    if (!root.isObject() && index_.exists()) return false;
    if (!root.isObject()) root = juce::var(new juce::DynamicObject);
    root.getDynamicObject()->setProperty(key, value);
    return write(root);
}

bool AssetLibrary::writeList(Kind kind, const std::vector<Entry> &list) const {
    juce::Array<juce::var> items;
    for (const auto &entry : list) {
        auto *item = new juce::DynamicObject;
        item->setProperty("number", entry.number);
        item->setProperty("name", entry.name);
        item->setProperty("path", entry.path);
        items.add(juce::var(item));
    }
    return writeKey(keyOf(kind), items);
}

juce::String AssetLibrary::presetLibrary() const {
    const auto folder = read()["presetLibrary"].toString();
    return juce::File::isAbsolutePath(folder) ? folder : juce::String{};
}

bool AssetLibrary::setPresetLibrary(const juce::String &folder) {
    if (!juce::File::isAbsolutePath(folder)) return false;
    return writeKey("presetLibrary", folder);
}

std::vector<std::uint32_t> AssetLibrary::favorites(const juce::String &library) const {
    std::vector<std::uint32_t> slots;
    const auto root = read(); // Kept: the list below points into it.
    if (const auto *list = root["favorites"][juce::Identifier(library.isEmpty() ? "-" : library)].getArray())
        for (const auto &v : *list)
            if (v.isInt() && static_cast<int>(v) >= 0) slots.push_back(static_cast<std::uint32_t>(static_cast<int>(v)));
    return slots;
}
bool AssetLibrary::setFavorite(const juce::String &library, std::uint32_t slot, bool favorite) {
    if (library.isEmpty()) return false;
    auto all = read()["favorites"];
    if (!all.isObject()) all = juce::var(new juce::DynamicObject);
    auto slots = favorites(library);
    slots.erase(std::remove(slots.begin(), slots.end(), slot), slots.end());
    if (favorite) slots.push_back(slot);
    std::sort(slots.begin(), slots.end());
    juce::Array<juce::var> list;
    for (const auto s : slots) list.add(static_cast<int>(s));
    all.getDynamicObject()->setProperty(juce::Identifier(library), list);
    return writeKey("favorites", all);
}

std::vector<AssetLibrary::Entry> AssetLibrary::entries(Kind kind) const {
    std::vector<Entry> result;
    const auto root = read();
    if (const auto *list = root[keyOf(kind)].getArray())
        for (const auto &item : *list) {
            Entry entry{static_cast<int>(item["number"]), item["name"].toString(), item["path"].toString()};
            if (entry.number < 1 || entry.number > capacity || !juce::File::isAbsolutePath(entry.path)) continue;
            if (std::any_of(result.begin(), result.end(), [&](const Entry &e) { return e.number == entry.number; }))
                continue; // A hand-edited duplicate: the first one counts.
            result.push_back(std::move(entry));
        }
    std::sort(result.begin(), result.end(), [](const Entry &a, const Entry &b) { return a.number < b.number; });
    return result;
}

std::optional<AssetLibrary::Entry> AssetLibrary::find(Kind kind, const juce::String &path) const {
    const juce::File wanted(path);
    for (auto &entry : entries(kind))
        if (juce::File(entry.path) == wanted) return entry;
    return std::nullopt;
}

std::optional<AssetLibrary::Entry> AssetLibrary::store(Kind kind, const juce::File &file) {
    if (!file.existsAsFile()) return std::nullopt;
    if (auto existing = find(kind, file.getFullPathName())) return existing;
    auto list = entries(kind);
    int number = 1;
    for (const auto &entry : list) {
        if (entry.number != number) break;
        ++number;
    }
    if (number > capacity) return std::nullopt;
    Entry added{number, file.getFileNameWithoutExtension(), file.getFullPathName()};
    list.push_back(added);
    if (!writeList(kind, list)) return std::nullopt;
    return added;
}

bool AssetLibrary::remove(Kind kind, int number) {
    auto list = entries(kind);
    const auto before = list.size();
    std::erase_if(list, [&](const Entry &entry) { return entry.number == number; });
    if (list.size() == before) return false;
    return writeList(kind, list);
}
} // namespace bessel::desktop
