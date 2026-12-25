#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "mercury/core/m68k_cpu.hpp"
#include "mercury/segacd/disc.hpp"

namespace mercury::segacd {

// The Sega CD / Mega-CD: a second computer bolted under the Mega Drive.
//
// A 12.5MHz 68000 of its own (the "sub CPU") with 512KB of program RAM, a
// 256KB block of "Word RAM" the two processors pass back and forth, 8KB of
// battery-backed RAM, a CD drive, a CD data controller that moves sectors off
// the disc, an eight-channel PCM sound chip, and a rotation/scaling graphics
// processor. The two 68000s talk through a gate array: a few flag bytes and
// sixteen command/status words, and interrupts in one direction only - the
// main CPU can interrupt the sub CPU, never the reverse.
//
// The models are GenX's own, written from how the hardware behaves: the
// Mega-CD documentation, and BlastEm (GPLv3) and ares (ISC-style licence)
// read for behaviour, never copied. Each file says where its rules come from
// and which choices were made where those sources differ; the final judge is
// the game library.
//
// The memory map here is the CD boot: the BIOS at the bottom of the main
// CPU's map, the program RAM window at $020000 and Word RAM at $200000. A
// cartridge booting with a CD unit attached ("mode 1") sees all of this moved
// to $400000; genesis.cpp maps it there.
class SegaCd {
  public:
    static constexpr std::uint32_t kSubClockHz = 12'500'000;
    static constexpr std::size_t kBiosSize = 0x20000;
    static constexpr std::size_t kPrgRamSize = 0x80000;
    static constexpr std::size_t kWordRamSize = 0x40000;
    static constexpr std::size_t kBackupRamSize = 0x2000;
    static constexpr std::size_t kPcmRamSize = 0x10000;
    // PCM and CD audio both come out at this rate, stereo, interleaved.
    static constexpr std::uint32_t kAudioRate = 44'100;

    SegaCd();

    // --- setup ---------------------------------------------------------------
    // The 128KB boot ROM. Nothing runs without it: unlike the 32X, the CD
    // unit's startup is the BIOS's own code on both processors, not a small
    // piece of firmware that could be stood in for.
    bool load_bios(const std::vector<std::uint8_t>& image, std::string& error);
    [[nodiscard]] bool bios_loaded() const noexcept { return bios_loaded_; }
    // What the BIOS image says about itself, for the load message.
    [[nodiscard]] std::string bios_description() const;
    // The BIOS's region, 'U', 'E' or 'J' from its header, or 0. The backup
    // RAM belongs to the console rather than to a disc, so the host keeps one
    // file per console region rather than one per game.
    [[nodiscard]] char bios_region() const noexcept;
    // The console the BIOS belongs to - 'U', 'E', 'J', 'A' (Southeast Asia,
    // PAL) or 0 - which is the console the machine has to be. See
    // bios_console_region.
    [[nodiscard]] char console_region() const noexcept { return console_region_; }

    // A disc in the tray, or none - the BIOS with no disc is the console's own
    // CD player and memory manager screen, which is a perfectly good thing to
    // boot.
    bool insert_disc(const std::filesystem::path& image, std::string& error);
    void eject_disc();
    // Change the disc with the console still running, the way a multi-disc
    // game expects: tray out, new disc, tray in. Does NOT reset anything the
    // game is holding - see the note on the definition.
    bool swap_disc(const std::filesystem::path& image, std::string& error);
    [[nodiscard]] Disc& disc() noexcept { return disc_; }
    [[nodiscard]] const Disc& disc() const noexcept { return disc_; }

    // Power-on: clears the RAMs (not the battery RAM) and holds the sub CPU.
    // A console reset: the main CPU restarts and the CD side goes back to its
    // power-on register state; RAM survives.
    void reset(bool power_on);

    // --- the main CPU's view -------------------------------------------------
    // $000000-$3FFFFF (BIOS, program RAM window, Word RAM) and $A12000-$A120FF
    // (the gate array). The accessors below take either range.
    [[nodiscard]] static bool main_decodes(std::uint32_t address) noexcept {
        address &= 0xFFFFFF;
        return address < 0x400000 || main_decodes_registers(address);
    }
    [[nodiscard]] static bool main_decodes_registers(std::uint32_t address) noexcept {
        return (address & 0xFFFF00) == 0xA12000;
    }
    // With a cartridge in the slot ("Mode 1", issue #28) the cartridge has the
    // bottom 4MB and the CD unit answers $400000-$7FFFFF instead - the same
    // BIOS, program RAM window and Word RAM, 4MB up. The accessors mask the
    // address to 22 bits, so they serve both.
    [[nodiscard]] static bool main_decodes_mode1(std::uint32_t address) noexcept {
        address &= 0xFFFFFF;
        return (address >= 0x400000 && address < 0x800000) || main_decodes_registers(address);
    }
    [[nodiscard]] std::uint16_t main_read16(std::uint32_t address) noexcept;
    [[nodiscard]] std::uint8_t main_read8(std::uint32_t address) noexcept;
    void main_write16(std::uint32_t address, std::uint16_t value) noexcept;
    void main_write8(std::uint32_t address, std::uint8_t value) noexcept;
    // The Z80 reaches the same bus through its window. What it does there must
    // not bring forward a register write the main CPU has waiting: see
    // main_write16 in segacd.cpp.
    void set_z80_on_bus(bool on) noexcept { z80_on_bus_ = on; }
    [[nodiscard]] std::size_t main_writes_waiting() const noexcept { return deferred_.size(); }

    // --- time ------------------------------------------------------------------
    // Run the CD side for the time the main CPU just spent. The sub CPU and
    // everything clocked from it catch up to the same moment, so each side
    // sees the other's register writes within one main-CPU instruction.
    void advance(std::uint32_t main_cycles, std::uint32_t main_clock_hz) noexcept;
    // The frame boundary: flushes audio that is generated lazily.
    void end_frame() noexcept;

    // --- audio -----------------------------------------------------------------
    // PCM and CD audio mixed, stereo interleaved at kAudioRate. The host takes
    // it each frame like the other sound chips' buffers.
    [[nodiscard]] const std::vector<std::int16_t>& audio() const noexcept { return audio_; }
    void clear_audio() noexcept { audio_.clear(); }

    // --- battery RAM ---------------------------------------------------------
    [[nodiscard]] const std::vector<std::uint8_t>& backup_ram() const noexcept { return backup_ram_; }
    void restore_backup_ram(const std::vector<std::uint8_t>& bytes) noexcept;
    // Write the empty directory a formatted backup RAM carries, losing
    // whatever was saved. See segacd.cpp.
    void format_backup_ram() noexcept;
    [[nodiscard]] bool backup_ram_formatted() const noexcept;
    [[nodiscard]] bool backup_ram_dirty() const noexcept { return backup_ram_dirty_; }
    void clear_backup_ram_dirty() noexcept { backup_ram_dirty_ = false; }

    // --- diagnostics -----------------------------------------------------------
    [[nodiscard]] mercury::core::M68kCpu& sub() noexcept { return sub_; }
    [[nodiscard]] const mercury::core::M68kCpu& sub() const noexcept { return sub_; }
    [[nodiscard]] bool sub_running() const noexcept;
    [[nodiscard]] std::uint64_t sub_instructions() const noexcept { return sub_instructions_; }
    // MERCURY_SCD_PROFILE=1: every sub-CPU instruction counted by its PC,
    // from MERCURY_SCD_PROFILE_FROM frames on (default 0). "Where is the sub
    // CPU spending its time" is the first question when the main CPU waits
    // on it for ever.
    [[nodiscard]] const std::unordered_map<std::uint32_t, std::uint64_t>& sub_pc_counts() const noexcept {
        return sub_pc_counts_;
    }
    [[nodiscard]] std::uint64_t sub_unimplemented() const noexcept { return sub_unimplemented_; }
    [[nodiscard]] const std::array<std::uint64_t, 7>& sub_interrupts() const noexcept {
        return sub_interrupts_;
    }
    [[nodiscard]] std::uint64_t cdd_commands() const noexcept { return cdd_commands_; }
    [[nodiscard]] std::uint64_t sectors_decoded() const noexcept { return sectors_decoded_; }
    [[nodiscard]] std::uint16_t reg(std::size_t word_index) const noexcept {
        return regs_[word_index & 0xFF];
    }
    [[nodiscard]] const std::vector<std::uint8_t>& prg_ram() const noexcept { return prg_ram_; }
    [[nodiscard]] const std::vector<std::uint8_t>& word_ram() const noexcept { return word_ram_; }
    // CHEAT CODES FOR THE UNIT'S OWN MEMORY (issue #90). $000000-$07FFFF is
    // the sub CPU's program RAM at its own addresses, $200000-$23FFFF the word
    // RAM at the main CPU's. Straight into the memory, whichever CPU has it
    // just then: a code that only worked while the main CPU held the bus would
    // come and go with the game's own timing.
    [[nodiscard]] static constexpr bool cheat_address(std::uint32_t address) noexcept {
        return address < 0x080000 || (address >= 0x200000 && address < 0x240000);
    }
    void cheat_write8(std::uint32_t address, std::uint8_t value) noexcept;
    [[nodiscard]] std::uint8_t cheat_read8(std::uint32_t address) const noexcept;
    [[nodiscard]] std::string describe() const;

    // --- save states -----------------------------------------------------------
    // The whole CD side, in one pass that serves both directions.
    //
    // THE STRUCTS GO FIELD BY FIELD, never whole. Several of them have gaps
    // the compiler pads - PcmVoice has a byte of it between `start_page` and
    // `position` - and padding holds whatever was on the stack. Written raw, two
    // machines in exactly the same state would save different bytes, and
    // netplay, which compares the hash of a save state at both ends, would
    // call that a desync.
    //
    // Carried: the battery RAM, because a game reads it while it runs and a
    // restored game must see what it saw. Not carried: the BIOS and the disc
    // (the machine's state header says which ones), the host's audio buffer
    // (taken every frame), and the diagnostic counters.
    template <typename Archive>
    void visit_state(Archive& ar) {
        sub_.visit_state(ar);
        ar(prg_ram_);
        ar(word_ram_);
        ar(backup_ram_);
        ar(regs_);
        ar(hint_vector_);
        ar(led_);
        ar(dmna_pending_);
        ar(sub_word_ram_wait_);
        ar(pending_);
        std::uint32_t deferred = static_cast<std::uint32_t>(deferred_.size());
        ar(deferred);
        if constexpr (Archive::loading()) {
            deferred_.resize(deferred > 64 ? 0 : deferred);
        }
        for (auto& write : deferred_) {
            ar(write.address);
            ar(write.value);
            ar(write.word);
        }
        ar(now_);
        ar(budget_);
        ar(timer_left_);
        ar(stopwatch_base_);
        ar(cdd_phase_);
        ar(drive_.state);
        ar(drive_.then);
        ar(drive_.report);
        ar(drive_.toc_track);
        ar(drive_.busy_ticks);
        ar(drive_.sector);
        ar(drive_.target);
        ar(drive_.scan);
        ar(drive_.spoken_to);
        ar(fader_);

        ar(cdc_.ifctrl);
        ar(cdc_.ifstat);
        ar(cdc_.ctrl0);
        ar(cdc_.ctrl1);
        ar(cdc_.count);
        ar(cdc_.from);
        ar(cdc_.write_at);
        ar(cdc_.block_at);
        ar(cdc_.header);
        ar(cdc_.subheader);
        ar(cdc_.stat);
        ar(cdc_.decoding);
        ar(cdc_.decoded_at);
        ar(cdc_.decoded_until);
        ar(cdc_.sending);
        ar(cdc_.moved_to);
        ar(cdc_.low_byte_next);
        ar(cdc_.address_low);
        ar(cdc_.line);
        ar(cdc_.ram);

        ar(stamp_.running);
        ar(stamp_.reached);
        ar(stamp_.vector);
        ar(stamp_.line_first_dot);
        ar(stamp_.next_dot);
        ar(stamp_.dots_drawn);
        ar(stamp_.line_open);
        ar(stamp_.x);
        ar(stamp_.y);
        ar(stamp_.step_x);
        ar(stamp_.step_y);

        for (auto& voice : pcm_.voices) {
            ar(voice.volume);
            ar(voice.balance);
            ar(voice.step);
            ar(voice.loop_at);
            ar(voice.start_page);
            ar(voice.position);
        }
        ar(pcm_.keyed_off);
        ar(pcm_.sounding);
        ar(pcm_.bank);
        ar(pcm_.voice);
        ar(pcm_.clock);
        ar(wave_ram_);
        // Both queues are emptied (PCM) or trimmed to 4704 samples (CD audio)
        // every frame, so 64K is far more than either can hold when a state
        // is taken - and a ceiling for one that arrives from elsewhere.
        ar.variable(pcm_native_, kMaxQueuedSamplesInState);
        ar(pcm_resample_phase_);
        ar(pcm_last_);
        // CD audio already read off the disc and waiting to be played. Without
        // it a load drops up to a few frames of music.
        ar.variable(cdda_, kMaxQueuedSamplesInState);
        if constexpr (Archive::loading()) {
            sanitize_loaded();
        }
    }
    static constexpr std::size_t kMaxQueuedSamplesInState = 65536;
    // A loaded state can come from someone else (the netplay host sends the
    // joiner its machine; state files are shared). Every bank, channel number,
    // track number and clock is brought back to what the hardware could hold,
    // so none of them can index past a buffer or spin a catch-up loop.
    void sanitize_loaded() noexcept;

    // Which BIOS image is running, as a number, for the same reason the 32X
    // has firmware_id: a state only means something to the code it came from.
    [[nodiscard]] std::uint64_t bios_id() const noexcept;
    // Which disc is in the tray: the Sega CD header, the track count and the
    // lead-out. 0 with no disc.
    [[nodiscard]] std::uint64_t disc_id() const noexcept;

    // Drive states, as reported in the first status nibble.
    enum DriveStatus : std::uint8_t {
        kStop = 0x00,
        kPlay = 0x01,
        kSeek = 0x02,
        kScan = 0x03,
        kPause = 0x04,
        kTrayOpen = 0x05,
        kReadingToc = 0x09,
        kTracking = 0x0A,
        kNoDisc = 0x0B,
        kDiscEnd = 0x0C,
    };

  private:
    // --- the sub CPU's view ----------------------------------------------------
    [[nodiscard]] std::uint16_t sub_read16(std::uint32_t address) noexcept;
    [[nodiscard]] std::uint8_t sub_read8(std::uint32_t address) noexcept;
    void sub_write16(std::uint32_t address, std::uint16_t value) noexcept;
    void sub_write8(std::uint32_t address, std::uint8_t value) noexcept;

    // --- gate array ------------------------------------------------------------
    [[nodiscard]] std::uint16_t main_register_read16(std::uint32_t address) noexcept;
    [[nodiscard]] std::uint8_t main_register_read8(std::uint32_t address) noexcept;
    void main_register_write16(std::uint32_t address, std::uint16_t value) noexcept;
    void main_register_write8(std::uint32_t address, std::uint8_t value) noexcept;
    [[nodiscard]] std::uint16_t sub_register_read16(std::uint32_t address) noexcept;
    [[nodiscard]] std::uint8_t sub_register_read8(std::uint32_t address) noexcept;
    void sub_register_write16(std::uint32_t address, std::uint16_t value) noexcept;
    void sub_register_write8(std::uint32_t address, std::uint8_t value) noexcept;

    // $A12001: reset and bus request for the sub CPU.
    void write_sub_control(std::uint8_t value) noexcept;
    // The sub-side registers whose power-on value is not zero; at power-on
    // and when the sub CPU resets its peripherals.
    void sub_register_defaults() noexcept;
    // $A12003 from the main side and $FF8003 from the sub side: who has Word
    // RAM, and in which layout.
    void main_write_memory_mode(std::uint8_t value) noexcept;
    void sub_write_memory_mode(std::uint8_t value) noexcept;
    void main_write_memory_mode_inner(std::uint8_t value) noexcept;
    void sub_write_memory_mode_inner(std::uint8_t value) noexcept;
    void log_memory_mode(char side, std::uint8_t value, std::uint8_t before) const;
    // Main-CPU register writes waiting for the end of their instruction. See
    // main_write16 in segacd.cpp.
    struct DeferredWrite {
        std::uint32_t address;
        std::uint16_t value;
        bool word;
    };
    std::vector<DeferredWrite> deferred_;
    bool z80_on_bus_ = false;  // only ever true inside one Z80 access
    void flush_main_writes() noexcept;
    void note_flags(char side) noexcept;  // MERCURY_SCD_FLAG_LOG
    // The main CPU interrupting the sub CPU (level 2).
    void request_level2() noexcept;

    // Register file helpers, word-indexed by byte address / 2.
    [[nodiscard]] std::uint8_t hi(std::size_t index) const noexcept {
        return static_cast<std::uint8_t>(regs_[index] >> 8);
    }
    [[nodiscard]] std::uint8_t lo(std::size_t index) const noexcept {
        return static_cast<std::uint8_t>(regs_[index]);
    }
    void set_hi(std::size_t index, std::uint8_t value) noexcept {
        regs_[index] = static_cast<std::uint16_t>((regs_[index] & 0x00FF) | (value << 8));
    }
    void set_lo(std::size_t index, std::uint8_t value) noexcept {
        regs_[index] = static_cast<std::uint16_t>((regs_[index] & 0xFF00) | value);
    }

    // --- Word RAM ----------------------------------------------------------------
    // One 256KB array holds both layouts. In 2M mode it is linear. In 1M mode
    // it is two 128KB banks that are the EVEN and ODD words of that same array
    // - which is how the hardware is wired, so a mode switch moves no data.
    [[nodiscard]] std::size_t cheat_word_ram_offset(std::uint32_t address) const noexcept;
    [[nodiscard]] static std::uint32_t bank_offset(int bank, std::uint32_t offset) noexcept {
        return ((offset >> 1) << 2) | (static_cast<std::uint32_t>(bank & 1) << 1) | (offset & 1);
    }
    [[nodiscard]] bool one_meg_mode() const noexcept { return (lo(0x01) & 0x04) != 0; }
    // 2M mode: who owns the whole block. RET set means the main CPU.
    [[nodiscard]] bool main_owns_word_ram() const noexcept { return (lo(0x01) & 0x01) != 0; }
    // 1M mode: which bank each side has. RET selects.
    [[nodiscard]] int main_bank() const noexcept { return (lo(0x01) & 0x01) != 0 ? 1 : 0; }
    [[nodiscard]] int sub_bank() const noexcept { return main_bank() ^ 1; }
    [[nodiscard]] std::uint32_t cell_image_offset(std::uint32_t address) const noexcept;

    // --- interrupts to the sub CPU ---------------------------------------------
    // Raise a level (1-6) if the sub side has it enabled.
    void raise(int level) noexcept;
    void update_sub_interrupt() noexcept;
    void acknowledge(int level) noexcept;

    // --- clocks ------------------------------------------------------------------
    void clock(std::uint32_t sub_cycles) noexcept;

    // --- the CD drive's controller (segacd_drive_mcu.cpp) ---------------------
    void drive_power() noexcept;    // a reset, or a disc going in or coming out
    void drive_tick() noexcept;     // 75 times a second: one block under the head
    void drive_command() noexcept;  // the sub CPU sent the ten command nibbles
    void drive_report() noexcept;   // rebuild the ten status nibbles
    void drive_seek(int target, std::uint8_t then) noexcept;
    // The block under the head, to the decoder or the speakers; true when it
    // was music.
    bool drive_deliver() noexcept;
    // The block the data decoder is being given (see cdc_decode_block).
    [[nodiscard]] int drive_sector() const noexcept { return drive_.sector; }

    // --- the data decoder, LC8951, and its transfers (segacd_lc8951.cpp) -------
    void cdc_reset() noexcept;                         // the chip's registers; not its RAM
    void cdc_register_write(std::uint8_t value) noexcept;  // $FF8007, register $FF8005
    [[nodiscard]] std::uint8_t cdc_register_read() noexcept;
    [[nodiscard]] std::uint16_t cdc_host_read(bool main_side) noexcept;  // $A12008 / $FF8008
    void cdc_mode_written() noexcept;                  // after a write to $FF8004
    void cdc_catch_up() noexcept;                      // move every byte due by now_
    void cdc_decode_block(std::uint32_t header) noexcept;  // BCD minute, second, frame, mode
    void cdc_settle() noexcept;                        // let DECI lapse when its time is up
    void cdc_update_line() noexcept;                   // the interrupt output; level 5 on a rise

    // --- stamp renderer: the graphics chip (segacd_stamp.cpp) -------------------
    void stamp_reset() noexcept;
    void stamp_begin() noexcept;  // the trace table address was written
    void stamp_run() noexcept;    // catch the chip up to now_
    [[nodiscard]] bool stamp_running() const noexcept { return stamp_.running; }
    // One dot of the source picture at the current position, 0-15.
    [[nodiscard]] std::uint8_t stamp_sample() const noexcept;
    // One dot into the image buffer, through the priority mode.
    void stamp_put(std::uint32_t dot_address, std::uint8_t dot) noexcept;
    void stamp_open_line() noexcept;
    void stamp_close_line() noexcept;

    // --- PCM (RF5C164, segacd_pcm.cpp) ---------------------------------------------
    void pcm_reset() noexcept;
    void pcm_write(std::uint32_t offset, std::uint8_t value) noexcept;
    [[nodiscard]] std::uint8_t pcm_read(std::uint32_t offset) noexcept;
    void pcm_catch_up() noexcept;          // play every sample due up to now_
    void pcm_play_sample() noexcept;       // one output sample, all eight voices
    [[nodiscard]] std::uint32_t pcm_window() const noexcept { return static_cast<std::uint32_t>(pcm_.bank) << 12; }

    // --- state -----------------------------------------------------------------
    mercury::core::M68kCpu sub_;
    Disc disc_;

    std::vector<std::uint8_t> bios_ = std::vector<std::uint8_t>(kBiosSize, 0xFF);
    std::vector<std::uint8_t> prg_ram_ = std::vector<std::uint8_t>(kPrgRamSize, 0);
    std::vector<std::uint8_t> word_ram_ = std::vector<std::uint8_t>(kWordRamSize, 0);
    std::vector<std::uint8_t> backup_ram_ = std::vector<std::uint8_t>(kBackupRamSize, 0);
    bool bios_loaded_ = false;
    char console_region_ = 0;
    bool backup_ram_dirty_ = false;

    // The gate array's registers, 256 words, indexed by (byte address / 2).
    // Both processors see the same storage through different windows and
    // with different rules; see the register functions.
    std::array<std::uint16_t, 0x100> regs_{};
    // The main CPU's horizontal interrupt vector, $A12006. It replaces the
    // low word of the BIOS's own vector at $000072.
    std::uint16_t hint_vector_ = 0xFFFF;
    // The sub side's LED register, which shares its address with the main
    // side's reset/bus-request register and so cannot live in regs_[0].
    std::uint8_t led_ = 0;
    // 1M mode: the main CPU asked for the banks to be swapped (wrote DMNA);
    // the swap happens when the sub CPU next writes RET.
    bool dmna_pending_ = false;
    // A sub-CPU write to the memory mode register waiting for the end of its
    // instruction (see queue_sub_memory_mode in segacd.cpp). Never left set
    // between calls to advance, so not saved.
    bool sub_mode_queued_ = false;
    std::uint8_t sub_mode_value_ = 0;
    void queue_sub_memory_mode(std::uint8_t value) noexcept;
    void apply_sub_memory_mode() noexcept;
    // The sub CPU is stopped mid-instruction on Word RAM it does not own.
    // See sub_word_ram_locked in segacd.cpp.
    bool sub_word_ram_wait_ = false;
    [[nodiscard]] bool sub_word_ram_locked() const noexcept;
    void note_sub_word_ram_wait() noexcept;

    // Interrupt levels waiting to be taken, bit n for level n.
    std::uint8_t pending_ = 0;

    // Time, in sub-CPU cycles since power-on.
    std::uint64_t now_ = 0;
    // Main-CPU time converted into sub-CPU time, in units of 1/(main*sub) of a
    // second so the conversion never drifts.
    std::int64_t budget_ = 0;
    // Timer: cycles until the next level 3 interrupt, 0 when stopped.
    std::int64_t timer_left_ = 0;
    // Stopwatch: cycles banked towards the next tick.
    std::uint64_t stopwatch_base_ = 0;
    // The drive's 75Hz clock, counted in thirds of a sub-CPU cycle.
    std::uint64_t cdd_phase_ = 0;

    // The drive: its mechanism and what its controller last reported.
    struct Drive {
        std::uint8_t state = kNoDisc;   // status nibble 0
        std::uint8_t then = kPause;     // what a seek, track jump or TOC read ends in
        std::uint8_t report = 0;        // the report the sub CPU last asked for (nibble 1)
        std::uint8_t toc_track = 1;     // the track a "track start" report describes
        int busy_ticks = 0;             // 75Hz ticks until that seek/jump/TOC read is over
        int sector = 0;                 // the block under the head; negative in the lead-in
        int target = 0;                 // where the seek is going
        int scan = 0;                   // blocks per tick while scanning, signed
        bool spoken_to = false;         // a command has come since power-on: it reports
    } drive_;
    std::uint16_t fader_ = 0x400;       // CD audio volume ($34), 0x400 = full

    // The data decoder and the transfer it is making (segacd_lc8951.cpp).
    struct Cdc {
        std::uint8_t ifctrl = 0;             // which interrupts; data/status output on
        std::uint8_t ifstat = 0xFF;          // its flags, every one active LOW
        std::uint8_t ctrl0 = 0;              // decoder on, buffer writes on, ...
        std::uint8_t ctrl1 = 0;              // mode/form asked for, sub-header reads
        std::uint16_t count = 0;             // DBC: bytes still to move, less one (12 bits)
        std::uint16_t from = 0;              // DAC: where in the buffer the next comes from
        std::uint16_t write_at = 0;          // WA: where the next block goes
        std::uint16_t block_at = 0;          // PT: the last block's header
        std::array<std::uint8_t, 4> header{};     // of the last block, BCD
        std::array<std::uint8_t, 4> subheader{};  // of the last block, Mode 2 only
        std::array<std::uint8_t, 4> stat{0, 0, 0, 0x80};
        bool decoding = false;               // a block is being decoded: DECI at decoded_at
        std::uint64_t decoded_at = 0;
        std::uint64_t decoded_until = 0;     // DECI lapses here (the next block's sync)
        bool sending = false;                // a transfer is under way
        std::uint64_t moved_to = 0;          // the cycle it has been carried up to
        bool low_byte_next = false;          // the next byte is a word's low half
        std::uint8_t address_low = 0;        // DMA address bits 0-2 ($FF800A holds 3-18)
        bool line = false;                   // the chip's interrupt output, last seen
        std::vector<std::uint8_t> ram = std::vector<std::uint8_t>(0x4000, 0);  // 16KB buffer
    } cdc_;

    // The stamp renderer's job in progress (see segacd_stamp.cpp). Addresses
    // in the image buffer count DOTS - half-bytes - from the start of Word
    // RAM; the trace table address counts bytes.
    struct StampJob {
        bool running = false;
        std::uint64_t reached = 0;        // the sub-CPU cycle the chip has worked up to
        std::uint32_t vector = 0;         // byte address of the next line's trace vector
        std::uint32_t line_first_dot = 0; // where the current line starts in the buffer
        std::uint32_t next_dot = 0;       // where the next dot of it goes
        std::uint16_t dots_drawn = 0;     // of the current line
        bool line_open = false;           // its trace vector has been read
        std::uint32_t x = 0;              // the source position, 13.11 fixed point,
        std::uint32_t y = 0;              //   24 bits
        std::uint32_t step_x = 0;         // added per dot; sign-extended 5.11
        std::uint32_t step_y = 0;
    } stamp_;
    std::uint64_t stamp_started_ = 0;  // MERCURY_SCD_STAMP_LOG only; not saved

    // The PCM chip (segacd_pcm.cpp): eight voices reading 8-bit samples out of
    // 64KB of wave RAM, each at its own pitch, volume and balance.
    struct PcmVoice {
        std::uint8_t volume = 0;      // register 0
        std::uint8_t balance = 0xFF;  // register 1: left in bits 3-0, right in bits 7-4 (power-on: both full)
        std::uint16_t step = 0;       // registers 2-3: added to the position every sample
        std::uint16_t loop_at = 0;    // registers 4-5: the byte a $FF sample sends it back to
        std::uint8_t start_page = 0;  // register 6: the 256-byte page it starts from
        std::uint32_t position = 0;   // byte address << 11 (27 bits: 16 whole, 11 fraction)
    };
    struct PcmChip {
        std::array<PcmVoice, 8> voices{};
        std::uint8_t keyed_off = 0xFF;  // register 8 as written: a 1 bit holds that voice silent
        bool sounding = false;          // register 7 bit 7: the chip as a whole plays
        std::uint8_t bank = 0;          // register 7 bits 3-0, written with bit 6 clear: the 4KB the CPU sees
        std::uint8_t voice = 0;         // register 7 bits 2-0, written with bit 6 set: whose registers 0-6 are
        std::uint64_t clock = 0;        // the sub-CPU cycle it has played up to
    } pcm_;
    std::vector<std::uint8_t> wave_ram_ = std::vector<std::uint8_t>(kPcmRamSize, 0);
    // Chip-rate output waiting to be resampled to kAudioRate.
    std::vector<std::int32_t> pcm_native_;
    double pcm_resample_phase_ = 0.0;
    std::array<std::int32_t, 2> pcm_last_{};

    // Mixed output for the host.
    std::vector<std::int16_t> audio_;
    // CD audio blocks at 44.1kHz waiting to be mixed.
    std::vector<std::int16_t> cdda_;
    // How many times the CD audio queue was trimmed for running long. A
    // steadily rising count means the drive and the video frame disagree
    // about how fast a second is; zero means the queue is only lumpy, which
    // is normal. See end_frame.
    std::uint64_t cdda_overruns_ = 0;

    // Diagnostics.
    std::uint64_t sub_instructions_ = 0;
    std::unordered_map<std::uint32_t, std::uint64_t> sub_pc_counts_;
    std::unordered_set<std::uint32_t> sub_first_seen_;  // MERCURY_SCD_FIRST_TRACE
    std::uint64_t sub_unimplemented_ = 0;
    std::array<std::uint64_t, 7> sub_interrupts_{};
    std::uint64_t cdd_commands_ = 0;
    std::uint64_t sectors_decoded_ = 0;
};

}  // namespace mercury::segacd
