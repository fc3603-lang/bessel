#include "BesselProcessor.hpp"
#include "HostParameter.hpp"
#include "HostState.hpp"
#include "bessel/control/control_runtime.hpp"
#include "bessel/desktop/host_contract.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <bit>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace bessel::desktop {
namespace {
constexpr std::uint64_t preparing = UINT64_MAX;
// TEMPORARY HOST DIAGNOSTIC: removed before final acceptance builds.
std::array<std::atomic<std::uint64_t>, 64> traceWords{};
std::atomic<unsigned> traceCount{};
std::array<std::atomic<std::uint64_t>, 64> traceSamples{};
void dumpTrace(const char *label, bool offline) {
    if (auto *file = std::fopen(R"(/Users/fc/Documents/bessel audio/bessel-main/outputs/validation/m4-2026-11-09/logic-fixes/host-diagnostic-02/trace.log)", "a")) {
        const auto count = std::min(64u, traceCount.load(std::memory_order_acquire));
        std::fprintf(file, "%s offline=%d count=%u\n", label, int(offline), count);
        for (unsigned i = 0; i < count; ++i)
            std::fprintf(file, "%u %llu %llu\n", i, static_cast<unsigned long long>(traceWords[i].load(std::memory_order_acquire)), static_cast<unsigned long long>(traceSamples[i].load(std::memory_order_acquire)));
        std::fclose(file);
    }
}

RigPreset builtin(BusLayout layout) {
    RigPreset p;
    p.graph.rigId = "bessel.desktop.default";
    p.graph.nodes = {{"in", "utility.input", layout.mainInputs},
                     {"g", "utility.gain", layout.mainInputs},
                     {"out", "utility.output", layout.mainOutputs}};
    p.graph.connections = {{"in", "out", "g", "in"}};
    if (layout.mainInputs != layout.mainOutputs) {
        p.graph.nodes.push_back({"convert", "utility.mono_to_stereo"});
        p.graph.connections.push_back({"g", "out", "convert", "in"});
        p.graph.connections.push_back({"convert", "out", "out", "in"});
    } else
        p.graph.connections.push_back({"g", "out", "out", "in"});
    p.controls.baseValues = {{{"g", "gain"}, 1}};
    p.controls.hostSlots = {{0, {"g", "gain"}, .53125f}};
    return p;
}
BusLayout layoutOf(const juce::AudioProcessor::BusesLayout &buses) {
    return {static_cast<std::uint32_t>(buses.getNumChannels(true, 0)),
            static_cast<std::uint32_t>(buses.getNumChannels(false, 0)),
            static_cast<std::uint32_t>(buses.getNumChannels(true, 1))};
}
const RigPreset &presetOf(const HostState &state) {
    if (auto *p = std::get_if<RigPreset>(&state.core))
        return *p;
    return std::get<DawState>(state.core).committed;
}
std::optional<ControlFrame> restoreOf(const HostState &state) {
    if (auto *d = std::get_if<DawState>(&state.core))
        return d->applied;
    return {};
}
std::string diagnostic(const std::vector<Diagnostic> &errors) {
    return errors.empty() ? "preparation rejected" : errors.front().message;
}
void checkInterfaces(const RigPreset &preset, BusLayout layout) {
    std::array<bool, 2> outputs{};
    bool input = false;
    for (const auto &n : preset.graph.nodes) {
        if (n.typeId == "utility.input") {
            input = true;
            for (std::uint64_t c = n.interfaceChannel;
                 c < std::uint64_t(n.interfaceChannel) + n.channels; ++c)
                if (!(c < layout.mainInputs || (c >= 2 && c < 2 + layout.auxInputs)))
                    throw std::runtime_error("Rig requests unavailable main/aux input port");
        }
        if (n.typeId == "utility.output") {
            for (std::uint64_t c = n.interfaceChannel;
                 c < std::uint64_t(n.interfaceChannel) + n.channels; ++c) {
                if (c >= layout.mainOutputs)
                    throw std::runtime_error("Rig requests unavailable output port");
                outputs[c] = true;
            }
        }
    }
    if (!input || !outputs[0] || (layout.mainOutputs == 2 && !outputs[1]))
        throw std::runtime_error(
            "Rig requires explicit available input and all main output interfaces");
}
} // namespace
struct BesselProcessor::Impl {
    mutable std::mutex mutex;
    HostState configured{builtin({})};
    bool custom{};
    std::string error;
    std::array<HostParameter *, hostSlotCount> parameters{};
    std::array<std::uint32_t, hostSlotCount> consumed{}; // audio only
    std::array<std::atomic<std::uint32_t>, hostSlotCount> restoreBaseline{};
    std::array<HostValueEvent, hostSlotCount> events{};
    std::atomic<std::uint64_t> gate{};
    std::atomic<bool> processing{};
    std::uint64_t settlingRequest{};
    std::uint32_t settledFrames{};
    std::atomic<double> tailSeconds{};
    std::unique_ptr<RealtimeEngine> engine;
    std::unique_ptr<RigService> service;
    RigService::Task deferred;
    PlanTicket latest;
    PlanTicket explicitRestore;
    ProcessSpec spec;
    BusLayout layout;
    HostClock clock;
    std::uint64_t revision{};

    DeviceProfile profile() const {
        DeviceProfile p;
        p.inputChannels = 4;
        p.outputChannels = layout.mainOutputs;
        return p;
    }
    void shutdown() {
        if (service)
            service->close();
        deferred = {};
        service.reset();
        if (engine) {
            engine->requestStop();
            engine->finishShutdownAfterAudioStopped();
            engine.reset();
        }
        gate.store(0, std::memory_order_release);
        explicitRestore = {};
    }
    HostValues values() const {
        HostValues result;
        for (std::size_t i = 0; i < hostSlotCount; ++i)
            result[i] = parameters[i]->getValue();
        return result;
    }
    HostState saved() const {
        HostState result = configured;
        if (engine) {
            if (auto applied = engine->readDawState()) {
                if (latest && applied->committed.graph.rigId.size()) {
                    const auto request = service->readRequest(latest);
                    if (request.state == RequestState::preparing ||
                        request.state == RequestState::ready ||
                        request.state == RequestState::commitQueued)
                        applied->recoveryDraft = service->readDraft(latest);
                }
                result.core = std::move(*applied);
            }
        }
        result.hostValues = values();
        return result;
    }
    HostState lifecycleState() const {
        // Saving a project still reports the applied frame plus a recovery draft.
        // A stopped/reprepared processor must also retain an explicit restore
        // accepted by this instance but not yet reached by its audio consumer.
        if (engine && explicitRestore && latest == explicitRestore &&
            engine->readApplied().ticket != explicitRestore) {
            auto state = configured;
            state.hostValues = values();
            return state;
        }
        return saved();
    }
    void preflight(const HostState &state, RigLoadMode mode, bool adopt) {
        const auto &p = presetOf(state);
        checkInterfaces(p, layout);
        auto valid = validatePreset(p);
        if (!valid)
            throw std::runtime_error(diagnostic(valid.diagnostics));
        auto assets = validateAssets(*valid.value);
        if (!assets.empty())
            throw std::runtime_error(diagnostic(assets));
        auto compiled = compileRig(valid.value->graph, profile(), spec);
        if (!compiled)
            throw std::runtime_error(diagnostic(compiled.diagnostics));
        auto control = compileControl(*valid.value, compiled.plan->parameterCatalog(), {}, mode,
                                      restoreOf(state), adopt);
        if (!control)
            throw std::runtime_error(diagnostic(control.diagnostics));
        if (engine && compiled.plan->latencyFrames() != engine->readApplied().latencyFrames)
            throw std::runtime_error(
                "Latency change requires host reprepare; current sound preserved");
    }
    BeginResult publish(const HostState &state, RigLoadMode mode, bool adopt, bool restoring,
                        bool restoreParameters = true) {
        engine->collectRetired();
        auto result =
            std::holds_alternative<DawState>(state.core)
                ? service->beginRestore(std::get<DawState>(state.core), profile(), ++revision)
                : service->beginPreset(std::get<RigPreset>(state.core), profile(), ++revision, mode,
                                       {}, adopt);
        if (result.outcome != RequestOutcome::accepted) {
            error = "request not accepted";
            return result;
        }
        const auto oldGate = gate.load(std::memory_order_acquire);
        const bool protect = restoring || oldGate != 0;
        struct GateRollback {
            std::atomic<std::uint64_t> &gate;
            std::uint64_t previous;
            bool armed;
            ~GateRollback() {
                if (armed)
                    gate.store(previous, std::memory_order_release);
            }
        } rollback{gate, oldGate, protect};
        std::array<std::uint64_t, hostSlotCount> before{};
        if (protect) {
            gate.store(preparing, std::memory_order_seq_cst);
            // Close the event-delivery epoch before publication. Only this non-RT
            // caller waits; a callback entering later observes the closed gate.
            while (processing.load(std::memory_order_seq_cst))
                std::this_thread::yield();
            for (std::size_t i = 0; i < hostSlotCount; ++i)
                before[i] = parameters[i]->snapshot();
        }
        auto work = std::move(deferred);
        if (work)
            work();
        const auto receipt = service->readRequest(result.ticket);
        if (receipt.state != RequestState::commitQueued && receipt.state != RequestState::ready &&
            receipt.state != RequestState::applied) {
            error = diagnostic(receipt.diagnostics);
            return {RequestOutcome::rejected, result.ticket};
        }
        latest = result.ticket;
        if (restoring) {
            for (std::size_t i = 0; i < hostSlotCount; ++i) {
                restoreBaseline[i].store(static_cast<std::uint32_t>(before[i] >> 32),
                                         std::memory_order_relaxed);
                if (restoreParameters)
                    parameters[i]->restore(state.hostValues[i], before[i]);
            }
        }
        // A later accepted preset owns any existing mute gate too; never leave
        // it waiting for a superseded request that can no longer become active.
        if (protect)
            gate.store(result.ticket.requestId, std::memory_order_release);
        rollback.armed = false;
        error.clear();
        return result;
    }
};
BesselProcessor::BesselProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Aux", juce::AudioChannelSet::stereo(), false)),
      impl_(std::make_unique<Impl>()) {
    for (std::size_t i = 0; i < hostSlotCount; ++i) {
        auto *p = new HostParameter(static_cast<std::uint32_t>(i), i == 0 ? .53125f : .5f);
        impl_->parameters[i] = p;
        addParameter(p);
    }
    impl_->configured.hostValues[0] = .53125f;
}
BesselProcessor::~BesselProcessor() { impl_->shutdown(); }
const juce::String BesselProcessor::getName() const { return "BESSEL Development"; }
bool BesselProcessor::isBusesLayoutSupported(const BusesLayout &buses) const {
    return buses.inputBuses.size() == 2 && buses.outputBuses.size() == 1 &&
           isSupported(layoutOf(buses));
}
void BesselProcessor::prepareToPlay(double rate, int block) {
    dumpTrace("prepare", isNonRealtime());
    traceCount.store(0, std::memory_order_release);
    auto &x = *impl_;
    std::lock_guard lock(x.mutex);
    try {
        if (x.engine)
            x.configured = x.lifecycleState();
        x.shutdown();
        if (!std::isfinite(rate) || rate <= 0 || block <= 0)
            throw std::runtime_error("Invalid host process specification");
        x.layout = layoutOf(getBusesLayout());
        if (!isSupported(x.layout))
            throw std::runtime_error("Unsupported host bus layout");
        x.spec = {rate, static_cast<std::uint32_t>(block), 4};
        if (!x.custom) {
            if (auto *daw = std::get_if<DawState>(&x.configured.core)) {
                daw->committed.graph = builtin(x.layout).graph;
                daw->committed.modules.clear();
            } else
                x.configured.core = builtin(x.layout);
        }
        const auto mode = std::holds_alternative<DawState>(x.configured.core)
                              ? RigLoadMode::restoreDaw
                              : RigLoadMode::replaceRig;
        x.preflight(x.configured, mode, true);
        x.engine = std::make_unique<RealtimeEngine>(x.spec);
        x.service = std::make_unique<RigService>(
            *x.engine, [&x](RigService::Task task) { x.deferred = std::move(task); });
        // Configured state has already restored the cache. A later host write must
        // survive prepare, including a write racing this non-RT preparation.
        auto result = x.publish(x.configured, mode, true, true, false);
        if (result.outcome != RequestOutcome::accepted)
            throw std::runtime_error(x.error);
        // Sequential pre-roll before the host owns the audio consumer. Settle all utility
        // 64-frame parameter ramps on silence without consuming host input or clock.
        std::array<std::array<float, 128>, 4> samples{};
        const float *inputs[] = {samples[0].data(), samples[1].data(), samples[2].data(),
                                 samples[3].data()};
        float *outputs[] = {samples[0].data(), samples[1].data()};
        std::size_t pending = 0;
        for (std::size_t i = 0; i < hostSlotCount; ++i) {
            const auto word = x.parameters[i]->snapshot();
            const auto version = static_cast<std::uint32_t>(word >> 32);
            if (version != x.consumed[i]) {
                x.events[pending++] = {static_cast<std::uint32_t>(i), HostParameter::valueOf(word)};
                x.consumed[i] = version;
            }
        }
        x.engine->process({inputs, {outputs, x.layout.mainOutputs}, 128}, {}, {},
                          {x.events.data(), pending});
        for (std::size_t i = 0; i < hostSlotCount; ++i) {
            const auto word = x.parameters[i]->snapshot();
            if (static_cast<std::uint32_t>(word >> 32) == x.consumed[i])
                if (auto value = x.engine->audioHostValue(static_cast<std::uint32_t>(i)))
                    x.parameters[i]->restore(*value, word);
        }
        auto applied = x.engine->readApplied();
        if (applied.ticket != result.ticket)
            throw std::runtime_error("Initial Rig did not apply");
        setLatencySamples(static_cast<int>(applied.latencyFrames));
        x.tailSeconds.store(applied.tailFrames / rate, std::memory_order_release);
        x.gate.store(0, std::memory_order_release);
        x.settlingRequest = 0;
        x.settledFrames = 0;
        x.clock.reset();
        x.error.clear();
    } catch (const std::exception &e) {
        x.error = e.what();
        x.shutdown();
    }
}
void BesselProcessor::releaseResources() {
    dumpTrace("release", isNonRealtime());
    auto &x = *impl_;
    std::lock_guard lock(x.mutex);
    if (x.engine)
        x.configured = x.lifecycleState();
    x.shutdown();
}
double BesselProcessor::getTailLengthSeconds() const {
    return impl_->tailSeconds.load(std::memory_order_acquire);
}
void BesselProcessor::processBlock(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &) {
    auto &x = *impl_;
    const auto frames = buffer.getNumSamples();
    if (!frames)
        return;
    if (!x.engine) {
        buffer.clear();
        return;
    }
    x.processing.store(true, std::memory_order_seq_cst);
    struct Exit {
        std::atomic<bool> &active;
        ~Exit() { active.store(false, std::memory_order_seq_cst); }
    } exit{x.processing};
    auto main = getBusBuffer(buffer, true, 0), aux = getBusBuffer(buffer, true, 1),
         out = getBusBuffer(buffer, false, 0);
    std::array<const float *, 2> ins{}, auxiliaries{};
    std::array<float *, 2> outs{};
    for (std::uint32_t c = 0; c < x.layout.mainInputs; ++c)
        ins[c] = main.getReadPointer(static_cast<int>(c));
    for (std::uint32_t c = 0; c < x.layout.auxInputs; ++c)
        auxiliaries[c] = aux.getReadPointer(static_cast<int>(c));
    for (std::uint32_t c = 0; c < x.layout.mainOutputs; ++c)
        outs[c] = out.getWritePointer(static_cast<int>(c));
    const auto buses = mapBuses(
        x.layout, {ins.data(), x.layout.mainInputs}, {auxiliaries.data(), x.layout.auxInputs},
        {outs.data(), x.layout.mainOutputs}, static_cast<std::uint32_t>(frames));
    if (!buses.valid) {
        out.clear();
        return;
    }
    HostClockInput time;
    if (auto *playhead = getPlayHead())
        if (auto position = playhead->getPosition()) {
            if (auto bpm = position->getBpm())
                time.tempo = *bpm;
            if (auto samples = position->getTimeInSamples())
                time.samplePosition = *samples;
            time.playing = position->getIsPlaying();
            time.externalSync = true;
        }
    auto gate = x.gate.load(std::memory_order_seq_cst);
    const auto traceGate = gate;
    const auto traceInput = ins[0][0];
    if (isNonRealtime() && gate && gate != preparing) {
        // An offline host may initialize before restoring project state. Settle
        // the accepted Utility plan on silence before consuming its first input
        // block, instead of writing the live restore mute into the export. This
        // stays on the sole audio consumer and does not advance the host clock.
        std::array<std::array<float, 128>, 4> silence{};
        const float *inputs[] = {silence[0].data(), silence[1].data(), silence[2].data(),
                                 silence[3].data()};
        float *outputs[] = {silence[0].data(), silence[1].data()};
        x.engine->process({inputs, {outputs, x.layout.mainOutputs}, 128});
        if (x.engine->audioApplied().requestId == gate) {
            auto expected = gate;
            if (x.gate.compare_exchange_strong(expected, 0, std::memory_order_acq_rel)) {
                for (std::size_t i = 0; i < hostSlotCount; ++i)
                    x.consumed[i] = x.restoreBaseline[i].load(std::memory_order_relaxed);
                gate = 0;
            }
        }
    }
    std::array<std::uint64_t, hostSlotCount> before{};
    for (std::size_t i = 0; i < hostSlotCount; ++i)
        before[i] = x.parameters[i]->snapshot();
    std::size_t count = 0;
    if (gate == 0)
        for (std::size_t i = 0; i < hostSlotCount; ++i) {
            auto word = before[i];
            auto revision = static_cast<std::uint32_t>(word >> 32);
            if (revision != x.consumed[i]) {
                x.events[count++] = {static_cast<std::uint32_t>(i), HostParameter::valueOf(word)};
                x.consumed[i] = revision;
            }
        }
    x.engine->process(buses.block(), {}, x.clock.resolve(time, static_cast<std::uint32_t>(frames)),
                      {x.events.data(), count});
    x.tailSeconds.store(x.engine->audioApplied().tailFrames / x.spec.sampleRate,
                        std::memory_order_release);
    const auto after = x.gate.load(std::memory_order_acquire);
    const bool cacheReady =
        (gate == 0 && after == 0) ||
        (after != 0 && after != preparing && x.engine->audioApplied().requestId == after);
    if (cacheReady)
        for (std::size_t i = 0; i < hostSlotCount; ++i) {
            const auto baseline =
                gate == 0 ? x.consumed[i] : x.restoreBaseline[i].load(std::memory_order_relaxed);
            // Pending host writes during a restore are not delivered yet. Do not
            // replace those newer values with the restored frame before delivery.
            if (static_cast<std::uint32_t>(before[i] >> 32) == baseline)
                if (auto value = x.engine->audioHostValue(static_cast<std::uint32_t>(i)))
                    x.parameters[i]->restore(*value, before[i]);
        }
    if (gate || after) {
        out.clear();
        if (after && after != preparing && x.engine->audioApplied().requestId == after) {
            if (x.settlingRequest != after) {
                x.settlingRequest = after;
                x.settledFrames = 0;
            }
            x.settledFrames += static_cast<std::uint32_t>(std::min(frames, 64));
            if (x.settledFrames >= 64) {
                for (std::size_t i = 0; i < hostSlotCount; ++i)
                    x.consumed[i] = x.restoreBaseline[i].load(std::memory_order_relaxed);
                auto expected = after;
                x.gate.compare_exchange_strong(expected, 0, std::memory_order_acq_rel);
            }
        }
    }
    {
        const auto index = traceCount.fetch_add(1, std::memory_order_acq_rel);
        if (index < traceWords.size()) {
            const std::uint64_t word = static_cast<std::uint32_t>(frames) |
                (std::uint64_t(isNonRealtime()) << 32) |
                (std::uint64_t(traceGate != 0) << 33) |
                (std::uint64_t(after != 0) << 34) |
                (std::uint64_t(out.getSample(0, 0) == 0) << 35) |
                (std::uint64_t(time.playing.value_or(false)) << 36) |
                (std::uint64_t(traceGate == preparing) << 37) |
                (std::uint64_t(after == preparing) << 38) |
                (std::uint64_t(time.samplePosition && *time.samplePosition == 0) << 39);
            const auto samples = (std::uint64_t(std::bit_cast<std::uint32_t>(traceInput)) << 32) |
                std::bit_cast<std::uint32_t>(out.getSample(0, 0));
            traceSamples[index].store(samples, std::memory_order_release);
            traceWords[index].store(word, std::memory_order_release);
        }
    }
}
void BesselProcessor::getStateInformation(juce::MemoryBlock &destination) {
    dumpTrace("getState", isNonRealtime());
    auto &x = *impl_;
    std::lock_guard lock(x.mutex);
    try {
        auto encoded = encodeHostState(x.saved());
        if (!encoded) {
            x.error = diagnostic(encoded.diagnostics);
            return;
        }
        destination.replaceAll(encoded.value->data(), encoded.value->size());
    } catch (const std::exception &e) {
        x.error = e.what();
    }
}
void BesselProcessor::setStateInformation(const void *bytes, int size) {
    dumpTrace("setState", isNonRealtime());
    auto &x = *impl_;
    std::lock_guard lock(x.mutex);
    try {
        if (!bytes || size <= 0)
            throw std::runtime_error("Invalid empty host state");
        auto decoded =
            decodeHostState({static_cast<const char *>(bytes), static_cast<std::size_t>(size)});
        if (!decoded)
            throw std::runtime_error(diagnostic(decoded.diagnostics));
        if (!x.engine)
            x.layout = layoutOf(getBusesLayout());
        auto mode = std::holds_alternative<DawState>(decoded.value->core) ? RigLoadMode::restoreDaw
                                                                          : RigLoadMode::replaceRig;
        x.preflight(*decoded.value, mode, true);
        if (x.engine) {
            const auto result = x.publish(*decoded.value, mode, true, true);
            if (result.outcome != RequestOutcome::accepted)
                return;
            x.explicitRestore = result.ticket;
        } else
            for (std::size_t i = 0; i < hostSlotCount; ++i) {
                const auto before = x.parameters[i]->snapshot();
                x.parameters[i]->restore(decoded.value->hostValues[i], before);
                x.consumed[i] = static_cast<std::uint32_t>(before >> 32);
            }
        x.configured = std::move(*decoded.value);
        x.custom = true;
        x.error.clear();
    } catch (const std::exception &e) {
        x.error = e.what();
    }
}
std::optional<DawState> BesselProcessor::readAppliedState() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->engine ? impl_->engine->readDawState() : std::nullopt;
}
std::string BesselProcessor::lastError() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->error;
}
BeginResult BesselProcessor::loadPreset(RigPreset preset, RigLoadMode mode, bool adopt) {
    auto &x = *impl_;
    std::lock_guard lock(x.mutex);
    try {
        if (!x.engine)
            throw std::runtime_error("Preset loading requires a prepared processor");
        HostState state{std::move(preset), x.values()};
        x.preflight(state, mode, adopt);
        auto result = x.publish(state, mode, adopt, false);
        if (result.outcome == RequestOutcome::accepted) {
            x.custom = true;
            x.explicitRestore = {};
        }
        return result;
    } catch (const std::exception &e) {
        x.error = e.what();
        return {};
    }
}
} // namespace bessel::desktop
juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() {
    return new bessel::desktop::BesselProcessor;
}
