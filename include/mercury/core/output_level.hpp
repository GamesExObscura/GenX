#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace mercury::core {

// How far each kind of game is brought up, measured over 114 games so that
// they end up about as loud as each other. A 32X's sampled sound is mixed far
// nearer to full scale than the Mega Drive's own chips, so it needs much less.
inline constexpr double kMegaDriveLevel = 6.0;
inline constexpr double k32xLevel = 2.5;

// THE SEGA CD'S SOUND WAS FAR TOO LOUD BESIDE THE MEGA DRIVE'S (issue #90,
// Popful Mail: its music is on the CD unit's PCM chip and its sword on the FM
// chip, 15 dB underneath). Against one FM voice at full scale, a disc's track
// could be twelve times as loud; other emulators have two to four.
//
// So with a CD unit running, everything sampled - the disc's tracks, the PCM
// chip, a 32X's PWM on the discs that use one - goes into the mix at a quarter
// of what it was, and the whole is brought up further to make up for it. Over
// 31 discs they are as loud as before to about 1 dB, and much closer to each
// other: 12 dB between the quietest and the loudest instead of 21.
inline constexpr double kSegaCdLevel = 8.0;

// A quarter of three quarters - the weight the FM chip has - of a sample, or
// of a stereo pair folded to mono. Rounded, not cut off: these are brought up
// by kSegaCdLevel afterwards.
[[nodiscard]] constexpr int beside_chips(int sample) noexcept { return (sample * 3 + 8) >> 4; }
[[nodiscard]] constexpr int beside_chips(int left, int right) noexcept {
    return ((left + right) * 3 + 16) >> 5;
}

// BRINGS A QUIET MIX UP TO A LISTENING LEVEL WITHOUT DISTORTING THE LOUD PARTS
// (issue #79).
//
// The Mega Drive's chips are mixed with room to spare for the moment when
// every channel is at its loudest, which almost no game ever reaches: over the
// library the loudest instant is typically a tenth of full scale. Simply
// multiplying the mix would make those games right and flatten the few loud
// ones - a Sega CD disc's music tracks are recorded at full scale already.
//
// So: a fixed gain, and behind it a limiter that turns the whole mix down for
// just as long as a peak would go over the ceiling. It looks a millisecond and
// a half ahead, so it is already down when the peak arrives and nothing is
// ever clipped; below the ceiling it is exactly the gain and nothing else.
class OutputLevel {
  public:
    static constexpr std::size_t kLookAhead = 64;  // samples; 1.45 ms at 44.1kHz

    explicit OutputLevel(double gain = 1.0) noexcept : gain_(gain) {}

    void set_gain(double gain) noexcept { gain_ = gain; }
    [[nodiscard]] double gain() const noexcept { return gain_; }

    // In place. The sound comes out kLookAhead - 1 samples late.
    void process(std::vector<std::int16_t>& samples) noexcept;

    // Silence in the look-ahead and no reduction left over: a new game.
    void reset() noexcept;

    // How far the limiter is turning the mix down right now, 1 for not at all.
    [[nodiscard]] double reduction() const noexcept { return held_; }

  private:
    double gain_ = 1.0;
    // The next kLookAhead samples, already multiplied by the gain, and how far
    // each of them on its own would have to be turned down.
    std::array<double, kLookAhead> ahead_{};
    std::array<double, kLookAhead> need_ = filled(1.0);
    // The last kLookAhead values of the held reduction; their average is what
    // is applied, which ramps it instead of stepping it.
    std::array<double, kLookAhead> ramp_ = filled(1.0);
    std::size_t at_ = 0;
    double held_ = 1.0;

    [[nodiscard]] static constexpr std::array<double, kLookAhead> filled(double value) noexcept {
        std::array<double, kLookAhead> out{};
        for (auto& each : out) {
            each = value;
        }
        return out;
    }
};

}  // namespace mercury::core
