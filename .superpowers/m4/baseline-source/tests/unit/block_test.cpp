#include "support/test_modules.hpp"
#include <limits>
using namespace bessel;
using namespace bessel::test;
BESSEL_TEST(block_full_rate_size_matrix_and_variable, "blocks") {
  for (double sr : {44100., 48000., 96000.}) {
    Engine e;
    e.prepare({sr, 128, 8});
    CHECK(e.loadRig(identity(2), {}).empty());
    for (unsigned n : {0u, 1u, 31u, 32u, 64u, 127u, 128u, 256u, 257u, 512u,
                       1024u, 4097u, 31u, 257u, 1u}) {
      std::vector<std::vector<float>> in(2, std::vector<float>(n));
      for (unsigned f = 0; f < n; ++f) {
        in[0][f] = float(int(f % 17) - 8) / 8;
        in[1][f] = float(int(f % 13) - 6) / 6;
      }
      auto out = run(e, in, 2);
      checkSignal(out[0], in[0]);
      checkSignal(out[1], in[1]);
    }
  }
}
BESSEL_TEST(block_nonfinite_input_and_internal_output, "blocks") {
  Engine e;
  e.prepare({});
  CHECK(e.loadRig(identity(), {}).empty());
  checkSignal(run(e, {{1, std::numeric_limits<float>::infinity(),
                       std::numeric_limits<float>::quiet_NaN(), -2}})[0],
              {1, 0, 0, -2});
  CHECK(e.stats().sanitizedInputSamples == 2);
  auto r = identity();
  auto g = node("g", "gain");
  g.gain = std::numeric_limits<float>::max();
  r.nodes.push_back(g);
  r.connections = {wire("i", "g"), wire("g", "o")};
  CHECK(e.loadRig(r, {}).empty());
  checkSignal(run(e, {{2, -2, 0}})[0], {0, 0, 0});
  CHECK(e.stats().nonFiniteOutputSamples == 2);
}
BESSEL_TEST(block_prepare_reset_and_invalid_spec_preserve, "blocks") {
  Engine e;
  e.prepare({});
  auto r = identity();
  auto d = node("d", "delay");
  d.delayFrames = 2;
  r.nodes.push_back(d);
  r.connections = {wire("i", "d"), wire("d", "o")};
  CHECK(e.loadRig(r, {}).empty());
  checkSignal(run(e, {{1}})[0], {0});
  bool threw = false;
  try {
    e.prepare({0, 128, 8});
  } catch (const std::invalid_argument &) {
    threw = true;
  }
  CHECK(threw);
  checkSignal(run(e, {{0, 0}})[0], {0, 1});
  e.reset();
  checkSignal(run(e, {{0, 0}})[0], {0, 0});
  CHECK(e.stats().processedFrames == 2);
  e.prepare({96000, 64, 8});
  CHECK(e.stats().processedFrames == 0);
  checkSignal(run(e, {{9}})[0], {0});
  CHECK(e.latencyFrames() == 0);
  for (auto s : {ProcessSpec{std::numeric_limits<double>::infinity(), 128, 8},
                 ProcessSpec{48000, 0, 8}, ProcessSpec{48000, 128, 0},
                 ProcessSpec{48000, 0xffffffffu, 8},
                 ProcessSpec{48000, 128, 0xffffffffu}}) {
    threw = false;
    try {
      e.prepare(s);
    } catch (const std::invalid_argument &) {
      threw = true;
    }
    CHECK(threw);
  }
}
