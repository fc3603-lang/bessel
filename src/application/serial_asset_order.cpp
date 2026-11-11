#include "bessel/application/serial_asset_order.hpp"

namespace bessel {
CodecResult<SerialAssetOrder> inspectSerialAssetOrder(const RigDocument &) {
    return {{}, {{"serial_asset_order", {}, {}, "Serial asset inspection is not implemented"}}};
}
CodecResult<RigPreset> swapSerialAssets(const RigPreset &) {
    return {{}, {{"serial_asset_order", {}, {}, "Serial asset swap is not implemented"}}};
}
} // namespace bessel
