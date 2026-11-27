#include "support/test_modules.hpp"
#include "bessel/engine/realtime_guard.hpp"
using namespace bessel;
using namespace bessel::test;
BESSEL_TEST(graph_noncommuting_order_and_layout, "graph") {
  auto reg = testRegistry();
  auto r = identity();
  auto g = node("g", "gain");
  g.gain = 2;
  auto s = node("s", "gain");
  s.typeId = "test.square";
  r.nodes.insert(r.nodes.begin() + 1, {s, g});
  r.connections = {wire("i", "g"), wire("g", "s"), wire("s", "o")};
  Engine e;
  e.prepare({});
  CHECK(e.loadRig(r, {}, reg).empty());
  checkSignal(run(e, {{0.25f, -0.5f}})[0], {0.25f, 1});
  r.connections = {wire("i", "s"), wire("s", "g"), wire("g", "o")};
  CHECK(e.loadRig(r, {}, reg).empty());
  auto expected = run(e, {{0.25f, -0.5f}})[0];
  checkSignal(expected, {0.125f, 0.5f});
  for (auto &n : r.nodes)
    n.layoutSlot = 100 - n.layoutSlot;
  std::reverse(r.nodes.begin(), r.nodes.end());
  CHECK(e.loadRig(r, {}, reg).empty());
  checkSignal(run(e, {{0.25f, -0.5f}})[0], expected);
  CHECK(!compileRig(r, {}, {}));
}
BESSEL_TEST(graph_split_merge_polarity_and_unconnected, "graph") {
  auto r = identity();
  auto m = node("m", "merge");
  m.mixGains = {0.75f, -0.25f};
  r.nodes.push_back(node("s", "split"));
  r.nodes.push_back(m);
  r.connections = {wire("i", "s"), wire("s", "m", "a", "a"),
                   wire("s", "m", "b", "b"), wire("m", "o")};
  Engine e;
  e.prepare({});
  CHECK(e.loadRig(r, {}).empty());
  checkSignal(run(e, {{1, -1, 0.25f}})[0], {0.5f, -0.5f, 0.125f});
  r.connections.clear();
  CHECK(e.loadRig(r, {}).empty());
  checkSignal(run(e, {{1, 2, 3}})[0], {0, 0, 0});
}
BESSEL_TEST(graph_explicit_channel_conversion, "graph") {
  auto r = identity(2);
  r.nodes.push_back(node("m", "stereo_to_mono"));
  r.nodes.push_back(node("s", "mono_to_stereo"));
  r.connections = {wire("i", "m"), wire("m", "s"), wire("s", "o")};
  Engine e;
  e.prepare({});
  CHECK(e.loadRig(r, {}).empty());
  auto out = run(e, {{1, 2}, {3, -2}}, 2);
  checkSignal(out[0], {2, 0});
  checkSignal(out[1], {2, 0});
  r.connections = {wire("i", "o")};
  r.nodes[1].channels = 1;
  CHECK(!e.loadRig(r, {}).empty());
}
BESSEL_TEST(graph_four_interface_routes_and_output_conflicts, "graph") {
  RigDocument r;
  for (unsigned c = 0; c < 4; ++c) {
    auto id = std::to_string(c);
    r.nodes.push_back(node("i" + id, "input", 1, c));
    r.nodes.push_back(node("o" + id, "output", 1, c));
    r.connections.push_back(wire("i" + id, "o" + id));
  }
  Engine e;
  e.prepare({});
  CHECK(e.loadRig(r, {}).empty());
  auto out = run(e, {{1, 2}, {3, 4}, {5, 6}, {7, 8}}, 4);
  for (unsigned c = 0; c < 4; ++c)
    checkSignal(out[c], {float(2 * c + 1), float(2 * c + 2)});
  r.nodes[3].interfaceChannel = 0;
  CHECK(!e.loadRig(r, {}).empty());
}
BESSEL_TEST(graph_structured_rejections, "graph") {
  auto check = [](RigDocument r, DeviceProfile d = DeviceProfile{}) {
    auto c = compileRig(r, d, {});
    CHECK(!c);
    CHECK(!c.diagnostics.empty());
    CHECK(!c.diagnostics[0].code.empty());
    CHECK(!c.diagnostics[0].message.empty());
  };
  auto r = identity();
  r.nodes.push_back(node("i", "gain"));
  check(r);
  r = identity();
  r.nodes[0].typeId = "missing";
  check(r);
  r = identity();
  r.connections[0].sourceId = "missing";
  check(r);
  r = identity();
  r.connections[0].sourcePort = "bad";
  check(r);
  r = identity();
  r.connections[0].destinationPort = "bad";
  check(r);
  r = identity();
  r.connections.push_back(r.connections[0]);
  check(r);
  r = identity();
  r.nodes[0].channels = 3;
  check(r);
  r = identity();
  r.nodes[0].channels = 2;
  check(r);
  r = identity();
  r.nodes[0].interfaceChannel = 4;
  check(r);
  DeviceProfile p;
  p.maxNodes = 1;
  check(identity(), p);
  p = {};
  p.maxConnections = 0;
  check(identity(), p);
  p = {};
  p.maxBufferSamples = 1;
  check(identity(), p);
  r = identity();
  auto d = node("d", "delay");
  d.delayFrames = 0xffffffffu;
  r.nodes.push_back(d);
  check(r);
  r = identity();
  r.nodes[0].instanceId = "";
  check(r);
}
BESSEL_TEST(graph_audio_and_sidechain_cycles, "graph") {
  auto reg = testRegistry();
  auto r = identity();
  auto a = node("a", "gain"), b = node("b", "gain");
  r.nodes.push_back(a);
  r.nodes.push_back(b);
  r.connections = {wire("a", "b"), wire("b", "a")};
  CHECK(!compileRig(r, {}, {}, reg));
  r.nodes[2].typeId = "test.sidechain";
  r.nodes[3].typeId = "test.sidechain";
  r.connections = {wire("i", "a"), wire("a", "b"),
                   wire("b", "a", "sc", "sc", PortKind::sidechain)};
  CHECK(!compileRig(r, {}, {}, reg));
  r.connections = {wire("i", "a"), wire("a", "b"),
                   wire("a", "b", "sc", "sc", PortKind::sidechain),
                   wire("b", "o")};
  Engine e;
  e.prepare({});
  CHECK(e.loadRig(r, {}, reg).empty());
  checkSignal(run(e, {{0.2f, 0.3f}})[0], {0.2f, 0.3f});
  r.connections[2].kind = PortKind::audio;
  CHECK(!compileRig(r, {}, {}, reg));
}
BESSEL_TEST(graph_audio_source_can_feed_explicit_sidechain_input, "graph") {
  auto r = identity();
  auto a = node("a", "gain"), b = node("b", "gain");
  a.typeId = b.typeId = "test.sidechain";
  r.nodes.push_back(a);
  r.nodes.push_back(b);
  r.connections = {wire("i", "a"), wire("a", "b"),
                   wire("i", "b", "out", "sc", PortKind::sidechain),
                   wire("b", "o")};
  Engine e;
  e.prepare({});
  CHECK(e.loadRig(r, {}, testRegistry()).empty());
  checkSignal(run(e, {{0.25f, -0.75f}})[0], {0.25f, -0.75f});
  r.connections[2].kind = PortKind::audio;
  CHECK(!compileRig(r, {}, {}, testRegistry()));
}

BESSEL_TEST(graph_exact_sample_budget_and_preflight_factory_guard, "graph") {
  DeviceProfile profile;
  // 8 staging channels + one mono source + one mono sink + the sink's own output
  // buffer (what the endpoint writes to the interface), each 128 frames.
  profile.maxBufferSamples = 11 * 128;
  CHECK(compileRig(identity(), profile, {}));
  --profile.maxBufferSamples;
  const auto rejected = compileRig(identity(), profile, {});
  CHECK(!rejected);
  CHECK(rejected.diagnostics[0].code == "buffer_budget");

  bool factoryCalled = false;
  auto registry = testRegistry();
  registry.add("test.never_allocate",
               [&](const NodeSpec &, const ProcessSpec &) {
                 factoryCalled = true;
                 return ModuleDefinition{};
               });
  auto rig = identity();
  auto delayed = node("oversized", "delay");
  delayed.typeId = "test.never_allocate";
  delayed.delayFrames = 0xffffffffu;
  rig.nodes.push_back(delayed);
  profile.maxDelayFrames = 0xffffffffu;
  profile.maxBufferSamples = 4096;
  CHECK(!compileRig(rig, profile, {}, registry));
  CHECK(!factoryCalled);

  auto badPort = identity();
  badPort.connections[0].destinationPort = "unknown";
  auto diagnostic = compileRig(badPort, {}, {});
  CHECK(diagnostic.diagnostics[0].nodeId == "o");
  CHECK(diagnostic.diagnostics[0].portId == "unknown");
  CHECK(diagnostic.diagnostics[0].code == "missing_port");
}

BESSEL_TEST(graph_shared_input_endpoints_are_allowed, "graph") {
  auto rig = identity();
  rig.nodes.push_back(node("same-input", "input"));
  rig.nodes.push_back(node("second-output", "output", 1, 1));
  rig.connections.push_back(wire("same-input", "second-output"));
  Engine engine;
  engine.prepare({});
  CHECK(engine.loadRig(rig, {}).empty());
  auto output = run(engine, {{0.25f, -0.75f}}, 2);
  checkSignal(output[0], {0.25f, -0.75f});
  checkSignal(output[1], output[0]);
}

// Grid cables: several cables into one audio input are summed (an FM9-style
// merge needs no Merge node), each aligned to the slowest path; one output
// may feed several inputs. A shunt carries signal through a cell unchanged.
BESSEL_TEST(graph_cables_into_one_input_are_summed_and_aligned, "graph") {
  // Two paths, x2 and x(-0.5), both into the output: 1.5x.
  auto r = identity();
  auto a = node("a", "gain"); a.gain = 2;
  auto b = node("b", "gain"); b.gain = -0.5f;
  r.nodes.insert(r.nodes.end(), {a, b, node("s", "shunt")});
  r.connections = {wire("i", "a"), wire("i", "b"), wire("a", "s"), wire("b", "s"), wire("s", "o")};
  Engine e;
  e.prepare({});
  CHECK(e.loadRig(r, {}).empty());
  checkSignal(run(e, {{1, -0.5f, 0.25f}})[0], {1.5f, -0.75f, 0.375f});
  // Straight into the output endpoint as well.
  r.connections = {wire("i", "a"), wire("i", "b"), wire("a", "o"), wire("b", "o")};
  CHECK(e.loadRig(r, {}).empty());
  checkSignal(run(e, {{1, -0.5f, 0.25f}})[0], {1.5f, -0.75f, 0.375f});
  // A path 3 frames late is matched by delaying the other: an impulse arrives
  // once, at frame 3, from both; an inverted copy cancels it completely.
  auto late = node("late", "latency"); late.algorithmLatencyFrames = 3;
  r.nodes.push_back(late);
  r.connections = {wire("i", "late"), wire("late", "o"), wire("i", "a"), wire("a", "o")};
  CHECK(e.loadRig(r, {}).empty());
  CHECK(e.latencyFrames() == 3);
  checkSignal(run(e, {{1, 0, 0, 0, 0, 0}})[0], {0, 0, 0, 3, 0, 0});
  r.nodes[2].gain = -1; // "a"
  CHECK(e.loadRig(r, {}).empty());
  e.reset();
  {
    std::vector<std::vector<float>> out(1, std::vector<float>(6, -99));
    std::vector<float> in{1, 0.5f, -1, 0, 0, 0};
    const float *ins[] = {in.data()};
    float *outs[] = {out[0].data()};
    realtime::resetCounters();
    {
      realtime::Scope audio;
      e.process({ins, outs, 6}, {});
    }
    checkSignal(out[0], {0, 0, 0, 0, 0, 0});
    CHECK(realtime::snapshot().allocations == 0); // Summing allocates nothing.
    realtime::resetCounters();
  }
  // The same cable twice is refused, and so is a second sidechain cable.
  r.connections = {wire("i", "a"), wire("i", "a"), wire("a", "o")};
  CHECK(!e.loadRig(r, {}).empty());
}
BESSEL_TEST(graph_a_sidechain_input_takes_one_cable, "graph") {
  auto reg = testRegistry();
  auto r = identity();
  auto c = node("c", "gain"); c.typeId = "test.sidechain";
  r.nodes.insert(r.nodes.end(), {c, node("x", "gain"), node("y", "gain")});
  r.connections = {wire("i", "x"), wire("i", "y"), wire("x", "c"), wire("i", "c", "out", "sc", PortKind::sidechain),
                   wire("c", "o")};
  Engine e;
  e.prepare({});
  CHECK(e.loadRig(r, {}, reg).empty());
  r.connections.push_back(wire("y", "c", "out", "sc", PortKind::sidechain));
  CHECK(!e.loadRig(r, {}, reg).empty());
}
