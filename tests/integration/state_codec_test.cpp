#include "bessel/persistence/state_codec.hpp"
#include "support/test_harness.hpp"
#include <bit>
#include <atomic>
#include <chrono>
#include <fstream>
#include <limits>
#include <thread>
using namespace bessel;
namespace {
class OwnedTemporaryDirectory {
  public:
    OwnedTemporaryDirectory() {
        static std::atomic<std::uint64_t> serial{0};
        const auto parent = std::filesystem::temp_directory_path();
        for (unsigned attempt = 0; attempt < 128; ++attempt) {
            const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
            auto candidate =
                parent / ("bessel-m3-state-owned-" + std::to_string(tick) + "-" +
                          std::to_string(serial.fetch_add(1, std::memory_order_relaxed)));
            std::error_code error;
            if (std::filesystem::create_directory(candidate, error)) {
                directory_ = std::move(candidate);
                return;
            }
            if (error && error != std::errc::file_exists)
                throw std::filesystem::filesystem_error("create owned test directory", candidate,
                                                        error);
        }
        throw std::runtime_error("owned test directory collision limit exceeded");
    }
    ~OwnedTemporaryDirectory() noexcept {
        if (!directory_.empty()) {
            try {
                std::error_code ignored;
                std::filesystem::remove_all(directory_, ignored);
            } catch (...) {
                // Cleanup must not replace an active assertion exception.
            }
        }
    }
    OwnedTemporaryDirectory(const OwnedTemporaryDirectory &) = delete;
    OwnedTemporaryDirectory &operator=(const OwnedTemporaryDirectory &) = delete;
    const std::filesystem::path &path() const noexcept { return directory_; }

  private:
    // Set only after exclusive create_directory succeeds; existing paths are never owned.
    std::filesystem::path directory_;
};
RigPreset fixture() {
    RigPreset p;
    p.graph.rigId = "测试 \"rig\"";
    p.graph.nodes = {{"g", "utility.gain", 2, 3, 0.5f, {.3f, .8f}, 12, 17, -4}};
    p.controls.baseValues = {{{"g", "gain"}, .5f}};
    p.controls.scenes = {{"A",
                          {{{"g", "gain"}, .8f}},
                          {{"pedal", "p", {{"g", "gain"}, 0, 1, 2}, "", TakeoverPolicy::hold}}}};
    p.controls.defaultScene = "A";
    p.controls.hostSlots = {{3, {"g", "gain"}, .7f, true}};
    p.controls.macros = {{"m", {{{"g", "gain"}, 0, 1, 1}}}};
    p.controls.stomps = {{"s", {{{"g", "bypass"}, 1}}, true}};
    return p;
}
std::string read(const std::filesystem::path &p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
} // namespace
BESSEL_TEST(state_full_roundtrip_and_integrity, "state") {
    auto p = fixture();
    auto e = encodePreset(p);
    CHECK(e);
    auto d = decodePreset(*e.value);
    CHECK(d);
    CHECK(d.value->graph.rigId == p.graph.rigId);
    CHECK(d.value->modules.size() == 1);
    auto &n = d.value->graph.nodes[0];
    CHECK(n.channels == 2);
    CHECK(n.interfaceChannel == 3);
    CHECK(n.gain == .5f);
    CHECK(n.mixGains[0] == .3f);
    CHECK(n.mixGains[1] == .8f);
    CHECK(n.delayFrames == 12);
    CHECK(n.algorithmLatencyFrames == 17);
    CHECK(n.layoutSlot == -4);
    CHECK(encodePreset(*d.value).value == e.value);
    for (std::size_t i : {0u, 12u, 50u}) {
        auto bad = *e.value;
        bad[i] ^= 1;
        CHECK(!decodePreset(bad));
    }
    CHECK(!decodePreset(e.value->substr(0, e.value->size() - 1)));
    CHECK(!decodePreset(std::string(maxStateBytes + 1, 'x')));
    auto bad = p;
    bad.graph.nodes[0].gain = std::numeric_limits<float>::quiet_NaN();
    CHECK(!encodePreset(bad));
    bad = p;
    bad.graph.rigId = "\xc0\xaf";
    CHECK(!encodePreset(bad));
    bad = p;
    bad.graph.nodes.push_back(bad.graph.nodes[0]);
    CHECK(!encodePreset(bad));
    bad = p;
    bad.graph.connections = {{"g", "out", "g", "in", static_cast<PortKind>(42)}};
    CHECK(!encodePreset(bad));
    bad = p;
    bad.controls.scenes[0].bindings[0].takeover = static_cast<TakeoverPolicy>(99);
    CHECK(!encodePreset(bad));
    bad = p;
    bad.controls.macros[0].targets.resize(maxStateItems + 1);
    CHECK(!encodePreset(bad));
}
BESSEL_TEST(state_save_daw_capture_applied_only, "state") {
    auto p = fixture();
    ControlFrame f;
    f.generation = 7;
    f.controlRevision = 9;
    f.lastSequence = 11;
    f.document = p.controls;
    f.document.baseValues[0].value = .6f;
    f.state.sceneId = "A";
    f.state.parameters = {{{"g", "gain"}, .6f, .2f, .8f, ControlSource::stomp}};
    f.state.bindings = {{"pedal", {"g", "gain"}, TakeoverState::waiting, .4f, .1f}};
    f.state.sources = {{"p", .1f, true}};
    f.state.stomps = {{"s", true}};
    auto save = makePresetForSave(p, f);
    CHECK(save.graph.nodes[0].gain == .6f);
    CHECK(save.controls.baseValues[0].value == .6f);
    CHECK(p.graph.nodes[0].gain == .5f);
    auto cap = captureCurrentSound(p, f);
    CHECK(cap.graph.nodes[0].gain == .2f);
    CHECK(cap.controls.baseValues[0].value == .2f);
    auto daw = makeDawState(p, f, p);
    auto bytes = encodeDawState(daw);
    CHECK(bytes);
    auto d = decodeDawState(*bytes.value);
    CHECK(d);
    CHECK(d.value->applied.generation == 7);
    CHECK(d.value->applied.controlRevision == 9);
    CHECK(d.value->applied.state.parameters[0].effectiveValue == .2f);
    CHECK(d.value->applied.state.stomps[0].active);
    CHECK(d.value->recoveryDraft);
    CHECK(encodeDawState(*d.value).value == bytes.value);
}
BESSEL_TEST(state_identity_import_undo, "state") {
    auto p = fixture();
    auto moved = moveNode(p, "g", 4);
    CHECK(moved);
    CHECK(moved.value->graph.nodes[0].instanceId == "g");
    auto copy = copyNode(p, "g", "copy");
    CHECK(copy);
    CHECK(copy.value->graph.nodes.size() == 2);
    CHECK(copy.value->controls.baseValues.back().address.instanceId == "copy");
    CHECK(copy.value->controls.hostSlots.size() == 1);
    CHECK(!copyNode(p, "g", "g"));
    auto del = deleteNode(p, "g");
    CHECK(del);
    CHECK(del.value->graph.nodes.empty());
    CHECK(del.value->controls.hostSlots[0].address.instanceId == "g");
    CHECK(p.graph.nodes.size() == 1);
    auto incoming = *copy.value;
    incoming.controls.hostSlots = {{2, {"copy", "gain"}, .3f, true}};
    CHECK(importPreset(incoming, p).controls.hostSlots[0].slot == 3);
    CHECK(importPreset(incoming, p, true).controls.hostSlots[0].slot == 2);
}
BESSEL_TEST(state_sha_assets_atomic_real_readback, "state") {
    CHECK(sha256("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    OwnedTemporaryDirectory temporary;
    const auto &dir = temporary.path();
    auto file = dir / "state";
    CHECK(atomicSave(file, "original").empty());
    CHECK(read(file) == "original");
    for (auto failure : {AtomicSaveFailure::duringWrite, AtomicSaveFailure::beforeRename,
                         AtomicSaveFailure::rename}) {
        CHECK(!atomicSave(file, "replacement", {failure, std::nullopt}).empty());
        CHECK(read(file) == "original");
        CHECK(!atomicSave(dir / "absent", "replacement", {failure, std::nullopt}).empty());
        CHECK(!std::filesystem::exists(dir / "absent"));
    }
    CHECK(!atomicSave(dir / "missing" / "x", "x").empty());
    auto p = fixture();
    p.assets = {{"g", file.string(), sha256("original")}};
    CHECK(validateAssets(p).empty());
    p.assets[0].sha256 = sha256("wrong");
    CHECK(!validateAssets(p).empty());
    p.assets[0].path = (dir / "absent").string();
    CHECK(!validateAssets(p).empty());
    bool savedA{}, savedB{};
    std::jthread a([&] { savedA = atomicSave(dir / "a", "a").empty(); });
    std::jthread b([&] { savedB = atomicSave(dir / "b", "b").empty(); });
    a.join();
    b.join();
    CHECK(savedA);
    CHECK(savedB);
    CHECK(read(dir / "a") == "a");
    CHECK(read(dir / "b") == "b");
    CHECK(std::distance(std::filesystem::directory_iterator(dir), {}) == 3);
}
BESSEL_TEST(state_capture_updates_active_scene_without_mutating_original, "state") {
    auto p = fixture();
    ControlFrame f;
    f.document = p.controls;
    f.state.sceneId = "A";
    f.state.parameters = {{{"g", "gain"}, .5f, .2f, .8f, ControlSource::host}};
    auto copy = captureCurrentSound(p, f);
    CHECK(copy.controls.scenes[0].values[0].value == .2f);
    CHECK(p.controls.scenes[0].values[0].value == .8f);
}
BESSEL_TEST(state_rejects_duplicate_readback_and_null_identifiers, "state") {
    auto p = fixture();
    auto f = ControlFrame{};
    f.document = p.controls;
    f.state.sources = {{"p", .2f, true}, {"p", .4f, true}};
    CHECK(!encodeDawState(makeDawState(p, f)));
    p.graph.nodes[0].instanceId = std::string("bad\0id", 6);
    CHECK(!encodePreset(p));
}
BESSEL_TEST(state_checked_payload_rejects_hostile_decode_before_allocation, "state") {
    auto p = fixture();
    auto encoded = encodePreset(p);
    CHECK(encoded);
    auto resign = [](std::string bytes) {
        bytes.replace(10, 64, sha256(std::string_view(bytes).substr(74)));
        return bytes;
    };
    auto bad = *encoded.value;
    bad[74] = static_cast<char>(currentPresetSchema + 1); // a future schema
    CHECK(!decodePreset(resign(bad)));
    bad = *encoded.value;
    bad[82] = static_cast<char>(0xff);
    CHECK(!decodePreset(resign(bad)));
    bad = *encoded.value;
    auto count = 82 + p.graph.rigId.size();
    for (unsigned i = 0; i < 4; ++i)
        bad[count + i] = static_cast<char>(0xff);
    CHECK(!decodePreset(resign(bad)));
    bad = *encoded.value;
    bad += 'x';
    CHECK(!decodePreset(resign(bad)));
    bad = *encoded.value;
    bad[9] = 2;
    CHECK(!decodePreset(bad));
}
BESSEL_TEST(state_canonicalization_and_macro_fanout_budget, "state") {
    RigPreset p;
    p.graph.rigId = "r";
    for (unsigned i = 0; i < 8193; ++i)
        p.graph.nodes.push_back({"n" + std::to_string(i), "utility.gain"});
    CHECK(!validatePreset(p));
}
BESSEL_TEST(state_macro_fanout_budget, "state") {
    auto p = fixture();
    p.controls.macros[0].targets.resize(128, p.controls.macros[0].targets[0]);
    p.controls.scenes[0].bindings.clear();
    for (unsigned i = 0; i < 129; ++i)
        p.controls.scenes[0].bindings.push_back({"b" + std::to_string(i),
                                                 "source" + std::to_string(i),
                                                 {},
                                                 "m",
                                                 TakeoverPolicy::pickup});
    CHECK(!encodePreset(p));
}

BESSEL_TEST(state_atomic_preserves_foreign_colliding_temporary_file, "state") {
    OwnedTemporaryDirectory temporary;
    const auto &dir = temporary.path();
    auto dest = dir / "state";
    auto foreign = dir / "state.bessel-tmp-42-0";
    {
        std::ofstream out(foreign);
        out << "foreign-owned";
    }
    CHECK(atomicSave(dest, "new", {AtomicSaveFailure::none, 42}).empty());
    CHECK(read(dest) == "new");
    CHECK(read(foreign) == "foreign-owned");
    // The deterministic nonce seam must actually exercise EEXIST before retry.
    CHECK(!std::filesystem::exists(dir / "state.bessel-tmp-42-1"));
    for (unsigned i = 1; i < 128; ++i) {
        std::ofstream out(dir / ("state.bessel-tmp-42-" + std::to_string(i)));
        out << "foreign-owned";
    }
    CHECK(!atomicSave(dest, "changed", {AtomicSaveFailure::none, 42}).empty());
    CHECK(read(dest) == "new");
}

BESSEL_TEST(state_sha_long_standard_vectors, "state") {
    CHECK(sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(sha256(std::string(1000000, 'a')) ==
          "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

BESSEL_TEST(state_copy_reserves_orphan_identities_and_generates_distinct_ids, "state") {
    auto p = fixture();
    p.controls.hostSlots.push_back({9, {"orphan", "gain"}, .6f, true});
    CHECK(!copyNode(p, "g", "orphan"));
    auto a = copyNode(p, "g");
    auto b = copyNode(p, "g");
    CHECK(a);
    CHECK(b);
    CHECK(a.value->graph.nodes.back().instanceId != b.value->graph.nodes.back().instanceId);
    CHECK(a.value->graph.nodes.back().instanceId != "g");
}

BESSEL_TEST(state_orphan_host_target_validity_survives_persistence_and_identity, "state") {
    auto p = fixture();
    p.controls.hostSlots[0].address = {"missing-node", "gain"};
    p.controls.hostSlots[0].targetValid = false;
    auto validated = validatePreset(p);
    CHECK(validated);
    CHECK(!validated.value->controls.hostSlots[0].targetValid);
    auto bytes = encodePreset(p);
    CHECK(bytes);
    auto decoded = decodePreset(*bytes.value);
    CHECK(decoded);
    CHECK(!decoded.value->controls.hostSlots[0].targetValid);
    CHECK(decoded.value->controls.hostSlots[0].address.instanceId == "missing-node");
    ControlFrame frame;
    frame.generation = 41;
    frame.document = p.controls;
    auto dawBytes = encodeDawState(makeDawState(p, frame));
    CHECK(dawBytes);
    auto daw = decodeDawState(*dawBytes.value);
    CHECK(daw);
    CHECK(!daw.value->committed.controls.hostSlots[0].targetValid);
    CHECK(!daw.value->applied.document.hostSlots[0].targetValid);
    auto incoherent = makeDawState(p, frame);
    incoherent.committed.controls.hostSlots[0].targetValid = true;
    CHECK(!encodeDawState(incoherent));
    auto copied = copyNode(p, "g", "copied");
    CHECK(copied);
    CHECK(copied.value->controls.hostSlots.size() == 1);
    CHECK(!copied.value->controls.hostSlots[0].targetValid);
    auto incoming = fixture();
    CHECK(incoming.controls.hostSlots[0].targetValid);
    CHECK(!importPreset(incoming, p).controls.hostSlots[0].targetValid);
    CHECK(!importPreset(p, incoming, true).controls.hostSlots[0].targetValid);
}

BESSEL_TEST(state_daw_macro_readback_roundtrip_and_rig_exclusion, "state") {
    auto p = fixture();
    ControlFrame frame;
    frame.generation = 41;
    frame.controlRevision = 7;
    frame.document = p.controls;
    // Definition matching is the control compiler's job; both IDs are
    // structurally valid.
    frame.state.macros = {{"m", .75f, true}, {"unset/macro", .25f, false}};
    auto bytes = encodeDawState(makeDawState(p, frame));
    CHECK(bytes);
    auto decoded = decodeDawState(*bytes.value);
    CHECK(decoded);
    CHECK(decoded.value->applied.state.macros.size() == 2);
    CHECK(decoded.value->applied.state.macros[0].id == "m");
    CHECK(decoded.value->applied.state.macros[0].position == .75f);
    CHECK(decoded.value->applied.state.macros[0].hasValue);
    CHECK(decoded.value->applied.state.macros[1].id == "unset/macro");
    CHECK(decoded.value->applied.state.macros[1].position == .25f);
    CHECK(!decoded.value->applied.state.macros[1].hasValue);
    CHECK(encodeDawState(*decoded.value).value == bytes.value);
    auto ordinary = encodePreset(makePresetForSave(p, frame));
    CHECK(ordinary);
    CHECK(ordinary.value == encodePreset(p).value);
    frame.state.macros = {{"m", .1f, false}};
    CHECK(encodePreset(makePresetForSave(p, frame)).value == ordinary.value);
}

BESSEL_TEST(state_daw_macro_readback_invalid_identity_and_position_reject, "state") {
    auto p = fixture();
    ControlFrame frame;
    frame.document = p.controls;
    frame.state.macros = {{"m", .5f, true}, {"m", .6f, false}};
    CHECK(!encodeDawState(makeDawState(p, frame)));
    for (const auto &invalid : {std::string{}, std::string("bad\0id", 6), std::string("\xff", 1)}) {
        frame.state.macros = {{invalid, .5f, true}};
        CHECK(!encodeDawState(makeDawState(p, frame)));
    }
    for (float invalid : {-0.1f, 1.1f, std::numeric_limits<float>::infinity(),
                          std::numeric_limits<float>::quiet_NaN()}) {
        for (bool hasValue : {false, true}) {
            frame.state.macros = {{"m", invalid, hasValue}};
            CHECK(!encodeDawState(makeDawState(p, frame)));
        }
    }
}

BESSEL_TEST(state_daw_macro_readback_decode_rejects_out_of_range_with_valid_checksum, "state") {
    auto p = fixture();
    ControlFrame frame;
    frame.document = p.controls;
    frame.state.macros = {{"m", .5f, true}};
    auto encoded = encodeDawState(makeDawState(p, frame));
    CHECK(encoded);
    CHECK(decodeDawState(*encoded.value));
    // Macro position is immediately before hasValue and the absent recovery-draft
    // marker.
    auto bytes = *encoded.value;
    auto bits = std::bit_cast<std::uint32_t>(1.5f);
    for (unsigned i = 0; i < 4; ++i)
        bytes[bytes.size() - 6 + i] = static_cast<char>((bits >> (i * 8)) & 255);
    bytes.replace(10, 64, sha256(std::string_view(bytes).substr(74)));
    auto decoded = decodeDawState(bytes);
    CHECK(!decoded);
    CHECK(decoded.diagnostics[0].message == "invalid applied macro position");
}

BESSEL_TEST(state_owned_temporary_directory_cleans_up_after_assertion_exception, "state") {
    std::filesystem::path owned;
    bool caught{};
    try {
        OwnedTemporaryDirectory temporary;
        owned = temporary.path();
        {
            std::ofstream file(owned / "owned-file");
            file << "test-owned";
        }
        CHECK(false); // Exercise the same stack unwinding as a failing test assertion.
    } catch (const std::runtime_error &) {
        caught = true;
    }
    CHECK(caught);
    CHECK(!owned.empty());
    CHECK(!std::filesystem::exists(owned));
}
