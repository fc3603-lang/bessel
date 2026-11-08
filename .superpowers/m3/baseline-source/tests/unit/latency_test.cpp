#include "support/test_modules.hpp"
using namespace bessel;
using namespace bessel::test;
BESSEL_TEST(latency_parallel_17_samples_compensated, "latency") {
  auto r = identity();
  auto l = node("l", "latency");
  l.algorithmLatencyFrames = 17;
  r.nodes.push_back(l);
  r.nodes.push_back(node("m", "merge"));
  r.connections = {wire("i", "l"), wire("i", "m", "out", "a"),
                   wire("l", "m", "out", "b"), wire("m", "o")};
  Engine e;
  e.prepare({48000, 31, 8});
  CHECK(e.loadRig(r, {}).empty());
  CHECK(e.latencyFrames() == 17);
  std::vector<float> in(128);
  in[0] = 1;
  auto out = run(e, {in})[0];
  for (unsigned i = 0; i < 128; ++i)
    CHECK_NEAR(out[i], i == 17 ? 2 : 0, 1e-6);
  e.reset();
  checkSignal(run(e, {std::vector<float>(128)})[0], std::vector<float>(128));
}
BESSEL_TEST(latency_intentional_delay_retains_240_samples, "latency") {
  auto r = identity();
  auto d = node("d", "delay");
  d.delayFrames = 240;
  auto l = node("l", "latency");
  l.algorithmLatencyFrames = 17;
  r.nodes.push_back(d);
  r.nodes.push_back(l);
  r.nodes.push_back(node("m", "merge"));
  r.connections = {wire("i", "l"), wire("i", "d"), wire("l", "m", "out", "a"),
                   wire("d", "m", "out", "b"), wire("m", "o")};
  Engine e;
  e.prepare({48000, 32, 8});
  CHECK(e.loadRig(r, {}).empty());
  CHECK(e.latencyFrames() == 17);
  CHECK(e.tailFrames() >= 240);
  std::vector<float> in(512);
  in[0] = 1;
  auto out = run(e, {in})[0];
  for (unsigned i = 0; i < 512; ++i)
    CHECK_NEAR(out[i], (i == 17 || i == 257) ? 1 : 0, 1e-6);
}
BESSEL_TEST(latency_multiple_outputs_align_algorithm_only, "latency") {
  auto r = identity();
  auto l = node("l", "latency");
  l.algorithmLatencyFrames = 17;
  r.nodes.push_back(l);
  r.nodes.push_back(node("o2", "output", 1, 1));
  r.connections = {wire("i", "o"), wire("i", "l"), wire("l", "o2")};
  Engine e;
  e.prepare({});
  CHECK(e.loadRig(r, {}).empty());
  std::vector<float> x(64);
  x[0] = 1;
  auto out = run(e, {x}, 2);
  checkSignal(out[0], out[1]);
  CHECK_NEAR(out[0][17], 1, 1e-6);
}
BESSEL_TEST(latency_independent_instances_failed_load_history_and_zero,
            "latency") {
  RigDocument r;
  for (unsigned i = 0; i < 2; ++i) {
    auto id = std::to_string(i);
    r.nodes.push_back(node("i" + id, "input", 1, i));
    auto d = node("d" + id, "delay");
    d.delayFrames = 3 + i;
    r.nodes.push_back(d);
    r.nodes.push_back(node("o" + id, "output", 1, i));
    r.connections.push_back(wire("i" + id, "d" + id));
    r.connections.push_back(wire("d" + id, "o" + id));
  }
  Engine e;
  e.prepare({48000, 2, 8});
  CHECK(e.loadRig(r, {}).empty());
  auto a = run(e, {{1}, {0}}, 2);
  CHECK_NEAR(a[0][0], 0, 1e-6);
  auto bad = r;
  bad.connections.push_back(bad.connections[0]);
  CHECK(!e.loadRig(bad, {}).empty());
  run(e, {{}, {}}, 2);
  auto out = run(e, {{0, 0, 0, 0, 0}, {0, 0, 0, 0, 0}}, 2);
  checkSignal(out[0], {0, 0, 1, 0, 0});
  checkSignal(out[1], {0, 0, 0, 0, 0});
  CHECK(e.stats().processedFrames == 6);
}
