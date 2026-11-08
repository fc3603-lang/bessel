#include "rig_io.hpp"
#include "text.hpp"
#include <charconv>
#include <cmath>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
namespace offline {
namespace {
template <class T> T number(const std::string &s) {
    T v{};
    auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc{} || end != s.data() + s.size())
        throw std::runtime_error("invalid number: " + s);
    if constexpr (std::is_floating_point_v<T>)
        if (!std::isfinite(v))
            throw std::runtime_error("non-finite rig value");
    return v;
}
std::pair<std::string, std::string> endpoint(const std::string &s) {
    auto p = s.find(':');
    if (p == std::string::npos || p == 0 || p + 1 == s.size() ||
        s.find(':', p + 1) != std::string::npos)
        throw std::runtime_error("invalid endpoint: " + s);
    return {s.substr(0, p), s.substr(p + 1)};
}
} // namespace
Rig readRig(const std::filesystem::path &path) {
    requireUtf8(path.string(), "rig path");
    std::ifstream in(path);
    if (!in)
        throw std::runtime_error("cannot open rig: " + path.string());
    if (std::filesystem::file_size(path) > 1024 * 1024)
        throw std::runtime_error("rig exceeds 1 MiB");
    Rig rig;
    std::string line;
    if (!std::getline(in, line))
        throw std::runtime_error("missing rig version");
    requireUtf8(line, "rig version line");
    if (!line.empty() && line.back() == '\r')
        line.pop_back();
    if (line != "bessel-rig 1")
        throw std::runtime_error("expected bessel-rig 1 first line");
    bool id = false, io = false;
    std::set<std::string> ids;
    unsigned lineno = 1;
    while (std::getline(in, line)) {
        ++lineno;
        requireUtf8(line, "rig line " + std::to_string(lineno));
        std::istringstream ss(line);
        std::vector<std::string> t;
        std::string part;
        while (ss >> part)
            t.push_back(part);
        if (t.empty() || t[0].starts_with('#'))
            continue;
        try {
            if (t[0] == "rig") {
                if (t.size() != 2 || id)
                    throw std::runtime_error("duplicate/invalid rig field");
                id = true;
                rig.document.rigId = t[1];
            } else if (t[0] == "io") {
                if (t.size() != 3 || io)
                    throw std::runtime_error("duplicate/invalid io field");
                io = true;
                rig.profile.inputChannels = number<std::uint32_t>(t[1]);
                rig.profile.outputChannels = number<std::uint32_t>(t[2]);
                if (!rig.profile.inputChannels || rig.profile.inputChannels > 8 ||
                    !rig.profile.outputChannels || rig.profile.outputChannels > 8)
                    throw std::runtime_error("io channels must be 1..8");
            } else if (t[0] == "node") {
                if (t.size() < 3 || rig.document.nodes.size() >= rig.profile.maxNodes ||
                    !ids.insert(t[1]).second)
                    throw std::runtime_error("invalid/duplicate node or node capacity exceeded");
                bessel::NodeSpec n;
                n.instanceId = t[1];
                n.typeId = t[2];
                std::set<std::string> fields;
                for (std::size_t k = 3; k < t.size(); ++k) {
                    auto p = t[k].find('=');
                    if (p == std::string::npos)
                        throw std::runtime_error("expected key=value");
                    auto key = t[k].substr(0, p), v = t[k].substr(p + 1);
                    if (!fields.insert(key).second)
                        throw std::runtime_error("duplicate node field: " + key);
                    if (key == "channels")
                        n.channels = number<std::uint32_t>(v);
                    else if (key == "interface")
                        n.interfaceChannel = number<std::uint32_t>(v);
                    else if (key == "gain")
                        n.gain = number<float>(v);
                    else if (key == "mix_a")
                        n.mixGains[0] = number<float>(v);
                    else if (key == "mix_b")
                        n.mixGains[1] = number<float>(v);
                    else if (key == "delay")
                        n.delayFrames = number<std::uint32_t>(v);
                    else if (key == "latency")
                        n.algorithmLatencyFrames = number<std::uint32_t>(v);
                    else if (key == "slot")
                        n.layoutSlot = number<std::int32_t>(v);
                    else
                        throw std::runtime_error("unknown node field: " + key);
                }
                if (!n.channels || n.channels > 8)
                    throw std::runtime_error("node channels must be 1..8");
                rig.document.nodes.push_back(n);
            } else if (t[0] == "connect") {
                if (t.size() < 3 || t.size() > 4 || (t.size() == 4 && t[3] != "sidechain") ||
                    rig.document.connections.size() >= rig.profile.maxConnections)
                    throw std::runtime_error("invalid connect or connection capacity exceeded");
                auto src = endpoint(t[1]), dst = endpoint(t[2]);
                rig.document.connections.push_back(
                    {src.first, src.second, dst.first, dst.second,
                     t.size() == 4 ? bessel::PortKind::sidechain : bessel::PortKind::audio});
            } else
                throw std::runtime_error("unknown rig directive: " + t[0]);
        } catch (const std::exception &e) {
            throw std::runtime_error("rig line " + std::to_string(lineno) + ": " + e.what());
        }
    }
    if (!id || !io)
        throw std::runtime_error("rig requires rig and io fields");
    for (const auto &c : rig.document.connections)
        if (!ids.contains(c.sourceId) || !ids.contains(c.destinationId))
            throw std::runtime_error("connection references undefined node");
    return rig;
}
} // namespace offline
