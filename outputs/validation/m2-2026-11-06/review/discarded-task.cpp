#include "bessel/application/rig_service.hpp"
#include <iostream>
int main() {
    bessel::RealtimeEngine engine({}, {1,1,1,1});
    bessel::RigService service(engine, [](bessel::RigService::Task) {});
    bessel::RigDocument document; document.rigId = "dropped";
    const auto first = service.beginRequest(document, {}, 1);
    const auto receipt = service.readRequest(first.ticket);
    const auto receipts = engine.collectRetired();
    const auto second = service.beginRequest(document, {}, 2);
    std::cout << "first accepted=" << (first.outcome == bessel::RequestOutcome::accepted)
              << " remains preparing=" << (receipt.state == bessel::RequestState::preparing)
              << " collected=" << receipts.size()
              << " next busy=" << (second.outcome == bessel::RequestOutcome::busy) << '\n';
    return receipt.state == bessel::RequestState::preparing && receipts.empty() && second.outcome == bessel::RequestOutcome::busy ? 1 : 0;
}
