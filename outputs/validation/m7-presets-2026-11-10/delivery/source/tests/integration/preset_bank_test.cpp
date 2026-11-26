#include "bessel/application/preset_bank.hpp"
#include "support/test_harness.hpp"
#include <atomic>
#include <chrono>
#include <fstream>
#include <iterator>
#include <thread>
#include <fcntl.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace bessel;
namespace {
class BankDirectory {
  public:
    BankDirectory() {
        static std::atomic<unsigned> serial{};
        for (unsigned attempt = 0; attempt < 128; ++attempt) {
            auto candidate = std::filesystem::temp_directory_path() /
                ("bessel-bank-owned-" + std::to_string(::getpid()) + "-" +
                 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
                 "-" + std::to_string(serial.fetch_add(1)));
            if (std::filesystem::create_directory(candidate)) { path_ = candidate; return; }
        }
        throw std::runtime_error("cannot create owned bank directory");
    }
    ~BankDirectory() { std::error_code ignored; std::filesystem::remove_all(path_, ignored); }
    const std::filesystem::path &path() const { return path_; }
  private:
    std::filesystem::path path_;
};
RigPreset bankPreset(float gain = .5f) {
    RigPreset p;
    p.graph.rigId = "original-rig";
    p.graph.nodes = {{"g", "utility.gain", 2, 0, gain}};
    p.controls.baseValues = {{{"g", "gain"}, gain}};
    return p;
}
SaveSlotRequest request(std::uint32_t slot, std::string name = "音色 / ../name",
                        float gain = .5f) {
    SaveSlotRequest r;
    r.slot = slot; r.name = std::move(name); r.preset = bankPreset(gain);
    return r;
}
std::string readBytes(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}
void writeBytes(const std::filesystem::path &path, std::string_view bytes) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    CHECK(file.good());
}
bool hasCode(const auto &result, std::string_view code) {
    for (const auto &d : result.diagnostics) if (d.code == code) return true;
    return false;
}
std::filesystem::path indexPath(const BankDirectory &d) { return d.path() / "index.bessel-bank"; }
std::filesystem::path blobPath(const BankDirectory &d, const PresetSlotToken &t) {
    return d.path() / "blobs" / (t.contentHash + ".preset");
}
int waitChild(pid_t child) {
    int status = 0;
    CHECK(::waitpid(child, &status, 0) == child);
    CHECK(WIFEXITED(status));
    return WEXITSTATUS(status);
}
// Launch two real writers with the same initial view. Their target tokens are
// intentionally both empty; process locking, not object-local locking, must merge.
std::pair<int, int> processWriters(const std::filesystem::path &root,
                                  std::uint32_t first, std::uint32_t second) {
    int gate[2]; CHECK(::pipe(gate) == 0);
    auto launch = [&](std::uint32_t slot) {
        const auto child = ::fork(); CHECK(child >= 0);
        if (child == 0) {
            ::close(gate[1]); char byte{};
            if (::read(gate[0], &byte, 1) != 1) ::_exit(13);
            ::close(gate[0]);
            auto result = PresetBank(root).saveSlot(request(slot, "child " + std::to_string(slot)));
            ::_exit(result ? 10 : (hasCode(result, "bank.conflict") ? 11 : 12));
        }
        return child;
    };
    const auto a = launch(first), b = launch(second);
    ::close(gate[0]); CHECK(::write(gate[1], "xx", 2) == 2); ::close(gate[1]);
    return {waitChild(a), waitChild(b)};
}
} // namespace

BESSEL_TEST(preset_bank_120_slots_and_roundtrip_001_041_120, "preset_bank") {
    BankDirectory d; PresetBank bank(d.path());
    auto empty = bank.refresh(); CHECK(empty); CHECK(empty.value->revision == 0);
    CHECK(empty.value->slots.size() == 120);
    for (const auto &slot : empty.value->slots) CHECK(!slot);
    for (const auto slot : {0u, 40u, 119u}) {
        auto saved = bank.saveSlot(request(slot)); CHECK(saved);
        CHECK(saved.value->slot == slot);
        auto loaded = PresetBank(d.path()).readSlot(slot, saved.value->token); CHECK(loaded);
        CHECK(loaded.value->name == "音色 / ../name");
        CHECK(loaded.value->preset.graph.rigId == "original-rig");
        CHECK(loaded.value->preset.graph.nodes[0].gain == .5f);
        CHECK(loaded.value->token == saved.value->token);
    }
    CHECK(bank.refresh().value->revision == 3);
    CHECK(!bank.readSlot(1));
    CHECK(hasCode(bank.readSlot(120), "bank.slot"));
    CHECK(hasCode(bank.saveSlot(request(120)), "bank.slot"));
    CHECK(hasCode(bank.saveSlot(request(UINT32_MAX)), "bank.slot"));
}

BESSEL_TEST(preset_bank_names_are_bounded_valid_utf8_metadata, "preset_bank") {
    BankDirectory d; PresetBank bank(d.path()); CHECK(bank.refresh());
    const auto before = readBytes(indexPath(d));
    for (const std::string &name : {std::string(), std::string(257, 'a'), std::string("a\nb"),
            std::string("a\0b", 3), std::string("\xc0\xaf", 2), std::string("\xed\xa0\x80", 3),
            std::string("\xf4\x90\x80\x80", 4), std::string("\xc2\x85", 2),
            std::string("\xf0\x9f", 2), std::string("\x7f", 1)}) {
        CHECK(hasCode(bank.saveSlot(request(0, name)), "bank.name"));
        CHECK(readBytes(indexPath(d)) == before);
    }
    const auto valid = std::string(252, 'a') + "😀";
    auto saved = bank.saveSlot(request(0, valid)); CHECK(saved);
    CHECK(bank.readSlot(0).value->name == valid);
}

BESSEL_TEST(preset_bank_requires_explicit_occupied_replacement_and_target_token, "preset_bank") {
    BankDirectory d; PresetBank a(d.path()), b(d.path());
    auto first = a.saveSlot(request(40)); CHECK(first);
    auto overwrite = request(40, "new", .7f);
    CHECK(hasCode(b.saveSlot(overwrite), "bank.conflict"));
    overwrite.expected = first.value->token;
    CHECK(hasCode(b.saveSlot(overwrite), "bank.occupied"));
    overwrite.replaceOccupied = true;
    auto second = b.saveSlot(overwrite); CHECK(second);
    CHECK(second.value->token.revision > first.value->token.revision);
    CHECK(hasCode(a.readSlot(40, first.value->token), "bank.conflict"));
    CHECK(hasCode(a.saveSlot(overwrite), "bank.conflict"));
    CHECK(a.readSlot(40).value->preset.graph.nodes[0].gain == .7f);
}

BESSEL_TEST(preset_bank_same_content_replacement_changes_token_and_blocks_aba, "preset_bank") {
    BankDirectory d; PresetBank bank(d.path());
    auto r = request(0); auto a = bank.saveSlot(r); CHECK(a);
    r.expected = a.value->token; r.replaceOccupied = true;
    auto b = bank.saveSlot(r); CHECK(b);
    CHECK(a.value->token.contentHash == b.value->token.contentHash);
    CHECK(a.value->token != b.value->token);
    CHECK(hasCode(bank.saveSlot(r), "bank.conflict"));
    r.expected = b.value->token; r.preset = bankPreset(.8f);
    auto c = bank.saveSlot(r); CHECK(c);
    r.expected = c.value->token; r.preset = bankPreset();
    auto again = bank.saveSlot(r); CHECK(again);
    CHECK(again.value->token.contentHash == a.value->token.contentHash);
    CHECK(hasCode(bank.readSlot(0, a.value->token), "bank.conflict"));
}

BESSEL_TEST(preset_bank_two_objects_merge_changes_to_other_slots, "preset_bank") {
    BankDirectory d; PresetBank a(d.path()), b(d.path()); CHECK(a.refresh()); CHECK(b.refresh());
    auto x = a.saveSlot(request(40)); CHECK(x);
    auto y = b.saveSlot(request(119)); CHECK(y);
    CHECK(y.value->snapshot.revision == 2);
    CHECK(y.value->snapshot.slots[40]->token == x.value->token);
    CHECK(a.readSlot(119)); CHECK(b.readSlot(40));
}

BESSEL_TEST(preset_bank_two_processes_merge_different_slots, "preset_bank") {
    BankDirectory d; CHECK(PresetBank(d.path()).refresh());
    auto [a, b] = processWriters(d.path(), 40, 119); CHECK(a == 10); CHECK(b == 10);
    PresetBank reader(d.path()); CHECK(reader.readSlot(40)); CHECK(reader.readSlot(119));
    CHECK(reader.refresh().value->revision == 2);
}

BESSEL_TEST(preset_bank_two_processes_same_slot_conflict, "preset_bank") {
    BankDirectory d; CHECK(PresetBank(d.path()).refresh());
    auto [a, b] = processWriters(d.path(), 40, 40);
    CHECK((a == 10 && b == 11) || (a == 11 && b == 10));
    CHECK(PresetBank(d.path()).refresh().value->revision == 1);
}

BESSEL_TEST(preset_bank_lock_is_bounded_and_reports_busy, "preset_bank") {
    BankDirectory d; PresetBank bank(d.path()); CHECK(bank.refresh());
    const int fd = ::open((d.path() / ".bessel-bank.lock").c_str(), O_RDWR); CHECK(fd >= 0);
    CHECK(::flock(fd, LOCK_EX | LOCK_NB) == 0);
    const auto start = std::chrono::steady_clock::now();
    auto busy = bank.saveSlot(request(0));
    const auto elapsed = std::chrono::steady_clock::now() - start;
    CHECK(hasCode(busy, "bank.busy")); CHECK(elapsed < std::chrono::seconds(2));
    CHECK(::flock(fd, LOCK_UN) == 0); CHECK(::close(fd) == 0);
    CHECK(bank.saveSlot(request(0)));
}

BESSEL_TEST(preset_bank_index_corruption_and_unknown_version_never_become_empty, "preset_bank") {
    BankDirectory d; PresetBank bank(d.path()); CHECK(bank.saveSlot(request(0)));
    const auto original = readBytes(indexPath(d)); CHECK(original.size() > 76);
    for (const auto offset : {0u, 20u, 80u}) {
        auto damaged = original; damaged[offset] ^= 1; writeBytes(indexPath(d), damaged);
        CHECK(!bank.refresh()); CHECK(!bank.readSlot(0)); CHECK(!bank.saveSlot(request(1)));
        CHECK(readBytes(indexPath(d)) == damaged);
    }
    auto version = original; version[8] = 99; writeBytes(indexPath(d), version);
    CHECK(hasCode(bank.refresh(), "bank.version")); CHECK(!bank.saveSlot(request(1)));
    writeBytes(indexPath(d), std::string(maxPresetBankIndexBytes + 1, 'x'));
    CHECK(!bank.refresh()); CHECK(!bank.saveSlot(request(1)));
    writeBytes(indexPath(d), original.substr(0, original.size() - 1)); CHECK(!bank.refresh());
}

BESSEL_TEST(preset_bank_missing_index_in_existing_library_is_damage, "preset_bank") {
    BankDirectory d; PresetBank bank(d.path()); CHECK(bank.refresh());
    CHECK(std::filesystem::remove(indexPath(d)));
    CHECK(!bank.refresh()); CHECK(!bank.saveSlot(request(0)));
    CHECK(!std::filesystem::exists(indexPath(d)));
}

BESSEL_TEST(preset_bank_missing_corrupt_oversized_blob_preserves_index, "preset_bank") {
    BankDirectory d; PresetBank bank(d.path()); auto saved = bank.saveSlot(request(0)); CHECK(saved);
    const auto index = readBytes(indexPath(d)), original = readBytes(blobPath(d, saved.value->token));
    CHECK(std::filesystem::remove(blobPath(d, saved.value->token))); CHECK(!bank.readSlot(0));
    writeBytes(blobPath(d, saved.value->token), "bad"); CHECK(!bank.readSlot(0));
    CHECK(!bank.saveSlot(request(1))); // Existing same-hash file must never be overwritten.
    CHECK(readBytes(blobPath(d, saved.value->token)) == "bad");
    writeBytes(blobPath(d, saved.value->token), std::string(maxStateBytes + 1, 'x'));
    CHECK(!bank.readSlot(0));
    writeBytes(blobPath(d, saved.value->token), original); CHECK(bank.readSlot(0));
    CHECK(readBytes(indexPath(d)) == index);
}

BESSEL_TEST(preset_bank_blob_and_index_failures_preserve_previous_commit, "preset_bank") {
    BankDirectory d; PresetBank bank(d.path()); auto first = bank.saveSlot(request(0)); CHECK(first);
    const auto before = readBytes(indexPath(d));
    for (const auto failure : {AtomicSaveFailure::duringWrite, AtomicSaveFailure::beforeRename,
                              AtomicSaveFailure::rename}) {
        for (const bool blob : {true, false}) {
            auto r = request(0, "replacement", .7f); r.expected = first.value->token; r.replaceOccupied = true;
            if (blob) r.options.blobFailure = failure; else r.options.indexFailure = failure;
            CHECK(!bank.saveSlot(r)); CHECK(readBytes(indexPath(d)) == before);
            CHECK(bank.readSlot(0, first.value->token));
        }
    }
    auto r = request(0, "replacement", .7f); r.expected = first.value->token; r.replaceOccupied = true;
    CHECK(bank.saveSlot(r)); CHECK(bank.readSlot(0).value->preset.graph.nodes[0].gain == .7f);
}

BESSEL_TEST(preset_bank_duplicate_payload_has_one_blob_and_independent_names, "preset_bank") {
    BankDirectory d; PresetBank bank(d.path());
    auto a = bank.saveSlot(request(0, "A")); CHECK(a);
    auto b = bank.saveSlot(request(119, "B")); CHECK(b);
    CHECK(a.value->token.contentHash == b.value->token.contentHash);
    unsigned count = 0; for (const auto &file : std::filesystem::directory_iterator(d.path() / "blobs")) {
        CHECK(file.path().extension() == ".preset"); ++count;
    }
    CHECK(count == 1); CHECK(bank.readSlot(0).value->name == "A"); CHECK(bank.readSlot(119).value->name == "B");
}

BESSEL_TEST(preset_bank_invalid_preset_is_rejected_before_any_commit, "preset_bank") {
    BankDirectory d; PresetBank bank(d.path()); CHECK(bank.refresh()); const auto before = readBytes(indexPath(d));
    auto r = request(0); r.preset.graph.rigId = std::string(maxStateBytes + 1, 'x');
    CHECK(!bank.saveSlot(r)); CHECK(readBytes(indexPath(d)) == before);
    r = request(0); r.preset.graph.nodes.push_back(r.preset.graph.nodes[0]);
    CHECK(!bank.saveSlot(r)); CHECK(readBytes(indexPath(d)) == before);
}

BESSEL_TEST(preset_bank_all_120_positions_accept_maximum_length_names, "preset_bank") {
    BankDirectory d; PresetBank bank(d.path());
    const std::string name(256, 'x');
    for (std::uint32_t slot = 0; slot < presetBankSlotCount; ++slot) CHECK(bank.saveSlot(request(slot, name)));
    auto snapshot = bank.refresh(); CHECK(snapshot); CHECK(snapshot.value->revision == 120);
    for (std::uint32_t slot = 0; slot < presetBankSlotCount; ++slot) {
        CHECK(snapshot.value->slots[slot]); CHECK(snapshot.value->slots[slot]->name == name);
        CHECK(snapshot.value->slots[slot]->token.revision == slot + 1);
    }
    CHECK(readBytes(indexPath(d)).size() <= maxPresetBankIndexBytes);
}

BESSEL_TEST(preset_bank_checks_index_structure_after_a_valid_checksum, "preset_bank") {
    BankDirectory d; PresetBank bank(d.path()); CHECK(bank.saveSlot(request(0)));
    const auto original = readBytes(indexPath(d));
    // v1 layout: header76, bankRevision8, count4, occupied1, entryRevision8,
    // contentHash64, nameLength4, name. These mutations bypass the checksum
    // guard so the bounded structural parser must reject them independently.
    for (const auto [offset, replacement] : {std::pair{84u, char(119)}, {88u, char(2)},
             {89u, char(0)}, {97u, 'z'}, {161u, char(0)}, {165u, '\n'}, {76u, char(2)}}) {
        auto bytes = original; CHECK(offset < bytes.size()); bytes[offset] = replacement;
        bytes.replace(12, 64, sha256(std::string_view(bytes).substr(76)));
        writeBytes(indexPath(d), bytes);
        CHECK(!bank.refresh()); CHECK(!bank.saveSlot(request(1)));
        CHECK(readBytes(indexPath(d)) == bytes);
    }
    auto trailing = original + "unexpected";
    trailing.replace(12, 64, sha256(std::string_view(trailing).substr(76)));
    writeBytes(indexPath(d), trailing); CHECK(!bank.refresh());
}

BESSEL_TEST(preset_bank_payload_must_decode_even_when_content_hash_matches, "preset_bank") {
    BankDirectory d; PresetBank bank(d.path()); auto saved = bank.saveSlot(request(0)); CHECK(saved);
    auto index = readBytes(indexPath(d));
    const std::string unsupported = "not a versioned preset";
    const auto hash = sha256(unsupported);
    writeBytes(d.path() / "blobs" / (hash + ".preset"), unsupported);
    const auto position = index.find(saved.value->token.contentHash, 76); CHECK(position != std::string::npos);
    index.replace(position, 64, hash);
    index.replace(12, 64, sha256(std::string_view(index).substr(76)));
    writeBytes(indexPath(d), index);
    CHECK(bank.refresh()); // Metadata is readable; selected content is not.
    CHECK(hasCode(bank.readSlot(0), "bank.blob"));
    CHECK(readBytes(indexPath(d)) == index);
}

BESSEL_TEST(preset_bank_first_save_failure_retains_readable_empty_library, "preset_bank") {
    BankDirectory d; PresetBank bank(d.path());
    auto r = request(0); r.options.indexFailure = AtomicSaveFailure::beforeRename;
    CHECK(!bank.saveSlot(r));
    auto empty = bank.refresh(); CHECK(empty); CHECK(empty.value->revision == 0); CHECK(!empty.value->slots[0]);
    CHECK(std::filesystem::exists(blobPath(d, {1, sha256(*encodePreset(r.preset).value)})));
    CHECK(bank.saveSlot(request(0))); CHECK(bank.readSlot(0));
}

BESSEL_TEST(preset_bank_nonregular_blob_is_rejected_without_waiting_for_a_writer, "preset_bank") {
    BankDirectory d; PresetBank bank(d.path()); auto saved = bank.saveSlot(request(0)); CHECK(saved);
    const auto path = blobPath(d, saved.value->token);
    CHECK(std::filesystem::remove(path)); CHECK(::mkfifo(path.c_str(), 0600) == 0);
    const auto child = ::fork(); CHECK(child >= 0);
    if (child == 0) ::_exit(hasCode(PresetBank(d.path()).readSlot(0), "bank.blob") ? 0 : 1);
    int status{}; bool exited = false;
    for (unsigned attempt = 0; attempt < 50; ++attempt) {
        const auto result = ::waitpid(child, &status, WNOHANG);
        if (result == child) { exited = true; break; }
        CHECK(result == 0); std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if (!exited) { ::kill(child, SIGKILL); CHECK(::waitpid(child, &status, 0) == child); }
    CHECK(exited); CHECK(WIFEXITED(status)); CHECK(WEXITSTATUS(status) == 0);
}

BESSEL_TEST(preset_bank_revision_exhaustion_preserves_index_and_blob_set, "preset_bank") {
    BankDirectory d; PresetBank bank(d.path()); CHECK(bank.saveSlot(request(0)));
    auto index = readBytes(indexPath(d));
    // A valid final revision remains readable, but another commit must not wrap.
    for (const auto offset : {76u, 89u}) index.replace(offset, 8, std::string(8, char(0xff)));
    index.replace(12, 64, sha256(std::string_view(index).substr(76)));
    writeBytes(indexPath(d), index);
    auto snapshot = bank.refresh(); CHECK(snapshot); CHECK(snapshot.value->revision == UINT64_MAX);
    CHECK(bank.readSlot(0, snapshot.value->slots[0]->token));
    CHECK(hasCode(bank.saveSlot(request(1, "would create new blob", .8f)), "bank.revision"));
    CHECK(readBytes(indexPath(d)) == index);
    unsigned count = 0; for (const auto &file : std::filesystem::directory_iterator(d.path() / "blobs")) {
        CHECK(file.path().extension() == ".preset"); ++count;
    }
    CHECK(count == 1);
}
