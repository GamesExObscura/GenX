// The Mega Drive's output level (issue #79): a gain that never clips.

#include "mercury/core/output_level.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

int failures = 0;

void check(const char* what, bool ok) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

using mercury::core::OutputLevel;
constexpr std::size_t kLate = OutputLevel::kLookAhead - 1;

std::vector<std::int16_t> tone(double size, double hz, std::size_t count) {
    std::vector<std::int16_t> out(count);
    for (std::size_t i = 0; i < count; ++i) {
        out[i] = static_cast<std::int16_t>(
            std::lround(size * std::sin(2.0 * 3.14159265358979 * hz * static_cast<double>(i) / 44100.0)));
    }
    return out;
}

int loudest(const std::vector<std::int16_t>& samples) {
    int most = 0;
    for (const auto each : samples) {
        most = std::max(most, std::abs(static_cast<int>(each)));
    }
    return most;
}

void test_quiet_sound_is_only_multiplied() {
    const auto in = tone(5000, 440, 20000);
    auto out = in;
    OutputLevel level(5.0);
    level.process(out);
    bool exact = true;
    for (std::size_t i = kLate; i < out.size(); ++i) {
        exact = exact && out[i] == in[i - kLate] * 5;
    }
    check("below the ceiling every sample is the gain times the original", exact);
    check("and nothing was turned down", level.reduction() == 1.0);
}

void test_loud_sound_never_clips() {
    // Full scale at the input, five times over the ceiling, starting suddenly.
    std::vector<std::int16_t> in(4000, 0);
    const auto loud = tone(32767, 1000, 40000);
    in.insert(in.end(), loud.begin(), loud.end());
    auto out = in;
    OutputLevel level(5.0);
    level.process(out);
    check("full scale input stays under the ceiling", loudest(out) <= 31654);
    check("and is not turned down more than it needs", loudest(out) > 31000);
    // It is the same wave turned down, not one with its tops cut off.
    double most = 0.0;
    for (std::size_t i = 20000; i + 1 < out.size(); ++i) {
        const double want = in[i - kLate] * (31653.0 / 32767.0);
        most = std::max(most, std::abs(out[i] - want));
    }
    check("the shape of the wave is kept", most < 150.0);
}

void test_one_spike() {
    std::vector<std::int16_t> samples(200000, 1000);
    samples[1000] = -32768;
    OutputLevel level(6.0);
    level.process(samples);
    check("a single spike is caught too", samples[1000 + kLate] >= -31654 && samples[1000 + kLate] < -31000);
    // No click on the way down: 64 even steps at most.
    int step = 0;
    for (std::size_t i = kLate + 1; i < 900 + kLate; ++i) {
        step = std::max(step, std::abs(samples[i] - samples[i - 1]));
    }
    for (std::size_t i = 940; i < 1000 + kLate; ++i) {
        step = std::max(step, std::abs(samples[i] - samples[i - 1]));
    }
    check("the way down is a ramp", step <= 6000 / 64 + 1);
    check("and the level comes all the way back", samples.back() == 6000);
}

void test_blocks_do_not_matter() {
    auto whole = tone(20000, 300, 30000);
    auto pieces = whole;
    OutputLevel a(5.0);
    a.process(whole);
    OutputLevel b(5.0);
    std::vector<std::int16_t> joined;
    for (std::size_t at = 0; at < pieces.size();) {
        const auto size = std::min<std::size_t>(1 + (at * 7) % 977, pieces.size() - at);
        std::vector<std::int16_t> part(pieces.begin() + static_cast<std::ptrdiff_t>(at),
                                       pieces.begin() + static_cast<std::ptrdiff_t>(at + size));
        b.process(part);
        joined.insert(joined.end(), part.begin(), part.end());
        at += size;
    }
    check("any block size gives the same sound", joined == whole);
}

void test_reset() {
    OutputLevel level(5.0);
    auto loud = tone(32767, 200, 5000);
    level.process(loud);
    level.reset();
    std::vector<std::int16_t> quiet(500, 0);
    level.process(quiet);
    check("a new game starts from silence", loudest(quiet) == 0 && level.reduction() == 1.0);
}

}  // namespace

int main() {
    test_quiet_sound_is_only_multiplied();
    test_loud_sound_never_clips();
    test_one_spike();
    test_blocks_do_not_matter();
    test_reset();
    if (failures == 0) {
        std::printf("output_level_tests: all checks passed\n");
        return 0;
    }
    std::printf("output_level_tests: %d failures\n", failures);
    return 1;
}
