#include "bessel/engine/realtime_engine.hpp"
#include <cstdio>
int main() {
    bessel::RigDocument doc{"identity", {{"i","utility.input"},{"o","utility.output"}}, {{"i","out","o","in"}}};
    auto prepared = bessel::compileRig(doc, {}, {});
    bessel::RuntimePlan moved(std::move(*prepared.plan));
    bessel::RealtimeEngine engine;
    auto request = engine.beginRequest({1, {}, "identity"});
    auto result = engine.submitPrepared(request.ticket, std::move(prepared.plan));
    std::printf("moved-from submission accepted=%d\n", result == bessel::RequestOutcome::accepted);
    std::fflush(stdout);
    float input=1, output=0; const float* inputs[]={&input}; float* outputs[]={&output};
    engine.process({inputs,outputs,1});
}
