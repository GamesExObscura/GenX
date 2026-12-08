// The Sega CD's stamp renderer - the graphics chip that rotates and scales.
//
// WHAT IT DOES. The sub CPU builds a picture out of STAMPS (16x16 or 32x32
// dots, each drawn as its map entry says: mirrored and/or turned) laid out on
// a STAMP MAP (256x256 or 4096x4096 dots), all in Word RAM. It then asks for
// an IMAGE BUFFER of so many lines of so many dots, also in Word RAM and laid
// out like Mega Drive tiles. For each line the chip reads a TRACE VECTOR - a
// start point on the map and a step to take per dot - and walks the map
// along that line, putting one dot into the buffer per step. A line at any
// angle and any pace is a rotated, scaled scanline: Sonic CD's special
// stages, Batman Returns' roads, the BIOS's spinning logo.
//
// WHERE THE RULES COME FROM. The register meanings, the stamp and map layout,
// the order of flip and turns, the tile layout of the buffer and the four
// priority modes are the hardware's, as Sega's Mega-CD hardware manual gives
// them; ares (md/mcd/gpu.cpp, ISC licence) and BlastEm (cd_graphics.c,
// GPLv3) agree on every one.
//
// HOW LONG IT TAKES. The manual gives a formula, but the only copy is a bad
// scan; BlastEm reads it as, per line,
//     13 + 2 * offset + 9 * (dots + offset - 1)
// sub-CPU cycles, where offset is the buffer's starting dot within its cell.
// That shape is used here, but NOT the 9: no hardware measurement of the cost
// of a dot is published, emulators use anything from 5 (ares) to 9 (BlastEm),
// and the BIOS itself says 9 is too slow - its intro draws each logo picture
// as two 40-line, 304-dot operations per frame, which at 9 a dot do not fit
// in a frame (2 x 109,600 cycles against 208,000) and only fit at 8 or less.
// The cost used is 7 a dot: the pace every Sega CD game had in GenX 1.1.7,
// measured from the outside (operations finished per run, BIOS intro and the
// heaviest users - Batman Returns, Batman & Robin, WWF Rage, Sonic CD, Wing
// Commander, Cliffhanger, Heart of the Alien, Battlecorps). It is a fitted
// number, chosen because compatibility comes first; MERCURY_SCD_STAMP_DOT
// changes it for experiments.
//
// HOW IT IS BUILT HERE. The chip is a little worker that spends sub-CPU
// cycles: opening a line (reading its trace vector) costs the line's fixed
// part, and every dot costs the same. Whenever the sub CPU's clock moves on,
// the chip does as many steps as have been paid for - so the buffer fills in
// dot by dot, as on the console, and the last dot lands at the moment the
// formula says the operation ends.

#include "mercury/segacd/segacd.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace mercury::segacd {

namespace {

// --- registers (byte addresses on the sub side) ---
// $58: bit 15 busy; low byte as below.
constexpr std::uint8_t kRepeat = 0x01;      // off the map wraps round instead of reading 0
constexpr std::uint8_t kBigStamps = 0x02;   // 32x32-dot stamps, else 16x16
constexpr std::uint8_t kBigMap = 0x04;      // 4096x4096 dots, else 256x256
constexpr std::uint16_t kBusy = 0x8000;
constexpr std::uint16_t kConfigBits = 0x0007;

// --- Word RAM as the chip sees it ---
constexpr std::uint32_t kWordRamBytes = 0x40000;
constexpr std::uint32_t kWordRamDots = kWordRamBytes * 2;

// Positions on the map: 13 bits of dots and 11 of fraction, in 24 bits.
constexpr unsigned kFraction = 11;
constexpr std::uint32_t kPositionBits = 0xFFFFFF;

// A map entry: the stamp's number in the low 11 bits, how to draw it on top.
constexpr std::uint16_t kMirror = 0x8000;      // flip left to right
constexpr std::uint16_t kTurnHalf = 0x4000;    // 180 degrees
constexpr std::uint16_t kTurnQuarter = 0x2000; // 90 degrees
constexpr std::uint16_t kNumberSmall = 0x07FF;
constexpr std::uint16_t kNumberBig = 0x07FC;   // a 32x32 stamp is four numbers' worth

// A stamp number counts 16x16-dot units: 256 dots, 128 bytes.
constexpr std::uint32_t kDotsPerNumber = 256;

// Tiles: 8x8-dot cells, stored a column of cells at a time.
constexpr std::uint32_t kCellWidth = 8;
constexpr std::uint32_t kDotsPerCell = 64;

// --- time, in sub-CPU cycles (the formula's shape, above) ---
constexpr int kLineSetup = 13;
constexpr int kPerOffsetDot = 2;
constexpr int kPerDot = 7;

// MERCURY_SCD_STAMP_DOT=<n>: the cost of a dot, for measuring how the speed
// of the chip shows in games. A diagnostic, not a user setting.
int per_dot() noexcept {
    static const int cost = [] {
        const char* e = std::getenv("MERCURY_SCD_STAMP_DOT");
        const int n = e != nullptr ? std::atoi(e) : 0;
        return n > 0 && n < 64 ? n : kPerDot;
    }();
    return cost;
}

// MERCURY_SCD_STAMP_LOG=1: a line per operation with its size and how many
// sub-CPU cycles it took from start to finish.
bool stamp_logging() noexcept {
    static const bool on = [] {
        const char* e = std::getenv("MERCURY_SCD_STAMP_LOG");
        return e != nullptr && *e != '0';
    }();
    return on;
}

std::uint32_t sign_extend_step(std::uint16_t word) noexcept {
    // 5.11 signed, widened to the 24-bit position it is added to.
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<std::int16_t>(word))) & kPositionBits;
}

}  // namespace

void SegaCd::stamp_reset() noexcept {
    stamp_ = StampJob{};
    stamp_.reached = now_;
}

// Writing the trace table's address ($66) starts an operation; everything
// else was set up first. The chip only works on Word RAM laid out as one
// 2M block - in 1M mode a start does nothing.
void SegaCd::stamp_begin() noexcept {
    if (one_meg_mode()) {
        return;
    }
    const std::uint16_t table = regs_[0x66 >> 1];
    const std::uint16_t buffer = regs_[0x5E >> 1];
    const std::uint8_t offset = static_cast<std::uint8_t>(regs_[0x60 >> 1] & 0x3F);

    stamp_ = StampJob{};
    stamp_.running = true;
    stamp_.reached = now_;
    // $66 counts 4-byte units, and a vector is 8 bytes, so bit 0 is unused.
    stamp_.vector = (static_cast<std::uint32_t>(table & 0xFFFE) * 4) % kWordRamBytes;
    // $5E counts 4-byte units of a whole cell (its low three bits unused);
    // $60 picks the line within that cell (bits 5-3) and the dot (bits 2-0).
    stamp_.line_first_dot =
        (static_cast<std::uint32_t>(buffer & 0xFFF8) * 4 * 2 + offset) % kWordRamDots;
    regs_[0x58 >> 1] = static_cast<std::uint16_t>(regs_[0x58 >> 1] | kBusy);
    if (stamp_logging()) {
        stamp_started_ = now_;
        std::fprintf(stderr, "[stamp] begin f%d lines=%d dots=%d off=%d\n",
                     static_cast<int>(now_ / (kSubClockHz / 60)), regs_[0x64 >> 1] & 0xFF,
                     regs_[0x62 >> 1] & 0x1FF, offset & 7);
    }
}

void SegaCd::stamp_run() noexcept {
    if (!stamp_.running) {
        return;
    }
    // In 2M mode with the main CPU holding Word RAM the chip cannot reach it,
    // and waits; it does not catch up the time afterwards.
    if (!one_meg_mode() && main_owns_word_ram()) {
        stamp_.reached = now_;
        return;
    }
    while (stamp_.running) {
        if (!stamp_.line_open && (regs_[0x64 >> 1] & 0xFF) == 0) {
            // No lines left (or none asked for): done.
            stamp_.running = false;
            regs_[0x58 >> 1] = static_cast<std::uint16_t>(regs_[0x58 >> 1] & ~kBusy);
            if (stamp_logging()) {
                std::fprintf(stderr, "[stamp] end f%d took=%llu\n", static_cast<int>(now_ / (kSubClockHz / 60)),
                             static_cast<unsigned long long>(now_ - stamp_started_));
            }
            if ((lo(0x19) & 0x02) != 0) {
                raise(1);
            }
            return;
        }
        const int offset = regs_[0x60 >> 1] & 0x07;
        const int dot = per_dot();
        const int cost = stamp_.line_open ? dot : std::max(0, kLineSetup + kPerOffsetDot * offset + dot * (offset - 1));
        if (stamp_.reached + static_cast<std::uint64_t>(cost) > now_) {
            return;  // not paid for yet
        }
        stamp_.reached += static_cast<std::uint64_t>(cost);

        if (!stamp_.line_open) {
            stamp_open_line();
        } else {
            stamp_put(stamp_.next_dot, stamp_sample());
            stamp_.x = (stamp_.x + stamp_.step_x) & kPositionBits;
            stamp_.y = (stamp_.y + stamp_.step_y) & kPositionBits;
            ++stamp_.dots_drawn;
            // Along the line: the next dot of this cell's row, and after the
            // eighth, the same row of the next cell to the right - one whole
            // column of cells further on.
            ++stamp_.next_dot;
            if (stamp_.next_dot % kCellWidth == 0) {
                const std::uint32_t column = ((regs_[0x5C >> 1] & 0x1F) + 1u) * kDotsPerCell;
                stamp_.next_dot += column - kCellWidth;
            }
            stamp_.next_dot %= kWordRamDots;
        }
        if (stamp_.line_open && stamp_.dots_drawn >= (regs_[0x62 >> 1] & 0x1FF)) {
            stamp_close_line();
        }
    }
}

// The line's trace vector: where to start (13.3, made 13.11) and the step per
// dot in each direction (signed 5.11).
void SegaCd::stamp_open_line() noexcept {
    const auto word = [this](std::uint32_t byte) -> std::uint16_t {
        byte %= kWordRamBytes;
        return static_cast<std::uint16_t>((word_ram_[byte] << 8) | word_ram_[(byte + 1) % kWordRamBytes]);
    };
    stamp_.x = (static_cast<std::uint32_t>(word(stamp_.vector)) << 8) & kPositionBits;
    stamp_.y = (static_cast<std::uint32_t>(word(stamp_.vector + 2)) << 8) & kPositionBits;
    stamp_.step_x = sign_extend_step(word(stamp_.vector + 4));
    stamp_.step_y = sign_extend_step(word(stamp_.vector + 6));
    stamp_.vector = (stamp_.vector + 8) % kWordRamBytes;
    stamp_.next_dot = stamp_.line_first_dot;
    stamp_.dots_drawn = 0;
    stamp_.line_open = true;
}

// A line is finished: one fewer to go ($64 counts them down where the sub CPU
// can watch), and the next one starts a row lower in the same cells.
void SegaCd::stamp_close_line() noexcept {
    const std::uint16_t left = regs_[0x64 >> 1] & 0xFF;
    regs_[0x64 >> 1] = static_cast<std::uint16_t>((regs_[0x64 >> 1] & 0xFF00) | ((left - 1u) & 0xFF));
    stamp_.line_first_dot = (stamp_.line_first_dot + kCellWidth) % kWordRamDots;
    stamp_.line_open = false;
}

std::uint8_t SegaCd::stamp_sample() const noexcept {
    const std::uint8_t config = lo(0x58 >> 1);
    const std::uint32_t side = (config & kBigStamps) != 0 ? 32 : 16;
    const std::uint32_t map_side = (config & kBigMap) != 0 ? 4096 : 256;

    std::uint32_t dot_x = stamp_.x >> kFraction;
    std::uint32_t dot_y = stamp_.y >> kFraction;
    if (dot_x >= map_side || dot_y >= map_side) {
        if ((config & kRepeat) == 0) {
            return 0;  // off the map
        }
        dot_x %= map_side;
        dot_y %= map_side;
    }

    // The map: one 16-bit entry per stamp, row by row, starting at $5A (in
    // 4-byte units) rounded down to a multiple of the map's own size.
    const std::uint32_t stamps_across = map_side / side;
    const std::uint32_t map_bytes = stamps_across * stamps_across * 2;
    const std::uint32_t map_start = (static_cast<std::uint32_t>(regs_[0x5A >> 1]) * 4) % kWordRamBytes / map_bytes * map_bytes;
    const std::uint32_t entry_at = map_start + ((dot_y / side) * stamps_across + dot_x / side) * 2;
    const std::uint16_t entry =
        static_cast<std::uint16_t>((word_ram_[entry_at % kWordRamBytes] << 8) | word_ram_[(entry_at + 1) % kWordRamBytes]);
    const std::uint32_t number = entry & (side == 32 ? kNumberBig : kNumberSmall);
    if (number == 0) {
        return 0;  // stamp 0 is never drawn
    }

    // Where in the stamp, then as the entry says to draw it: mirrored first,
    // then turned half way, then a quarter.
    const std::uint32_t last = side - 1;
    std::uint32_t across = dot_x % side;
    std::uint32_t down = dot_y % side;
    if ((entry & kMirror) != 0) {
        across = last - across;
    }
    if ((entry & kTurnHalf) != 0) {
        across = last - across;
        down = last - down;
    }
    if ((entry & kTurnQuarter) != 0) {
        const std::uint32_t old_across = across;
        across = last - down;
        down = old_across;
    }

    // The stamp's dots are tiles too: a column of cells (side dots tall, 8
    // wide) at a time, 8 dots a row inside it.
    const std::uint32_t dot_address = number * kDotsPerNumber + (across / kCellWidth) * (side * kCellWidth) +
                                      down * kCellWidth + across % kCellWidth;
    const std::uint8_t pair = word_ram_[(dot_address / 2) % kWordRamBytes];
    return (dot_address % 2) == 0 ? static_cast<std::uint8_t>(pair >> 4) : static_cast<std::uint8_t>(pair & 0x0F);
}

// The priority mode ($03 bits 4-3) decides whether a dot replaces what is
// already in the buffer: 0 always, 1 only over a 0 ("underwrite"), 2 only
// when the new dot is not 0 ("overwrite"), 3 never.
void SegaCd::stamp_put(std::uint32_t dot_address, std::uint8_t dot) noexcept {
    std::uint8_t& pair = word_ram_[(dot_address / 2) % kWordRamBytes];
    const bool high = (dot_address % 2) == 0;
    const std::uint8_t there = high ? static_cast<std::uint8_t>(pair >> 4) : static_cast<std::uint8_t>(pair & 0x0F);
    bool replace = false;
    switch ((lo(0x02 >> 1) >> 3) & 3) {
        case 0: replace = true; break;
        case 1: replace = there == 0; break;
        case 2: replace = dot != 0; break;
        default: replace = false; break;
    }
    if (replace) {
        pair = high ? static_cast<std::uint8_t>((pair & 0x0F) | (dot << 4))
                    : static_cast<std::uint8_t>((pair & 0xF0) | dot);
    }
}

}  // namespace mercury::segacd
