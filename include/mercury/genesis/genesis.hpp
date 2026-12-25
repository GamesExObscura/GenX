#pragma once

#include <array>
#include <utility>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "mercury/core/m68k_cpu.hpp"
#include "mercury/core/module_status.hpp"
#include "mercury/core/z80_cpu.hpp"
#include "mercury/gamegear/psg.hpp"
#include "mercury/genesis/cartridge.hpp"
#include "mercury/genesis/eeprom.hpp"
#include "mercury/genesis/spi_eeprom.hpp"
#include "mercury/genesis/io.hpp"
#include "mercury/genesis/svp.hpp"
#include "mercury/genesis/vdp.hpp"
#include "mercury/genesis/ym2612.hpp"
#include "mercury/segacd/segacd.hpp"
#include "mercury/thirtytwox/thirtytwox.hpp"

namespace mercury::genesis {

// A Mega Drive. Two CPUs that share a bus, one video chip, two sound chips.
//
// The Z80 is a full second processor with its own address space, not a
// coprocessor: it has 8KB of its own RAM, a bank register that gives it a
// 32KB sliding window into 68000 space, and a bus-arbitration handshake the
// 68000 must complete before it can touch any of it. Modelling that handshake
// honestly is what makes sound drivers work.
class Genesis {
public:
    // NTSC master clock over seven. The whole machine's timing derives from it.
    static constexpr std::uint32_t kM68kClockHz = 7'670'453;
    static constexpr std::uint32_t kZ80ClockHz = 3'579'545;

    Genesis();

    struct LoadResult {
        bool loaded = false;
        std::string message;
    };

    [[nodiscard]] LoadResult load_rom(const std::filesystem::path& path);
    // Line a Menacer up with the game that is in (kMenacerGames). Loading does
    // it; whoever puts a disc into a tray that was empty has to ask.
    void recognise_gun_game();
    // Boot the Sega CD instead of a cartridge: its BIOS at the bottom of the
    // map, and a disc in the drive - or no disc, which boots the BIOS's own
    // CD player and memory manager. See segacd::SegaCd.
    [[nodiscard]] LoadResult load_cd(const std::filesystem::path& disc,
                                     const std::vector<std::uint8_t>& bios);
    [[nodiscard]] bool cd_mode() const noexcept { return cd_mode_; }
    // A disc in a Sega CD UNDER THE CARTRIDGE that is loaded ("Mode 1", issue
    // #28): the console boots the cartridge, and the CD unit sits at
    // $400000-$7FFFFF and $A12000 for the cartridge to drive. Pier Solar's
    // Enhanced Soundtrack disc is played this way. Needs a cartridge already
    // loaded; loading another cartridge or a disc on its own takes it out.
    [[nodiscard]] LoadResult attach_cd(const std::filesystem::path& disc,
                                       const std::vector<std::uint8_t>& bios);
    void detach_cd() noexcept;
    [[nodiscard]] bool cd_attached() const noexcept { return cd_attached_; }
    // The CD unit is running: a disc booted on its own, or one under a
    // cartridge. What clocks the sub CPU, the drive and the CD audio.
    [[nodiscard]] bool cd_unit_active() const noexcept { return cd_mode_ || cd_attached_; }
    // Whether a 32X sits on the console. It always does for a cartridge. For
    // a disc it is the player's choice (set_cd_32x, default yes) AND it needs
    // the real 32X BIOS, because a disc has no header to synthesise the 32X's
    // startup from - see load_cd. Unplugged, the 68000 finds no 32X at all,
    // which is how a Sega CD on its own looks: Fahrenheit's first disc then
    // plays its Sega CD version instead of asking for the 32X disc.
    // Takes effect at the next load or reset().
    void set_cd_32x(bool wanted) noexcept;
    [[nodiscard]] bool cd_32x_wanted() const noexcept { return cd_32x_wanted_; }
    [[nodiscard]] bool thirtytwox_plugged() const noexcept { return thirtytwox_plugged_; }
    // A disc that looked for a 32X while none was plugged in. Cleared by a load.
    [[nodiscard]] bool cd_looked_for_32x() const noexcept { return cd_looked_for_32x_; }
    // Diagnostic: how often the 68000 has put the Z80 into reset (a release
    // followed by an assert counts once), and the frame of the last time.
    [[nodiscard]] std::uint64_t z80_reset_asserts() const noexcept { return z80_reset_asserts_; }
    [[nodiscard]] std::uint32_t z80_reset_last_frame() const noexcept { return z80_reset_last_frame_; }
    [[nodiscard]] mercury::segacd::SegaCd& segacd() noexcept { return *segacd_; }
    [[nodiscard]] const mercury::segacd::SegaCd& segacd() const noexcept { return *segacd_; }
    void reset() noexcept;

    // Runs until the VDP finishes a frame. Returns the number of 68000 cycles
    // spent, which is roughly kM68kClockHz / 60.
    std::uint32_t run_frame() noexcept;
    [[nodiscard]] mercury::core::M68kStepResult step() noexcept;

    [[nodiscard]] Vdp& vdp() noexcept { return vdp_; }
    [[nodiscard]] const Vdp& vdp() const noexcept { return vdp_; }
    // The console's RESET button: processors and video chip restart, RAM and
    // battery saves survive. Distinct from reset(), which is a power cycle.
    void soft_reset() noexcept;

    [[nodiscard]] const Svp& svp() const noexcept { return svp_; }
    [[nodiscard]] mercury::thirtytwox::ThirtyTwoX& thirtytwox() noexcept { return *thirtytwox_; }
    [[nodiscard]] const mercury::thirtytwox::ThirtyTwoX& thirtytwox() const noexcept {
        return *thirtytwox_;
    }
    [[nodiscard]] std::uint64_t vdp_data_reads() const noexcept { return vdp_data_reads_; }
    [[nodiscard]] std::uint64_t vdp_status_reads() const noexcept { return vdp_status_reads_; }
    [[nodiscard]] std::uint64_t vdp_hv_reads() const noexcept { return vdp_hv_reads_; }
    [[nodiscard]] const std::array<std::pair<std::uint32_t, std::uint64_t>, 12>&
    hv_reader_pcs() const noexcept { return hv_reader_pcs_; }
    [[nodiscard]] std::uint32_t watch_write_pc() const noexcept { return watch_write_pc_; }
    [[nodiscard]] const std::vector<std::uint32_t>& watch_stack() const noexcept { return watch_stack_; }
    [[nodiscard]] std::uint32_t watch_stack_line() const noexcept { return watch_stack_line_; }
    [[nodiscard]] const std::array<std::uint64_t, 320>& watch_lines() const noexcept { return watch_lines_; }
    [[nodiscard]] const std::array<std::pair<std::uint32_t, std::uint64_t>, 12>&
    ctrl_writer_pcs() const noexcept { return ctrl_writer_pcs_; }
    [[nodiscard]] const std::array<std::pair<std::uint32_t, std::uint64_t>, 12>&
    watch_writer_pcs() const noexcept { return watch_writer_pcs_; }
    [[nodiscard]] std::uint64_t watch_write_count() const noexcept { return watch_write_count_; }
    [[nodiscard]] std::uint32_t needle_cmd_pc() const noexcept { return needle_cmd_pc_; }
    [[nodiscard]] std::uint64_t needle_cmd_count() const noexcept { return needle_cmd_count_; }
    // Games keep their handler tables and state flags in work RAM; when one
    // dispatches through a pointer that turns out to be zero, the question is
    // whether the whole region is uninitialised or just that one slot.
    [[nodiscard]] const std::vector<std::uint8_t>& work_ram() const noexcept { return work_ram_; }
    // A Z80 executing all-zero RAM looks healthy from the outside: 0x00 is a
    // valid NOP, so the instruction count climbs and nothing reports an error.
    // The only way to tell that apart from a running driver is to look.
    [[nodiscard]] const std::vector<std::uint8_t>& z80_ram() const noexcept { return z80_ram_; }
    [[nodiscard]] Ym2612& ym2612() noexcept { return ym2612_; }
    [[nodiscard]] mercury::gamegear::Psg& psg() noexcept { return psg_; }
    [[nodiscard]] Cartridge& cartridge() noexcept { return cartridge_; }
    [[nodiscard]] const Cartridge& cartridge() const noexcept { return cartridge_; }
    [[nodiscard]] mercury::core::M68kCpu& m68k() noexcept { return m68k_; }
    // WHAT IS THE 68000 DOING? The 32X side has had a per-instruction trace
    // sink since the SH-2 work; this is the same thing for the Mega Drive
    // processor, and it exists because two 32X cartridges came down to the
    // 68000 half of a handshake with no way to see it. Off unless a tool sets
    // it, and it costs one null check per instruction when it is.
    using M68kTraceSink =
        std::function<void(const mercury::core::M68kStepResult&,
                           const mercury::core::M68kRegisters&)>;
    void set_m68k_trace(M68kTraceSink sink) noexcept { m68k_trace_ = std::move(sink); }
    [[nodiscard]] mercury::core::Z80Cpu& z80() noexcept { return z80_; }
    [[nodiscard]] ControllerPort& port1() noexcept { return port1_; }
    [[nodiscard]] ControllerPort& port2() noexcept { return port2_; }
    [[nodiscard]] const ControllerPort& port1() const noexcept { return port1_; }
    [[nodiscard]] const ControllerPort& port2() const noexcept { return port2_; }

    void set_pal(bool pal) noexcept;
    [[nodiscard]] bool pal() const noexcept { return pal_; }

    // Which console a CARTRIDGE runs on (issue #35): 0 = the one its header
    // and the Europe-only list pick (the default), 'U' a US console (60Hz),
    // 'E' a European one (50Hz), 'J' a Japanese one (60Hz, domestic). A Sega
    // CD disc keeps the region its BIOS needs. Applied at the next load_rom,
    // or now with apply_cartridge_region() followed by a reset.
    void set_region_override(char region) noexcept { region_override_ = region; }
    [[nodiscard]] char region_override() const noexcept { return region_override_; }
    void apply_cartridge_region() noexcept;

    [[nodiscard]] mercury::core::ModuleStatuses module_statuses() const;
    [[nodiscard]] std::string describe() const;

    // --- 68000 address space ---
    [[nodiscard]] std::uint16_t read16(std::uint32_t address) noexcept;
    void write16(std::uint32_t address, std::uint16_t value) noexcept;
    [[nodiscard]] std::uint8_t read8(std::uint32_t address) noexcept;
    void write8(std::uint32_t address, std::uint8_t value) noexcept;
    // ACTION REPLAY CODES INTO MEMORY, before every frame (issues #48, #90).
    // Whether an address is memory on the machine as it stands: work RAM
    // always, and with a disc in, the Sega CD's own. Everything else is the
    // cartridge, where a code is a ROM patch.
    [[nodiscard]] bool cheat_is_memory(std::uint32_t address) const noexcept;
    void cheat_poke(std::uint32_t address, std::uint16_t value, bool word) noexcept;
    // Forget what the game's reads have shown about its codes (cheat_watches_
    // below): the list of codes changed, or another game went in.
    void forget_cheat_watches() noexcept { cheat_watches_.clear(); }
    // Netplay: two consoles must do the same thing on the same frame, and what
    // each has seen of the game's reads may differ. Off, a code always means
    // the word it is written as.
    void set_cheat_learning(bool on) noexcept {
        cheat_learning_ = on;
        if (!on) {
            cheat_watches_.clear();
        }
    }
    // What the code's address holds now, for the diagnostic log.
    [[nodiscard]] std::uint16_t cheat_peek(std::uint32_t address, std::uint16_t value, bool word) noexcept;
    // Cartridge offset for the 32X's $880000/$900000 windows, or -1 when the
    // address is not one of them - which is always, while the adapter is off.
    [[nodiscard]] std::int64_t thirtytwox_rom_offset(std::uint32_t address) const noexcept;
    // The per-disc behaviour switches, standing in for the cartridge quirk
    // table a disc has no header for. See the definitions.
    [[nodiscard]] bool disc_charges_ea_time() const;
    [[nodiscard]] bool disc_renders_at_hblank() const;
    // Combine the 32X's layer into the finished Mega Drive picture, so that
    // every caller of vdp().frame_pixels() sees one image. Returns at once
    // for a cartridge with no 32X, which is nearly all of them.
    void composite_thirtytwox() noexcept;
    // Let the SH-2s run out whatever 68000 time has passed since they last
    // did, and carry the vertical blank edge across to them.
    //
    // THE TWO SIDES HAVE TO INTERLEAVE. Running a whole 68000 frame and then
    // a whole 32X frame cannot work: a 32X game's startup is a conversation
    // through the communication ports, the 68000 writes a word and then spins
    // waiting for the answer, and at frame granularity the answer cannot
    // arrive until the 68000 has already spent the frame spinning. Measured
    // across the library - 26 of 30 cartridges sat with BOTH sides polling
    // communication port 0 and neither able to move.
    void thirtytwox_catch_up() noexcept;

private:
    void attach_buses() noexcept;
    // Fires a light gun when the raster reaches the line it is aimed at.
    void service_light_guns() noexcept;
    // Shared by reset() and soft_reset(); power_on additionally clears RAM and
    // the diagnostic counters.
    void reset_internal(bool power_on) noexcept;
    [[nodiscard]] std::uint8_t read_io(std::uint32_t address) noexcept;
    void write_io(std::uint32_t address, std::uint8_t value) noexcept;
    [[nodiscard]] bool in_sram(std::uint32_t address) const noexcept;
    [[nodiscard]] std::uint32_t sram_offset(std::uint32_t address) const noexcept;
    [[nodiscard]] std::uint32_t map_rom(std::uint32_t address) const noexcept;
    [[nodiscard]] bool serial_eeprom_cart() const noexcept;
    // The save chip's pins on this cartridge's board. See kSaveChipCarts.
    enum class SaveChipWiring : std::uint8_t { unknown, sega, ea, nba_jam, acclaim };
    void find_save_chip() noexcept;
    void eeprom_write(std::uint32_t address, std::uint16_t value, bool word) noexcept;
    [[nodiscard]] std::uint8_t eeprom_level() const noexcept;
    [[nodiscard]] bool in_hidden_sram(std::uint32_t address) const noexcept;
    void note_hidden_sram_write(std::uint32_t address) noexcept;

    // --- Z80 address space ---
    [[nodiscard]] std::uint8_t z80_read(std::uint16_t address) noexcept;
    void z80_write(std::uint16_t address, std::uint8_t value) noexcept;
    // A 68000 write into Z80 RAM while it does not hold the Z80's bus (see
    // genesis.cpp). Counted in z80_ram_writes_dropped().
    bool m68k_write_to_z80_ram_dropped(std::uint32_t address) noexcept;
    void note_z80_control_write(std::uint32_t address, std::uint16_t value, bool byte) noexcept;
    [[nodiscard]] std::uint64_t z80_ram_writes_dropped() const noexcept { return z80_ram_writes_dropped_; }

  public:
    // --- controller-port register traffic ---------------------------------
    //
    // Which of the sixteen I/O registers does a game actually touch, and how
    // often? The data and control registers are the pads. The nine above them
    // are three UARTs, one per port, and GenX answers zero for all of them -
    // so a peripheral that talks serially, like the Miracle Piano, cannot
    // work and cannot be diagnosed either.
    //
    // Counted before any of that is built, for the same reason the Game Gear
    // link counters came first: the numbers say whether a game reaches for
    // the hardware at all, which settles what has to be emulated.
    struct IoActivity {
        // Indexed by (address & 0x1F) | 1, halved: register 0x01 is slot 0,
        // 0x03 is slot 1, up to 0x1F at slot 15.
        std::array<std::uint64_t, 16> reads{};
        std::array<std::uint64_t, 16> writes{};
        std::array<std::uint8_t, 16> last_write{};
    };
    [[nodiscard]] const IoActivity& io_activity() const noexcept { return io_activity_; }
    void clear_io_activity() noexcept { io_activity_ = IoActivity{}; }

    // A trace of the traffic itself, not just how much of it there was.
    //
    // Counting says a game drives a port. Only the sequence of values, with
    // the times between them, says what protocol it is speaking - which pin
    // is the clock, which carries data, how wide a pulse is, and what it
    // expects to read back. Off until switched on, because recording every
    // I/O access costs more than counting them.
    struct IoTraceEntry {
        std::uint64_t cycle = 0;
        std::uint8_t slot = 0;
        std::uint8_t value = 0;
        bool write = false;
    };
    void set_io_trace(bool enabled, std::size_t limit = 65536) {
        io_trace_enabled_ = enabled;
        io_trace_.clear();
        if (enabled) {
            io_trace_.reserve(limit);
        }
        io_trace_limit_ = limit;
    }
    [[nodiscard]] const std::vector<IoTraceEntry>& io_trace() const noexcept { return io_trace_; }
    // The register name for a slot, for anything that prints these.
    [[nodiscard]] static const char* io_register_name(std::size_t slot) noexcept;

  private:
    IoActivity io_activity_{};
    std::vector<IoTraceEntry> io_trace_{};
    std::size_t io_trace_limit_ = 0;
    bool io_trace_enabled_ = false;
    void note_io(std::uint32_t reg, std::uint8_t value, bool write) noexcept;

  public:
    // --- battery-backed saves ---------------------------------------------
    // A cartridge's SRAM or serial EEPROM survives a power cycle on real
    // hardware, so it has to reach a file or a game's progress dies with the
    // process. Kept separate from save states: a state is a snapshot of the
    // whole machine, this is the one thing the cartridge itself remembers.
    [[nodiscard]] bool battery_backed() const noexcept;
    // True when a serial EEPROM rather than parallel SRAM, which decides which
    // of the two blobs below is the meaningful one.
    [[nodiscard]] bool battery_is_eeprom() const noexcept;
    [[nodiscard]] bool battery_dirty() const noexcept {
        return cd_mode_ ? segacd_->backup_ram_dirty() : battery_dirty_;
    }
    void clear_battery_dirty() noexcept {
        battery_dirty_ = false;
        segacd_->clear_backup_ram_dirty();
    }
    // Whether the cartridge is WaterMelon's T-5740 board (Pier Solar), whose
    // 64KB SPI EEPROM is kept in the battery RAM buffer.
    [[nodiscard]] bool t5740_board() const noexcept { return t5740_board_; }
    // Whether the cartridge is on Realtec's board (Whac-a-Critter, issue #30),
    // and whether that board is still showing its boot block. See
    // realtec_board_.
    [[nodiscard]] bool realtec_board() const noexcept { return realtec_board_; }
    [[nodiscard]] bool realtec_booting() const noexcept { return realtec_boot_; }
    // Whether the cartridge is one of the four made for the HeartBeat
    // Catalyst exercise box (issue #71), which do nothing at all without it.
    [[nodiscard]] bool wants_catalyst() const noexcept { return wants_catalyst_; }
    // The port the running game reads Sega's Team Player in (issue #70), or 0
    // for a game that has no use for one - nearly all of them, and to those
    // the adapter looks like a pad with left and right held down.
    [[nodiscard]] int team_player_port() const noexcept { return team_player_port_; }
    // The same, from an image that has the usual header at $100: a ROM, or
    // the start of a disc.
    [[nodiscard]] static int team_player_port_of(const std::vector<std::uint8_t>& image) noexcept;
    // The test for that board, on the ROM image alone.
    [[nodiscard]] static bool is_realtec_image(const std::vector<std::uint8_t>& rom) noexcept;
    // Raw bytes, no header - the same shape every other emulator's .srm has.
    [[nodiscard]] std::vector<std::uint8_t> battery_snapshot() const;
    void restore_battery(const std::vector<std::uint8_t>& bytes) noexcept;

    // Save states. The ROM itself is not carried - a state is only meaningful
    // against the cartridge it was taken from, and save_state_blob() records
    // enough to refuse a mismatch rather than loading garbage into a machine.
    // The per-game quirk flags and the forced-SRAM window are configuration
    // that comes from the quirk table at load time, so they are not in here
    // either.
    //
    // WHAT ELSE IS ATTACHED, from version 5. A state carries the SVP, the 32X
    // and the Sega CD when they are in use and says so in `media` (the
    // kMedia bits), which the header records so a load knows what to read.
    // Before version 5 none of the three were saved at all: a 32X or Sega CD
    // state restored the Mega Drive half and left the rest where it was, and
    // netplay refused those machines for exactly that reason.
    //
    // Version 6 appends the VDP's raster samples (Vdp::visit_raster_samples)
    // at the very end, so everything before them is laid out exactly as in
    // version 5 and the older files keep loading.
    //
    // Version 7 appends the T-5740 board's SPI EEPROM state machine (Pier
    // Solar) after those, for the same reason. Its 64KB array is the battery
    // RAM, which every version already carries.
    //
    // Version 8 appends the VDP's DMA state (Vdp::visit_dma_state): a fill
    // still running, address bit 16, the write FIFO and VSRAM's unused entries.
    //
    // Version 9 appends Realtec's board (issue #30): whether it still shows
    // its boot block, its three registers and the blocks they selected.
    //
    // Version 10 appends the VDP's address latch (issue #34) - the top two
    // address bits a lone first command word takes.
    //
    // Version 11 is the Sega CD's own model: its graphics chip, sound chip,
    // drive and data decoder keep different state from the versions before,
    // so a Sega CD state older than 11 is refused (kOldestCdVersion) rather
    // than read with every field out of place. Cartridge states are unchanged.
    //
    // Version 12 appends the game a reset multicart is on (issue #61). Older
    // states load with the first game, which is the only one they could hold.
    //
    // Version 13 appends the echo chip's four latches (issue #68). Older
    // states load with them clear; no game with the chip ran in them.
    //
    // Version 14 appends the video chip's write queue (Sol-Deace).
    static constexpr std::uint32_t kStateVersion = 14;
    static constexpr std::uint32_t kOldestCdVersion = 11;
    static constexpr std::uint8_t kMediaCd = 0x01;
    static constexpr std::uint8_t kMedia32x = 0x02;
    static constexpr std::uint8_t kMediaSvp = 0x04;
    // The HeartBeat Catalyst on port 1 (issue #71): its conversation, memory
    // and clock, at the very end. A state made without the box still loads -
    // the controllers in the ports are never part of a state - and leaves the
    // box as it is, apart from whatever it was in the middle of saying.
    static constexpr std::uint8_t kMediaCatalyst = 0x08;
    // The SF-004 board's registers (issue #72), at the very end as well: only
    // a cartridge that has the board carries them.
    static constexpr std::uint8_t kMediaSf004 = 0x10;
    // A Team Player (issue #70): which port it is in and how far the game is
    // through reading it, at the very end. Many games look for the adapter
    // once, at power-on, and from then on read player 1 where they found it
    // or did not. So a load puts it back the way it was when the state was
    // made, in or out - otherwise player 1's pad does nothing afterwards.
    static constexpr std::uint8_t kMediaTeamPlayer = 0x20;
    // Things in the controller ports. An old state that knows nothing of them
    // can still put the console itself back.
    static constexpr std::uint8_t kMediaInPorts = kMediaCatalyst | kMediaTeamPlayer;
    // A serial save chip of more than 256 bytes: the rest of it, at the very
    // end. States of those games from before GenX knew the chips load too.
    static constexpr std::uint8_t kMediaLargeSaveChip = 0x40;

    template <typename Archive>
    void visit_state(Archive& ar, std::uint32_t version, std::uint8_t media) {
        m68k_.visit_state(ar);
        z80_.visit_state(ar);
        vdp_.visit_state(ar);
        ym2612_.visit_state(ar);
        psg_.visit_state(ar);
        port1_.visit_state(ar);
        port2_.visit_state(ar);
        ext_.visit_state(ar);
        eeprom_.visit_state(ar, eeprom_.large() && (media & kMediaLargeSaveChip) == 0);

        ar(work_ram_);
        ar(z80_ram_);
        ar(sram_);
        ar(sram_enabled_);
        ar(rom_banks_);
        ar(hidden_sram_active_);
        ar(z80_bus_requested_);
        ar(z80_reset_asserted_);
        ar(z80_bank_);
        ar(z80_bank_bits_);
        ar(pal_);
        ar(z80_cycle_debt_);
        ar(psg_cycle_debt_);
        ar(svp_cycle_debt_);
        ar(z80_in_vblank_);
        ar(z80_interrupt_cycles_);
        if (version >= 5) {
            visit_media_blocks(ar, media);
        }
        if (version >= 6) {
            vdp_.visit_raster_samples(ar);
        } else if constexpr (Archive::loading()) {
            vdp_.derive_raster_samples();
        }
        if (version >= 7) {
            spi_eeprom_.visit_state(ar);
        } else if constexpr (Archive::loading()) {
            spi_eeprom_.reset();
        }
        if (version >= 8) {
            vdp_.visit_dma_state(ar);
            if ((media & kMedia32x) != 0) {
                thirtytwox_->adapter().visit_v8_state(ar);
            }
        } else if constexpr (Archive::loading()) {
            vdp_.reset_dma_state();
            if ((media & kMedia32x) != 0) {
                thirtytwox_->adapter().reset_v8_state();
            }
        }
        if (version >= 9) {
            ar(realtec_boot_);
            ar(realtec_regs_);
            // Also a menu multicart's bank (issues #66, #67), which needed
            // no new version: the same two numbers describe it.
            ar(block_base_);
            ar(block_count_);
        } else if constexpr (Archive::loading()) {
            // Older files predate the board; a Realtec game never got past its
            // check in them, so the plain map is as good as anything.
            realtec_boot_ = false;
            realtec_regs_ = {};
            block_base_ = 0;
            block_count_ = 0;
        }
        if (version >= 10) {
            vdp_.visit_address_latch(ar);
        } else if constexpr (Archive::loading()) {
            vdp_.derive_address_latch();
        }
        if (version >= 12) {
            ar(multicart_game_);
        } else if constexpr (Archive::loading()) {
            multicart_game_ = 0;
        }
        if (version >= 13) {
            ar(echo_latches_);
        } else if constexpr (Archive::loading()) {
            echo_latches_ = {};
        }
        if (version >= 14) {
            vdp_.visit_write_queue(ar);
        } else if constexpr (Archive::loading()) {
            vdp_.derive_write_queue();
        }
        if ((media & kMediaCatalyst) != 0) {
            port1_.catalyst().visit_state(ar);
        } else if constexpr (Archive::loading()) {
            port1_.catalyst().reset_link();
        }
        if ((media & kMediaSf004) != 0) {
            ar(sf004_);
        }
        if ((media & kMediaTeamPlayer) != 0) {
            std::uint8_t ports = team_player_ports();
            ar(ports);
            if constexpr (Archive::loading()) {
                put_team_players(ports);
            }
            port1_.visit_tap_state(ar);
            port2_.visit_tap_state(ar);
        } else if constexpr (Archive::loading()) {
            put_team_players(0);
        }
        if ((media & kMediaLargeSaveChip) != 0) {
            eeprom_.visit_large_state(ar);
        }
        if constexpr (Archive::loading()) {
            sanitize_loaded();
        }
    }
    // A loaded state can come from someone else - the netplay host sends the
    // joiner its whole machine, and state files are shared. Values the
    // hardware could never hold are brought back into range, so none of them
    // can become an address past the ROM or a loop that never ends.
    void sanitize_loaded() noexcept;

  private:
    // The ports a Team Player is in: bit 0 port 1, bit 1 port 2. And making
    // it so, when a state is loaded: it takes the place of a pad, and a pad
    // takes its place. Nothing else in a port is moved.
    [[nodiscard]] std::uint8_t team_player_ports() const noexcept;
    void put_team_players(std::uint8_t ports) noexcept;
    template <typename Archive>
    void visit_media_blocks(Archive& ar, std::uint8_t media) {
        if ((media & kMediaSvp) != 0) {
            svp_.visit_state(ar);
        }
        if ((media & kMedia32x) != 0) {
            ar(thirtytwox_quantum_);
            ar(thirtytwox_owed_);
            ar(thirtytwox_vblank_);
            ar(thirtytwox_last_line_);
            thirtytwox_->visit_state(ar);
        } else if constexpr (Archive::loading()) {
            // Saved before the adapter was switched on - a Sega CD 32X disc
            // still in its Mega Drive startup. Put the adapter back to that.
            if (thirtytwox_->adapter().enabled()) {
                thirtytwox_->reset();
            }
            thirtytwox_quantum_ = 0;
            thirtytwox_owed_ = 0;
            thirtytwox_vblank_ = false;
            thirtytwox_last_line_ = 0;
        }
        if ((media & kMediaCd) != 0) {
            segacd_->visit_state(ar);
        }
    }

  public:
    // Which kMedia blocks a state taken now would carry.
    [[nodiscard]] std::uint8_t state_media() const noexcept;
    // Everything a save state or a netplay session has to agree on beyond
    // the cartridge bytes: which disc, which Sega CD BIOS, and which 32X
    // firmware when a 32X cartridge is in. One number, for the netplay
    // handshake; the state header keeps the parts separate so a refusal can
    // say which one differs.
    [[nodiscard]] std::uint64_t media_id() const noexcept;

    // Serialise into / restore from a byte blob, with a header that identifies
    // the cartridge. Returns false and leaves the machine untouched-looking on
    // a mismatch or a truncated file.
    [[nodiscard]] std::vector<std::uint8_t> save_state_blob() const;
    [[nodiscard]] bool load_state_blob(const std::vector<std::uint8_t>& blob, std::string& error);

  private:
    // The last scanline a light gun was considered on, so the check runs once
    // per line instead of once per instruction.
    std::uint32_t light_gun_line_ = 0xFFFFFFFF;
    Cartridge cartridge_;
    mercury::core::M68kCpu m68k_;
    mercury::core::Z80Cpu z80_;
    Vdp vdp_;
    Ym2612 ym2612_;
    mercury::gamegear::Psg psg_;
    ControllerPort port1_;
    ControllerPort port2_;
    ControllerPort ext_;

    std::vector<std::uint8_t> work_ram_ = std::vector<std::uint8_t>(0x10000, 0);
    std::vector<std::uint8_t> z80_ram_ = std::vector<std::uint8_t>(0x2000, 0);
    std::vector<std::uint8_t> sram_ = std::vector<std::uint8_t>(0x10000, 0xFF);
    bool sram_enabled_ = false;
    // Set by every write that reaches SRAM or the EEPROM, so the host knows
    // there is something worth flushing without diffing 64KB each frame.
    bool battery_dirty_ = false;
    // The Sega mapper fitted to cartridges larger than the 4MB the 68000 can
    // see. It splits that window into eight 512KB slots; the low slot is fixed
    // and the other seven can each be pointed at any 512KB page of the ROM.
    // Super Street Fighter II is 5MB and unreachable without it.
    std::array<std::uint32_t, 8> rom_banks_{};
    // Set the first time a game writes into the ROM-space battery window.
    bool hidden_sram_active_ = false;
    // Battery RAM supplied by the quirk table for a cartridge whose header does
    // not declare what it actually carries.
    bool forced_sram_ = false;
    std::uint32_t forced_sram_start_ = 0;
    std::uint32_t forced_sram_end_ = 0;
    SerialEeprom eeprom_;
    // From the cartridge; not part of a state.
    SaveChipWiring save_chip_wiring_ = SaveChipWiring::unknown;
    // WATERMELON'S T-5740 BOARD (Pier Solar), found by the header's product
    // code. Its registers sit in the $A130xx block: $A13003/05/07 page any of
    // sixteen 512KB banks into $280000/$300000/$380000, $A13009 drives the SPI
    // EEPROM, and reads anywhere in the block return the EEPROM's output on
    // bit 0. It also answers byte reads of $018100-$0181FF from the start of
    // the ROM instead - see read8. The Sega mapper's $A130F1-FF registers do
    // not exist on it.
    bool t5740_board_ = false;
    SpiEeprom spi_eeprom_;
    void t5740_write(std::uint32_t address, std::uint16_t value) noexcept;
    // REALTEC'S BOARD (Whac-a-Critter, issue #30), found from the image: see
    // is_realtec_image. The last 8KB of the ROM is a boot program with its own
    // vectors, and from power-on or reset the board shows only that block,
    // repeated over the whole cartridge space. The boot program writes three
    // registers - $402000 the number of 128KB blocks to show, $404000 and
    // $400000 where they start - and the write to $400000 switches the board
    // over to them; it then restarts the 68000 through the vectors at $000000.
    // The boot program is also what leaves the $0031 at $FF2000 that the game
    // checks for before it will run.
    // UNLICENSED CARTRIDGES WITH A PROTECTION CHIP (issue #27): the fixed
    // values the chip answers at a few addresses, chosen at load from the
    // image (kProtectedCarts in genesis.cpp). Fixed values, so nothing to save.
    // Empty for every other cartridge.
    std::array<std::pair<std::uint32_t, std::uint16_t>, 6> protection_reads_{};
    std::size_t protection_count_ = 0;
    // THE OR BANK REGISTER on some of those boards (issues #55-#57): a byte
    // written anywhere in $700000-$7FFFFF; while it holds V, a cartridge read
    // at A comes from A | (V << 15). Set, used and cleared inside one routine
    // with interrupts masked, so it is not part of a state - see
    // kProtectedCarts. Zero, and never written, on every other board.
    bool or_bank_board_ = false;
    std::uint8_t or_bank_ = 0;
    // THE ECHO CHIP (issue #68, Squirrel King): four one-byte latches at
    // $400000-$40000F, one per four bytes - a write stores the byte, a read
    // anywhere in the same four gives it back. Saved (version 13): one of
    // the game's writes is read back three frames later.
    bool echo_chip_ = false;
    std::array<std::uint8_t, 4> echo_latches_{};
    // A multicart that changes game on the RESET button (issue #61): its games
    // as (offset, size), how many (0 for every other cartridge), and the one
    // it is on - which IS saved, since a state can be taken in any of them.
    std::array<std::pair<std::uint32_t, std::uint32_t>, 4> multicart_games_{};
    std::uint8_t multicart_count_ = 0;
    std::uint8_t multicart_game_ = 0;
    // A MULTICART WITH A MENU (issues #66, #67): the menu picks a game by
    // writing to $A130xx, and the address is the game's place in the ROM in
    // 64KB blocks - see kMenuMulticarts in genesis.cpp. Its bank lives in
    // block_base_/block_count_ below, which states already carry.
    bool menu_multicart_ = false;
    // THE SF-004 BOARD (issue #72, Star Odyssey): its own bank registers, in
    // the ROM's own addresses - see sf004_write. Saved, all four bytes.
    bool sf004_board_ = false;
    std::array<std::uint8_t, 4> sf004_{};
    enum : std::size_t { kSf004Ram, kSf004Mode, kSf004Base, kSf004Locked };
    void sf004_write(std::uint32_t address, std::uint8_t value) noexcept;
    [[nodiscard]] std::uint32_t sf004_map(std::uint32_t address) const noexcept;
    void menu_multicart_write(std::uint32_t address) noexcept;
    bool realtec_board_ = false;
    bool realtec_boot_ = false;
    // $400000, $402000 and $404000, as last written.
    std::array<std::uint8_t, 3> realtec_regs_{};
    // A WINDOW OF 64KB BLOCKS over the ROM, for the boards that show one:
    // the first block and how many before the window repeats (0 = the plain
    // map). Realtec's board sets both on its switch; a menu multicart's
    // register sets the first block and a count that covers the whole 4MB.
    std::uint32_t block_base_ = 0;
    std::uint32_t block_count_ = 0;
    void realtec_write(std::uint32_t address, std::uint8_t value) noexcept;
    // The DSP on the Virtua Racing cartridge. Inert unless the loaded ROM is an
    // SVP cart, and its address windows sit above every normal cartridge, so it
    // cannot affect any other game.
    Svp svp_;
    // The 32X, ALWAYS ATTACHED. It starts inert - see thirtytwox::Adapter -
    // so a Mega Drive cartridge that never reads $A15100 cannot tell it is
    // here, and the only cost on the ordinary path is one range check per
    // bus access in a gap no Mega Drive hardware uses.
    //
    // ON THE HEAP, and that is not a style choice. The 32X carries 256KB of
    // SDRAM, two 128KB frame buffer banks and a boot ROM page - about 410KB.
    // Genesis is built as a plain local in the probe and in most of the test
    // tools, and a 1MB default stack cannot hold that: every one of them died
    // with STACK_OVERFLOW the moment the adapter became a member, which is how
    // a 693-ROM sweep came back PROBE_FAIL on every single row. A unique_ptr
    // keeps the object at a fixed address for the lifetime of the machine, so
    // the bus lambdas that capture it stay valid.
    std::unique_ptr<mercury::thirtytwox::ThirtyTwoX> thirtytwox_;
    // The Sega CD. On the heap for the same two reasons as the 32X - it is
    // about a megabyte, and its sub CPU's bus lambdas capture its address -
    // and inert unless cd_mode_ is set, which only load_cd does. Every bus
    // access pays one boolean test for it.
    std::unique_ptr<mercury::segacd::SegaCd> segacd_;
    // "FF9416:0009": A WORD, OR THE BYTE AT $FF9416? The Action Replay writes
    // the word, and that is what most published codes mean. But many were
    // published by people whose emulator writes a byte when the value fits in
    // one, and as a word those put 00 where the game keeps its nine lives.
    // Nothing in the code tells the two apart; the game does. Over 90 such
    // codes in 25 games, the ones meant as a word are for addresses the game
    // reads as a word, and the ones meant as a byte are for addresses it
    // never does. So its reads are counted, and until they show something the
    // code is the word it is written as.
    struct CheatWatch {
        std::uint16_t address = 0;  // in work RAM, even
        std::uint32_t words = 0;    // reads of the word
        std::uint32_t firsts = 0;   // reads of the byte at the address
        std::uint32_t seconds = 0;  // reads of the byte after it
        // Settled as a byte, until the game reads a word there after all.
        bool byte = false;
        // What the game itself had in the two bytes, while the code was still
        // writing both. Nothing but zero in the first and a number in the
        // second is a number of two bytes read one at a time (Skitchin's
        // clock): that is what the word is for.
        bool first_used = false;
        bool second_used = false;
        bool wrote_word = false;
        // The byte after, as the game last had it, for when it turns out the
        // code should never have touched it.
        std::uint8_t after = 0;
        void settle() noexcept;
    };
    std::vector<CheatWatch> cheat_watches_{};
    bool cheat_learning_ = true;
    void note_cheat_read(std::uint32_t address, bool word) noexcept;
    [[nodiscard]] CheatWatch* cheat_watch(std::uint32_t address) noexcept;
    bool cd_mode_ = false;
    // Mode 1 - see attach_cd. Not in save states: a state is only accepted by
    // a machine with the same disc in (state_media/kMediaCd and the disc id).
    bool cd_attached_ = false;
    // See set_cd_32x. Not in save states, like domestic_: they follow from the
    // BIOS files and a setting, and a state is restored onto the same ones.
    bool cd_32x_wanted_ = true;
    bool thirtytwox_plugged_ = true;
    bool cd_looked_for_32x_ = false;
    // 68000 cycles since the machine was made, added at the end of every
    // instruction. Only DIFFERENCES are used (the controller ports' TH release
    // window - see ControllerPort::kThReleaseLatency), so it is not reset or
    // saved: it only has to keep going up.
    std::uint64_t io_clock_ = 0;
    bool wants_catalyst_ = false;
    int team_player_port_ = 0;
    std::uint64_t z80_reset_asserts_ = 0;
    std::uint32_t z80_reset_last_frame_ = 0;
    void note_z80_reset_asserted() noexcept;
    // 68000 cycles run since the SH-2s last caught up, and the SH-2 cycles
    // still owed to them after the last slice overshot or fell short.
    std::uint32_t thirtytwox_quantum_ = 0;
    M68kTraceSink m68k_trace_{};
    std::int64_t thirtytwox_owed_ = 0;
    bool thirtytwox_vblank_ = false;
    std::uint32_t thirtytwox_last_line_ = 0;
    std::uint64_t vdp_data_reads_ = 0;
    std::uint64_t vdp_status_reads_ = 0;
    std::uint64_t vdp_hv_reads_ = 0;
    std::array<std::pair<std::uint32_t, std::uint64_t>, 12> hv_reader_pcs_{};
    std::uint32_t watch_write_pc_ = 0;
    std::array<std::pair<std::uint32_t, std::uint64_t>, 12> watch_writer_pcs_{};
    std::vector<std::uint32_t> watch_stack_{};
    std::uint32_t watch_stack_line_ = 0;
    std::array<std::uint64_t, 320> watch_lines_{};
    std::array<std::pair<std::uint32_t, std::uint64_t>, 12> ctrl_writer_pcs_{};
    std::uint64_t watch_write_count_ = 0;
    std::uint32_t needle_cmd_pc_ = 0;
    std::uint64_t needle_cmd_count_ = 0;
    // Carried remainder for the DSP's clock, which runs at 23MHz against the
    // 68000's 7.67MHz - very close to three to one.
    std::int64_t svp_cycle_debt_ = 0;

    // Bus arbitration. The 68000 asks for the Z80's bus and must see the
    // request granted before its accesses to A00000-A0FFFF mean anything.
    bool z80_bus_requested_ = false;
    std::uint64_t z80_ram_writes_dropped_ = 0;
    bool z80_reset_asserted_ = true;
    std::uint32_t z80_bank_ = 0;
    // Bank register is loaded one bit at a time, LSB first, over nine writes.
    std::uint32_t z80_bank_bits_ = 0;

    bool pal_ = false;
    // A Japanese-type console: bit 7 of the version register clear. Only a
    // Sega CD sets it, from its BIOS (load_cd) - Japanese and Southeast Asian
    // BIOSes refuse to start on anything else. Not in save states: it follows
    // from the BIOS that was loaded, which a state is always restored onto.
    bool domestic_ = false;
    // The region override (set_region_override) and what the cartridge's
    // header picked, so the override can be taken off again.
    char region_override_ = 0;
    bool cartridge_pal_ = false;
    // The Z80 runs at 7/15 of the 68000's rate; the remainder is carried so the
    // ratio stays exact over a frame instead of drifting.
    std::int64_t z80_cycle_debt_ = 0;
    // Same carried remainder for the PSG's clock division.
    std::int64_t psg_cycle_debt_ = 0;
    // The VDP's vertical interrupt reaches the Z80 as well as the 68000, held
    // for about one scanline. Sound drivers tick their sequencer off it, so
    // without this the music never advances even though the driver is running.
    bool z80_in_vblank_ = false;
    std::int32_t z80_interrupt_cycles_ = 0;

public:
    // Diagnostics. A silent game is usually a stalled Z80, and these say so
    // directly instead of leaving it to be inferred.
    [[nodiscard]] std::uint64_t z80_unimplemented_count() const noexcept { return z80_unimplemented_count_; }
    [[nodiscard]] std::uint16_t z80_last_bad_pc() const noexcept { return z80_last_bad_pc_; }
    [[nodiscard]] std::uint64_t z80_instructions() const noexcept { return z80_instructions_; }
    [[nodiscard]] std::uint64_t z80_interrupts() const noexcept { return z80_interrupts_; }
    [[nodiscard]] std::uint64_t m68k_hint_count() const noexcept { return m68k_hint_count_; }
    [[nodiscard]] std::uint64_t m68k_vint_count() const noexcept { return m68k_vint_count_; }
    // Level 2, the light gun's external interrupt. Should sit at roughly one
    // per frame; far more than that means it is being raised and not retired.
    [[nodiscard]] std::uint64_t m68k_ext_count() const noexcept { return m68k_ext_count_; }
    [[nodiscard]] bool battery_window_written() const noexcept { return hidden_sram_active_; }
    // Writes into cartridge space that nothing claimed, so they went nowhere.
    // A game whose saved data does not survive a reset is usually writing to a
    // battery window this emulator has not mapped, and those writes are
    // invisible unless they are counted where they are dropped.
    [[nodiscard]] const std::map<std::uint32_t, std::uint64_t>& dropped_rom_writes() const noexcept {
        return dropped_rom_writes_;
    }
    [[nodiscard]] bool z80_running() const noexcept { return !z80_reset_asserted_ && !z80_bus_requested_; }
    // Unimplemented 68000 opcodes, with a tally per opcode. Across a whole
    // library this is the list of what still needs writing, ordered by how much
    // it matters - far more useful than a single count.
    [[nodiscard]] std::uint64_t m68k_unimplemented_count() const noexcept { return m68k_unimplemented_count_; }
    [[nodiscard]] const std::map<std::uint16_t, std::uint64_t>& m68k_unimplemented_opcodes() const noexcept {
        return m68k_unimplemented_opcodes_;
    }

    // Read tally. When a game wedges in a polling loop the question is always
    // "waiting for WHAT" - and the addresses it reads answer that directly,
    // where staring at the PC only says where it is stuck.
    void set_trace_reads(bool on) noexcept { trace_reads_ = on; }
    // A serial save chip was driven on a cartridge kSaveChipCarts doesn't list,
    // so it is taken for the usual chip on the usual pins.
    [[nodiscard]] bool unknown_save_chip_used() const noexcept {
        return save_chip_wiring_ == SaveChipWiring::unknown && eeprom_.ever_used();
    }
    [[nodiscard]] const std::map<std::uint32_t, std::uint64_t>& read_tally() const noexcept {
        return read_tally_;
    }
    [[nodiscard]] const std::map<std::uint32_t, std::uint64_t>& pc_tally() const noexcept {
        return pc_tally_;
    }

private:
    bool trace_reads_ = false;
    std::map<std::uint32_t, std::uint64_t> read_tally_{};
    // With the tally on, MERCURY_READ_LOG=<lo>-<hi> (hex) also prints each
    // tallied read in that range with the instruction's PC, frame and line
    // (first 300) - which code reads a protection chip at an address it built.
    void log_traced_read(std::uint32_t address) const noexcept;
    std::map<std::uint32_t, std::uint64_t> dropped_rom_writes_{};
    std::map<std::uint32_t, std::uint64_t> pc_tally_{};
    std::uint64_t m68k_unimplemented_count_ = 0;
    std::map<std::uint16_t, std::uint64_t> m68k_unimplemented_opcodes_{};
    std::uint64_t z80_unimplemented_count_ = 0;
    std::uint16_t z80_last_bad_pc_ = 0;
    std::uint64_t z80_instructions_ = 0;
    std::uint64_t z80_interrupts_ = 0;
    std::uint64_t m68k_hint_count_ = 0;
    std::uint64_t m68k_vint_count_ = 0;
    std::uint64_t m68k_ext_count_ = 0;
};

}  // namespace mercury::genesis







