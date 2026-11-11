#include "bessel/application/serial_asset_order.hpp"
#include <algorithm>
#include <map>

namespace bessel {
namespace {
CodecResult<SerialAssetOrder> invalid() {
    return {{}, {{"serial_asset_order", {}, {}, "Expected a complete canonical AMP/CAB serial chain"}}};
}
}
CodecResult<SerialAssetOrder> inspectSerialAssetOrder(const RigDocument &g) {
    std::map<std::string, const NodeSpec *> nodes;
    for (const auto &n : g.nodes) if (!nodes.emplace(n.instanceId, &n).second) return invalid();
    const bool convert = nodes.contains("convert");
    if (nodes.size() != (convert ? 6u : 5u)) return invalid();
    for (const auto &[id, type] : std::map<std::string,std::string>{{"in","utility.input"},
         {"g","utility.gain"},{"cab","cab.ir"},{"out","utility.output"}})
        if (!nodes.contains(id) || nodes.at(id)->typeId != type) return invalid();
    if (!nodes.contains("amp") || (nodes.at("amp")->typeId != "amp.nam.lstm" &&
        nodes.at("amp")->typeId != "amp.nam.wavenet")) return invalid();
    if (convert && nodes.at("convert")->typeId != "utility.mono_to_stereo") return invalid();
    for (const bool reverse : {false,true}) {
        std::vector<std::string> chain{"in","g",reverse?"cab":"amp",reverse?"amp":"cab"};
        if (convert) chain.push_back("convert");
        chain.push_back("out");
        if (g.connections.size() != chain.size()-1) continue;
        bool matches=true;
        for (std::size_t i=1;i<chain.size();++i) {
            const Connection wanted{chain[i-1],"out",chain[i],"in",PortKind::audio};
            if (std::count(g.connections.begin(),g.connections.end(),wanted)!=1) {matches=false;break;}
        }
        if (matches) return {reverse?SerialAssetOrder::cabThenAmp:SerialAssetOrder::ampThenCab,{}};
    }
    return invalid();
}
CodecResult<RigPreset> swapSerialAssets(const RigPreset &source) {
    auto order=inspectSerialAssetOrder(source.graph);
    if (!order) return {{},std::move(order.diagnostics)};
    auto candidate=source;
    const auto exchange=[](std::string &id) {if(id=="amp")id="cab";else if(id=="cab")id="amp";};
    for(auto &edge:candidate.graph.connections) {exchange(edge.sourceId);exchange(edge.destinationId);}
    auto amp=std::find_if(candidate.graph.nodes.begin(),candidate.graph.nodes.end(),[](const NodeSpec &n){return n.instanceId=="amp";});
    auto cab=std::find_if(candidate.graph.nodes.begin(),candidate.graph.nodes.end(),[](const NodeSpec &n){return n.instanceId=="cab";});
    std::swap(amp->layoutSlot,cab->layoutSlot);
    return {std::move(candidate),{}};
}
} // namespace bessel
