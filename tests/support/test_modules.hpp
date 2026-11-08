#pragma once
#include "bessel/engine/engine.hpp"
#include "support/test_harness.hpp"
#include <algorithm>
#include <array>
#include <vector>
namespace bessel::test {
inline NodeSpec node(std::string id, std::string type,
                     std::uint32_t channels = 1, std::uint32_t channel = 0) {
  NodeSpec n;
  n.instanceId = std::move(id);
  n.typeId = "utility." + type;
  n.channels = channels;
  n.interfaceChannel = channel;
  return n;
}
inline Connection wire(std::string a, std::string b, std::string out = "out",
                       std::string in = "in", PortKind kind = PortKind::audio) {
  return {std::move(a), std::move(out), std::move(b), std::move(in), kind};
}
inline RigDocument identity(std::uint32_t channels = 1) {
  return {"identity",
          {node("i", "input", channels), node("o", "output", channels)},
          {wire("i", "o")}};
}
inline std::vector<std::vector<float>>
run(Engine &e, const std::vector<std::vector<float>> &input,
    std::uint32_t outputs = 1, std::span<const ParameterEvent> events = {}) {
  std::uint32_t frames =
      input.empty() ? 0 : static_cast<std::uint32_t>(input[0].size());
  std::vector<std::vector<float>> out(outputs, std::vector<float>(frames, -99));
  std::vector<const float *> ins;
  std::vector<float *> outs;
  for (auto &c : input)
    ins.push_back(c.data());
  for (auto &c : out)
    outs.push_back(c.data());
  e.process({ins, outs, frames}, events);
  return out;
}
class Square final : public Processor {
public:
  void process(std::span<const ConstAudioPort> in,
               std::span<const AudioPort> out,
               std::uint32_t frames) noexcept override {
    for (std::size_t c = 0; c < out[0].channels.size(); ++c)
      for (std::uint32_t f = 0; f < frames; ++f) {
        auto x = in[0].channels[c][f];
        out[0].channels[c][f] = x * x;
      }
  }
  void reset() noexcept override {}
};
class SidechainThrough final : public Processor {
public:
  void process(std::span<const ConstAudioPort> in,
               std::span<const AudioPort> out,
               std::uint32_t frames) noexcept override {
    for (std::size_t c = 0; c < out[0].channels.size(); ++c)
      std::copy_n(in[0].channels[c], frames, out[0].channels[c]);
  }
  void reset() noexcept override {}
};
inline ModuleRegistry testRegistry() {
  auto r = makeBuiltinRegistry();
  r.add("test.square", [](const NodeSpec &n, const ProcessSpec &) {
    ModuleDescriptor d;
    d.inputs = {{"in", n.channels, PortKind::audio}};
    d.outputs = {{"out", n.channels, PortKind::audio}};
    return ModuleDefinition{std::move(d), std::make_unique<Square>()};
  });
  r.add("test.sidechain", [](const NodeSpec &n, const ProcessSpec &) {
    ModuleDescriptor d;
    d.inputs = {{"in", n.channels, PortKind::audio},
                {"sc", n.channels, PortKind::sidechain}};
    d.outputs = {{"out", n.channels, PortKind::audio},
                 {"sc", n.channels, PortKind::sidechain}};
    return ModuleDefinition{std::move(d), std::make_unique<SidechainThrough>()};
  });
  return r;
}
inline void checkSignal(const std::vector<float> &actual,
                        const std::vector<float> &expected) {
  CHECK(actual.size() == expected.size());
  for (std::size_t i = 0; i < actual.size(); ++i)
    CHECK_NEAR(actual[i], expected[i], 1e-6);
}
} // namespace bessel::test
