#include "parameter_migration.hpp"
#include "bessel/modules/effects.hpp"
#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace bessel {
namespace {
// A parameter as an older schema defined it, kept so stored values and host positions can be
// read the way they were written.
struct Legacy {
    std::string_view id;
    float minimum, maximum, defaultValue;
};
struct TypeChange {
    std::string_view typeId;
    std::vector<Legacy> before; // every parameter of the older schema
    float (*convert)(std::string_view parameterId, float value); // older value -> newer value
};
float unchanged(std::string_view, float value) { return value; }

// Changes made by the step from `from` to `from + 1`.
const std::vector<TypeChange> &step(std::uint32_t from) {
    // 1 -> 2: Compressor takes the parameter index ranges and defaults. Every schema-1 value
    // fits the wider ranges, so values stay; only defaults and host positions move.
    static const std::vector<TypeChange> one{
        {"dynamics.compressor",
         {{"threshold", -60, 0, -24},
          {"ratio", 1, 20, 4},
          {"attack", .1f, 100, 10},
          {"release", 10, 1000, 150},
          {"makeup", 0, 24, 0},
          {"bypass", 0, 1, 0}},
         unchanged}};
    static const std::vector<TypeChange> none;
    return from == 1 ? one : none;
}

using Types = std::map<std::string, std::string, std::less<>>; // instance ID -> type ID
Types typesOf(const RigPreset &p) {
    Types types;
    for (const auto &n : p.graph.nodes)
        types.emplace(n.instanceId, n.typeId);
    return types;
}
struct Step {
    const std::vector<TypeChange> &changes;
    const Types &types;
    const TypeChange *changeFor(std::string_view instanceId) const {
        auto type = types.find(instanceId);
        if (type == types.end())
            return nullptr;
        for (const auto &c : changes)
            if (c.typeId == type->second)
                return &c;
        return nullptr;
    }
    float value(const ParameterAddress &a, float v) const {
        const auto *c = changeFor(a.instanceId);
        return c ? c->convert(a.parameterId, v) : v;
    }
    std::optional<ParameterDefinition> newer(std::string_view typeId, std::string_view id) const {
        for (auto &d : effectParameters(typeId))
            if (d.id == id)
                return d;
        return std::nullopt;
    }
    // A host position is a 0-1 place on the parameter's range; keep the value it pointed at.
    float position(const ParameterAddress &a, float normalized) const {
        const auto *c = changeFor(a.instanceId);
        // An invalid position stays as it is, so validation still rejects the file.
        if (!c || !(normalized >= 0 && normalized <= 1))
            return normalized;
        auto legacy = std::find_if(c->before.begin(), c->before.end(),
                                   [&](const Legacy &l) { return l.id == a.parameterId; });
        auto d = newer(c->typeId, a.parameterId);
        if (legacy == c->before.end() || !d || d->maximum == d->minimum)
            return normalized;
        const float old = legacy->minimum + normalized * (legacy->maximum - legacy->minimum);
        const float moved = (c->convert(a.parameterId, old) - d->minimum) / (d->maximum - d->minimum);
        return std::clamp(moved, 0.f, 1.f);
    }
    void document(ControlDocument &doc) const {
        for (auto &v : doc.baseValues)
            v.value = value(v.address, v.value);
        // A parameter that relied on the older default keeps that default's sound.
        for (const auto &[instance, type] : types) {
            const auto *c = changeFor(instance);
            if (!c)
                continue;
            for (const auto &l : c->before) {
                auto d = newer(type, l.id);
                const ParameterAddress address{instance, std::string{l.id}};
                const float kept = c->convert(l.id, l.defaultValue);
                const bool stored =
                    std::any_of(doc.baseValues.begin(), doc.baseValues.end(),
                                [&](const ParameterValue &v) { return v.address == address; });
                if (d && !stored && kept != d->defaultValue)
                    doc.baseValues.push_back({address, kept});
            }
        }
        auto target = [&](BindingTarget &t) {
            t.minimum = value(t.address, t.minimum);
            t.maximum = value(t.address, t.maximum);
        };
        for (auto &scene : doc.scenes) {
            for (auto &v : scene.values)
                v.value = value(v.address, v.value);
            for (auto &b : scene.bindings)
                target(b.target);
        }
        for (auto &m : doc.macros)
            for (auto &t : m.targets)
                target(t);
        for (auto &s : doc.stomps)
            for (auto &v : s.onValues)
                v.value = value(v.address, v.value);
        for (auto &slot : doc.hostSlots)
            slot.normalizedValue = position(slot.address, slot.normalizedValue);
    }
    void state(ControlState &s) const {
        for (auto &p : s.parameters) {
            p.baseValue = value(p.address, p.baseValue);
            p.effectiveValue = value(p.address, p.effectiveValue);
            if (p.sceneValue)
                *p.sceneValue = value(p.address, *p.sceneValue);
        }
    }
};
bool known(std::uint32_t schema) { return schema >= 1 && schema < currentPresetSchema; }
} // namespace

bool migratePreset(RigPreset &p) {
    if (!known(p.schemaVersion))
        return false;
    const auto types = typesOf(p);
    for (; known(p.schemaVersion); ++p.schemaVersion)
        Step{step(p.schemaVersion), types}.document(p.controls);
    return true;
}
bool migrateDawState(DawState &d) {
    // The applied frame belongs to the committed rig and was written with its schema.
    const auto types = typesOf(d.committed);
    for (auto schema = d.committed.schemaVersion; known(schema); ++schema) {
        Step s{step(schema), types};
        s.document(d.applied.document);
        s.state(d.applied.state);
    }
    bool changed = migratePreset(d.committed);
    if (d.recoveryDraft)
        changed = migratePreset(*d.recoveryDraft) || changed;
    return changed;
}
} // namespace bessel
