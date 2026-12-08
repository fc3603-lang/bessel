#include "LibraryBackup.hpp"
#include "GlobalSetup.hpp"
#include "PerformanceSet.hpp"
#include <algorithm>

namespace bessel::desktop {
namespace {
constexpr int backupFormat = 1;
constexpr std::int64_t maxHashedAsset = 512ll * 1024 * 1024;
juce::String position(std::uint32_t slot) { return juce::String(slot + 1).paddedLeft('0', 3); }
std::string bytesOf(const juce::File &file) {
    juce::MemoryBlock block;
    if (!file.loadFileAsData(block)) return {};
    return {static_cast<const char *>(block.getData()), block.getSize()};
}
bool writeBytes(const juce::File &file, const std::string &bytes) {
    return file.replaceWithData(bytes.data(), bytes.size());
}
// Why the file is not here as the preset saved it, or empty.
std::string assetProblem(const AssetReference &a) {
    const juce::File file{juce::String(a.path)};
    if (!juce::File::isAbsolutePath(a.path) || !file.existsAsFile()) return a.path + " (not found)";
    if (a.sha256.empty() || file.getSize() > maxHashedAsset) return {};
    return sha256(bytesOf(file)) == a.sha256 ? std::string{} : a.path + " (different content)";
}
std::string firstMessage(const std::vector<Diagnostic> &d) { return d.empty() ? std::string{"unknown"} : d.front().message; }
} // namespace

BackupReport writeBackup(const std::filesystem::path &library, const juce::File &globalSetup,
                         const juce::File &destination, const BackupChoice &choice) {
    BackupReport report;
    if (destination.exists()) { report.failed.push_back("The backup folder already exists"); return report; }
    if (!destination.createDirectory() || !destination.getChildFile("presets").createDirectory()) {
        report.failed.push_back("The backup folder cannot be made");
        return report;
    }
    PresetBank bank(library);
    auto *root = new juce::DynamicObject;
    const juce::var keep(root);
    root->setProperty("format", backupFormat);
    juce::Array<juce::var> presets, assets;
    if (choice.presets) {
        const auto snapshot = bank.refresh();
        if (!snapshot) report.failed.push_back("Presets: " + firstMessage(snapshot.diagnostics));
        std::string tagsWhy;
        const auto tags = readPresetTags(library, &tagsWhy);
        if (snapshot && !tags) report.failed.push_back("Preset tags: " + tagsWhy + " (presets backed up without them)");
        for (auto slot = choice.first; snapshot && slot <= choice.last && slot < presetBankSlotCount; ++slot) {
            if (!snapshot.value->slots[slot]) continue;
            const auto label = "Preset " + position(slot).toStdString();
            auto loaded = bank.readSlot(slot);
            auto bytes = loaded ? encodePreset(loaded.value->preset) : CodecResult<std::string>{};
            const auto file = destination.getChildFile("presets").getChildFile(position(slot) + ".preset");
            if (!loaded || !bytes || !writeBytes(file, *bytes.value)) {
                report.failed.push_back(label + ": " + (loaded ? std::string{"cannot be written"} : firstMessage(loaded.diagnostics)));
                continue;
            }
            auto *entry = new juce::DynamicObject;
            entry->setProperty("slot", static_cast<int>(slot));
            entry->setProperty("name", juce::String(loaded.value->name));
            entry->setProperty("file", "presets/" + file.getFileName());
            if (tags) {
                juce::Array<juce::var> names;
                for (const auto &n : tagNames(tags->slots[slot])) names.add(juce::String(n));
                entry->setProperty("tags", names);
            }
            presets.add(juce::var(entry));
            for (const auto &a : loaded.value->preset.assets) {
                auto *asset = new juce::DynamicObject;
                asset->setProperty("slot", static_cast<int>(slot));
                asset->setProperty("node", juce::String(a.nodeId));
                asset->setProperty("path", juce::String(a.path));
                asset->setProperty("sha256", juce::String(a.sha256));
                assets.add(juce::var(asset));
            }
            report.done.push_back(label + " " + loaded.value->name);
        }
    }
    root->setProperty("presets", presets);
    root->setProperty("assets", assets); // A list only: the files stay where they are.
    bool performance = false, global = false;
    if (choice.performance) {
        auto bytes = bank.readExtra(performanceSetFile);
        if (!bytes) report.failed.push_back("Songs and layouts: " + firstMessage(bytes.diagnostics));
        else if (bytes.value->empty()) report.skipped.push_back("Songs and layouts: none in this library");
        else if (!writeBytes(destination.getChildFile(performanceSetFile), *bytes.value))
            report.failed.push_back("Songs and layouts: cannot be written");
        else { performance = true; report.done.push_back("Songs, Setlists and layouts"); }
    }
    if (choice.global) {
        if (!globalSetup.existsAsFile()) report.skipped.push_back("Global Setup: none saved yet");
        else if (!globalSetup.copyFileTo(destination.getChildFile("Global Setup.json")))
            report.failed.push_back("Global Setup: cannot be copied");
        else { global = true; report.done.push_back("Global Setup"); }
    }
    root->setProperty("performance", performance);
    root->setProperty("global", global);
    if (!destination.getChildFile("backup.json").replaceWithText(juce::JSON::toString(keep)))
        report.failed.push_back("backup.json cannot be written");
    return report;
}

ImportPreview previewImport(const juce::File &backup, const std::filesystem::path &library,
                            const juce::File &globalSetup) {
    ImportPreview preview;
    const auto index = juce::JSON::parse(backup.getChildFile("backup.json"));
    if (!index.isObject()) { preview.error = "This folder is not a BESSEL backup"; return preview; }
    if (!index["format"].isInt() || static_cast<int>(index["format"]) != backupFormat) {
        preview.error = "This backup is in another format; nothing was changed";
        return preview;
    }
    PresetBank bank(library);
    const auto snapshot = bank.refresh();
    if (!snapshot) { preview.error = "The library cannot be read: " + firstMessage(snapshot.diagnostics); return preview; }
    const auto tagsNow = readPresetTags(library); // None (damaged): tags count as different.
    if (const auto *presets = index["presets"].getArray())
        for (const auto &entry : *presets) {
            ImportItem item;
            const auto slot = static_cast<int>(entry["slot"]);
            item.name = entry["name"].toString().toStdString();
            const auto file = entry["file"].toString();
            if (!entry["slot"].isInt() || slot < 0 || slot >= static_cast<int>(presetBankSlotCount) ||
                !file.startsWith("presets/") || file.containsChar('\\') || file.contains("..")) {
                item.problem = "damaged entry";
                preview.items.push_back(std::move(item));
                continue;
            }
            item.slot = static_cast<std::uint32_t>(slot);
            item.file = file.toStdString();
            if (const auto *names = entry["tags"].getArray()) {
                std::vector<std::string> list;
                for (const auto &n : *names) list.push_back(n.toString().toStdString());
                item.tags = tagMaskOf(list);
            }
            if (std::any_of(preview.items.begin(), preview.items.end(), [&](const ImportItem &i) {
                    return i.kind == ImportItem::Kind::preset && i.slot == item.slot && i.problem.empty();
                })) {
                item.problem = "a second entry for the same position";
                preview.items.push_back(std::move(item));
                continue;
            }
            const auto bytes = bytesOf(backup.getChildFile(file));
            item.sourceHash = sha256(bytes);
            const auto decoded = decodePreset(bytes);
            if (!decoded) item.problem = "cannot be read: " + firstMessage(decoded.diagnostics);
            else
                for (const auto &a : decoded.value->assets)
                    if (auto why = assetProblem(a); !why.empty()) item.missingAssets.push_back(why);
            const auto &current = snapshot.value->slots[item.slot];
            if (current) {
                item.expected = current->token;
                const auto encoded = decoded ? encodePreset(*decoded.value) : CodecResult<std::string>{};
                item.same = encoded && sha256(*encoded.value) == current->token.contentHash && current->name == item.name &&
                            (!item.tags || (tagsNow && tagsNow->slots[item.slot] == *item.tags));
                item.conflict = !item.same;
            }
            item.take = item.problem.empty() && !item.conflict && !item.same;
            preview.items.push_back(std::move(item));
        }
    const auto other = [&](ImportItem::Kind kind, const juce::File &from, const std::string &now, bool exists, const char *name) {
        ImportItem item;
        item.kind = kind;
        item.name = name;
        const auto bytes = bytesOf(from);
        item.sourceHash = sha256(bytes);
        item.expectedBytes = now;
        if (kind == ImportItem::Kind::performance) {
            std::string why;
            if (!decodePerformanceSet(bytes, &why)) item.problem = "cannot be read: " + why;
        } else if (!juce::JSON::parse(juce::String(bytes)).isObject()) item.problem = "cannot be read";
        item.same = exists && bytes == now;
        item.conflict = exists && !item.same;
        item.take = item.problem.empty() && !item.conflict && !item.same;
        preview.items.push_back(std::move(item));
    };
    if (index["performance"].isBool() && static_cast<bool>(index["performance"])) {
        const auto now = bank.readExtra(performanceSetFile);
        if (!now) { preview.error = "The library cannot be read: " + firstMessage(now.diagnostics); return preview; }
        other(ImportItem::Kind::performance, backup.getChildFile(performanceSetFile), *now.value, !now.value->empty(),
              "Songs, Setlists and layouts");
    }
    if (index["global"].isBool() && static_cast<bool>(index["global"]))
        other(ImportItem::Kind::global, backup.getChildFile("Global Setup.json"), bytesOf(globalSetup),
              globalSetup.existsAsFile(), "Global Setup");
    return preview;
}

BackupReport applyImport(const juce::File &backup, const std::filesystem::path &library, const juce::File &globalSetup,
                         const ImportPreview &preview) {
    BackupReport report;
    if (!preview.error.empty()) { report.failed.push_back(preview.error); return report; }
    PresetBank bank(library);
    for (const auto &item : preview.items) {
        const auto label = item.kind == ImportItem::Kind::preset
            ? "Preset " + position(item.slot).toStdString() + " " + item.name : item.name;
        if (!item.take) {
            report.skipped.push_back(label + (item.same ? " (already there)" : item.problem.empty() ? "" : " (" + item.problem + ")"));
            continue;
        }
        if (!item.problem.empty()) { report.failed.push_back(label + ": " + item.problem); continue; }
        if (item.kind == ImportItem::Kind::preset) {
            const juce::String file(item.file);
            if (!file.startsWith("presets/") || file.containsChar('\\') || file.contains("..")) {
                report.failed.push_back(label + ": damaged entry");
                continue;
            }
            const auto bytes = bytesOf(backup.getChildFile(file));
            if (sha256(bytes) != item.sourceHash) { report.failed.push_back(label + ": the backup changed since the preview"); continue; }
            auto decoded = decodePreset(bytes);
            if (!decoded) { report.failed.push_back(label + ": cannot be read"); continue; }
            auto saved = bank.saveSlot({item.slot, item.name, std::move(*decoded.value), item.expected, true});
            if (!saved) { report.failed.push_back(label + ": " + firstMessage(saved.diagnostics) + " (preview again)"); continue; }
            std::string why;
            if (item.tags && !storePresetTags(library, item.slot, *item.tags, &why))
                report.failed.push_back(label + ": imported, but its tags not: " + why);
            else report.done.push_back(label);
        } else if (item.kind == ImportItem::Kind::performance) {
            const auto bytes = bytesOf(backup.getChildFile(performanceSetFile));
            if (sha256(bytes) != item.sourceHash) { report.failed.push_back(label + ": the backup changed since the preview"); continue; }
            // Written only if the library's file is still as the preview saw it (under the library's lock).
            const auto diagnostics = bank.replaceExtra(performanceSetFile, item.expectedBytes, bytes);
            if (!diagnostics.empty())
                report.failed.push_back(label + ": " + (diagnostics.front().code == "bank.conflict" ? std::string{"changed since the preview"}
                                                                                                    : firstMessage(diagnostics)));
            else report.done.push_back(label);
        } else {
            if (bytesOf(globalSetup) != item.expectedBytes) { report.failed.push_back(label + ": changed since the preview"); continue; }
            if (sha256(bytesOf(backup.getChildFile("Global Setup.json"))) != item.sourceHash) {
                report.failed.push_back(label + ": the backup changed since the preview");
                continue;
            }
            // Read and written as settings: values out of range are brought into range.
            const auto settings = GlobalSetup(backup.getChildFile("Global Setup.json")).read();
            if (!GlobalSetup(globalSetup).write(settings)) report.failed.push_back(label + ": cannot be written");
            else report.done.push_back(label);
        }
    }
    return report;
}
} // namespace bessel::desktop
