#include "allocation_probe.hpp"
#include "bessel/engine/realtime_guard.hpp"
#include <cstdlib>
#include <new>

// Test executable only: intercept allocation AND destruction while process runs.
// This does not intercept third-party private allocators or prove lock freedom.
void *operator new(std::size_t bytes) {
    if (bessel::test::rejectAllocationsAtOrAbove &&
        bytes >= bessel::test::rejectAllocationsAtOrAbove)
        throw std::bad_alloc();
    bessel::realtime::noteForbidden(bessel::realtime::Operation::allocation);
    if (bessel::test::probeEnabled)
        ++bessel::test::allocationCount;
    if (auto *p = std::malloc(bytes == 0 ? 1 : bytes))
        return p;
    throw std::bad_alloc();
}
void *operator new[](std::size_t bytes) { return ::operator new(bytes); }
void operator delete(void *p) noexcept {
    if (p)
        bessel::realtime::noteForbidden(bessel::realtime::Operation::deallocation);
    if (p && bessel::test::probeEnabled)
        ++bessel::test::deallocationCount;
    std::free(p);
}
void operator delete[](void *p) noexcept { ::operator delete(p); }
void *operator new(std::size_t bytes, std::align_val_t alignment) {
    if (bessel::test::rejectAllocationsAtOrAbove &&
        bytes >= bessel::test::rejectAllocationsAtOrAbove)
        throw std::bad_alloc();
    bessel::realtime::noteForbidden(bessel::realtime::Operation::allocation);
    if (bessel::test::probeEnabled)
        ++bessel::test::allocationCount;
    void *p{};
    if (posix_memalign(&p, static_cast<std::size_t>(alignment), bytes == 0 ? 1 : bytes) != 0)
        throw std::bad_alloc();
    return p;
}
void *operator new[](std::size_t bytes, std::align_val_t alignment) {
    return ::operator new(bytes, alignment);
}
void operator delete(void *p, std::align_val_t) noexcept { ::operator delete(p); }
void operator delete[](void *p, std::align_val_t) noexcept { ::operator delete(p); }
void *operator new(std::size_t bytes, const std::nothrow_t &) noexcept {
    try {
        return ::operator new(bytes);
    } catch (...) {
        return nullptr;
    }
}
void *operator new[](std::size_t bytes, const std::nothrow_t &) noexcept {
    try {
        return ::operator new[](bytes);
    } catch (...) {
        return nullptr;
    }
}
void operator delete(void *p, const std::nothrow_t &) noexcept { ::operator delete(p); }
void operator delete[](void *p, const std::nothrow_t &) noexcept { ::operator delete[](p); }
#if defined(__cpp_sized_deallocation)
void operator delete(void *p, std::size_t) noexcept { ::operator delete(p); }
void operator delete[](void *p, std::size_t) noexcept { ::operator delete(p); }
void operator delete(void *p, std::size_t, std::align_val_t) noexcept { ::operator delete(p); }
void operator delete[](void *p, std::size_t, std::align_val_t) noexcept { ::operator delete(p); }
#endif
