// Changing an existing parameter's meaning, range or default needs a new preset schema and a
// migration step (src/persistence/parameter_migration.cpp), or old projects silently change.
// tests/fixtures/parameter-definitions/schema-N.txt pins every type's definitions at schema N;
// those files are frozen by tools/validation/check-repo-rules.py, so the pin cannot simply be
// rewritten. Pinned per (type, parameter): new types and new parameters whose default keeps the old
// sound are free (they are not in the file); option names count (reordering options changes what
// stored indices mean). Limit: the test cannot see that a bump came with a real migration step.
#include "bessel/domain/control_document.hpp"
#include "bessel/modules/effects.hpp"
#include "support/test_harness.hpp"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

using namespace bessel;

namespace {
// One parameter's definition and option names: what a stored value means.
std::uint64_t definitionHash(std::string_view type, const ParameterDefinition &d) {
    std::uint64_t h = 1469598103934665603ull;
    const auto mix = [&](const std::string &s) {
        for (const unsigned char ch : s) { h ^= ch; h *= 1099511628211ull; }
    };
    char line[256];
    std::snprintf(line, sizeof line, "%s|%a|%a|%a|%d|%d;", d.unit.c_str(), d.minimum, d.maximum, d.defaultValue,
                  d.discrete ? 1 : 0, d.logarithmic ? 1 : 0);
    mix(line);
    for (const auto choice : effectParameterChoices(type, d.id)) mix(std::string(choice) + ",");
    return h;
}
// Every type with parameters: the catalogue plus the built-in types it does not list.
std::vector<std::string> pinnedTypes() {
    std::vector<std::string> all{"utility.input", "utility.output", "utility.split", "utility.merge", "ir.player",
                                 "cab.ir", "cab.grid", "amp.nam.lstm", "amp.nam.wavenet"};
    for (const auto &t : effectTypes()) all.emplace_back(t.typeId);
    return all;
}
std::map<std::pair<std::string, std::string>, std::uint64_t> currentDefinitions() {
    std::map<std::pair<std::string, std::string>, std::uint64_t> all;
    for (const auto &t : pinnedTypes())
        for (const auto &d : effectParameters(t)) all[{t, d.id}] = definitionHash(t, d);
    return all;
}
} // namespace

BESSEL_TEST(parameter_definitions_change_only_with_a_new_schema, "version") {
    const auto dir = std::filesystem::path(__FILE__).parent_path().parent_path() / "fixtures" / "parameter-definitions";
    const auto name = "schema-" + std::to_string(currentPresetSchema) + ".txt";
    const auto now = currentDefinitions();
    std::ifstream in(dir / name);
    // An empty file counts as missing (a shell redirect creates it before the test runs).
    if (!in || in.peek() == std::ifstream::traits_type::eof()) {
        std::printf("  tests/fixtures/parameter-definitions/%s is missing. After adding the migration step, save these\n"
                    "  lines as that file (write to a temporary file first), then run tools/validation/check-repo-rules.py --record-new:\n", name.c_str());
        for (const auto &[key, hash] : now)
            std::printf("%s %s %016llx\n", key.first.c_str(), key.second.c_str(), static_cast<unsigned long long>(hash));
        CHECK(false);
        return;
    }
    std::string type, id, hex;
    int pinned = 0;
    while (in >> type >> id >> hex) {
        ++pinned;
        const auto it = now.find({type, id});
        if (it == now.end() || it->second != std::stoull(hex, nullptr, 16)) {
            std::printf("  %s %s: %s since schema %u. Changing or removing an existing parameter needs a higher\n"
                        "  currentPresetSchema and a migration step in parameter_migration.cpp (old definitions + conversion)\n"
                        "  so old projects sound the same; then record the new schema's file.\n",
                        type.c_str(), id.c_str(), it == now.end() ? "removed" : "range, default, unit or options changed",
                        currentPresetSchema);
            CHECK(false);
        }
    }
    CHECK(pinned > 0);
}
