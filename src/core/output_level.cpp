#include "mercury/core/output_level.hpp"

#include <algorithm>
#include <cmath>

namespace mercury::core {

namespace {

// Just under full scale (-0.3 dB), so what follows - the volume setting, a
// sound card's own filter - has a little room.
constexpr double kCeiling = 32767.0 * 0.966;
// How quickly the level comes back after a peak: most of the way in 0.15 s at
// 44.1kHz. Faster is heard as the music pumping, slower as it staying down.
constexpr double kRelease = 1.0 / (44100.0 * 0.15);

}  // namespace

void OutputLevel::process(std::vector<std::int16_t>& samples) noexcept {
    for (auto& sample : samples) {
        const double loud = static_cast<double>(sample) * gain_;
        const double size = std::abs(loud);
        ahead_[at_] = loud;
        need_[at_] = size > kCeiling ? kCeiling / size : 1.0;

        // Down at once to whatever the loudest sample in view needs, back up
        // slowly. held_ is never above what any sample in view needs.
        double lowest = 1.0;
        if (held_ < 1.0 || need_[at_] < 1.0) {
            lowest = *std::min_element(need_.begin(), need_.end());
        }
        held_ = std::min(lowest, held_ + (1.0 - held_) * kRelease);
        if (held_ > 0.99999) {
            held_ = lowest;
        }
        ramp_[at_] = held_;
        at_ = (at_ + 1) % kLookAhead;

        // The oldest sample in view goes out. Every value being averaged was
        // taken while it was in view, so the average cannot exceed its need.
        double reduction = 1.0;
        if (std::any_of(ramp_.begin(), ramp_.end(), [](double each) { return each < 1.0; })) {
            reduction = 0.0;
            for (const auto each : ramp_) {
                reduction += each;
            }
            reduction /= static_cast<double>(kLookAhead);
        }
        sample = static_cast<std::int16_t>(std::clamp(std::lround(ahead_[at_] * reduction), -32768L, 32767L));
    }
}

void OutputLevel::reset() noexcept {
    ahead_.fill(0.0);
    need_.fill(1.0);
    ramp_.fill(1.0);
    at_ = 0;
    held_ = 1.0;
}

}  // namespace mercury::core
