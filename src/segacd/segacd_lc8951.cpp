// The Sega CD's data decoder: a Sanyo LC8951, and the gate array's side of
// moving what it decodes.
//
// WHAT IT DOES. Each data block the drive reads (segacd_drive_mcu.cpp) comes
// here. With its decoder on (CTRL0 DECEN) the chip latches the block's header
// - minute, second, frame, mode, in BCD - and raises "decoded" (DECI); with
// buffer writes on as well (WRRQ) it puts the whole 2352-byte block into its
// 16KB of buffer RAM at the write address (WA) and points PT at the block's
// header. The sub CPU then has it TRANSFER part of the buffer: a count (DBC,
// one less than the bytes) from an address (DAC), to wherever the gate
// array's $FF8004 says - one of the two CPUs a word at a time through the
// host data register ($A12008 / $FF8008), or straight into program RAM, Word
// RAM or the PCM chip's wave RAM by DMA. When the count runs out the chip
// raises "transfer done" (DTEI) and the gate array sets EDT.
//
// The sub CPU reaches the chip's sixteen registers through $FF8005 (which
// register) and $FF8007 (its data); the register number steps on by one after
// each access, except for register 0. Several numbers mean one register when
// written and another when read. The chip's interrupt output is DECI, DTEI or
// CMDI, each where IFCTRL enables it; the gate array turns its rising edge
// into the sub CPU's level 5, when $FF8033 bit 5 allows.
//
// WHERE THE RULES COME FROM. The register map and bits, the transfer and the
// gate-array behaviour are as BlastEm (lc8951.c and segacd.c, GPLv3) and ares
// (md/mcd/cdc.cpp, cdc-transfer.cpp, io-internal.cpp, ISC-style licence)
// describe them - read for behaviour, not copied; see cdc_facts.md beside
// the source tree. Where they differ, the choice here and why:
//   - where a block goes: BlastEm writes it, sync first, at WA and sets PT to
//     its header (the chip writes what comes off the disc, in order); ares
//     moves PT and WA on together. BlastEm's here: its model was checked on
//     a real console (mcd-verificator).
//   - when DECI comes: BlastEm's. The chip decodes a block once the next
//     block's sync shows it has all of it - here, at the drive's tick - and
//     DECI comes 133,000 sub-CPU cycles (10.6ms) later, measured on a real
//     console with mcd-verificator. It goes at the next sync, 2.7ms after
//     that, or when STAT3 is read.
//   - STAT0 CRCOK follows DECEN (ares; there are no read errors here).
//   - STAT2: MODE is MODRQ as written (ares); FORM is the block's own form
//     from its sub-header when AUTORQ asks the chip to find out, else FORMRQ.
//   - transfer speed: 6 sub-CPU cycles a byte (BlastEm), into wave RAM as
//     well. BlastEm gives wave RAM 21 and ares 3 for everything; Mansion of
//     Hidden Souls settles it. It streams sound into wave RAM 2048 bytes at a
//     time and gives up on each transfer after 1537 polls of EDT - about
//     40,000 cycles, short of the 43,008 that 21 a byte would take - then
//     stops the drive and asks again, for ever, at its title screen.
//     A word read from the host data register before the next one is all
//     there gets what the register holds (BlastEm): the BIOS's boot loader
//     reads 1024 words in a row without looking at DSR, 16 cycles apart, and
//     relies on the transfer keeping ahead - which is why every disc runs
//     with the 68000's addressing time charged (Genesis::
//     disc_charges_ea_time).
//   - a transfer into memory the sub side does not hold - program RAM while
//     the main CPU has the sub CPU's bus or holds it in reset, Word RAM in 2M
//     mode while the main CPU owns it - waits, and carries on once it may
//     (BlastEm).
// And what GenX's own library needs:
//   - a Mode 2 block read with MODRQ clear has its data straight after the
//     header, with no sub-header in front (Wonder Library).
//
// The 12-byte sync, the header, the data and then zeros where the error
// correction bytes would be: the image files hold only the data, and nothing
// reads the rest back.

#include "mercury/segacd/segacd.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>

namespace mercury::segacd {

namespace {

// MERCURY_SCD_CDC_LOG=1: every register access, block and transfer end, to
// stderr, with the frame and the sub-CPU cycle - for a game that stops
// taking sectors.
bool cdc_logging() {
    static const bool on = [] {
        const char* e = std::getenv("MERCURY_SCD_CDC_LOG");
        return e != nullptr && *e != '0';
    }();
    return on;
}

constexpr std::uint32_t kBufferMask = 0x3FFF;  // 16KB
constexpr std::uint32_t kBlockBytes = 2352;
constexpr std::uint64_t kCyclesPerByte = 6;
// From a block's arrival (the next block's sync) to DECI, and to the sync
// after that, which ends it: a 75Hz block period is 166,667 sub-CPU cycles.
constexpr std::uint64_t kDecodeTime = 133'000;
constexpr std::uint64_t kBlockPeriod = 166'667;

// IFCTRL
constexpr std::uint8_t kCmdien = 0x80, kDteien = 0x40, kDecien = 0x20, kDouten = 0x02, kSouten = 0x01;
// IFSTAT, all active low; bit 4 always reads 1
constexpr std::uint8_t kCmdi = 0x80, kDtei = 0x40, kDeci = 0x20, kDtbsy = 0x08, kStbsy = 0x04, kDten = 0x02;
// CTRL0
constexpr std::uint8_t kDecen = 0x80, kAutorq = 0x10, kWrrq = 0x04;
// CTRL1
constexpr std::uint8_t kModrq = 0x08, kFormrq = 0x04, kShdren = 0x01;
// STAT0 / STAT3
constexpr std::uint8_t kCrcok = 0x80, kNotValid = 0x80;
// $FF8004, high byte
constexpr std::uint8_t kEdt = 0x80, kDsr = 0x40;

// Gate-array destinations ($FF8004 bits 10-8).
constexpr std::uint8_t kToMain = 2, kToSub = 3, kToWave = 4, kToProgram = 5, kToWordRam = 7;

}  // namespace

void SegaCd::cdc_reset() noexcept {
    // The chip's own registers; its buffer RAM keeps what it holds.
    cdc_.ifctrl = 0;
    cdc_.ifstat = 0xFF;
    cdc_.ctrl0 = 0;
    cdc_.ctrl1 = 0;
    cdc_.count = 0;
    cdc_.from = 0;
    cdc_.write_at = 0;
    cdc_.block_at = 0;
    cdc_.header = {};
    cdc_.subheader = {};
    cdc_.stat = {0, 0, 0, kNotValid};
    cdc_.decoding = false;
    cdc_.decoded_at = 0;
    cdc_.decoded_until = 0;
    cdc_.sending = false;
    cdc_.moved_to = now_;
    cdc_.low_byte_next = false;
    cdc_.address_low = 0;
    cdc_.line = false;
}

void SegaCd::cdc_settle() noexcept {
    // A block being decoded: when it is done, the header and status are
    // valid and DECI goes active.
    if (cdc_.decoding && now_ >= cdc_.decoded_at) {
        cdc_.decoding = false;
        cdc_.stat[3] = 0;
        cdc_.ifstat &= static_cast<std::uint8_t>(~kDeci);
        cdc_update_line();
    }
    // DECI (and the header's validity with it) lapses at the next block's
    // sync, whether or not anyone looked.
    if ((cdc_.ifstat & kDeci) == 0 && now_ >= cdc_.decoded_until) {
        cdc_.ifstat |= kDeci;
        cdc_.stat[3] |= kNotValid;
        cdc_update_line();
    }
}

void SegaCd::cdc_update_line() noexcept {
    const bool line = (~cdc_.ifstat & cdc_.ifctrl & (kCmdien | kDteien | kDecien)) != 0;
    if (line && !cdc_.line && (lo(0x19) & 0x20) != 0) {
        if (cdc_logging()) std::fprintf(stderr, "[cdc] f%d c%llu IRQ5 ifstat=%02X\n", static_cast<int>(now_ / (kSubClockHz / 60)), static_cast<unsigned long long>(now_), cdc_.ifstat);
        raise(5);
    }
    cdc_.line = line;
}

std::uint8_t SegaCd::cdc_register_read() noexcept {
    cdc_settle();
    const std::uint8_t which = lo(0x02) & 0x0F;
    const auto& head = (cdc_.ctrl1 & kShdren) != 0 ? cdc_.subheader : cdc_.header;
    std::uint8_t value = 0xFF;
    switch (which) {
        case 0x0: value = 0xFF; break;  // COMIN: no command bytes ever come
        case 0x1: value = static_cast<std::uint8_t>(cdc_.ifstat | 0x10); break;
        case 0x2: value = static_cast<std::uint8_t>(cdc_.count); break;
        case 0x3: value = static_cast<std::uint8_t>(cdc_.count >> 8); break;
        case 0x4: case 0x5: case 0x6: case 0x7: value = head[which - 4u]; break;
        case 0x8: value = static_cast<std::uint8_t>(cdc_.block_at); break;
        case 0x9: value = static_cast<std::uint8_t>(cdc_.block_at >> 8); break;
        case 0xA: value = static_cast<std::uint8_t>(cdc_.write_at); break;
        case 0xB: value = static_cast<std::uint8_t>(cdc_.write_at >> 8); break;
        case 0xC: case 0xD: case 0xE: value = cdc_.stat[which - 0xCu]; break;
        case 0xF:
            // Reading STAT3 is how DECI is acknowledged.
            value = cdc_.stat[3];
            cdc_.stat[3] |= kNotValid;
            cdc_.ifstat |= kDeci;
            cdc_update_line();
            break;
        default: break;
    }
    if (cdc_logging()) std::fprintf(stderr, "[cdc] f%d c%llu R%X=%02X\n", static_cast<int>(now_ / (kSubClockHz / 60)), static_cast<unsigned long long>(now_), which, value);
    if (which != 0) set_lo(0x02, static_cast<std::uint8_t>((which + 1) & 0x0F));
    return value;
}

void SegaCd::cdc_register_write(std::uint8_t value) noexcept {
    cdc_settle();
    cdc_catch_up();
    const std::uint8_t which = lo(0x02) & 0x0F;
    if (cdc_logging()) std::fprintf(stderr, "[cdc] f%d c%llu W%X=%02X\n", static_cast<int>(now_ / (kSubClockHz / 60)), static_cast<unsigned long long>(now_), which, value);
    switch (which) {
        case 0x1:  // IFCTRL
            cdc_.ifctrl = value;
            if ((value & kDouten) == 0) {
                // Output off: a transfer in progress is dropped, and no DTEI.
                cdc_.sending = false;
                cdc_.ifstat |= kDtbsy | kDten | kDtei;
            }
            if ((value & kSouten) == 0) cdc_.ifstat |= kStbsy;
            cdc_update_line();
            break;
        case 0x2: cdc_.count = static_cast<std::uint16_t>((cdc_.count & 0xFF00) | value); break;
        case 0x3: cdc_.count = static_cast<std::uint16_t>((cdc_.count & 0x00FF) | ((value & 0x0F) << 8)); break;
        case 0x4: cdc_.from = static_cast<std::uint16_t>((cdc_.from & 0xFF00) | value); break;
        case 0x5: cdc_.from = static_cast<std::uint16_t>((cdc_.from & 0x00FF) | (value << 8)); break;
        case 0x6:  // DTTRG
            if ((cdc_.ifctrl & kDouten) != 0) {
                cdc_.sending = true;
                cdc_.moved_to = now_;
                cdc_.low_byte_next = false;
                cdc_.address_low = 0;
                cdc_.ifstat = static_cast<std::uint8_t>((cdc_.ifstat & ~(kDtbsy | kDten)) | kDtei);
                // A new transfer clears EDT, and DSR with it (BlastEm: Penn &
                // Teller's Smoke and Mirrors needs the second).
                set_hi(0x02, static_cast<std::uint8_t>(hi(0x02) & ~(kEdt | kDsr)));
                cdc_update_line();
            }
            break;
        case 0x7:  // DTACK
            cdc_.ifstat |= kDtei;
            cdc_update_line();
            break;
        case 0x8: cdc_.write_at = static_cast<std::uint16_t>((cdc_.write_at & 0xFF00) | value); break;
        case 0x9: cdc_.write_at = static_cast<std::uint16_t>((cdc_.write_at & 0x00FF) | (value << 8)); break;
        case 0xA:  // CTRL0
            cdc_.ctrl0 = value;
            cdc_.stat[0] = static_cast<std::uint8_t>((cdc_.stat[0] & ~kCrcok) | (value & kDecen ? kCrcok : 0));
            break;
        case 0xB: cdc_.ctrl1 = value; break;
        case 0xC: cdc_.block_at = static_cast<std::uint16_t>((cdc_.block_at & 0xFF00) | value); break;
        case 0xD: cdc_.block_at = static_cast<std::uint16_t>((cdc_.block_at & 0x00FF) | (value << 8)); break;
        case 0xF:  // RESET
            cdc_.ifstat = 0xFF;
            cdc_.ifctrl = 0;
            cdc_.ctrl0 = 0;
            cdc_.ctrl1 = 0;
            cdc_.sending = false;
            cdc_update_line();
            break;
        default:
            break;  // SBOUT (no status bytes go anywhere) and CTRL2
    }
    if (which != 0) set_lo(0x02, static_cast<std::uint8_t>((which + 1) & 0x0F));
}

void SegaCd::cdc_mode_written() noexcept {
    // $FF8004: a new destination. The DMA address starts again from zero
    // (mcd-verificator); a transfer that was waiting for somewhere to go
    // carries on from here.
    regs_[0x0A >> 1] = 0;
    cdc_.address_low = 0;
    cdc_.moved_to = std::max(cdc_.moved_to, now_);
}

std::uint16_t SegaCd::cdc_host_read(bool main_side) noexcept {
    cdc_catch_up();
    const std::uint8_t destination = hi(0x02) & 0x07;
    if (destination == (main_side ? kToMain : kToSub) && (hi(0x02) & kDsr) != 0) {
        // The word is taken; the next one follows.
        set_hi(0x02, static_cast<std::uint8_t>(hi(0x02) & ~kDsr));
        cdc_.moved_to = std::max(cdc_.moved_to, now_);
    }
    return regs_[0x08 >> 1];
}

void SegaCd::cdc_catch_up() noexcept {
    while (cdc_.sending) {
        const std::uint8_t destination = hi(0x02) & 0x07;
        constexpr std::uint64_t per_byte = kCyclesPerByte;
        if (cdc_.moved_to + per_byte > now_) {
            return;
        }
        const bool sub_held = (lo(0x00) & 0x01) == 0 || (lo(0x00) & 0x02) != 0;
        const bool waiting = (destination == kToMain || destination == kToSub) ? (hi(0x02) & kDsr) != 0
                             : destination == kToProgram ? sub_held
                             : destination == kToWordRam ? (!one_meg_mode() && main_owns_word_ram())
                             : destination != kToWave;  // 0, 1 and 6 lead nowhere
        if (waiting) {
            cdc_.moved_to = now_;  // time passes, nothing moves
            return;
        }
        cdc_.moved_to += per_byte;
        const std::uint8_t byte = cdc_.ram[cdc_.from & kBufferMask];
        cdc_.from = static_cast<std::uint16_t>(cdc_.from + 1);
        std::uint16_t& host = regs_[0x08 >> 1];
        std::uint32_t address = (static_cast<std::uint32_t>(regs_[0x0A >> 1]) << 3) | cdc_.address_low;
        if (destination == kToWave) {
            // Wave RAM takes bytes, through the window the PCM chip shows.
            host = cdc_.low_byte_next ? static_cast<std::uint16_t>((host & 0xFF00) | byte)
                                      : static_cast<std::uint16_t>((host & 0x00FF) | (byte << 8));
            cdc_.low_byte_next = !cdc_.low_byte_next;
            pcm_write(0x1000 | ((address >> 1) & 0x0FFF), byte);
            address += 2;
        } else if (!cdc_.low_byte_next) {
            host = static_cast<std::uint16_t>((host & 0x00FF) | (byte << 8));
            cdc_.low_byte_next = true;
        } else {
            host = static_cast<std::uint16_t>((host & 0xFF00) | byte);
            cdc_.low_byte_next = false;
            if (destination == kToMain || destination == kToSub) {
                set_hi(0x02, static_cast<std::uint8_t>(hi(0x02) | kDsr));
            } else if (destination == kToProgram) {
                const std::uint32_t at = address & 0x7FFFE;
                prg_ram_[at] = static_cast<std::uint8_t>(host >> 8);
                prg_ram_[at + 1] = static_cast<std::uint8_t>(host);
                address += 2;
            } else {
                if (one_meg_mode()) {
                    const std::uint32_t at = address & 0x1FFFE;
                    word_ram_[bank_offset(sub_bank(), at)] = static_cast<std::uint8_t>(host >> 8);
                    word_ram_[bank_offset(sub_bank(), at + 1)] = static_cast<std::uint8_t>(host);
                } else {
                    const std::uint32_t at = address & 0x3FFFE;
                    word_ram_[at] = static_cast<std::uint8_t>(host >> 8);
                    word_ram_[at + 1] = static_cast<std::uint8_t>(host);
                }
                address += 2;
            }
        }
        regs_[0x0A >> 1] = static_cast<std::uint16_t>(address >> 3);
        cdc_.address_low = static_cast<std::uint8_t>(address & 7);
        // DBC is the count less one: the byte that takes it below zero is
        // the last, and it is left reading FFFF - the high byte counts down
        // through all eight bits although only four can be written (BlastEm).
        const bool last = cdc_.count == 0;
        cdc_.count = static_cast<std::uint16_t>(cdc_.count - 1);
        if (last) {
            cdc_.sending = false;
            cdc_.ifstat = static_cast<std::uint8_t>((cdc_.ifstat & ~kDtei) | kDtbsy | kDten);
            set_hi(0x02, static_cast<std::uint8_t>(hi(0x02) | kEdt));
            if (cdc_logging()) std::fprintf(stderr, "[cdc] f%d c%llu END dest=%d dac=%04X dma=%04X\n", static_cast<int>(now_ / (kSubClockHz / 60)), static_cast<unsigned long long>(cdc_.moved_to), destination, cdc_.from, regs_[0x0A >> 1]);
            cdc_update_line();
        }
    }
}

void SegaCd::cdc_decode_block(std::uint32_t header) noexcept {
    cdc_settle();
    cdc_catch_up();
    // This block's arrival is the next block's sync: the last block's DECI
    // ends here even if its time is a cycle short (the drive's period is not
    // a whole number of cycles), so the new one is an edge of its own.
    if ((cdc_.ifstat & kDeci) == 0) {
        cdc_.ifstat |= kDeci;
        cdc_.stat[3] |= kNotValid;
        cdc_update_line();
    }
    if ((cdc_.ctrl0 & kDecen) == 0) {
        return;
    }
    ++sectors_decoded_;
    cdc_.header = {static_cast<std::uint8_t>(header >> 24), static_cast<std::uint8_t>(header >> 16),
                   static_cast<std::uint8_t>(header >> 8), static_cast<std::uint8_t>(header)};
    const bool mode2 = cdc_.header[3] == 2;
    std::array<std::uint8_t, 2048> data{};
    std::array<std::uint8_t, 4> sub{};
    (void)disc_.read_data(drive_sector(), data.data(), mode2 ? sub.data() : nullptr);
    cdc_.subheader = mode2 ? sub : std::array<std::uint8_t, 4>{};

    if ((cdc_.ctrl0 & kWrrq) != 0) {
        // The block as it came off the disc, from the write address on.
        std::array<std::uint8_t, kBlockBytes> block{};
        std::fill(block.begin() + 1, block.begin() + 11, std::uint8_t{0xFF});  // sync: 00, ten FF, 00
        std::copy(cdc_.header.begin(), cdc_.header.end(), block.begin() + 12);
        std::size_t at = 16;
        if (mode2 && (cdc_.ctrl1 & kModrq) != 0) {
            for (int copy = 0; copy < 2; ++copy) {
                std::copy(sub.begin(), sub.end(), block.begin() + static_cast<std::ptrdiff_t>(at));
                at += 4;
            }
        }
        std::copy(data.begin(), data.end(), block.begin() + static_cast<std::ptrdiff_t>(at));
        for (std::uint32_t i = 0; i < kBlockBytes; ++i) {
            cdc_.ram[(cdc_.write_at + i) & kBufferMask] = block[i];
        }
        cdc_.block_at = static_cast<std::uint16_t>(cdc_.write_at + 12);
        cdc_.write_at = static_cast<std::uint16_t>(cdc_.write_at + kBlockBytes);
    }

    const bool form2 = mode2 && (sub[2] & 0x20) != 0;
    cdc_.stat[0] = (cdc_.ctrl0 & kDecen) != 0 ? kCrcok : 0;
    cdc_.stat[1] = 0;
    cdc_.stat[2] = static_cast<std::uint8_t>((cdc_.ctrl1 & kModrq) |
                                             ((cdc_.ctrl0 & kAutorq) != 0 ? (form2 ? kFormrq : 0) : (cdc_.ctrl1 & kFormrq)));
    // Valid, and DECI, once the decode is done (cdc_settle).
    cdc_.decoding = true;
    cdc_.decoded_at = now_ + kDecodeTime;
    cdc_.decoded_until = now_ + kBlockPeriod;
    if (cdc_logging()) std::fprintf(stderr, "[cdc] f%d c%llu BLOCK %02X%02X%02X%02X wa=%04X pt=%04X ifstat=%02X ifctrl=%02X ctrl=%02X%02X\n", static_cast<int>(now_ / (kSubClockHz / 60)), static_cast<unsigned long long>(now_), cdc_.header[0], cdc_.header[1], cdc_.header[2], cdc_.header[3], cdc_.write_at, cdc_.block_at, cdc_.ifstat, cdc_.ifctrl, cdc_.ctrl0, cdc_.ctrl1);
    cdc_update_line();
}

}  // namespace mercury::segacd
