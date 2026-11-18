#include "parameter_migration.hpp"
#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace bessel {
namespace {
// A parameter's range and default as one schema defined it. Each step keeps both sides, so a
// module that changes again later still converts through the definitions of its time.
struct Definition {
    std::string_view id;
    float minimum, maximum, defaultValue;
};
// One module's parameter values, keyed by parameter ID.
using Values = std::map<std::string, float, std::less<>>;
struct TypeChange {
    std::string_view typeId;
    std::vector<Definition> before, after; // every parameter, older and newer schema
    // Turns a complete set of older values into a complete set of newer ones (rename, split,
    // unit change, new parameters). Null keeps the values.
    void (*convert)(Values &) = nullptr;
};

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
         {{"threshold", -80, 0, -18},
          {"ratio", 1, 20, 3},
          {"attack", .1f, 200, 20},
          {"release", 5, 2000, 100},
          {"makeup", -24, 24, 0},
          {"bypass", 0, 1, 0}}}};
    static const std::vector<TypeChange> none;
    return from == 1 ? one : none;
}

const Definition *find(const std::vector<Definition> &defs, std::string_view id) {
    auto d = std::find_if(defs.begin(), defs.end(), [&](const Definition &x) { return x.id == id; });
    return d == defs.end() ? nullptr : &*d;
}

using Types = std::map<std::string, std::string, std::less<>>; // instance ID -> type ID
Types typesOf(const RigPreset &p) {
    Types types;
    for (const auto &n : p.graph.nodes)
        types.emplace(n.instanceId, n.typeId);
    return types;
}

// Stored values for one instance, taken out of a value list, and put back.
Values take(const std::vector<ParameterValue> &list, std::string_view instance) {
    Values out;
    for (const auto &v : list)
        if (v.address.instanceId == instance)
            out[v.address.parameterId] = v.value;
    return out;
}
void put(std::vector<ParameterValue> &list, std::string_view instance, const Values &values) {
    std::erase_if(list, [&](const ParameterValue &v) { return v.address.instanceId == instance; });
    for (const auto &[id, value] : values)
        list.push_back({{std::string{instance}, id}, value});
}

// One instance's conversion through one TypeChange.
struct Change {
    const TypeChange &c;
    std::string_view instance;
    Values base; // older stored base values
    // Older stored values over older defaults, converted to a complete newer set.
    Values newer(const Values &stored) const {
        Values all;
        for (const auto &d : c.before)
            all[std::string{d.id}] = d.defaultValue;
        for (const auto &[id, v] : stored)
            all[id] = v;
        if (c.convert)
            c.convert(all);
        return all;
    }
    Values over(const Values &stored) const {
        auto merged = base;
        for (const auto &[id, v] : stored)
            merged[id] = v;
        return newer(merged);
    }
    // What a partial set (a Scene, a Stomp) keeps after conversion: values that now differ
    // from the converted base, those it stored before, or all of them if it was complete.
    Values partial(const Values &stored) const {
        if (stored.empty())
            return {};
        const auto b = newer(base), all = over(stored);
        const bool complete = std::all_of(c.before.begin(), c.before.end(), [&](const Definition &d) {
            return stored.contains(d.id);
        });
        Values out;
        for (const auto &[id, v] : all)
            if (complete || stored.contains(id) || b.at(id) != v)
                out[id] = v;
        return out;
    }
    // One parameter set to `value`, the rest at the base; nothing if the step removes it.
    std::optional<float> one(std::string_view id, float value) const {
        const auto all = over({{std::string{id}, value}});
        auto v = all.find(id);
        return v == all.end() ? std::nullopt : std::optional{v->second};
    }
    // A binding range on a parameter the step removes is dropped.
    bool target(BindingTarget &t) const {
        if (t.address.instanceId != instance)
            return true;
        auto lo = one(t.address.parameterId, t.minimum);
        auto hi = one(t.address.parameterId, t.maximum);
        if (!lo || !hi)
            return false;
        t.minimum = *lo;
        t.maximum = *hi;
        return true;
    }
    // A host position is a 0-1 place on the parameter's range; keep the value it pointed at.
    // A slot on a parameter the step removes keeps its place but loses its target.
    void position(HostSlot &slot) const {
        const auto &id = slot.address.parameterId;
        const float n = slot.normalizedValue;
        const auto *old = find(c.before, id);
        if (slot.address.instanceId != instance || !old || !(n >= 0 && n <= 1))
            return; // An invalid position is left for validation to reject.
        const auto *d = find(c.after, id);
        auto value = one(id, old->minimum + n * (old->maximum - old->minimum));
        if (!d || !value) {
            slot.targetValid = false;
            return;
        }
        if (d->maximum != d->minimum)
            slot.normalizedValue =
                std::clamp((*value - d->minimum) / (d->maximum - d->minimum), 0.f, 1.f);
    }
    // Stored values plus any converted value that differs from the newer default.
    Values stored() const {
        Values out;
        for (const auto &[id, v] : newer(base)) {
            const auto *d = find(c.after, id);
            if (base.contains(id) || (d && d->defaultValue != v))
                out[id] = v;
        }
        return out;
    }
};

struct Step {
    const std::vector<TypeChange> &changes;
    const Types &types;
    const TypeChange *changeFor(std::string_view type) const {
        for (const auto &c : changes)
            if (c.typeId == type)
                return &c;
        return nullptr;
    }
    void document(ControlDocument &doc) const {
        for (const auto &[instance, type] : types) {
            const auto *c = changeFor(type);
            if (!c)
                continue;
            const Change change{*c, instance, take(doc.baseValues, instance)};
            for (auto &scene : doc.scenes) {
                put(scene.values, instance, change.partial(take(scene.values, instance)));
                std::erase_if(scene.bindings,
                              [&](ControlBinding &b) { return !change.target(b.target); });
            }
            for (auto &stomp : doc.stomps)
                put(stomp.onValues, instance, change.partial(take(stomp.onValues, instance)));
            for (auto &m : doc.macros)
                std::erase_if(m.targets, [&](BindingTarget &t) { return !change.target(t); });
            for (auto &slot : doc.hostSlots)
                change.position(slot);
            put(doc.baseValues, instance, change.stored());
        }
    }
    // Readback values; a parameter the step adds is left out and takes the document's value.
    void state(ControlState &s) const {
        for (const auto &[instance, type] : types) {
            const auto *c = changeFor(type);
            if (!c)
                continue;
            Values base, effective, scene;
            for (const auto &p : s.parameters)
                if (p.address.instanceId == instance) {
                    base[p.address.parameterId] = p.baseValue;
                    effective[p.address.parameterId] = p.effectiveValue;
                    if (p.sceneValue)
                        scene[p.address.parameterId] = *p.sceneValue;
                }
            const Change change{*c, instance, base};
            const auto newBase = change.newer(base), newEffective = change.newer(effective),
                       newScene = change.over(scene);
            std::erase_if(s.parameters, [&](ParameterReadback &p) {
                if (p.address.instanceId != instance)
                    return false;
                const auto &id = p.address.parameterId;
                if (!newEffective.contains(id))
                    return true;
                p.baseValue = newBase.at(id);
                p.effectiveValue = newEffective.at(id);
                if (p.sceneValue)
                    *p.sceneValue = newScene.at(id);
                return false;
            });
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
