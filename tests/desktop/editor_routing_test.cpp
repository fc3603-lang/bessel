#include "BesselProcessor.hpp"
#include "HostState.hpp"
#include "support/test_modules.hpp"
#include <chrono>
#include <filesystem>
#include <thread>
using namespace bessel;
using namespace bessel::desktop;
using namespace bessel::test;
namespace {
void waitRouting(BesselProcessor &p, bool success = true) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(25);
    while (p.readEditorState().editorBusy && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK(!p.readEditorState().editorBusy);
    if (success) CHECK(p.lastError().empty());
}
void routingAudio(BesselProcessor &p, unsigned blocks = 1) {
    juce::AudioBuffer<float> audio(2,128); juce::MidiBuffer midi;
    for (unsigned b=0;b<blocks;++b) { audio.clear(); p.processBlock(audio,midi); }
}
void routingRestore(BesselProcessor &p,const HostState &state) {
    const auto encoded=encodeHostState(state); CHECK(encoded);
    p.setStateInformation(encoded.value->data(),static_cast<int>(encoded.value->size()));
}
HostState routingSaved(BesselProcessor &p) {
    juce::MemoryBlock bytes;p.getStateInformation(bytes);
    auto decoded=decodeHostState({static_cast<const char *>(bytes.getData()),bytes.getSize()});
    CHECK(decoded);return *decoded.value;
}
#if BESSEL_TEST_EDITOR_USER_ASSETS
void routingAssets(BesselProcessor &p) {
    CHECK(p.requestEditorAssets(BESSEL_USER_NAM_FIXTURE_PATH,BESSEL_USER_IR_FIXTURE_PATH));
    waitRouting(p); CHECK(p.readEditorState().swapToken);
}
#endif
}
BESSEL_TEST(editor_routing_missing_assets_and_empty_foreign_tokens_reject,"editor_routing") {
    BesselProcessor p,other; CHECK(!p.readEditorState().swapToken);
    CHECK(!p.requestEditorSwapAssets({}));
    CHECK(!p.requestEditorSwapAssets({1,1,1,1,1}));
    p.prepareToPlay(48000,128);CHECK(p.lastError().empty());
    CHECK(!p.readEditorState().swapToken);CHECK(!p.requestEditorSwapAssets({}));
    CHECK(p.readEditorState().assetOrder==SerialAssetOrder::ampThenCab);
    CHECK(p.readEditorState().supportedGain); CHECK(!other.readEditorState().swapToken);
}
#if BESSEL_TEST_EDITOR_USER_ASSETS
BESSEL_TEST(editor_routing_off_swap_preserves_graph_identity_host_values_and_positions,"editor_routing") {
    BesselProcessor p; routingAssets(p);p.getParameters()[0]->setValue(.5625f);
    for(int i=1;i<128;++i)p.getParameters()[i]->setValue(static_cast<float>(i)/128.f);
    const auto before=p.snapshotEditorPresetForSave();CHECK(before);
    const auto token=*p.readEditorState().swapToken;
    CHECK(p.requestEditorSwapAssets(token));waitRouting(p);
    const auto shown=p.readEditorState();CHECK(!shown.prepared && !shown.pending);
    CHECK(shown.assetOrder==SerialAssetOrder::cabThenAmp);CHECK(shown.swapToken);
    CHECK(!p.requestEditorSwapAssets(token));
    auto after=p.snapshotEditorPresetForSave();CHECK(after);
    CHECK(after.value->assets==before.value->assets);
    CHECK(after.value->controls==before.value->controls);
    for(int i=0;i<128;++i)CHECK_NEAR(p.getParameters()[i]->getValue(),i?static_cast<float>(i)/128.f:.5625f,1e-7);
    for(const auto &node:after.value->graph.nodes) {
        if(node.instanceId=="amp")CHECK(node.layoutSlot==5);
        if(node.instanceId=="cab")CHECK(node.layoutSlot==3);
    }
    CHECK(p.requestEditorSwapAssets(*shown.swapToken));waitRouting(p);
    CHECK(p.readEditorState().assetOrder==SerialAssetOrder::ampThenCab);
}
#endif
