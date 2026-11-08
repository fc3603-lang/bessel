#include "bessel/application/rig_service.hpp"
#include "bessel/persistence/state_codec.hpp"
#include <array>
#include <bit>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using namespace bessel;
void require(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}
template <class T> T take(CodecResult<T> result) {
    if (!result)
        throw std::runtime_error(result.diagnostics.empty() ? "state operation failed"
                                                            : result.diagnostics.front().message);
    return std::move(*result.value);
}
std::string quote(std::string_view value) {
    constexpr char hex[] = "0123456789abcdef";
    std::string result = "\"";
    for (unsigned char c : value) {
        if (c == '"' || c == '\\') {
            result += '\\';
            result += static_cast<char>(c);
        } else if (c < 32) {
            result += "\\u00";
            result += hex[c >> 4];
            result += hex[c & 15];
        } else
            result += static_cast<char>(c);
    }
    return result + '"';
}
std::array<float, 128> render(RealtimeEngine &engine) {
    std::array<float, 128> input{}, output{};
    input.fill(1);
    const float *in[] = {input.data()};
    float *out[] = {output.data()};
    engine.process({in, out, 128});
    engine.process({in, out, 128});
    return output;
}
std::string samples(const std::array<float, 128> &audio) {
    std::string result;
    result.reserve(audio.size() * 4);
    for (float value : audio) {
        const auto bits = std::bit_cast<std::uint32_t>(value);
        for (unsigned n = 0; n < 4; ++n)
            result.push_back(static_cast<char>((bits >> (8 * n)) & 255));
    }
    return result;
}
void save(const std::filesystem::path &path, std::string_view bytes) {
    const auto errors = atomicSave(path, bytes);
    if (!errors.empty())
        throw std::runtime_error(errors.front().message);
}
std::string read(const std::filesystem::path &path) {
    const auto count = std::filesystem::file_size(path);
    require(count <= maxStateBytes, "state too large");
    std::string bytes(static_cast<std::size_t>(count), '\0');
    std::ifstream input(path, std::ios::binary);
    input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    require(input.good(), "cannot read complete state");
    return bytes;
}
RigPreset fixture() {
    RigPreset p;
    p.graph.rigId = "state-fixture";
    p.graph.nodes = {{"i", "utility.input"},
                     {"g", "utility.gain"},
                     {"h", "utility.gain"},
                     {"o", "utility.output"}};
    p.graph.nodes[1].gain = .25f;
    p.graph.nodes[2].gain = .5f;
    p.graph.connections = {
        {"i", "out", "g", "in"}, {"g", "out", "h", "in"}, {"h", "out", "o", "in"}};
    p.controls.scenes = {{"A", {{{"g", "gain"}, .25f}, {{"h", "gain"}, .5f}}, {}},
                         {"B", {{{"g", "gain"}, .75f}, {{"h", "gain"}, .4f}}, {}}};
    p.controls.defaultScene = "A";
    p.controls.stomps = {{"bypass", {{{"g", "bypass"}, 1}}, true}};
    p.controls.macros = {{"gain-macro", {{{"g", "gain"}, 0, 1, 1}}}};
    return p;
}
DawState state(RealtimeEngine &engine) {
    auto value = engine.readDawState();
    require(value.has_value(), "no published applied state");
    return std::move(*value);
}
void post(RealtimeEngine &e, ControlCommand c) {
    c.generation = e.readApplied().generation;
    require(e.postControl(std::move(c)).outcome == ControlOutcome::accepted,
            "control was not accepted");
}
void report(const DawState &s, const std::array<float, 128> &audio) {
    require(s.applied.state.macros.size() == 1, "fixture macro readback missing");
    const auto &macro = s.applied.state.macros.front();
    std::cout << "{\"rigId\":" << quote(s.committed.graph.rigId)
              << ",\"scene\":" << quote(s.applied.state.sceneId)
              << ",\"generation\":" << s.applied.generation
              << ",\"controlRevision\":" << s.applied.controlRevision
              << ",\"macroHasValue\":" << (macro.hasValue ? "true" : "false")
              << ",\"macroPosition\":" << macro.position
              << ",\"frames\":128,\"sampleRate\":48000,\"channels\":1,\"pendingDraftApplied\":"
              << (s.committed.graph.rigId == "pending-draft" ? "true" : "false")
              << ",\"samplesSha256\":" << quote(sha256(samples(audio))) << "}\n";
}
void createFixture(const std::filesystem::path &directory) {
    RealtimeEngine engine;
    std::vector<RigService::Task> jobs;
    RigService service(engine, [&](auto task) { jobs.push_back(std::move(task)); });
    auto p = fixture();
    require(service.beginPreset(p, {}, 1).outcome == RequestOutcome::accepted,
            "fixture request failed");
    jobs.back()();
    render(engine);
    ControlCommand c;
    c.sequence = 1;
    c.kind = ControlCommandKind::scene;
    c.id = "B";
    post(engine, c);
    c = {};
    c.sequence = 2;
    c.kind = ControlCommandKind::macro;
    c.id = "gain-macro";
    c.value = .3f;
    post(engine, c);
    c = {};
    c.sequence = 3;
    c.kind = ControlCommandKind::bindHost;
    c.hostSlot = 7;
    c.address = {"g", "gain"};
    c.value = .5625f;
    post(engine, c);
    c = {};
    c.sequence = 4;
    c.kind = ControlCommandKind::stomp;
    c.id = "bypass";
    c.value = 1;
    post(engine, c);
    const auto audio = render(engine);
    auto committed = state(engine);
    auto draft = p;
    draft.graph.rigId = "pending-draft";
    draft.graph.nodes[1].gain = 9;
    draft.controls.scenes[0].values[0].value = 9;
    const auto pending = service.beginPreset(draft, {}, 2);
    require(pending.outcome == RequestOutcome::accepted, "pending draft failed");
    committed =
        makeDawState(committed.committed, committed.applied, service.readDraft(pending.ticket));
    std::filesystem::create_directories(directory);
    save(directory / "committed.daw", take(encodeDawState(committed)));
    save(directory / "saved.preset",
         take(encodePreset(makePresetForSave(committed.committed, committed.applied))));
    save(directory / "source.f32", samples(audio));
    report(committed, audio);
}
void restore(const std::filesystem::path &input, const std::filesystem::path &output) {
    const auto bytes = read(input);
    require(bytes.size() > 8, "state header missing");
    RealtimeEngine engine;
    RigService service(engine, [](auto task) { task(); });
    BeginResult request;
    if (bytes[8] == 'D')
        request = service.beginRestore(take(decodeDawState(bytes)), {}, 1);
    else
        request = service.beginPreset(take(decodePreset(bytes)), {}, 1);
    require(request.outcome == RequestOutcome::accepted, "restore request rejected");
    if (service.readRequest(request.ticket).state == RequestState::rejected) {
        const auto error = service.readRequest(request.ticket).diagnostics;
        throw std::runtime_error(error.empty() ? "preparation rejected" : error.front().message);
    }
    const auto audio = render(engine);
    const auto applied = state(engine);
    save(output, samples(audio));
    report(applied, audio);
}
} // namespace
int main(int argc, char **argv) {
    try {
        if (argc == 3 && std::string_view(argv[1]) == "--fixture")
            createFixture(argv[2]);
        else if (argc == 4 && std::string_view(argv[1]) == "--restore")
            restore(argv[2], argv[3]);
        else
            throw std::runtime_error(
                "usage: bessel_state_probe --fixture DIRECTORY | --restore STATE OUTPUT.f32");
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "state probe: " << error.what() << '\n';
        return 1;
    }
}
