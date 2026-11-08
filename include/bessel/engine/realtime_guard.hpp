#pragma once

#include <cstdint>
#include <mutex>

namespace bessel::realtime {

enum class Operation { allocation, deallocation, lockWait, fileAccess, planDestruction };
struct GuardSnapshot {
    std::uint64_t allocations{}, deallocations{}, locks{}, files{}, planDestructions{};
};

class Scope {
  public:
    Scope() noexcept;
    ~Scope();
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;

  private:
    bool previous_{};
};

[[nodiscard]] bool isAudioThread() noexcept;
void noteForbidden(Operation) noexcept;
// Controlled non-RT entry points check before touching locks/files. This is
// an explicit hook, not arbitrary system-call or private-allocator interposition.
[[nodiscard]] bool permitNonRealtimeOperation(Operation) noexcept;
[[nodiscard]] GuardSnapshot snapshot() noexcept;
void resetCounters() noexcept; // Only after all callbacks are stopped.

class CheckedMutex {
  public:
    void lock(); // Throws before a forbidden RT wait; RT code never calls it.
    bool try_lock() noexcept;
    void unlock() noexcept;

  private:
    std::mutex mutex_;
};

} // namespace bessel::realtime
