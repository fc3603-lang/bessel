#pragma once

#include <cstddef>

namespace bessel::test {
inline thread_local bool probeEnabled{false};
inline thread_local std::size_t allocationCount{0};
inline thread_local std::size_t deallocationCount{0};
struct AllocationProbe {
    AllocationProbe() { allocationCount = 0; deallocationCount = 0; probeEnabled = true; }
    ~AllocationProbe() { probeEnabled = false; }
};
} // namespace bessel::test
