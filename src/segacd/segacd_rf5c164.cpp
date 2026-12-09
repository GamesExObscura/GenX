// The Sega CD's PCM sound chip - a Ricoh RF5C164.
//
// WHAT IT DOES. Eight voices play 8-bit samples out of 64KB of wave RAM. A
// voice has a POSITION in wave RAM (a byte address with eleven bits of
// fraction), a STEP added to it for every sample - its pitch - and a volume
// and a left/right balance. It starts from a 256-byte page, and when it reads
// the byte $FF it goes back to its loop address instead of playing it, so a
// sound loops by ending in $FF. The chip makes one stereo sample every 384
// sub-CPU cycles (12.5MHz / 384 = 32,552Hz), all eight voices added together.
//
// The sub CPU sees it as a byte-wide device: registers 0-6 belong to whichever
// voice register 7 last selected, register 7 also switches the whole chip on
// and picks which 4KB of wave RAM appears in the CPU's window, register 8
// silences voices (a 1 bit holds that voice at its start), and every voice's
// position can be read back.
//
// WHERE THE RULES COME FROM. Ricoh's register map and sample format, as ares
// (md/mcd/pcm.cpp, ISC licence) and BlastEm (rf5c164.c, GPLv3) both implement
// them. Where those two disagree, the choice here and why:
//   - balance: ares (and MAME's RF5C68, the same design) put the LEFT level in
//     the low four bits; BlastEm the right. Low = left here, two against one.
//   - balance at power-on: ares has every voice full on both sides, BlastEm
//     silent. Full here. Pier Solar streams its music through voices 0 and 1
//     and sets only voice 0's balance; with voice 1 silent, its right channel
//     was gone.
//   - a $FF sample: both go to the loop address; they differ over a single
//     sample around the jump. Here the voice jumps and plays the loop's first
//     byte at once, then steps on from it. A loop whose first byte is also
//     $FF can never play anything, and is silent.
//   - wave RAM read back while the chip is playing: ares gives the RAM,
//     BlastEm $FF. The RAM here - a game that checks what it wrote must see it.
//   - the eight voices' sum is clipped to 16 bits, as BlastEm has it (ares
//     goes on to drop it to a 10-bit DAC's resolution, which is a quarter of
//     the level and coarser; the level here is what GenX 1.1.7 played at).

#include "mercury/segacd/segacd.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace mercury::segacd {

namespace {

constexpr std::uint64_t kCyclesPerSample = 384;
constexpr unsigned kFractionBits = 11;
constexpr std::uint32_t kPositionMask = 0x7FFFFFF;  // 27 bits: 64KB and the fraction
constexpr std::uint8_t kLoopMarker = 0xFF;
constexpr std::uint8_t kPositive = 0x80;            // the sign bit set means positive
constexpr std::uint32_t kWindowSize = 0x1000;

}  // namespace

void SegaCd::pcm_reset() noexcept {
    pcm_catch_up();  // what was due before the reset is still heard
    pcm_ = PcmChip{};
    pcm_.clock = now_;
}

void SegaCd::pcm_catch_up() noexcept {
    while (pcm_.clock + kCyclesPerSample <= now_) {
        pcm_.clock += kCyclesPerSample;
        pcm_play_sample();
    }
}

void SegaCd::pcm_play_sample() noexcept {
    std::int32_t left = 0;
    std::int32_t right = 0;
    if (pcm_.sounding) {
        for (unsigned n = 0; n < pcm_.voices.size(); ++n) {
            if (((pcm_.keyed_off >> n) & 1) != 0) {
                continue;  // held at its start (pcm_write put it there)
            }
            PcmVoice& voice = pcm_.voices[n];
            std::uint8_t sample = wave_ram_[voice.position >> kFractionBits];
            if (sample == kLoopMarker) {
                voice.position = static_cast<std::uint32_t>(voice.loop_at) << kFractionBits;
                sample = wave_ram_[voice.loop_at];
                if (sample == kLoopMarker) {
                    continue;
                }
            }
            // Sign and magnitude, not two's complement: $80 and $00 are both
            // silence, $FF would be the loudest positive were it not the marker.
            const std::int32_t level = static_cast<std::int32_t>(sample & 0x7F) * voice.volume;
            std::int32_t to_left = (level * (voice.balance & 0x0F)) >> 5;
            std::int32_t to_right = (level * (voice.balance >> 4)) >> 5;
            if ((sample & kPositive) == 0) {
                to_left = -to_left;
                to_right = -to_right;
            }
            left += to_left;
            right += to_right;
            voice.position = (voice.position + voice.step) & kPositionMask;
        }
    }
    pcm_native_.push_back(std::clamp<std::int32_t>(left, -32768, 32767));
    pcm_native_.push_back(std::clamp<std::int32_t>(right, -32768, 32767));
}

// `offset` is the chip's own address: the CPU's byte address within the PCM
// area, halved (the chip sits on the odd bytes only).
void SegaCd::pcm_write(std::uint32_t offset, std::uint8_t value) noexcept {
    pcm_catch_up();  // the change takes effect from this moment, not the last sample
    // MERCURY_SCD_PCM_LOG=1: every register write (not wave RAM), with the
    // frame and the voice it lands on.
    static const bool logging = [] {
        const char* e = std::getenv("MERCURY_SCD_PCM_LOG");
        return e != nullptr && *e != '0';
    }();
    if (logging && offset < kWindowSize) {
        std::fprintf(stderr, "[pcm] f%d v%u r%u=%02X\n", static_cast<int>(now_ / (kSubClockHz / 60)),
                     static_cast<unsigned>(pcm_.voice), static_cast<unsigned>(offset), value);
    }
    if (offset >= kWindowSize) {
        wave_ram_[pcm_window() + (offset & (kWindowSize - 1))] = value;
        return;
    }
    const auto home = [](const PcmVoice& voice) {
        return static_cast<std::uint32_t>(voice.start_page) << (8 + kFractionBits);
    };
    PcmVoice& voice = pcm_.voices[pcm_.voice];
    switch (offset) {
        case 0: voice.volume = value; break;
        case 1: voice.balance = value; break;
        case 2: voice.step = static_cast<std::uint16_t>((voice.step & 0xFF00) | value); break;
        case 3: voice.step = static_cast<std::uint16_t>((voice.step & 0x00FF) | (value << 8)); break;
        case 4: voice.loop_at = static_cast<std::uint16_t>((voice.loop_at & 0xFF00) | value); break;
        case 5: voice.loop_at = static_cast<std::uint16_t>((voice.loop_at & 0x00FF) | (value << 8)); break;
        case 6:
            voice.start_page = value;
            // A silenced voice sits at its start, and reads back there.
            if (((pcm_.keyed_off >> pcm_.voice) & 1) != 0) {
                voice.position = home(voice);
            }
            break;
        case 7:
            pcm_.sounding = (value & 0x80) != 0;
            if ((value & 0x40) != 0) {
                pcm_.voice = static_cast<std::uint8_t>(value & 0x07);
            } else {
                pcm_.bank = static_cast<std::uint8_t>(value & 0x0F);
            }
            break;
        case 8:
            pcm_.keyed_off = value;
            for (unsigned n = 0; n < pcm_.voices.size(); ++n) {
                if (((value >> n) & 1) != 0) {
                    pcm_.voices[n].position = home(pcm_.voices[n]);
                }
            }
            break;
        default:
            break;  // nothing else takes a write
    }
}

std::uint8_t SegaCd::pcm_read(std::uint32_t offset) noexcept {
    if (offset >= kWindowSize) {
        return wave_ram_[pcm_window() + (offset & (kWindowSize - 1))];
    }
    if (offset >= 0x10 && offset < 0x20) {
        // Where each voice is playing: the byte address, low byte at the even
        // register and high at the odd, voice by voice.
        pcm_catch_up();
        const std::uint32_t at = pcm_.voices[(offset >> 1) & 7].position >> kFractionBits;
        return static_cast<std::uint8_t>((offset & 1) != 0 ? at >> 8 : at);
    }
    return 0xFF;  // the control registers cannot be read
}

}  // namespace mercury::segacd
