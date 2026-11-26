#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

// A module's signal for a reader that is not on the audio thread (an analyser view): one
// audio writer, any number of readers, no locks on the audio side. A reader may see a block
// half written, which a spectrum over thousands of samples does not notice.
namespace bessel {

class SignalTap {
  public:
    static constexpr std::size_t frames = 1u << 14;
    SignalTap() : samples_(new std::atomic<float>[2 * frames]()) {}
    // Audio thread: appends a block (right may be null: the left again).
    void write(const float *left, const float *right, std::uint32_t count) noexcept {
        auto at = written_.load(std::memory_order_relaxed);
        for (std::uint32_t f = 0; f < count; ++f, ++at) {
            const auto slot = static_cast<std::size_t>(at % frames);
            samples_[slot].store(left[f], std::memory_order_relaxed);
            samples_[frames + slot].store(right ? right[f] : left[f], std::memory_order_relaxed);
        }
        written_.store(at, std::memory_order_release);
    }
    // Any thread: the latest count frames (at most frames) of each channel, oldest first.
    // Returns how many frames have been written in all (0: nothing yet).
    std::uint64_t read(std::vector<float> &left, std::vector<float> &right, std::size_t count) const {
        count = std::min(count, frames);
        left.assign(count, 0.f);
        right.assign(count, 0.f);
        const auto end = written_.load(std::memory_order_acquire);
        const auto have = static_cast<std::size_t>(std::min<std::uint64_t>(end, count));
        for (std::size_t i = 0; i < have; ++i) {
            const auto slot = static_cast<std::size_t>((end - have + i) % frames);
            left[count - have + i] = samples_[slot].load(std::memory_order_relaxed);
            right[count - have + i] = samples_[frames + slot].load(std::memory_order_relaxed);
        }
        return end;
    }

  private:
    std::unique_ptr<std::atomic<float>[]> samples_;
    std::atomic<std::uint64_t> written_{0};
};

// A looper's transport for the editor: one audio writer, any reader.
struct LooperStatus {
    std::atomic<int> state{0}; // Empty, Recording, Playing, Overdub, Stopped.
    std::atomic<std::uint32_t> length{0}, position{0};
    std::atomic<bool> undoable{false};
};

// A tone match's captures for the processor: the energy per band (sums of squares) and frames
// added up on each side, and whether each is capturing now. One audio writer, any reader. A
// module goes on from the status it is given (a module rebuilt by an edit keeps its captures);
// the processor decides when captures end by giving out a new status (forgetToneMatches).
struct ToneMatchStatus {
    std::array<std::atomic<double>, 31> reference{}, local{};
    std::atomic<std::uint64_t> referenceFrames{0}, localFrames{0};
    std::atomic<bool> capturingReference{false}, capturingLocal{false};
};

// The taps of one rig's modules by instance ID, shared by every plan that builds them, so a
// module rebuilt by an edit keeps writing where the reader looks. Not for the audio thread.
class TapBoard {
  public:
    std::shared_ptr<SignalTap> tapFor(std::string_view instanceId) {
        std::lock_guard lock(mutex_);
        auto &tap = taps_[std::string(instanceId)];
        if (!tap) tap = std::make_shared<SignalTap>();
        return tap;
    }
    std::shared_ptr<LooperStatus> looperFor(std::string_view instanceId) {
        std::lock_guard lock(mutex_);
        auto &status = loopers_[std::string(instanceId)];
        if (!status) status = std::make_shared<LooperStatus>();
        return status;
    }
    std::shared_ptr<const LooperStatus> findLooper(std::string_view instanceId) const {
        std::lock_guard lock(mutex_);
        const auto found = loopers_.find(std::string(instanceId));
        return found == loopers_.end() ? nullptr : found->second;
    }
    std::shared_ptr<ToneMatchStatus> toneMatchFor(std::string_view instanceId) {
        std::lock_guard lock(mutex_);
        auto &status = toneMatches_[std::string(instanceId)];
        if (!status) status = std::make_shared<ToneMatchStatus>();
        return status;
    }
    std::shared_ptr<const ToneMatchStatus> findToneMatch(std::string_view instanceId) const {
        std::lock_guard lock(mutex_);
        const auto found = toneMatches_.find(std::string(instanceId));
        return found == toneMatches_.end() ? nullptr : found->second;
    }
    using ToneMatches = std::map<std::string, std::shared_ptr<ToneMatchStatus>>;
    // The tone matches' captures end except for these instance IDs (all of them end with an
    // empty list): a module built later on another ID starts empty. Modules still playing keep
    // the status they hold. Returns what was forgotten, for keepToneMatches when the change
    // they were forgotten for does not happen.
    ToneMatches forgetToneMatches(const std::vector<std::string> &keep = {}) {
        std::lock_guard lock(mutex_);
        ToneMatches forgotten;
        for (auto it = toneMatches_.begin(); it != toneMatches_.end();)
            if (std::find(keep.begin(), keep.end(), it->first) == keep.end()) { forgotten.insert(*it); it = toneMatches_.erase(it); }
            else ++it;
        return forgotten;
    }
    // Puts forgotten captures back (an ID given a new status since keeps the new one).
    void keepToneMatches(const ToneMatches &forgotten) {
        std::lock_guard lock(mutex_);
        for (const auto &entry : forgotten) toneMatches_.insert(entry);
    }
    std::shared_ptr<const SignalTap> find(std::string_view instanceId) const {
        std::lock_guard lock(mutex_);
        const auto found = taps_.find(std::string(instanceId));
        return found == taps_.end() ? nullptr : found->second;
    }

  private:
    mutable std::mutex mutex_;
    std::map<std::string, std::shared_ptr<SignalTap>> taps_;
    std::map<std::string, std::shared_ptr<LooperStatus>> loopers_;
    ToneMatches toneMatches_;
};
} // namespace bessel
