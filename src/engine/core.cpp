#include "bessel/engine/engine.hpp"
#include "bessel/engine/realtime_guard.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace bessel {
namespace {
constexpr auto noIndex = std::numeric_limits<std::size_t>::max();

bool validSpec(const ProcessSpec &spec) noexcept {
    return std::isfinite(spec.sampleRate) && spec.sampleRate > 0 && spec.sampleRate <= 768000 &&
           spec.maxBlockFrames > 0 && spec.maxBlockFrames <= 1'048'576 && spec.maxChannels > 0 &&
           spec.maxChannels <= 64;
}

void silence(AudioBlockView block) noexcept {
    for (auto *out : block.outputs)
        if (out)
            std::fill_n(out, block.frames, 0.0f);
}

struct Buffer {
    std::vector<float> samples;
    std::vector<const float *> read;
    std::vector<float *> write;

    Buffer(std::uint32_t channels, std::uint32_t capacity)
        : samples(static_cast<std::size_t>(channels) * capacity, 0.0f), read(channels),
          write(channels) {
        for (std::uint32_t c = 0; c < channels; ++c)
            read[c] = write[c] = samples.data() + static_cast<std::size_t>(c) * capacity;
    }
    void clear(std::uint32_t frames) noexcept {
        for (auto *channel : write)
            std::fill_n(channel, frames, 0.0f);
    }
};

struct AlignmentDelay {
    std::vector<float> history;
    std::uint32_t length{};
    std::uint32_t cursor{};

    void prepare(std::uint32_t channels, std::uint32_t frames) {
        length = frames;
        history.assign(static_cast<std::size_t>(channels) * frames, 0.0f);
    }
    void reset() noexcept {
        std::fill(history.begin(), history.end(), 0.0f);
        cursor = 0;
    }
    // Writes the delayed source into target, or adds it (several cables into
    // one input are summed).
    void transfer(const Buffer &source, Buffer &target, std::uint32_t frames, bool add) noexcept {
        if (length == 0) {
            for (std::size_t c = 0; c < target.write.size(); ++c) {
                if (add)
                    for (std::uint32_t f = 0; f < frames; ++f) target.write[c][f] += source.read[c][f];
                else
                    std::copy_n(source.read[c], frames, target.write[c]);
            }
            return;
        }
        for (std::uint32_t f = 0; f < frames; ++f) {
            for (std::size_t c = 0; c < target.write.size(); ++c) {
                auto &cell = history[c * length + cursor];
                target.write[c][f] = add ? target.write[c][f] + cell : cell;
                cell = source.read[c][f];
            }
            if (++cursor == length)
                cursor = 0;
        }
    }
};

struct Link {
    std::size_t sourceNode{noIndex};
    std::size_t sourcePort{noIndex};
    std::uint32_t compensation{};
    AlignmentDelay delay;
};

struct RuntimeNode {
    NodeSpec spec;
    ModuleDefinition definition;
    std::vector<Buffer> inputs;
    std::vector<Buffer> outputs;
    std::vector<ConstAudioPort> inputViews;
    std::vector<AudioPort> outputViews;
    std::vector<std::vector<Link>> links; // Per input port: every cable into it, summed.
    std::uint32_t latency{};
    std::uint32_t tail{};
};

std::size_t portIndex(const std::vector<PortDescriptor> &ports, std::string_view id) {
    for (std::size_t p = 0; p < ports.size(); ++p)
        if (ports[p].id == id)
            return p;
    return noIndex;
}
} // namespace

struct RuntimePlan::Impl {
    ProcessSpec spec;
    RigDocument sourceDocument;
    std::vector<RuntimeNode> nodes;
    std::vector<std::size_t> order;
    std::unique_ptr<Buffer> inputScratch;
    std::uint32_t latency{};
    std::uint32_t tail{};
    double tempo{}; // 0: none delivered yet.
    std::unique_ptr<InternalBuses> buses; // Only when a module uses them.
    std::uint32_t chunk{};                 // The most frames rendered at once.

    void render(AudioBlockView block, std::uint32_t offset, std::uint32_t frames,
                EngineStats &stats) noexcept {
        // Stage every external input before touching outputs, including exact
        // in-place permutations. Each source sample is sanitized only once.
        for (std::size_t c = 0; c < inputScratch->write.size(); ++c) {
            auto *dest = inputScratch->write[c];
            const auto *source = c < block.inputs.size() ? block.inputs[c] : nullptr;
            for (std::uint32_t f = 0; f < frames; ++f) {
                float value = source ? source[offset + f] : 0.0f;
                if (!std::isfinite(value)) {
                    value = 0;
                    ++stats.sanitizedInputSamples;
                }
                dest[f] = value;
            }
        }
        for (auto *output : block.outputs)
            std::fill_n(output + offset, frames, 0.0f);
        for (const auto index : order) {
            auto &node = nodes[index];
            const auto &descriptor = node.definition.descriptor;
            for (std::size_t p = 0; p < node.inputs.size(); ++p) {
                auto &links = node.links[p];
                if (links.empty())
                    node.inputs[p].clear(frames);
                for (std::size_t l = 0; l < links.size(); ++l)
                    links[l].delay.transfer(nodes[links[l].sourceNode].outputs[links[l].sourcePort],
                                            node.inputs[p], frames, l != 0);
            }
            for (auto &output : node.outputs)
                output.clear(frames);
            if (descriptor.interfaceInput) {
                // An input endpoint reads its interface pair (its channel and
                // the next, where the scratch has it), whatever its width:
                // its processor picks the channels it passes on.
                const std::size_t first = node.spec.interfaceChannel;
                const auto count = std::min<std::size_t>(
                    2, inputScratch->read.size() > first ? inputScratch->read.size() - first : 0);
                const ConstAudioPort pair{{inputScratch->read.data() + first, count}};
                node.definition.processor->process({&pair, 1}, node.outputViews, frames);
            } else {
                node.definition.processor->process(node.inputViews, node.outputViews, frames);
            }
            for (auto &output : node.outputs) {
                for (auto *channel : output.write) {
                    for (std::uint32_t f = 0; f < frames; ++f) {
                        if (!std::isfinite(channel[f])) {
                            channel[f] = 0.0f;
                            ++stats.nonFiniteOutputSamples;
                        }
                    }
                }
            }
            if (descriptor.interfaceOutput) {
                // What the output endpoint's processor wrote (its own buffer, no port).
                for (std::uint32_t c = 0; c < node.spec.channels; ++c) {
                    auto channel = node.spec.interfaceChannel + c;
                    if (channel < block.outputs.size())
                        std::copy_n(node.outputs[0].read[c], frames,
                                    block.outputs[channel] + offset);
                }
            }
        }
    }
};

RuntimePlan::RuntimePlan(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
RuntimePlan::~RuntimePlan() { realtime::noteForbidden(realtime::Operation::planDestruction); }
RuntimePlan::RuntimePlan(RuntimePlan &&) noexcept = default;
RuntimePlan &RuntimePlan::operator=(RuntimePlan &&) noexcept = default;
bool RuntimePlan::valid() const noexcept { return impl_ != nullptr; }
bool RuntimePlan::matchesDocument(const RigDocument &document) const noexcept {
    return impl_ && impl_->sourceDocument == document;
}
std::vector<ParameterSpec> RuntimePlan::parameterCatalog() const {
    std::vector<ParameterSpec> result;
    if (!impl_)
        return result;
    for (const auto &node : impl_->nodes) {
        for (const auto &parameter : node.definition.descriptor.parameters) {
            // Parameters that start from a value stored on the node itself.
            float initial = node.spec.typeId == "utility.gain" && parameter.id == "gain" ? node.spec.gain
                                                                                      : parameter.defaultValue;
            if (node.spec.typeId == "utility.merge" && (parameter.id == "level_a" || parameter.id == "level_b"))
                initial = std::clamp(node.spec.mixGains[parameter.id == "level_a" ? 0 : 1],
                                     parameter.minimum, parameter.maximum);
            result.push_back({{node.spec.instanceId, parameter.id},
                              node.spec.typeId,
                              node.definition.descriptor.algorithmVersion,
                              parameter,
                              initial});
        }
    }
    return result;
}
bool RuntimePlan::matchesParameterCatalog(std::span<const ParameterSpec> catalog) const noexcept {
    if (!impl_)
        return false;
    std::size_t index = 0;
    for (const auto &node : impl_->nodes) {
        for (const auto &parameter : node.definition.descriptor.parameters) {
            if (index == catalog.size())
                return false;
            const auto &entry = catalog[index++];
            // Parameters that start from a value stored on the node itself.
            float initial = node.spec.typeId == "utility.gain" && parameter.id == "gain" ? node.spec.gain
                                                                                      : parameter.defaultValue;
            if (node.spec.typeId == "utility.merge" && (parameter.id == "level_a" || parameter.id == "level_b"))
                initial = std::clamp(node.spec.mixGains[parameter.id == "level_a" ? 0 : 1],
                                     parameter.minimum, parameter.maximum);
            if (entry.address.instanceId != node.spec.instanceId ||
                entry.address.parameterId != parameter.id || entry.typeId != node.spec.typeId ||
                entry.algorithmVersion != node.definition.descriptor.algorithmVersion ||
                entry.definition != parameter || entry.initialValue != initial)
                return false;
        }
    }
    return index == catalog.size();
}
ProcessSpec RuntimePlan::processSpec() const noexcept {
    return impl_ ? impl_->spec : ProcessSpec{};
}
std::uint32_t RuntimePlan::latencyFrames() const noexcept { return impl_ ? impl_->latency : 0; }
std::uint32_t RuntimePlan::tailFrames() const noexcept { return impl_ ? impl_->tail : 0; }

void RuntimePlan::setTempo(double beatsPerMinute) noexcept {
    if (!impl_ || !(beatsPerMinute > 0) || beatsPerMinute == impl_->tempo) return;
    impl_->tempo = beatsPerMinute;
    for (auto &node : impl_->nodes)
        if (node.definition.processor) node.definition.processor->setTempo(beatsPerMinute);
}

void RuntimePlan::reset() noexcept {
    if (!impl_)
        return;
    if (impl_->buses) *impl_->buses = InternalBuses{}; // The modules start their time again.
    for (auto &node : impl_->nodes) {
        node.definition.processor->reset();
        for (auto &links : node.links)
            for (auto &link : links)
                link.delay.reset();
    }
}

void RuntimePlan::process(AudioBlockView block, std::span<const ParameterEvent> events,
                          EngineStats &stats) noexcept {
    if (block.frames == 0)
        return;
    std::size_t eventIndex = 0;
    std::uint32_t previousOffset = 0;
    std::uint32_t rendered = 0;
    while (true) {
        const ParameterEvent *next = nullptr;
        RuntimeNode *target = nullptr;
        while (eventIndex < events.size()) {
            const auto &event = events[eventIndex++];
            const bool ordered = event.sampleOffset >= previousOffset;
            previousOffset = std::max(previousOffset, event.sampleOffset);
            if (ordered && event.sampleOffset < block.frames && std::isfinite(event.value)) {
                for (auto &node : impl_->nodes) {
                    if (node.spec.instanceId == event.instanceId) {
                        for (const auto &parameter : node.definition.descriptor.parameters) {
                            if (parameter.id == event.parameterId &&
                                event.value >= parameter.minimum &&
                                event.value <= parameter.maximum &&
                                (!parameter.discrete || std::floor(event.value) == event.value))
                                target = &node;
                        }
                        break;
                    }
                }
            }
            if (target) {
                next = &event;
                break;
            }
            ++stats.invalidEvents;
        }
        const std::uint32_t end = next ? next->sampleOffset : block.frames;
        while (rendered < end) {
            const auto count = std::min(impl_->chunk, end - rendered);
            impl_->render(block, rendered, count, stats);
            rendered += count;
        }
        if (!next)
            break;
        if (!target->definition.processor->setParameterSmooth(next->parameterId, next->value,
                                                              next->rampFrames))
            ++stats.invalidEvents;
    }
    stats.processedFrames += block.frames;
}

CompileResult compileRig(const RigDocument &document, const DeviceProfile &profile,
                         const ProcessSpec &spec, const ModuleRegistry &registry) {
    CompileResult result;
    const auto fail = [&](std::string code, std::string node, std::string port,
                          std::string message) {
        result.diagnostics.push_back(
            {std::move(code), std::move(node), std::move(port), std::move(message)});
    };
    if (!validSpec(spec)) {
        fail("invalid_spec", "", "", "sample rate or processing capacity is invalid");
        return result;
    }
    if (profile.inputChannels > spec.maxChannels || profile.outputChannels > spec.maxChannels) {
        fail("channel_budget", "", "", "device channels exceed prepared channel capacity");
        return result;
    }
    if (document.nodes.size() > profile.maxNodes ||
        document.connections.size() > profile.maxConnections) {
        fail("graph_budget", "", "", "node or connection count exceeds device budget");
        return result;
    }
    // Reject user-controlled ring sizes before invoking any module factory.
    std::uint64_t samples = static_cast<std::uint64_t>(spec.maxChannels) * spec.maxBlockFrames;
    for (const auto &node : document.nodes) {
        if (node.instanceId.empty() || node.typeId.empty()) {
            fail("invalid_id", node.instanceId, "", "instance and type IDs must be nonempty");
            return result;
        }
        if (node.channels != 1 && node.channels != 2) {
            fail("invalid_channels", node.instanceId, "",
                 "nodes require explicit mono or stereo channels");
            return result;
        }
        if (node.delayFrames > profile.maxDelayFrames ||
            node.algorithmLatencyFrames > profile.maxDelayFrames) {
            fail("delay_budget", node.instanceId, "", "requested delay exceeds device budget");
            return result;
        }
        if (!std::isfinite(node.gain) || !std::isfinite(node.mixGains[0]) ||
            !std::isfinite(node.mixGains[1])) {
            fail("invalid_parameter", node.instanceId, "", "initial gains must be finite");
            return result;
        }
        std::uint64_t extra = 0;
        try { extra = registry.stateSamples(node, spec); }
        catch (const std::exception &exception) {
            fail("module_factory", node.instanceId, "", exception.what());
            return result;
        }
        if (samples > profile.maxBufferSamples || extra > profile.maxBufferSamples - samples) {
            fail("buffer_budget", node.instanceId, "", "module state exceeds device sample budget");
            return result;
        }
        samples += extra;
        const auto delaySamples = static_cast<std::uint64_t>(node.channels) *
                                  (static_cast<std::uint64_t>(node.delayFrames) + node.algorithmLatencyFrames);
        if (delaySamples > profile.maxBufferSamples - samples) {
            fail("buffer_budget", node.instanceId, "",
                 "state storage exceeds device sample budget");
            return result;
        }
        samples += delaySamples;
    }
    if (samples > profile.maxBufferSamples) {
        fail("buffer_budget", "", "", "input staging exceeds device sample budget");
        return result;
    }
    try {
        auto impl = std::make_unique<RuntimePlan::Impl>();
        impl->spec = spec;
        impl->sourceDocument = document;
        impl->nodes.reserve(document.nodes.size());
        std::map<std::string, std::size_t, std::less<>> ids;
        std::vector<bool> outputUsed(profile.outputChannels, false);
        for (const auto &node : document.nodes) {
            if (!ids.emplace(node.instanceId, impl->nodes.size()).second) {
                fail("duplicate_id", node.instanceId, "", "instance ID is already present");
                return result;
            }
            ModuleDefinition definition;
            try {
                definition = registry.create(node, spec);
            } catch (const std::exception &exception) {
                fail("module_factory", node.instanceId, "", exception.what());
                return result;
            }
            const auto &descriptor = definition.descriptor;
            if (!descriptor.algorithmVersion || !descriptor.parameterSchemaVersion ||
                descriptor.parameters.size() > 512) {
                fail("invalid_parameter_descriptor", node.instanceId, "",
                     "invalid parameter versions/budget");
                return result;
            }
            for (std::size_t i = 0; i < descriptor.parameters.size(); ++i) {
                const auto &parameter = descriptor.parameters[i];
                bool duplicate = false;
                for (std::size_t j = 0; j < i; ++j)
                    duplicate = duplicate || descriptor.parameters[j].id == parameter.id;
                if (parameter.id.empty() || parameter.id.size() > 255 || duplicate ||
                    !parameter.schemaVersion || !std::isfinite(parameter.minimum) ||
                    !std::isfinite(parameter.maximum) || !std::isfinite(parameter.defaultValue) ||
                    parameter.minimum >= parameter.maximum ||
                    parameter.defaultValue < parameter.minimum ||
                    parameter.defaultValue > parameter.maximum ||
                    parameter.smoothingFrames > 1048576) {
                    fail("invalid_parameter_descriptor", node.instanceId, parameter.id,
                         "invalid parameter definition");
                    return result;
                }
            }
            if (!definition.processor ||
                (descriptor.interfaceInput && descriptor.interfaceOutput)) {
                fail("invalid_module", node.instanceId, "",
                     "module has no processor or conflicting interface roles");
                return result;
            }
            for (const auto *ports : {&descriptor.inputs, &descriptor.outputs}) {
                for (std::size_t i = 0; i < ports->size(); ++i) {
                    const auto &port = (*ports)[i];
                    if (port.id.empty() || (port.channels != 1 && port.channels != 2) ||
                        port.channels > spec.maxChannels || portIndex(*ports, port.id) != i) {
                        fail("invalid_port", node.instanceId, port.id,
                             "ports require unique IDs and explicit mono/stereo channels");
                        return result;
                    }
                    samples += static_cast<std::uint64_t>(port.channels) * spec.maxBlockFrames;
                }
            }
            if (descriptor.interfaceOutput) // Its own output buffer (see below).
                samples += static_cast<std::uint64_t>(node.channels) * spec.maxBlockFrames;
            if (samples > profile.maxBufferSamples) {
                fail("buffer_budget", node.instanceId, "",
                     "port buffers exceed device sample budget");
                return result;
            }
            if (descriptor.latencyFrames > profile.maxDelayFrames ||
                descriptor.tailFrames > profile.maxDelayFrames) {
                fail("delay_budget", node.instanceId, "",
                     "module latency or tail exceeds device budget");
                return result;
            }
            if (descriptor.interfaceInput || descriptor.interfaceOutput) {
                const bool input = descriptor.interfaceInput;
                const auto &ports = input ? descriptor.outputs : descriptor.inputs;
                const auto &forbidden = input ? descriptor.inputs : descriptor.outputs;
                const auto limit = input ? profile.inputChannels : profile.outputChannels;
                if (!forbidden.empty() || ports.size() != 1 || ports[0].channels != node.channels ||
                    ports[0].kind != PortKind::audio ||
                    static_cast<std::uint64_t>(node.interfaceChannel) + node.channels > limit) {
                    fail("interface_range", node.instanceId, "",
                         "interface endpoint layout or channel range is invalid");
                    return result;
                }
                if (!input) {
                    for (std::uint32_t c = 0; c < node.channels; ++c) {
                        const auto channel = node.interfaceChannel + c;
                        if (outputUsed[channel]) {
                            fail("output_conflict", node.instanceId, ports[0].id,
                                 "output channel already has an endpoint");
                            return result;
                        }
                        outputUsed[channel] = true;
                    }
                }
            }
            RuntimeNode runtime;
            runtime.spec = node;
            runtime.definition = std::move(definition);
            runtime.links.resize(runtime.definition.descriptor.inputs.size());
            impl->nodes.push_back(std::move(runtime));
        }
        std::vector<std::size_t> indegree(impl->nodes.size(), 0);
        std::vector<std::vector<std::size_t>> successors(impl->nodes.size());
        for (const auto &connection : document.connections) {
            auto source = ids.find(connection.sourceId);
            auto destination = ids.find(connection.destinationId);
            if (source == ids.end() || destination == ids.end()) {
                fail("missing_node",
                     source == ids.end() ? connection.sourceId : connection.destinationId,
                     source == ids.end() ? connection.sourcePort : connection.destinationPort,
                     "connection references an unknown instance");
                return result;
            }
            auto &from = impl->nodes[source->second];
            auto &to = impl->nodes[destination->second];
            const auto sourcePort =
                portIndex(from.definition.descriptor.outputs, connection.sourcePort);
            const auto destinationPort =
                portIndex(to.definition.descriptor.inputs, connection.destinationPort);
            if (sourcePort == noIndex || destinationPort == noIndex) {
                fail("missing_port",
                     sourcePort == noIndex ? connection.sourceId : connection.destinationId,
                     sourcePort == noIndex ? connection.sourcePort : connection.destinationPort,
                     "connection references an unknown or wrongly directed port");
                return result;
            }
            const auto &a = from.definition.descriptor.outputs[sourcePort];
            const auto &b = to.definition.descriptor.inputs[destinationPort];
            const bool sourceKindMatches =
                a.kind == connection.kind ||
                (a.kind == PortKind::audio && connection.kind == PortKind::sidechain);
            if (a.channels != b.channels || !sourceKindMatches || b.kind != connection.kind) {
                fail("port_mismatch", connection.destinationId, connection.destinationPort,
                     "channel counts and audio/sidechain kinds must match explicitly");
                return result;
            }
            // Several cables into one audio input are summed; a sidechain input
            // takes one, and the same cable twice is refused.
            auto &links = to.links[destinationPort];
            const bool repeated = std::any_of(links.begin(), links.end(), [&](const Link &l) {
                return l.sourceNode == source->second && l.sourcePort == sourcePort;
            });
            if (repeated || (!links.empty() && b.kind != PortKind::audio)) {
                fail("duplicate_connection", connection.destinationId, connection.destinationPort,
                     repeated ? "the same connection is listed twice"
                              : "a sidechain input accepts exactly one connection");
                return result;
            }
            auto &link = links.emplace_back();
            link.sourceNode = source->second;
            link.sourcePort = sourcePort;
            ++indegree[destination->second];
            successors[source->second].push_back(destination->second);
        }
        for (std::size_t i = 0; i < indegree.size(); ++i)
            if (indegree[i] == 0)
                impl->order.push_back(i);
        for (std::size_t i = 0; i < impl->order.size(); ++i)
            for (auto child : successors[impl->order[i]])
                if (--indegree[child] == 0)
                    impl->order.push_back(child);
        if (impl->order.size() != impl->nodes.size()) {
            auto index = std::find_if(indegree.begin(), indegree.end(),
                                      [](auto count) { return count != 0; });
            fail("cycle",
                 impl->nodes[static_cast<std::size_t>(index - indegree.begin())].spec.instanceId,
                 "", "audio and sidechain dependencies must form a DAG");
            return result;
        }
        for (auto index : impl->order) {
            auto &node = impl->nodes[index];
            std::uint32_t incoming = 0;
            std::uint32_t tail = 0;
            for (const auto &links : node.links)
                for (const auto &link : links) {
                    incoming = std::max(incoming, impl->nodes[link.sourceNode].latency);
                    tail = std::max(tail, impl->nodes[link.sourceNode].tail);
                }
            const auto latency =
                static_cast<std::uint64_t>(incoming) + node.definition.descriptor.latencyFrames;
            const auto tailTotal =
                static_cast<std::uint64_t>(tail) + node.definition.descriptor.tailFrames;
            if (latency > profile.maxDelayFrames ||
                tailTotal > std::numeric_limits<std::uint32_t>::max()) {
                fail("latency_budget", node.spec.instanceId, "",
                     "path latency or tail exceeds supported range");
                return result;
            }
            node.latency = static_cast<std::uint32_t>(latency);
            node.tail = static_cast<std::uint32_t>(tailTotal);
            for (auto &links : node.links)
                for (auto &link : links)
                    link.compensation = incoming - impl->nodes[link.sourceNode].latency;
            if (node.definition.descriptor.interfaceOutput) {
                impl->latency = std::max(impl->latency, node.latency);
                impl->tail = std::max(impl->tail, node.tail);
            }
        }
        for (auto &node : impl->nodes) {
            const auto &descriptor = node.definition.descriptor;
            for (std::size_t p = 0; p < node.links.size(); ++p)
                for (auto &link : node.links[p]) {
                    if (descriptor.interfaceOutput)
                        link.compensation += impl->latency - node.latency;
                    samples +=
                        static_cast<std::uint64_t>(link.compensation) * descriptor.inputs[p].channels;
                    if (samples > profile.maxBufferSamples) {
                        fail("buffer_budget", node.spec.instanceId, descriptor.inputs[p].id,
                             "latency alignment exceeds device sample budget");
                        return result;
                    }
                }
        }
        // Every sample allocation below has now been included in the budget.
        impl->inputScratch = std::make_unique<Buffer>(spec.maxChannels, spec.maxBlockFrames);
        // Send / Return: this plan's own buses, and chunks no longer than their delay.
        impl->chunk = spec.maxBlockFrames;
        for (auto &node : impl->nodes)
            if (auto *user = dynamic_cast<InternalBusUser *>(node.definition.processor.get())) {
                if (!impl->buses) impl->buses = std::make_unique<InternalBuses>();
                user->attachBuses(*impl->buses);
                impl->chunk = std::min(spec.maxBlockFrames, internalBusDelayFrames);
            }
        for (auto &node : impl->nodes) {
            const auto &descriptor = node.definition.descriptor;
            node.inputs.reserve(descriptor.inputs.size());
            node.outputs.reserve(descriptor.outputs.size() + (descriptor.interfaceOutput ? 1 : 0));
            node.inputViews.reserve(descriptor.inputs.size());
            node.outputViews.reserve(descriptor.outputs.size() + (descriptor.interfaceOutput ? 1 : 0));
            for (std::size_t p = 0; p < descriptor.inputs.size(); ++p) {
                const auto channels = descriptor.inputs[p].channels;
                node.inputs.emplace_back(channels, spec.maxBlockFrames);
                node.inputViews.push_back({node.inputs.back().read});
                for (auto &link : node.links[p]) link.delay.prepare(channels, link.compensation);
            }
            for (const auto &port : descriptor.outputs) {
                node.outputs.emplace_back(port.channels, spec.maxBlockFrames);
                node.outputViews.push_back({node.outputs.back().write});
            }
            // An output endpoint writes its interface channels through a buffer of its own
            // (it has no output port; nothing can be connected to it).
            if (descriptor.interfaceOutput) {
                node.outputs.emplace_back(node.spec.channels, spec.maxBlockFrames);
                node.outputViews.push_back({node.outputs.back().write});
            }
        }
        result.plan = std::make_unique<RuntimePlan>(std::move(impl));
    } catch (const std::exception &exception) {
        fail("compile_resource", "", "", exception.what());
    }
    return result;
}

CompileResult compileRig(const RigDocument &document, const DeviceProfile &profile,
                         const ProcessSpec &spec) {
    return compileRig(document, profile, spec, makeBuiltinRegistry());
}

void Engine::prepare(const ProcessSpec &spec) {
    if (!validSpec(spec))
        throw std::invalid_argument("invalid sample rate, block capacity or channel capacity");
    spec_ = spec;
    prepared_ = true;
    plan_.reset();
    stats_ = {};
}

std::vector<Diagnostic> Engine::loadRig(const RigDocument &document, const DeviceProfile &profile,
                                        const ModuleRegistry &registry) {
    if (!prepared_)
        return {{"not_prepared", "", "", "prepare must precede loading a rig"}};
    auto compiled = compileRig(document, profile, spec_, registry);
    if (compiled)
        plan_ = std::move(compiled.plan);
    return std::move(compiled.diagnostics);
}

std::vector<Diagnostic> Engine::loadRig(const RigDocument &document, const DeviceProfile &profile) {
    return loadRig(document, profile, makeBuiltinRegistry());
}

void Engine::process(AudioBlockView block, std::span<const ParameterEvent> events,
                     const ProcessContext &context) noexcept {
    if (block.frames == 0)
        return;
    bool valid = prepared_ && block.inputs.size() <= spec_.maxChannels &&
                 block.outputs.size() <= spec_.maxChannels;
    for (auto *output : block.outputs)
        valid = valid && output != nullptr;
    if (!valid) {
        silence(block);
        ++stats_.invalidBlocks;
        return;
    }
    if (plan_) {
        plan_->setTempo(context.tempo);
        plan_->process(block, events, stats_);
    }
    else {
        silence(block);
        stats_.processedFrames += block.frames;
        stats_.invalidEvents += events.size();
    }
}

void Engine::reset() noexcept {
    if (plan_)
        plan_->reset();
    stats_ = {};
}
std::uint32_t Engine::latencyFrames() const noexcept { return plan_ ? plan_->latencyFrames() : 0; }
std::uint32_t Engine::tailFrames() const noexcept { return plan_ ? plan_->tailFrames() : 0; }
} // namespace bessel
