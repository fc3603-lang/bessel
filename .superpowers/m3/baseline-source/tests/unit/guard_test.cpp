#include "bessel/engine/realtime_guard.hpp"
#include "support/test_harness.hpp"

#include <new>

using namespace bessel::realtime;

BESSEL_TEST(guard_scope_is_thread_local_and_nested, "guard") {
    resetCounters();
    CHECK(!isAudioThread());
    {
        Scope outer;
        CHECK(isAudioThread());
        {
            Scope inner;
            CHECK(isAudioThread());
        }
        CHECK(isAudioThread());
    }
    CHECK(!isAudioThread());
    CHECK(permitNonRealtimeOperation(Operation::fileAccess));
    CHECK(snapshot().files == 0);
    resetCounters();
}

BESSEL_TEST(guard_blocks_controlled_lock_and_file_entries, "guard") {
    resetCounters();
    CheckedMutex mutex;
    bool locked = false, fileAllowed = true;
    {
        Scope audio;
        locked = mutex.try_lock();
        if (locked)
            mutex.unlock();
        fileAllowed = permitNonRealtimeOperation(Operation::fileAccess);
        noteForbidden(Operation::planDestruction);
    }
    CHECK(!locked);
    CHECK(!fileAllowed);
    const auto counts = snapshot();
    CHECK(counts.locks == 1);
    CHECK(counts.files == 1);
    CHECK(counts.planDestructions == 1);
    CHECK(mutex.try_lock());
    mutex.unlock();
    resetCounters();
}

BESSEL_TEST(guard_observes_actual_cpp_array_and_aligned_allocations, "guard") {
    resetCounters();
    {
        Scope audio;
        auto *a = ::operator new(16);
        ::operator delete(a);
        auto *b = ::operator new[](32);
        ::operator delete[](b);
        auto *c = ::operator new[](64, std::align_val_t{64});
        ::operator delete[](c, std::align_val_t{64});
    }
    const auto counts = snapshot();
    CHECK(counts.allocations == 3);
    CHECK(counts.deallocations == 3);
    resetCounters();
}
