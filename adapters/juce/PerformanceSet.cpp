#include "PerformanceSet.hpp"
#include "bessel/application/preset_bank.hpp"
#include <juce_core/juce_core.h>
#include <algorithm>
#include <set>

namespace bessel::desktop {
namespace {
constexpr int format = 1;
constexpr std::array<const char *, 14> actionNames{
    "none", "preset", "scene", "bypass", "channel", "nextSection", "previousSection",
    "songStart", "nextSong", "previousSong", "nextPage", "previousPage", "tuner", "alias"};
bool nameOk(const std::string &name) {
    if (name.size() > maxPerformanceName) return false;
    return std::none_of(name.begin(), name.end(), [](char c) { return static_cast<unsigned char>(c) < 0x20; });
}
std::string bindingProblem(const SwitchBinding &b) {
    switch (b.action) {
    case SwitchAction::preset: return b.number < presetBankSlotCount ? "" : "a switch names a preset position past 120";
    case SwitchAction::scene: return b.number < 4 ? "" : "a switch names a Scene past 4";
    case SwitchAction::bypass: return b.instanceId.empty() ? "a bypass switch names no module" : "";
    case SwitchAction::channel:
        return b.instanceId.empty() || b.number >= 4 ? "a Channel switch needs a module and Channel A-D" : "";
    case SwitchAction::alias:
        return b.number < maxLayoutPages * switchesPerPage && b.instanceId.empty() ? "" : "an alias names no switch";
    default: return b.number == 0 && b.instanceId.empty() ? "" : "a switch action has settings it does not use";
    }
}
juce::var binding(const SwitchBinding &b) {
    auto *o = new juce::DynamicObject;
    o->setProperty("action", actionNames[static_cast<std::size_t>(b.action)]);
    if (b.number) o->setProperty("number", static_cast<int>(b.number));
    if (!b.instanceId.empty()) o->setProperty("module", juce::String(b.instanceId));
    return juce::var(o);
}
bool integer(const juce::var &v, std::int64_t low, std::int64_t high, std::int64_t &out) {
    if (!v.isInt() && !v.isInt64()) return false;
    out = static_cast<std::int64_t>(v);
    return out >= low && out <= high;
}
std::string text(const juce::var &v) { return v.isString() ? v.toString().toStdString() : std::string{}; }
} // namespace

std::string validate(const PerformanceSet &s) {
    if (s.songs.size() > maxSongs) return "at most 128 Songs";
    if (s.setlists.size() > maxSetlists) return "at most 32 Setlists";
    if (s.layouts.size() > maxLayouts) return "at most 16 layouts";
    std::set<std::string> ids;
    for (const auto &song : s.songs) {
        if (song.id.empty() || !nameOk(song.id) || !ids.insert(song.id).second) return "each Song needs its own id";
        if (!nameOk(song.name)) return "a Song name is too long or has control characters";
        if (song.sections.size() > maxSongSections) return "at most 32 sections in a Song";
        for (const auto &section : song.sections) {
            if (!nameOk(section.name)) return "a section name is too long or has control characters";
            if (section.slot >= presetBankSlotCount) return "a section names a preset position past 120";
            if (section.scene < -1 || section.scene > 3) return "a section names a Scene past 4";
        }
    }
    for (const auto &list : s.setlists) {
        if (!nameOk(list.name)) return "a Setlist name is too long or has control characters";
        if (list.songs.size() > maxSetlistEntries) return "at most 128 entries in a Setlist";
        for (const auto &id : list.songs)
            if (!ids.count(id)) return "a Setlist names a Song that is not there";
    }
    for (const auto &layout : s.layouts) {
        if (!nameOk(layout.name)) return "a layout name is too long or has control characters";
        if (layout.pages.empty() || layout.pages.size() > maxLayoutPages) return "a layout has 1 to 8 pages";
        for (const auto &page : layout.pages)
            for (const auto &sw : page.switches) {
                if (!nameOk(sw.label)) return "a switch label is too long or has control characters";
                for (const auto *b : {&sw.press, &sw.hold}) {
                    if (auto why = bindingProblem(*b); !why.empty()) return why;
                    if (b->action != SwitchAction::alias) continue;
                    const auto p = b->number / switchesPerPage, k = b->number % switchesPerPage;
                    if (p >= layout.pages.size()) return "an alias names a page that is not there";
                    const auto &target = layout.pages[p].switches[k];
                    if (&target == &sw || target.press.action == SwitchAction::alias ||
                        target.hold.action == SwitchAction::alias)
                        return "an alias must name another switch that is not an alias";
                }
            }
    }
    if (!s.layouts.empty() && s.startupLayout >= s.layouts.size()) return "the startup layout is not there";
    if (s.layouts.empty() && s.startupLayout != 0) return "the startup layout is not there";
    if (s.switchChannel < 1 || s.switchChannel > 16) return "the foot controller's channel is 1 to 16";
    for (std::size_t k = 0; k < switchesPerPage; ++k)
        if (s.switchLatching[k])
            for (const auto &layout : s.layouts)
                for (const auto &page : layout.pages)
                    if (page.switches[k].hold.action != SwitchAction::none)
                        return "a latching switch has no hold (its pedal sends no release)";
    std::set<std::uint32_t> overridden;
    for (const auto &o : s.presetLayouts)
        if (o.slot >= presetBankSlotCount || o.layout >= s.layouts.size() || !overridden.insert(o.slot).second)
            return "a preset's own layout names no layout, or a position twice";
    std::set<std::int32_t> controllers;
    for (auto cc : s.switchControllers) {
        // Bank Select and the channel-mode messages a host's stop button sends are not switches.
        if (cc < -1 || cc == 0 || cc == 32 || cc > 119) return "a switch's controller is 1 to 119 (not 32)";
        if (cc >= 0 && !controllers.insert(cc).second) return "two switches send the same controller";
    }
    return {};
}

std::string encodePerformanceSet(const PerformanceSet &s) {
    auto *root = new juce::DynamicObject;
    const juce::var keep(root);
    root->setProperty("format", format);
    juce::Array<juce::var> songs;
    for (const auto &song : s.songs) {
        auto *o = new juce::DynamicObject;
        o->setProperty("id", juce::String(song.id));
        o->setProperty("name", juce::String(song.name));
        juce::Array<juce::var> sections;
        for (const auto &section : song.sections) {
            auto *x = new juce::DynamicObject;
            x->setProperty("name", juce::String(section.name));
            x->setProperty("slot", static_cast<int>(section.slot));
            x->setProperty("scene", section.scene);
            sections.add(juce::var(x));
        }
        o->setProperty("sections", sections);
        songs.add(juce::var(o));
    }
    root->setProperty("songs", songs);
    juce::Array<juce::var> setlists;
    for (const auto &list : s.setlists) {
        auto *o = new juce::DynamicObject;
        o->setProperty("name", juce::String(list.name));
        juce::Array<juce::var> entries;
        for (const auto &id : list.songs) entries.add(juce::String(id));
        o->setProperty("songs", entries);
        setlists.add(juce::var(o));
    }
    root->setProperty("setlists", setlists);
    juce::Array<juce::var> layouts;
    for (const auto &layout : s.layouts) {
        auto *o = new juce::DynamicObject;
        o->setProperty("name", juce::String(layout.name));
        juce::Array<juce::var> pages;
        for (const auto &page : layout.pages) {
            juce::Array<juce::var> switches;
            for (const auto &sw : page.switches) {
                auto *x = new juce::DynamicObject;
                x->setProperty("label", juce::String(sw.label));
                x->setProperty("colour", static_cast<juce::int64>(sw.colour));
                x->setProperty("press", binding(sw.press));
                x->setProperty("hold", binding(sw.hold));
                switches.add(juce::var(x));
            }
            pages.add(switches);
        }
        o->setProperty("pages", pages);
        layouts.add(juce::var(o));
    }
    root->setProperty("layouts", layouts);
    root->setProperty("startupLayout", static_cast<int>(s.startupLayout));
    root->setProperty("switchChannel", static_cast<int>(s.switchChannel));
    juce::Array<juce::var> controllers, latching, presetLayouts;
    for (auto cc : s.switchControllers) controllers.add(cc);
    root->setProperty("switchControllers", controllers);
    for (auto l : s.switchLatching) latching.add(l);
    root->setProperty("switchLatching", latching);
    for (const auto &o : s.presetLayouts) {
        auto *x = new juce::DynamicObject;
        x->setProperty("slot", static_cast<int>(o.slot));
        x->setProperty("layout", static_cast<int>(o.layout));
        presetLayouts.add(juce::var(x));
    }
    root->setProperty("presetLayouts", presetLayouts);
    return juce::JSON::toString(keep).toStdString();
}

std::optional<PerformanceSet> decodePerformanceSet(const std::string &bytes, std::string *why) {
    const auto fail = [&](const char *reason) -> std::optional<PerformanceSet> {
        if (why) *why = reason;
        return std::nullopt;
    };
    PerformanceSet s;
    if (bytes.empty()) return s;
    juce::var root;
    if (juce::JSON::parse(juce::String::fromUTF8(bytes.data(), static_cast<int>(bytes.size())), root).failed() ||
        !root.isObject())
        return fail("the library's Songs and layouts cannot be read");
    std::int64_t n{};
    if (!integer(root["format"], format, format, n)) return fail("the library's Songs and layouts are in a newer format");
    if (const auto *songs = root["songs"].getArray())
        for (const auto &o : *songs) {
            Song song{text(o["id"]), text(o["name"]), {}};
            if (const auto *sections = o["sections"].getArray())
                for (const auto &x : *sections) {
                    std::int64_t slot{}, scene{};
                    if (!integer(x["slot"], 0, presetBankSlotCount - 1, slot) || !integer(x["scene"], -1, 3, scene))
                        return fail("a Song section is damaged");
                    song.sections.push_back({text(x["name"]), static_cast<std::uint32_t>(slot),
                                             static_cast<std::int32_t>(scene)});
                }
            s.songs.push_back(std::move(song));
        }
    if (const auto *setlists = root["setlists"].getArray())
        for (const auto &o : *setlists) {
            Setlist list{text(o["name"]), {}};
            if (const auto *entries = o["songs"].getArray())
                for (const auto &id : *entries) list.songs.push_back(text(id));
            s.setlists.push_back(std::move(list));
        }
    if (const auto *layouts = root["layouts"].getArray())
        for (const auto &o : *layouts) {
            FootswitchLayout layout{text(o["name"]), {}};
            if (const auto *pages = o["pages"].getArray())
                for (const auto &p : *pages) {
                    const auto *switches = p.getArray();
                    if (!switches || switches->size() != static_cast<int>(switchesPerPage))
                        return fail("a footswitch page is damaged");
                    FootswitchPage page;
                    for (std::size_t k = 0; k < switchesPerPage; ++k) {
                        const auto &x = (*switches)[static_cast<int>(k)];
                        auto &sw = page.switches[k];
                        sw.label = text(x["label"]);
                        std::int64_t colour{};
                        if (integer(x["colour"], 0, 0xffffffffLL, colour)) sw.colour = static_cast<std::uint32_t>(colour);
                        for (auto [key, into] : {std::pair{"press", &sw.press}, std::pair{"hold", &sw.hold}}) {
                            const auto &b = x[key];
                            const auto name = text(b["action"]);
                            const auto at = std::find(actionNames.begin(), actionNames.end(), name);
                            if (at == actionNames.end()) return fail("a switch action is not known");
                            into->action = static_cast<SwitchAction>(at - actionNames.begin());
                            std::int64_t number{};
                            if (!b["number"].isVoid() && !integer(b["number"], 0, 127, number))
                                return fail("a switch action is damaged");
                            into->number = static_cast<std::uint32_t>(number);
                            into->instanceId = text(b["module"]);
                        }
                    }
                    layout.pages.push_back(page);
                }
            s.layouts.push_back(std::move(layout));
        }
    std::int64_t startup{}, channel{1};
    if (!root["startupLayout"].isVoid() && !integer(root["startupLayout"], 0, maxLayouts, startup))
        return fail("the startup layout is damaged");
    if (!root["switchChannel"].isVoid() && !integer(root["switchChannel"], 1, 16, channel))
        return fail("the foot controller's channel is damaged");
    s.startupLayout = static_cast<std::uint32_t>(startup);
    s.switchChannel = static_cast<std::uint32_t>(channel);
    if (const auto *controllers = root["switchControllers"].getArray()) {
        if (controllers->size() != static_cast<int>(switchesPerPage)) return fail("the foot controller's switches are damaged");
        for (std::size_t k = 0; k < switchesPerPage; ++k) {
            std::int64_t cc{};
            if (!integer((*controllers)[static_cast<int>(k)], -1, 127, cc))
                return fail("the foot controller's switches are damaged");
            s.switchControllers[k] = static_cast<std::int32_t>(cc);
        }
    }
    // Added to format 1 later (read as none when missing).
    for (const char *key : {"switchLatching", "presetLayouts"})
        if (!root[key].isVoid() && !root[key].isArray()) return fail("the foot controller's settings are damaged");
    if (const auto *latching = root["switchLatching"].getArray()) {
        if (latching->size() != static_cast<int>(switchesPerPage)) return fail("the foot controller's switches are damaged");
        for (std::size_t k = 0; k < switchesPerPage; ++k) {
            const auto &v = (*latching)[static_cast<int>(k)];
            if (!v.isBool()) return fail("the foot controller's switches are damaged");
            s.switchLatching[k] = v;
        }
    }
    if (const auto *list = root["presetLayouts"].getArray())
        for (const auto &o : *list) {
            std::int64_t slot{}, layout{};
            if (!integer(o["slot"], 0, presetBankSlotCount - 1, slot) || !integer(o["layout"], 0, maxLayouts, layout))
                return fail("a preset's own layout is damaged");
            s.presetLayouts.push_back({static_cast<std::uint32_t>(slot), static_cast<std::uint32_t>(layout)});
        }
    // A latching switch has no hold (a file from before that rule may hold one): dropped.
    for (std::size_t k = 0; k < switchesPerPage; ++k)
        if (s.switchLatching[k])
            for (auto &layout : s.layouts)
                for (auto &page : layout.pages) page.switches[k].hold = {};
    if (auto problem = validate(s); !problem.empty()) {
        if (why) *why = problem;
        return std::nullopt;
    }
    return s;
}

const Song *songAt(const PerformanceSet &s, const SetlistPosition &p) {
    if (p.setlist >= s.setlists.size()) return nullptr;
    const auto &list = s.setlists[p.setlist];
    if (p.entry >= list.songs.size()) return nullptr;
    for (const auto &song : s.songs)
        if (song.id == list.songs[p.entry]) return &song;
    return nullptr;
}
const SongSection *sectionAt(const PerformanceSet &s, const SetlistPosition &p) {
    const auto *song = songAt(s, p);
    return song && p.section < song->sections.size() ? &song->sections[p.section] : nullptr;
}

std::optional<SetlistPosition> navigate(const PerformanceSet &s, SetlistPosition p, SwitchAction action) {
    if (p.setlist >= s.setlists.size()) return std::nullopt;
    const auto entries = s.setlists[p.setlist].songs.size();
    const auto sections = [&](std::size_t entry) {
        const auto *song = songAt(s, {p.setlist, entry, 0});
        return song ? song->sections.size() : 0;
    };
    // The nearest entry from `from` in steps of `by` that has sections.
    const auto playable = [&](std::ptrdiff_t from, std::ptrdiff_t by) -> std::optional<std::size_t> {
        for (auto e = from; e >= 0 && e < static_cast<std::ptrdiff_t>(entries); e += by)
            if (sections(static_cast<std::size_t>(e))) return static_cast<std::size_t>(e);
        return std::nullopt;
    };
    const auto at = static_cast<std::ptrdiff_t>(p.entry);
    switch (action) {
    case SwitchAction::nextSection:
        if (p.entry < entries && p.section + 1 < sections(p.entry)) return SetlistPosition{p.setlist, p.entry, p.section + 1};
        if (auto e = playable(at + 1, 1)) return SetlistPosition{p.setlist, *e, 0};
        return std::nullopt;
    case SwitchAction::previousSection:
        if (p.entry < entries && p.section > 0 && p.section <= sections(p.entry))
            return SetlistPosition{p.setlist, p.entry, p.section - 1};
        if (auto e = playable(at - 1, -1)) return SetlistPosition{p.setlist, *e, sections(*e) - 1};
        return std::nullopt;
    case SwitchAction::songStart:
        if (p.entry < entries && sections(p.entry)) return SetlistPosition{p.setlist, p.entry, 0};
        return std::nullopt;
    case SwitchAction::nextSong:
        if (auto e = playable(at + 1, 1)) return SetlistPosition{p.setlist, *e, 0};
        return std::nullopt;
    case SwitchAction::previousSong:
        if (auto e = playable(at - 1, -1)) return SetlistPosition{p.setlist, *e, 0};
        return std::nullopt;
    default: return std::nullopt;
    }
}

std::vector<std::string> sectionsUsing(const PerformanceSet &s, std::uint32_t slot) {
    std::vector<std::string> result;
    for (const auto &song : s.songs)
        for (const auto &section : song.sections)
            if (section.slot == slot) result.push_back(song.name + ": " + section.name);
    return result;
}

std::uint32_t layoutForSlot(const PerformanceSet &s, std::uint32_t slot) {
    for (const auto &o : s.presetLayouts)
        if (o.slot == slot) return o.layout;
    return s.layouts.empty() ? 0 : s.startupLayout;
}
SwitchBinding switchBinding(const FootswitchLayout &layout, std::size_t page, std::size_t k, bool hold) {
    if (page >= layout.pages.size() || k >= switchesPerPage) return {};
    auto b = hold ? layout.pages[page].switches[k].hold : layout.pages[page].switches[k].press;
    if (b.action == SwitchAction::alias) {
        const auto p = b.number / switchesPerPage, j = b.number % switchesPerPage;
        if (p >= layout.pages.size()) return {};
        b = hold ? layout.pages[p].switches[j].hold : layout.pages[p].switches[j].press;
        if (b.action == SwitchAction::alias) return {}; // Never followed twice (validate refuses it).
    }
    return b;
}
std::optional<std::size_t> switchForController(const PerformanceSet &s, std::uint32_t channel,
                                               std::uint32_t controller) {
    if (channel != s.switchChannel) return std::nullopt;
    for (std::size_t k = 0; k < switchesPerPage; ++k)
        if (s.switchControllers[k] == static_cast<std::int32_t>(controller)) return k;
    return std::nullopt;
}
} // namespace bessel::desktop
