#include "bessel/engine/realtime_guard.hpp"

#include <array>
#include <atomic>
#include <stdexcept>

namespace bessel::realtime {
namespace {
thread_local bool audioThread = false;
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
std::array<std::atomic<std::uint64_t>, 5> counts{};
} // namespace
Scope::Scope() noexcept : previous_(audioThread) { audioThread = true; }
Scope::~Scope() { audioThread = previous_; }
bool isAudioThread() noexcept { return audioThread; }
void noteForbidden(Operation operation) noexcept {
    if (audioThread)
        counts[static_cast<unsigned>(operation)].fetch_add(1, std::memory_order_relaxed);
}
bool permitNonRealtimeOperation(Operation operation) noexcept {
    if (!audioThread)
        return true;
    noteForbidden(operation);
    return false;
}
GuardSnapshot snapshot() noexcept {
    return {counts[0].load(std::memory_order_relaxed), counts[1].load(std::memory_order_relaxed),
            counts[2].load(std::memory_order_relaxed), counts[3].load(std::memory_order_relaxed),
            counts[4].load(std::memory_order_relaxed)};
}
void resetCounters() noexcept {
    for (auto &count : counts)
        count.store(0, std::memory_order_relaxed);
}
void CheckedMutex::lock() {
    if (!permitNonRealtimeOperation(Operation::lockWait))
        throw std::logic_error("control lock requested from audio context");
    mutex_.lock();
}
bool CheckedMutex::try_lock() noexcept {
    return permitNonRealtimeOperation(Operation::lockWait) && mutex_.try_lock();
}
void CheckedMutex::unlock() noexcept {
    noteForbidden(Operation::lockWait);
    mutex_.unlock();
}
} // namespace bessel::realtime
