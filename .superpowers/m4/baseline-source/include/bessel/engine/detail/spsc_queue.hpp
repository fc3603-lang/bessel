#pragma once

#include <atomic>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <type_traits>

namespace bessel::detail {

// One serialized control producer and one audio consumer. Allocation happens
// only in the constructor. Caller must stop both users before destruction.
template <class T> class SpscQueue {
    static_assert(std::is_trivially_copyable_v<T>);

  public:
    explicit SpscQueue(std::size_t capacity) : capacity_(capacity) {
        if (capacity == 0 || capacity > 65536)
            throw std::invalid_argument("queue capacity must be 1..65536");
        storage_ = std::make_unique<T[]>(capacity + 1);
    }
    bool tryPush(const T &value) noexcept {
        const auto write = write_.load(std::memory_order_relaxed);
        const auto next = advance(write);
        if (next == read_.load(std::memory_order_acquire))
            return false;
        storage_[write] = value;
        write_.store(next, std::memory_order_release);
        return true;
    }
    bool tryPop(T &value) noexcept {
        const auto read = read_.load(std::memory_order_relaxed);
        if (read == write_.load(std::memory_order_acquire))
            return false;
        value = storage_[read];
        read_.store(advance(read), std::memory_order_release);
        return true;
    }
    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }

  private:
    std::size_t capacity_;
    std::unique_ptr<T[]> storage_;
    static_assert(std::atomic<std::size_t>::is_always_lock_free);
    alignas(64) std::atomic<std::size_t> write_{0};
    alignas(64) std::atomic<std::size_t> read_{0};
    std::size_t advance(std::size_t value) const noexcept {
        return value == capacity_ ? 0 : value + 1;
    }
};

} // namespace bessel::detail
