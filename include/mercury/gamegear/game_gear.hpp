#pragma once

#include <filesystem>
#include <string>

#include "mercury/core/module_status.hpp"
#include "mercury/core/rom_image.hpp"
#include "mercury/core/z80_cpu.hpp"
#include "mercury/gamegear/bus.hpp"
#include "mercury/gamegear/cartridge.hpp"
#include "mercury/gamegear/input_state.hpp"
#include "mercury/gamegear/memory_map.hpp"
#include "mercury/gamegear/psg.hpp"
#include "mercury/gamegear/system_control.hpp"
#include "mercury/gamegear/vdp.hpp"

namespace mercury::gamegear {

class GameGear {
public:
    GameGear();

    [[nodiscard]] mercury::core::RomLoadResult load_rom(const std::filesystem::path& path);
    // With an X-Terminator loaded (issue #62), the game cartridge plugged into
    // it - an empty path takes the game out - and the console powered on
    // again. Refused when the loaded cartridge is not an X-Terminator.
    [[nodiscard]] mercury::core::RomLoadResult insert_game(const std::filesystem::path& path);
    void reset() noexcept;
    [[nodiscard]] mercury::core::Z80StepResult step() noexcept;

    [[nodiscard]] const GameGearBus& bus() const noexcept;
    // Game Genie codes, watched on the bus - see GameGearBus::attach_cheats.
    // The list belongs to the host, which is where codes are typed and kept.
    void attach_cheats(const mercury::core::CheatMap* cheats) noexcept {
        bus_.attach_cheats(cheats);
    }
    [[nodiscard]] const Cartridge& cartridge() const noexcept;
    // Non-const access, for the host to hand a battery file back to the cart.
    [[nodiscard]] Cartridge& mutable_cartridge() noexcept { return cartridge_; }
    [[nodiscard]] mercury::core::Z80Cpu& cpu() noexcept;
    [[nodiscard]] const mercury::core::Z80Cpu& cpu() const noexcept;
    [[nodiscard]] InputState& input_state() noexcept;
    [[nodiscard]] const InputState& input_state() const noexcept;
    [[nodiscard]] const MemoryMap& memory_map() const noexcept;
    [[nodiscard]] Psg& psg() noexcept;
    [[nodiscard]] const Psg& psg() const noexcept;
    [[nodiscard]] const SystemControl& system_control() const noexcept;
    // Non-const access, for the host to plug a Gear-to-Gear cable in.
    [[nodiscard]] SystemControl& mutable_system_control() noexcept { return system_control_; }
    [[nodiscard]] const Vdp& vdp() const noexcept;
    // For probes' A/B switches only.
    [[nodiscard]] Vdp& mutable_vdp() noexcept { return vdp_; }

    // Whether this cartridge needs the link port's transmit holding register.
    // See the definition: exactly one game does, and exactly one game breaks
    // if it is on for everybody.
    [[nodiscard]] static bool wants_tx_holding_register(
        const std::vector<std::uint8_t>& rom) noexcept;
    [[nodiscard]] mercury::core::Z80BusCallbacks make_z80_callbacks() noexcept;

    [[nodiscard]] mercury::core::ModuleStatuses module_statuses() const;
    [[nodiscard]] std::string describe() const;

private:
    void initialize_runtime() noexcept;
    void synchronize_interrupts() noexcept;

  public:
    // 2: the PSG moved from phase accumulators to hardware counters, changing the
    // shape of its channel structs.
    // 3: the Gear-to-Gear serial port became real hardware, so system control now
    // carries a transmit/receive state machine.
    // 4: the baseball cartridges' serial EEPROM, appended at the very end so a
    // version 3 file is laid out exactly as before and still loads.
    // 5: the VDP's sprite latch (the sprite settings it took for the next
    // line), appended after the EEPROM for the same reason.
    // 6: the Master System controller port's I/O control register, paddle
    // flip-flop and the VDP's H counter latch (Light Phaser), appended again.
    // 7: Master System mode's horizontal scroll for the next line (a late R8
    // write waits a line), and a sprite collision drawn but not yet flagged
    // (only with MERCURY_SMS_COL_AT_PIXEL=1).
    // 8: the Korean 8KB mappers' windows (issue #49) and the Sports Pad's
    // nibble sequencer (issue #43).
    static constexpr std::uint32_t kStateVersion = 8;

    template <typename Archive>
    void visit_state(Archive& ar, std::uint32_t version = kStateVersion) {
        cpu_.visit_state(ar);
        vdp_.visit_state(ar);
        psg_.visit_state(ar);
        bus_.visit_state(ar);
        cartridge_.visit_state(ar);
        system_control_.visit_state(ar);
        ar(pause_button_was_pressed_);
        if (version >= 4) {
            cartridge_.visit_eeprom_state(ar);
        } else if constexpr (Archive::loading()) {
            cartridge_.reset_eeprom_logic();
        }
        if (version >= 5) {
            vdp_.visit_sprite_latch_state(ar);
        } else if constexpr (Archive::loading()) {
            vdp_.derive_sprite_latch();
        }
        if (version >= 6) {
            system_control_.visit_peripheral_state(ar);
            vdp_.visit_h_latch_state(ar);
        } else if constexpr (Archive::loading()) {
            system_control_.reset_peripheral_state();
            vdp_.clear_h_latch();
        }
        if (version >= 7) {
            vdp_.visit_collision_state(ar);
            if constexpr (Archive::loading()) {
                vdp_.sanitize_loaded();
            }
        } else if constexpr (Archive::loading()) {
            vdp_.clear_pending_collision();
        }
        if (version >= 8) {
            cartridge_.visit_korean_state(ar);
            system_control_.visit_sports_pad_state(ar);
        } else if constexpr (Archive::loading()) {
            cartridge_.reset_korean_windows();
            system_control_.reset_sports_pad_state();
        }
        // The X-Terminator (issue #62), last and only when there is one, so
        // every other cartridge's state is exactly the shape it was and no
        // version change is needed. Whether there is one comes from the file
        // that was loaded, never from the state.
        if (cartridge_.has_xterminator()) {
            cartridge_.visit_xterminator_state(ar);
        }
        // Likewise the Master System's own ROM (issues #85-#87).
        if (cartridge_.has_console_rom()) {
            cartridge_.visit_console_rom_state(ar);
        }
    }

    // The device this cartridge was made for (a Master System Light Phaser or
    // paddle game), found from its CRC when it was loaded. The host plugs it
    // in unless the player has chosen otherwise.
    [[nodiscard]] SmsCartridgeDevice cartridge_device() const noexcept { return cartridge_device_; }

    // An Action Replay RAM code (issue #48): a byte into work RAM, every frame.
    // Folded onto $C000-$DFFF so a code can never reach the mapper registers
    // at the top of the mirror.
    void poke_ram(std::uint16_t address, std::uint8_t value) noexcept {
        bus_.write_work_ram(address, value);
    }
    [[nodiscard]] std::uint8_t peek_ram(std::uint16_t address) const noexcept {
        return bus_.read_work_ram(address);
    }

    // Which console a Master System cartridge runs on (issue #35): 0 = by the
    // cartridge (50Hz only for the Europe-only list), 'E' a European 50Hz
    // console, 'U' or 'J' a 60Hz one. A Game Gear is always 60Hz. Applied at
    // the next load, or now with apply_region() followed by reset().
    void set_region_override(char region) noexcept { region_override_ = region; }
    // A Japanese console answers port $00 bit 6 with 0 (issue #42): when the
    // player picks Japan, and on Automatic for the cartridges that refuse an
    // export console. USA and Europe, and Automatic for everything else, are
    // the export console GenX always was.
    [[nodiscard]] bool japanese_console() const noexcept {
        if (region_override_ == 'J') {
            return true;
        }
        if (region_override_ == 'U' || region_override_ == 'E') {
            return false;
        }
        return cartridge_device_.needs_japanese_console;
    }
    void apply_region() noexcept {
        const bool sms = vdp_.display_mode() == Vdp::DisplayMode::master_system;
        const bool pal = region_override_ == 'E'   ? true
                         : region_override_ == 0   ? cartridge_device_.needs_pal
                                                   : false;
        vdp_.set_pal(sms && pal);
        system_control_.set_overseas(!japanese_console());
    }

    // Same contract as the Mega Drive side: a header identifies the cartridge
    // so a state can be refused rather than loaded into the wrong game.
    [[nodiscard]] std::vector<std::uint8_t> save_state_blob() const;
    [[nodiscard]] bool load_state_blob(const std::vector<std::uint8_t>& blob, std::string& error);

  private:
    SmsCartridgeDevice cartridge_device_{};
    char region_override_ = 0;
    GameGearBus bus_;
    Cartridge cartridge_;
    mercury::core::Z80Cpu cpu_;
    MemoryMap memory_map_;
    Psg psg_;
    SystemControl system_control_;
    Vdp vdp_;
    // Previous state of the SMS pause line, so the NMI fires on the press
    // rather than continuously while the button is held.
    bool pause_button_was_pressed_ = false;
};

}  // namespace mercury::gamegear
