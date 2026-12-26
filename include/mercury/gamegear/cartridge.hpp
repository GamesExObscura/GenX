#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

#include "mercury/core/rom_image.hpp"
#include "mercury/gamegear/mapper_state.hpp"
#include "mercury/gamegear/serial_eeprom.hpp"

namespace mercury::gamegear {

class Cartridge {
public:
    static constexpr std::size_t kBankSize = 16 * 1024;
    static constexpr std::size_t kCodemastersRamSize = 8 * 1024;
    // Sega mapper supports up to 32 KB of battery-backed cartridge RAM,
    // exposed as two 16 KB banks at 8000-BFFF.
    static constexpr std::size_t kCartRamSize = 32 * 1024;

    // Only two mappers were ever official. Sega's uses the registers at
    // FFFC-FFFF; Codemasters' own cartridges instead latch banks from writes
    // to 0000/4000/8000 and have no fixed first kilobyte.
    //
    // KOREAN CARTRIDGES (issue #49) used their own, found by the cartridge's
    // CRC32 (the list and register behaviour Genesis Plus GX uses; SMS Power
    // documents the same registers). NONE OF THESE HAS BEEN RUN ON A REAL
    // DUMP HERE YET - they are built from that documentation.
    // The three 16KB ones ride the Sega registers (mapper_), only fed from
    // other addresses:
    //   korean_a000  $A000 picks the 16KB bank at $8000; $FFFC-$FFFF do
    //                nothing (Dodgeball King, Jang Pung II/3, Sangokushi 3).
    //   korean_16k   $4000 and $8000 pick the 16KB banks there, and the Sega
    //                registers work as well (the SMS-GG Jang Pung II, Street
    //                Battle / Street Hero prototypes).
    //   msx_16k      any write to $8000-$BFFF picks the bank there (Wonder
    //                Kid prototype).
    // The four 8KB ones use six 8KB windows over $0000-$BFFF instead (see
    // korean_pages_):
    //   janggun      $4000/$6000/$8000/$A000 pick 8KB banks, $FFFE/$FFFF a
    //                16KB pair; bit 7 of the $4000 / $8000 bank reads that
    //                whole 16KB half bit-reversed (Janggun-ui Adeul).
    //   msx          $0000-$0003 pick 8KB banks for $8000/$A000/$4000/$6000
    //                (Korean ports of MSX games: Penguin Adventure, F-1 Spirit,
    //                Knightmare II, Nemesis 2...).
    //   msx_nemesis  the same, with 8KB page 15 fixed at $0000 (Nemesis).
    //   multi_4x8k   one write to $2000 picks all four 8KB banks, each with
    //                its own XOR (128 Hap, Game Mo-eumjip 188 Hap).
    //
    // four_pak (issue #63) is the Australian 4 PAK All Action multicart
    // (HES/Open Corp). It keeps the windows in korean_pages_ as 16KB pairs:
    //   $3FFE picks the bank at $0000 - the WHOLE slot, no fixed first
    //   kilobyte (a game starts with JP $0000 into its own bank); $7FFF the
    //   bank at $4000; $BFFF the bank at $8000, added to bits 4-5 of the
    //   $3FFE bank. $FFFC-$FFFF do nothing. Measured from the ROM: the menu
    //   writes all three and jumps to $0000, and Twin Mouse (at bank $18)
    //   adds 8 to each $BFFF value itself while the games at $10/$20 add 0.
    enum class MapperKind {
        sega,
        codemasters,
        korean_a000,
        korean_16k,
        msx_16k,
        janggun,
        msx,
        msx_nemesis,
        multi_4x8k,
        four_pak,
        hicom,
    };
    // The kinds that read through korean_pages_ rather than mapper_.
    [[nodiscard]] static bool uses_8k_windows(MapperKind kind) noexcept {
        return kind == MapperKind::janggun || kind == MapperKind::msx || kind == MapperKind::msx_nemesis ||
               kind == MapperKind::multi_4x8k || kind == MapperKind::four_pak || kind == MapperKind::hicom;
    }

    bool load(mercury::core::RomImage image);
    void reset();

    [[nodiscard]] bool loaded() const noexcept;
    // The cartridge's bytes as loaded, for anything that has to identify the
    // game itself rather than its file name - netplay's fingerprint, so that
    // two people cannot start different cartridges and only find out when the
    // games drift apart.
    [[nodiscard]] const std::vector<std::uint8_t>& rom() const noexcept { return rom_.bytes; }
    [[nodiscard]] std::size_t rom_size_bytes() const noexcept;
    [[nodiscard]] std::size_t rom_bank_count() const noexcept;
    [[nodiscard]] const MapperState& mapper() const noexcept;
    [[nodiscard]] MapperKind mapper_kind() const noexcept { return kind_; }

    // The Codemasters header's checksum word at 0x7FE6, or zero on a cartridge
    // that has no such header. It is a checksum of the ROM contents, so it is
    // the same in every dump of a given release and different between
    // releases - which makes it a usable identity for the handful of
    // per-cartridge behaviours that need to know WHICH game is in the slot.
    [[nodiscard]] std::uint16_t codemasters_checksum() const noexcept {
        return codemasters_checksum_;
    }

    [[nodiscard]] std::uint8_t read(std::uint16_t address) const noexcept;
    void write(std::uint16_t address, std::uint8_t value) noexcept;
    [[nodiscard]] std::array<std::uint8_t, 4> mapper_registers() const noexcept;
    [[nodiscard]] std::array<std::size_t, 3> visible_banks() const noexcept;
    [[nodiscard]] std::string describe() const;

private:
    [[nodiscard]] std::uint8_t read_rom(std::uint16_t bank, std::uint16_t offset) const noexcept;
    [[nodiscard]] static MapperKind detect_mapper(const mercury::core::RomImage& image) noexcept;
    [[nodiscard]] static bool detect_serial_eeprom(const mercury::core::RomImage& image) noexcept;

  public:
    // Cartridge RAM is battery-backed on the carts that have it, so it survives
    // a power cycle on hardware and has to reach a file here. cart_ram_ is
    // already deliberately not cleared on reset for the same reason.
    [[nodiscard]] bool battery_dirty() const noexcept { return battery_dirty_; }
    void clear_battery_dirty() noexcept { battery_dirty_ = false; }
    [[nodiscard]] const std::array<std::uint8_t, kCartRamSize>& battery_bytes() const noexcept {
        return cart_ram_;
    }
    void restore_battery(const std::uint8_t* data, std::size_t size) noexcept {
        std::memcpy(cart_ram_.data(), data, size < kCartRamSize ? size : kCartRamSize);
        battery_dirty_ = false;
    }

    // rom_ and kind_ come from the file that was loaded, not from a state; the
    // banking registers and the cartridge's own RAM are what change as it runs.
    template <typename Archive>
    void visit_state(Archive& ar) {
        mapper_.visit_state(ar);
        ar(codemasters_banks_);
        ar(codemasters_ram_enabled_);
        ar(codemasters_ram_);
        ar(cart_ram_);
    }
    // The serial EEPROM's own logic, added in Game Gear state version 4 and
    // kept apart so it can go at the very end of the state, where version 3
    // files simply stop. Its stored words are already in cart_ram_ above.
    template <typename Archive>
    void visit_eeprom_state(Archive& ar) {
        eeprom_.visit_state(ar);
        ar(eeprom_selected_);
    }
    // A version 3 state has no EEPROM logic in it: start that from idle.
    void reset_eeprom_logic() noexcept {
        eeprom_.reset();
        eeprom_selected_ = false;
    }
    [[nodiscard]] bool uses_serial_eeprom() const noexcept { return uses_serial_eeprom_; }
    [[nodiscard]] const SerialEeprom& serial_eeprom() const noexcept { return eeprom_; }

    // The 8KB Korean mappers' windows, added in Game Gear state version 8.
    template <typename Archive>
    void visit_korean_state(Archive& ar) {
        ar(korean_pages_);
    }
    // An older state has none: start them from power-on.
    void reset_korean_windows() noexcept;
    // Which Korean mapper a CRC32 names, or sega when it names none.
    [[nodiscard]] static MapperKind korean_mapper_for_crc(std::uint32_t crc) noexcept;
    // Use this mapper whatever the cartridge is, then reset. For the tests,
    // and behind MERCURY_SMS_MAPPER for trying a mapper on a dump whose CRC
    // is not in the list.
    void force_mapper(MapperKind kind) noexcept {
        kind_ = kind;
        reset();
    }
    [[nodiscard]] static const char* mapper_name(MapperKind kind) noexcept;
    // MERCURY_SMS_MAPPER's value (the names mapper_name gives), or false.
    [[nodiscard]] static bool mapper_from_name(const char* name, MapperKind& kind) noexcept;

    // A MASTER SYSTEM'S OWN ROM loaded as if it were a cartridge (issues #85,
    // #86, #87). It is the console's built-in program with a game in it, and
    // the first thing it does is switch itself off and look in the slots. With
    // nothing modelling that it found itself in the cartridge slot: the check
    // failed ("SOFTWARE ERROR") or passed and started it again for ever. So
    // while port $3E bit 3 is set, this ROM is off the bus and every slot is
    // empty. A cartridge, whatever it writes to $3E, is never affected.
    [[nodiscard]] static bool is_console_rom(std::uint32_t crc) noexcept;
    [[nodiscard]] bool has_console_rom() const noexcept { return console_rom_; }
    [[nodiscard]] bool console_rom_off() const noexcept { return console_rom_off_; }
    void write_memory_control(std::uint8_t value) noexcept {
        console_rom_off_ = console_rom_ && (value & 0x08) != 0;
    }
    // Only a console ROM's states carry this, so every cartridge's state keeps
    // its shape.
    template <typename Archive>
    void visit_console_rom_state(Archive& ar) {
        ar(console_rom_off_);
    }
    // For the tests: treat the loaded ROM as a console's own.
    void force_console_rom() noexcept {
        console_rom_ = true;
        reset();
    }

    // X-TERMINATOR (issue #62): a Game Gear cheat device. The game cartridge
    // plugs into the top of it and it plugs into the console. Loading its own
    // 8KB program (found by CRC) puts it in front of an empty slot;
    // insert_game puts a game in that slot.
    //   - While it is ACTIVE, the whole cartridge space reads its program
    //     (mirrored), except $2000-$3FFF, which is its own 8KB of RAM, and
    //     $0007, whose bit 0 is its RESET button (0 = held). Cartridge writes
    //     go to that RAM or nowhere. It starts active.
    //   - Every read of $0038 - the IRQ vector, so every interrupt - decides
    //     again: with its switch on NORMAL the game takes over (or the device,
    //     while RESET is held); on ACTION it swaps, so the device's handler
    //     (a NOP at $0038, then its own code) runs on each interrupt, pokes
    //     its six codes into RAM and jumps to $0038 again, which hands over to
    //     the game's own handler. Its menu starts the game the same way: a
    //     read of $0038, then JP $0000.
    //   - The $FFFC-$FFFF registers always reach the game's mapper.
    // From MAME's sega8 X-Terminator device and this program's own code.
    [[nodiscard]] static bool is_xterminator(const std::vector<std::uint8_t>& bytes) noexcept;
    // Put this program in as the X-Terminator, in front of an empty slot,
    // switch on NORMAL - what load() does with a known X-Terminator dump (and
    // the tests with a made-up one). An empty program is refused.
    bool attach_xterminator(std::vector<std::uint8_t> program);
    [[nodiscard]] bool has_xterminator() const noexcept { return !xterm_rom_.empty(); }
    [[nodiscard]] bool has_game() const noexcept { return !rom_.empty(); }
    // The game in the X-Terminator's slot (an empty image takes it out), as
    // if just powered on.
    void insert_game(mercury::core::RomImage game);
    // The NORMAL / ACTION switch on its side, and its RESET button.
    void set_xterminator_action(bool action) noexcept { xterm_action_ = action; }
    [[nodiscard]] bool xterminator_action() const noexcept { return xterm_action_; }
    void set_xterminator_reset(bool held) noexcept { xterm_reset_held_ = held; }
    [[nodiscard]] bool xterminator_active() const noexcept { return xterm_active_; }
    // Its RAM ($2000-$3FFF), for probes and tests.
    [[nodiscard]] const std::array<std::uint8_t, 0x2000>& xterminator_ram() const noexcept { return xterm_ram_; }
    // Which side answers and the device's RAM. Only the X-Terminator's states
    // carry these, so every other cartridge's state keeps its shape.
    template <typename Archive>
    void visit_xterminator_state(Archive& ar) {
        ar(xterm_active_);
        ar(xterm_ram_);
    }

  private:
    // The game's bytes become this cartridge: mapper, EEPROM, RAM.
    void adopt_game(mercury::core::RomImage image);
    [[nodiscard]] std::uint8_t read_xterminator(std::uint16_t address) const noexcept;
    [[nodiscard]] std::uint8_t read_8k_window(std::uint16_t address) const noexcept;
    // True when the write was a Korean mapper's alone; false sends it on to
    // the Sega handling (korean_16k keeps the Sega registers too).
    [[nodiscard]] bool write_korean(std::uint16_t address, std::uint8_t value) noexcept;
    mercury::core::RomImage rom_;
    MapperState mapper_;
    MapperKind kind_ = MapperKind::sega;
    // Codemasters latches: slots 0/1/2 power up as banks 0/1/0.
    std::array<std::uint8_t, 3> codemasters_banks_{0x00, 0x01, 0x00};
    bool codemasters_ram_enabled_ = false;
    std::array<std::uint8_t, kCodemastersRamSize> codemasters_ram_{};
    std::array<std::uint8_t, kCartRamSize> cart_ram_{};
    bool battery_dirty_ = false;
    // A handful of baseball carts fit a 93C46 serial EEPROM instead of
    // battery SRAM (see serial_eeprom.hpp). On those, $FFFC is the chip's
    // control register rather than the Sega mapper's, so they never page
    // cartridge RAM in. The chip's 128 bytes live at the start of cart_ram_.
    bool uses_serial_eeprom_ = false;
    SerialEeprom eeprom_;
    // $FFFC bit 3: the chip answers at $8000.
    bool eeprom_selected_ = false;
    std::uint16_t codemasters_checksum_ = 0;
    // The Master System's own ROM, and whether port $3E has it switched off.
    bool console_rom_ = false;
    bool console_rom_off_ = false;
    // 8KB Korean mappers: the value last written for each window $0000,
    // $2000, $4000, $6000, $8000, $A000. The ROM page is that value modulo
    // the ROM's 8KB page count, worked out on every read, so any value is
    // safe; Janggun keeps bit 7 in it as its bit-reversal switch. four_pak
    // stores each 16KB bank as its two 8KB pages (2n, 2n+1).
    std::array<std::uint16_t, 6> korean_pages_{0, 1, 0, 0, 0, 0};
    // The X-Terminator: its program (empty when there is none), its RAM,
    // which side answers (mutable: a READ of $0038 flips it, and reads are
    // const), its switch and its RESET button.
    std::vector<std::uint8_t> xterm_rom_;
    std::array<std::uint8_t, 0x2000> xterm_ram_{};
    mutable bool xterm_active_ = true;
    bool xterm_action_ = false;
    bool xterm_reset_held_ = false;
};

}  // namespace mercury::gamegear
