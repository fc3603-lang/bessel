#pragma once

#include <cstddef>

namespace bessel::test {
inline thread_local bool probeEnabled{false};
inline thread_local std::size_t allocationCount{0};
inline thread_local std::size_t deallocationCount{0};
// Failure injection is thread local, so concurrent audio threads are unaffected.
inline thread_local std::size_t rejectAllocationsAtOrAbove{0};
struct AllocationFailureScope {
    std::size_t previous{rejectAllocationsAtOrAbove};
    ~AllocationFailureScope() { rejectAllocationsAtOrAbove = previous; }
};
struct AllocationProbe {
    AllocationProbe() {
        allocationCount = 0;
        deallocationCount = 0;
        probeEnabled = true;
    }
    ~AllocationProbe() { probeEnabled = false; }
};
} // namespace bessel::test
