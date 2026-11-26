#include "bessel/desktop/device_session.hpp"
#include "support/test_harness.hpp"

#include <functional>
#include <limits>
#include <type_traits>

using namespace bessel::desktop;
namespace {
// Fake only at the device boundary: these events are not real-device qualification.
struct Backend final : DeviceBackend {
    std::vector<std::string> events;
    std::string openError, startError;
    int openThrow{}, startThrow{};
    DeviceSettings opened;
    std::function<void()> onOpen, onStart;
    std::string open(const DeviceSettings &settings) override {
        events.push_back("open");
        opened = settings;
        if (onOpen)
            onOpen();
        if (openThrow == 1)
            throw std::runtime_error("open exception");
        if (openThrow == 2)
            throw 42;
        return openError;
    }
    std::string start() override {
        events.push_back("start");
        if (onStart)
            onStart();
        if (startThrow == 1)
            throw std::runtime_error("start exception");
        if (startThrow == 2)
            throw 42;
        return startError;
    }
    void stop() noexcept override { events.push_back("stop"); }
    void close() noexcept override { events.push_back("close"); }
};
bool same(const DeviceSettings &a, const DeviceSettings &b) {
    return a.inputName == b.inputName && a.outputName == b.outputName &&
           a.sampleRate == b.sampleRate && a.bufferFrames == b.bufferFrames &&
           a.inputChannels == b.inputChannels && a.outputChannels == b.outputChannels &&
           a.inputStarts == b.inputStarts && a.outputStarts == b.outputStarts;
}
} // namespace

static_assert(!std::is_copy_constructible_v<DeviceSession>);
static_assert(!std::is_move_constructible_v<DeviceSession>);
static_assert(std::is_nothrow_destructible_v<DeviceSession>);

BESSEL_TEST(device_session_default_closed_and_unconfigured, "device_session") {
    Backend backend;
    {
        DeviceSession session(backend);
        CHECK(session.state() == DeviceSessionState::closed);
        CHECK(session.error().empty());
        CHECK(!session.enable());
        session.disable();
        CHECK(session.state() == DeviceSessionState::closed);
    }
    CHECK(backend.events.empty());
}

BESSEL_TEST(device_session_configuration_boundaries, "device_session") {
    Backend backend;
    DeviceSession session(backend);
    for (double rate : {8000.0, 384000.0})
        for (std::uint32_t frames : {1u, 1048576u})
            for (auto channels : {std::pair{1u, 1u}, {1u, 2u}, {2u, 2u}}) {
                DeviceSettings config{std::string(1024, 'i'), "", rate, frames, channels.first,
                                      channels.second};
                CHECK(session.configure(config));
                CHECK(same(session.settings(), config));
                CHECK(session.state() == DeviceSessionState::configured);
                config.inputName = "caller mutation";
                CHECK(session.settings().inputName.size() == 1024);
            }
    const auto saved = session.settings();
    const auto reject = [&](DeviceSettings invalid) {
        CHECK(!session.configure(invalid));
        CHECK(same(session.settings(), saved));
        CHECK(session.state() == DeviceSessionState::configured);
        CHECK(session.error().empty());
    };
    for (double rate :
         {7999.0, 384001.0, std::numeric_limits<double>::infinity(),
          -std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()}) {
        auto bad = saved;
        bad.sampleRate = rate;
        reject(bad);
    }
    for (auto frames : {0u, 1048577u, std::numeric_limits<unsigned>::max()}) {
        auto bad = saved;
        bad.bufferFrames = frames;
        reject(bad);
    }
    for (std::uint32_t in = 0; in <= 4; ++in)
        for (std::uint32_t out = 0; out <= 4; ++out) {
            if ((in == 1 && (out == 1 || out == 2)) || (in == 2 && out == 2))
                continue;
            auto bad = saved;
            bad.inputChannels = in;
            bad.outputChannels = out;
            reject(bad);
        }
    for (bool input : {false, true})
        for (const auto start : {-2, deviceChannelLimit + 1}) {
            auto bad = saved;
            (input ? bad.inputStarts : bad.outputStarts)[1] = start;
            reject(bad);
        }
    for (bool input : {false, true})
        for (const auto &name : {std::string(1025, 'x'), std::string("a\0b", 3)}) {
            auto bad = saved;
            (input ? bad.inputName : bad.outputName) = name;
            reject(bad);
        }
    CHECK(backend.events.empty());
}

BESSEL_TEST(device_session_enable_disable_order_and_reentry_gate, "device_session") {
    Backend backend;
    DeviceSession session(backend);
    const DeviceSettings config{"input", "output", 96000, 512, 1, 2};
    CHECK(session.configure(config));
    backend.onOpen = [&] {
        CHECK(session.state() == DeviceSessionState::opening);
        CHECK(!session.configure({}));
        CHECK(!session.enable());
        CHECK(same(session.settings(), config));
    };
    backend.onStart = [&] { CHECK(session.state() == DeviceSessionState::opening); };
    CHECK(session.enable());
    CHECK(session.state() == DeviceSessionState::active);
    CHECK(same(backend.opened, config));
    CHECK(session.enable());
    CHECK(!session.configure({}));
    CHECK(backend.events == std::vector<std::string>({"open", "start"}));
    session.disable();
    session.disable();
    CHECK(session.state() == DeviceSessionState::configured);
    CHECK(same(session.settings(), config));
    CHECK(session.error().empty());
    CHECK(backend.events == std::vector<std::string>({"open", "start", "stop", "close"}));
    CHECK(session.enable());
}

BESSEL_TEST(device_session_failure_cleanup_diagnostics_and_retry, "device_session") {
    for (int failure = 0; failure < 6; ++failure) {
        Backend backend;
        if (failure == 0)
            backend.openError = "open rejected";
        if (failure == 1)
            backend.startError = "start rejected";
        if (failure == 2)
            backend.openThrow = 1;
        if (failure == 3)
            backend.startThrow = 1;
        if (failure == 4)
            backend.openThrow = 2;
        if (failure == 5)
            backend.startThrow = 2;
        DeviceSession session(backend);
        CHECK(session.configure({}));
        CHECK(!session.enable());
        CHECK(session.state() == DeviceSessionState::error);
        CHECK(!session.error().empty());
        if (failure == 0)
            CHECK(session.error().find("open rejected") != std::string::npos);
        if (failure == 1)
            CHECK(session.error().find("start rejected") != std::string::npos);
        if (failure == 2)
            CHECK(session.error().find("open exception") != std::string::npos);
        if (failure == 3)
            CHECK(session.error().find("start exception") != std::string::npos);
        const bool failedOpen = failure == 0 || failure == 2 || failure == 4;
        CHECK(backend.events == (failedOpen
                                     ? std::vector<std::string>{"open", "stop", "close"}
                                     : std::vector<std::string>{"open", "start", "stop", "close"}));
        const auto savedError = session.error();
        auto invalid = session.settings();
        invalid.bufferFrames = 0;
        CHECK(!session.configure(invalid));
        CHECK(session.state() == DeviceSessionState::error && session.error() == savedError);
        backend.events.clear();
        backend.openError.clear();
        backend.startError.clear();
        backend.openThrow = backend.startThrow = 0;
        CHECK(session.enable());
        CHECK(session.error().empty());
        CHECK(session.state() == DeviceSessionState::active);
        session.disable();
        CHECK(backend.events == std::vector<std::string>({"open", "start", "stop", "close"}));
    }
}

BESSEL_TEST(device_session_failed_attempt_disable_and_reconfigure, "device_session") {
    Backend backend;
    DeviceSession session(backend);
    CHECK(session.configure({}));
    backend.openError = "failure";
    CHECK(!session.enable());
    auto events = backend.events;
    session.disable();
    CHECK(backend.events == events);
    CHECK(session.state() == DeviceSessionState::configured && session.error().empty());
    CHECK(!session.enable());
    CHECK(session.configure({"replacement", ""}));
    CHECK(session.state() == DeviceSessionState::configured && session.error().empty());
}

BESSEL_TEST(device_session_destructor_only_cleans_owned_attempt, "device_session") {
    Backend backend;
    {
        DeviceSession session(backend);
        CHECK(session.configure({}));
    }
    CHECK(backend.events.empty());
    {
        DeviceSession session(backend);
        CHECK(session.configure({}));
        CHECK(session.enable());
    }
    CHECK(backend.events == std::vector<std::string>({"open", "start", "stop", "close"}));
    backend.events.clear();
    backend.startError = "failure";
    {
        DeviceSession session(backend);
        CHECK(session.configure({}));
        CHECK(!session.enable());
    }
    CHECK(backend.events == std::vector<std::string>({"open", "start", "stop", "close"}));
}
