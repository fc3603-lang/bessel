#include "bessel/persistence/state_codec.hpp"
#include "support/test_harness.hpp"
using namespace bessel;
BESSEL_TEST(version_strict_manifest_copy_and_future_rejection, "version") {
    RigPreset p;
    p.graph.rigId = "r";
    p.graph.nodes = {{"g", "utility.gain"}};
    auto v = validatePreset(p);
    CHECK(v);
    CHECK(v.value->modules.size() == 1);
    CHECK(p.modules.empty());
    p = *v.value;
    for (auto version : {0u, 2u}) {
        auto bad = p;
        bad.schemaVersion = version;
        CHECK(!encodePreset(bad));
    }
    auto bad = p;
    bad.modules[0].algorithmVersion = 2;
    CHECK(!encodePreset(bad));
    bad = p;
    bad.modules[0].parameterSchemaVersion = 2;
    CHECK(!encodePreset(bad));
    bad = p;
    bad.modules[0].qualityProfile = "future";
    CHECK(!encodePreset(bad));
    bad = p;
    bad.graph.nodes[0].typeId = "unknown";
    CHECK(!encodePreset(bad));
    bad = p;
    bad.modules[0].instanceId = "missing";
    CHECK(!encodePreset(bad));
}
