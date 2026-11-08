#include "bessel/engine/realtime_engine.hpp"
#include <cstdio>
#include <cstdlib>
#include <new>
static std::size_t rejectAt;
void* operator new(std::size_t n) { if (rejectAt && n>=rejectAt) throw std::bad_alloc(); if(auto p=std::malloc(n?n:1)) return p; throw std::bad_alloc(); }
void operator delete(void* p) noexcept { std::free(p); }
int main() {
    bessel::RigDocument doc{"identity", {{"i","utility.input"},{"o","utility.output"}}, {{"i","out","o","in"}}};
    bessel::RealtimeEngine engine;
    float input=1, output=0; const float* inputs[]={&input}; float* outputs[]={&output};
    auto first = engine.beginRequest({1, {}, "identity"});
    engine.submitPrepared(first.ticket, bessel::compileRig(doc, {}, {}).plan);
    engine.process({inputs,outputs,1});
    auto second = engine.beginRequest({2, {}, "identity"});
    engine.submitPrepared(second.ticket, bessel::compileRig(doc, {}, {}).plan);
    engine.process({inputs,outputs,1});
    bool threw=false;
    rejectAt=2*sizeof(bessel::RequestReceipt);
    try { engine.collectRetired(); } catch(const std::bad_alloc&) { threw=true; }
    rejectAt=0;
    unsigned firstApplied=0,firstRetired=0;
    for(const auto& r:engine.collectRetired()) if(r.ticket==first.ticket) {
        firstApplied+=r.state==bessel::RequestState::applied;
        firstRetired+=r.state==bessel::RequestState::retired;
    }
    std::printf("collection threw=%d retry first applied=%u first retired=%u\n",threw,firstApplied,firstRetired);
    return threw && !firstApplied && firstRetired ? 1 : 0;
}
