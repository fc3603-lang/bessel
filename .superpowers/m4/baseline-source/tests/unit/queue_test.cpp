#include "bessel/engine/detail/spsc_queue.hpp"
#include "support/test_harness.hpp"

#include <atomic>
#include <thread>

using bessel::detail::SpscQueue;

BESSEL_TEST(queue_single_slot_full_and_wraparound, "queue") {
    SpscQueue<unsigned> queue(1);
    unsigned value = 999;
    CHECK(!queue.tryPop(value));
    CHECK(value == 999);
    for (unsigned i = 0; i < 100; ++i) {
        CHECK(queue.tryPush(i));
        CHECK(!queue.tryPush(i + 1));
        CHECK(queue.tryPop(value));
        CHECK(value == i);
        CHECK(!queue.tryPop(value));
    }
}

BESSEL_TEST(queue_fifo_and_invalid_capacity, "queue") {
    SpscQueue<unsigned> queue(3);
    CHECK(queue.capacity() == 3);
    for (unsigned i = 0; i < 3; ++i)
        CHECK(queue.tryPush(i));
    CHECK(!queue.tryPush(9));
    for (unsigned i = 0; i < 3; ++i) {
        unsigned value{};
        CHECK(queue.tryPop(value));
        CHECK(value == i);
    }
    for (auto capacity : {0U, 65537U}) {
        bool rejected = false;
        try {
            SpscQueue<unsigned> bad(capacity);
        } catch (const std::invalid_argument &) {
            rejected = true;
        }
        CHECK(rejected);
    }
}

BESSEL_TEST(queue_real_concurrent_fifo, "queue") {
    SpscQueue<std::uint64_t> queue(7);
    std::atomic<bool> failed{false};
    std::atomic<bool> abort{false};
    constexpr std::uint64_t count = 100000;
    std::thread producer([&] {
        for (std::uint64_t n = 1; n <= count && !abort.load(); ++n)
            while (!queue.tryPush(n) && !abort.load())
                std::this_thread::yield();
    });
    for (std::uint64_t expected = 1; expected <= count; ++expected) {
        std::uint64_t value{};
        while (!queue.tryPop(value))
            std::this_thread::yield();
        if (value != expected) {
            failed = true;
            abort = true;
            break;
        }
    }
    producer.join();
    CHECK(!failed);
}
