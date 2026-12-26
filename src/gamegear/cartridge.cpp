#include "mercury/gamegear/cartridge.hpp"

#include <cstdlib>
#include <cstring>
#include <iterator>
#include <sstream>
#include <utility>

#include "mercury/gamegear/sms_peripherals.hpp"

namespace mercury::gamegear {

namespace {

constexpr std::size_t kWindowSize = 8 * 1024;

struct KoreanCartridge {
    std::uint32_t crc;
    Cartridge::MapperKind kind;
};

// Genesis Plus GX's table for these mappers (issue #49), by CRC32 of the
// dump without any copier header.
constexpr KoreanCartridge kKoreanCartridges[] = {
    {0x89B79E77, Cartridge::MapperKind::korean_a000},  // Dodgeball King
    {0x929222C4, Cartridge::MapperKind::korean_a000},  // Jang Pung II
    {0x18FB98A3, Cartridge::MapperKind::korean_a000},  // Jang Pung 3
    {0x97D03541, Cartridge::MapperKind::korean_a000},  // Sangokushi 3
    {0x76C5BDFB, Cartridge::MapperKind::korean_16k},   // Jang Pung II [SMS-GG]
    {0x01A2D595, Cartridge::MapperKind::korean_16k},   // Street Battle (prototype)
    {0x9FA727A0, Cartridge::MapperKind::korean_16k},   // Street Hero (prototype 0)
    {0xFB481971, Cartridge::MapperKind::korean_16k},   // Street Hero (prototype 1)
    {0x5E7B18C8, Cartridge::MapperKind::msx_16k},      // Wonder Kid (prototype)
    {0x192949D5, Cartridge::MapperKind::janggun},      // Janggun-ui Adeul
    {0x445525E2, Cartridge::MapperKind::msx},          // Penguin Adventure
    {0x83F0EEDE, Cartridge::MapperKind::msx},          // Street Master
    {0xA05258F5, Cartridge::MapperKind::msx},          // Wonsiin
    {0x06965ED9, Cartridge::MapperKind::msx},          // F-1 Spirit
    {0x77EFE84A, Cartridge::MapperKind::msx},          // Cyborg Z
    {0xF89AF3CC, Cartridge::MapperKind::msx},          // Knightmare II
    {0x9195C34C, Cartridge::MapperKind::msx},          // Super Boy 3
    {0x0A77FA5E, Cartridge::MapperKind::msx},          // Nemesis 2
    {0xE316C06D, Cartridge::MapperKind::msx_nemesis},  // Nemesis
    {0xBA5EC0E3, Cartridge::MapperKind::multi_4x8k},   // 128 Hap
    {0x380D7400, Cartridge::MapperKind::multi_4x8k},   // Game Mo-eumjip 188 Hap (v0)
    {0xC76601E0, Cartridge::MapperKind::multi_4x8k},   // Game Mo-eumjip 188 Hap (v1)
    // Not Korean, but known the same way: no header names its board.
    {0xA67F2A5C, Cartridge::MapperKind::four_pak},     // 4 PAK All Action (Australia) (issue #63)
    // Hi-Com's "The Best Game Collection" cartridges. The first two were run
    // here (issues #88, #89); the other CRCs are from MAME's software list,
    // which puts all nine on the same board.
    {0x98AF0236, Cartridge::MapperKind::hicom},        // 3 in 1 (A): Hang On, Pit Pot, Spy vs Spy
    {0xFBA94148, Cartridge::MapperKind::hicom},        // 8 in 1 (A)
    {0x8333C86E, Cartridge::MapperKind::hicom},        // 8 in 1 (B)
    {0x00E9809F, Cartridge::MapperKind::hicom},        // 8 in 1 (C)
    {0x6EBFE1C3, Cartridge::MapperKind::hicom},        // 3 in 1: Great Baseball, Great Soccer, Super Tennis
    {0x81A36A4F, Cartridge::MapperKind::hicom},        // 3 in 1: Teddy Boy Blues, Pit Pot, Astro Flash
    {0x8D2D695D, Cartridge::MapperKind::hicom},        // 3 in 1: Teddy Boy Blues, Great Soccer, Comical Machine Gun Joe
    {0x82C09B57, Cartridge::MapperKind::hicom},        // 3 in 1: Ghost House, Teddy Boy Blues, Seishun Scandal
    {0x4088EEB4, Cartridge::MapperKind::hicom},        // 3 in 1: Satellite-7, Great Baseball, Seishun Scandal
};

// THE MASTER SYSTEM'S OWN ROM, by CRC32 (issues #85, #86, #87). The console
// starts from this chip, not from the cartridge: its program copies itself to
// RAM, switches the chip off and each slot on in turn with port $3E, looks for
// "TMR SEGA" there, and either starts what it finds or switches itself back on
// and plays its built-in game. CRCs from MAME's Master System driver.
constexpr std::uint32_t kConsoleRoms[] = {
    0x0072ED54,  // v1.3 (USA, Europe), no game
    0xB3D854F8,  // v2.0 (Europe), no game
    0x48D44A13,  // v2.1 (Japan), no game
    0x91E93385,  // v2.4, Hang On and Safari Hunt
    0x8EDF7AC6,  // v3.4, Hang On
    0xE79BB689,  // v4.4, Missile Defense 3-D
    0xCF4A09EA,  // Alex Kidd in Miracle World (USA, Europe, Brazil)
    0x9C5BAD91,  // Alex Kidd in Miracle World (Korea)
    0x81C3476B,  // Sonic the Hedgehog (Europe, Brazil)
};

constexpr const char* kMapperNames[] = {
    "sega", "codemasters", "korean_a000", "korean_16k", "msx_16k", "janggun", "msx", "msx_nemesis", "multi_4x8k",
    "four_pak", "hicom",
};

// Janggun's reversed banks: bit 7 swaps with bit 0, 6 with 1, and so on.
std::uint8_t reverse_bits(std::uint8_t value) noexcept {
    value = static_cast<std::uint8_t>(((value & 0xF0) >> 4) | ((value & 0x0F) << 4));
    value = static_cast<std::uint8_t>(((value & 0xCC) >> 2) | ((value & 0x33) << 2));
    value = static_cast<std::uint8_t>(((value & 0xAA) >> 1) | ((value & 0x55) << 1));
    return value;
}

}  // namespace

Cartridge::MapperKind Cartridge::korean_mapper_for_crc(std::uint32_t crc) noexcept {
    for (const auto& known : kKoreanCartridges) {
        if (known.crc == crc) {
            return known.kind;
        }
    }
    return MapperKind::sega;
}

const char* Cartridge::mapper_name(MapperKind kind) noexcept {
    const auto index = static_cast<std::size_t>(kind);
    return index < std::size(kMapperNames) ? kMapperNames[index] : "?";
}

bool Cartridge::mapper_from_name(const char* name, MapperKind& kind) noexcept {
    if (name == nullptr) {
        return false;
    }
    for (std::size_t index = 0; index < std::size(kMapperNames); ++index) {
        if (std::strcmp(name, kMapperNames[index]) == 0) {
            kind = static_cast<MapperKind>(index);
            return true;
        }
    }
    return false;
}

bool Cartridge::is_console_rom(std::uint32_t crc) noexcept {
    for (const auto known : kConsoleRoms) {
        if (known == crc) {
            return true;
        }
    }
    return false;
}

Cartridge::MapperKind Cartridge::detect_mapper(const mercury::core::RomImage& image) noexcept {
    // The Korean cartridges have no header that gives them away, so they are
    // known by their CRC32 (the same rule sms_device_for_rom uses: a 512-byte
    // copier header in front is skipped).
    if (!image.bytes.empty()) {
        const std::size_t skip = (image.bytes.size() % 0x4000) == 512 ? 512 : 0;
        const auto korean = korean_mapper_for_crc(crc32(image.bytes.data() + skip, image.bytes.size() - skip));
        if (korean != MapperKind::sega) {
            return korean;
        }
    }

    // Codemasters cartridges carry their own header at 0x7FE0 because the
    // stock BIOS checksum routine cannot cope with their mapper. The two
    // 16-bit words at 0x7FE6 and 0x7FE8 are a checksum and its complement, so
    // they sum to zero; Sega-mapper ROMs leave the whole area blank, which is
    // why a non-zero checksum is required as well. Verified across a 225-ROM
    // library: this matches exactly the four Codemasters titles and nothing
    // else.
    if (image.bytes.size() < 0x8000) {
        return MapperKind::sega;
    }

    const auto word_at = [&image](std::size_t offset) {
        return static_cast<std::uint16_t>(image.bytes[offset] |
                                          (static_cast<std::uint16_t>(image.bytes[offset + 1]) << 8));
    };

    const auto checksum = word_at(0x7FE6);
    const auto complement = word_at(0x7FE8);
    if (checksum != 0 &&
        static_cast<std::uint16_t>(checksum + complement) == 0) {
        return MapperKind::codemasters;
    }

    return MapperKind::sega;
}

bool Cartridge::detect_serial_eeprom(const mercury::core::RomImage& image) noexcept {
    // These carts carry a 93C46 (128 byte, 3-wire serial) chip rather than
    // battery-backed SRAM. The game bit-bangs a clock and data line through
    // writes to 0x8000 and reads the response back; presenting plain RAM
    // there makes it read its own clock line and hang before booting.
    // Matched on the Sega header product code at 0x7FFC-0x7FFE. The low
    // nibble of 0x7FFE is not part of it: that is the cartridge's revision.
    // Reading it as the code's last digit recognised World Series Baseball
    // Rev 1 (0x7FFE = 0x01) and left the original release without its chip,
    // which hung it on a black screen (issue #14).
    if (image.bytes.size() < 0x8000) {
        return false;
    }

    const auto product = (static_cast<std::uint32_t>(image.bytes[0x7FFC]) |
                          (static_cast<std::uint32_t>(image.bytes[0x7FFD]) << 8) |
                          (static_cast<std::uint32_t>(image.bytes[0x7FFE]) << 16)) &
                         0xF0FFFFu;

    switch (product) {
        case 0x002439:  // World Series Baseball
        case 0x002537:  // World Series Baseball '95
        case 0x002418:  // The Majors - Pro Baseball
            return true;
        default:
            return false;
    }
}

bool Cartridge::is_xterminator(const std::vector<std::uint8_t>& bytes) noexcept {
    if (bytes.size() != 8 * 1024) {
        return false;
    }
    const auto crc = crc32(bytes.data(), bytes.size());
    // v2.1J is the dump issue #62 came with. v2.1 (USA, Europe) is the CRC
    // MAME's Game Gear software list gives; no dump of it was tried here.
    return crc == 0xE498090D || crc == 0x0F448220;
}

bool Cartridge::load(mercury::core::RomImage image) {
    if (image.empty()) {
        return false;
    }

    if (is_xterminator(image.bytes)) {
        return attach_xterminator(std::move(image.bytes));
    }
    xterm_rom_.clear();
    adopt_game(std::move(image));
    return true;
}

bool Cartridge::attach_xterminator(std::vector<std::uint8_t> program) {
    if (program.empty()) {
        return false;
    }
    xterm_rom_ = std::move(program);
    xterm_action_ = false;
    xterm_reset_held_ = false;
    adopt_game({});
    return true;
}

void Cartridge::insert_game(mercury::core::RomImage game) {
    adopt_game(std::move(game));
}

void Cartridge::adopt_game(mercury::core::RomImage image) {
    rom_ = std::move(image);
    kind_ = rom_.empty() ? MapperKind::sega : detect_mapper(rom_);
    // A diagnostic: run a dump that is not in the Korean list on one of
    // those mappers anyway (MERCURY_SMS_MAPPER=janggun, msx, ...).
    if (MapperKind forced{}; mapper_from_name(std::getenv("MERCURY_SMS_MAPPER"), forced)) {
        kind_ = forced;
    }
    console_rom_ = !rom_.empty() && is_console_rom(crc32(rom_.bytes.data(), rom_.bytes.size()));
    uses_serial_eeprom_ = !rom_.empty() && detect_serial_eeprom(rom_);
    codemasters_checksum_ =
        kind_ == MapperKind::codemasters
            ? static_cast<std::uint16_t>(rom_.bytes[0x7FE6] |
                                         (static_cast<std::uint16_t>(rom_.bytes[0x7FE7]) << 8))
            : 0;
    // Uninitialised cartridge RAM reads as 0xFF on hardware - a cart with no
    // RAM chip fitted floats the bus, and blank battery RAM reads the same.
    // Zero-filling here changes what games see before they write anything:
    // World Series Baseball enables slot-2 RAM and reads it back, and hangs
    // if those reads come back 0x00.
    cart_ram_.fill(0xFF);
    reset();
}

void Cartridge::reset() {
    // Power on: the X-Terminator answers first, with blank RAM (its program
    // checks a flag there to tell a cold start from its RESET button).
    xterm_active_ = true;
    xterm_ram_.fill(0x00);
    mapper_.reset();
    codemasters_banks_ = {0x00, 0x01, 0x00};
    codemasters_ram_enabled_ = false;
    codemasters_ram_.fill(0x00);
    // Note: cart_ram_ is deliberately NOT cleared on reset - it models
    // battery-backed save RAM, which survives a power cycle. The same goes for
    // the EEPROM's words, which live in it; only the chip's logic restarts.
    reset_eeprom_logic();
    console_rom_off_ = false;
    // The 16KB Korean mappers power up with page 0 at $8000 rather than
    // the Sega mapper's page 2 (and Wonder Kid with page 0 at $4000 too).
    switch (kind_) {
        case MapperKind::korean_a000:
        case MapperKind::korean_16k:
            mapper_.write_register(MapperState::kSlot2RegisterAddress, 0);
            break;
        case MapperKind::msx_16k:
            mapper_.write_register(MapperState::kSlot1RegisterAddress, 0);
            mapper_.write_register(MapperState::kSlot2RegisterAddress, 0);
            break;
        default:
            break;
    }
    reset_korean_windows();
}

void Cartridge::reset_korean_windows() noexcept {
    // $0000-$3FFF the first 16KB, and page 0 in every switched window - the
    // banks are not XORed or otherwise set up until the game writes them.
    korean_pages_ = {0, 1, 0, 0, 0, 0};
    if (kind_ == MapperKind::msx_nemesis) {
        // Nemesis has 8KB page 15 (its last) wired at $0000 for good.
        korean_pages_[0] = 15;
    }
    if (kind_ == MapperKind::four_pak) {
        // 16KB banks 0, 1, 2. Only bank 0 at $0000 matters: the menu's first
        // instructions write $3FFE, and it sets all three before it reads
        // the other two.
        korean_pages_ = {0, 1, 2, 3, 4, 5};
    }
    if (kind_ == MapperKind::hicom) {
        // The menu's 32KB, and its first 16KB again at $8000.
        korean_pages_ = {0, 1, 2, 3, 0, 1};
    }
}

bool Cartridge::loaded() const noexcept {
    return !rom_.empty() || has_xterminator();
}

std::size_t Cartridge::rom_size_bytes() const noexcept {
    return rom_.size_bytes();
}

std::size_t Cartridge::rom_bank_count() const noexcept {
    if (!loaded()) {
        return 0;
    }

    return (rom_size_bytes() + kBankSize - 1) / kBankSize;
}

const MapperState& Cartridge::mapper() const noexcept {
    return mapper_;
}

std::uint8_t Cartridge::read_xterminator(std::uint16_t address) const noexcept {
    if (address >= 0x2000 && address <= 0x3FFF) {
        return xterm_ram_[address & 0x1FFF];
    }
    if (address == 0x0007) {
        return static_cast<std::uint8_t>((xterm_rom_[0x0007] & 0xFE) | (xterm_reset_held_ ? 0x00 : 0x01));
    }
    return address <= 0xBFFF ? xterm_rom_[address % xterm_rom_.size()] : std::uint8_t{0xFF};
}

std::uint8_t Cartridge::read(std::uint16_t address) const noexcept {
    if (has_xterminator()) {
        if (address == 0x0038) {
            xterm_active_ = xterm_action_ ? !xterm_active_ : xterm_reset_held_;
        }
        if (xterm_active_) {
            return read_xterminator(address);
        }
    }
    if (rom_.empty() || console_rom_off_) {
        return 0xFF;
    }

    if (kind_ == MapperKind::codemasters) {
        // No fixed first kilobyte here: slot 0 is banked in full.
        if (address <= 0x3FFF) {
            return read_rom(codemasters_banks_[0], address);
        }
        if (address <= 0x7FFF) {
            return read_rom(codemasters_banks_[1], static_cast<std::uint16_t>(address - 0x4000));
        }
        if (address <= 0xBFFF) {
            // Optional 8 KB of on-cart RAM overlays the top half of slot 2.
            if (codemasters_ram_enabled_ && address >= 0xA000) {
                return codemasters_ram_[static_cast<std::size_t>(address - 0xA000)];
            }
            return read_rom(codemasters_banks_[2], static_cast<std::uint16_t>(address - 0x8000));
        }
        return 0xFF;
    }

    if (uses_8k_windows(kind_)) {
        return address <= 0xBFFF ? read_8k_window(address) : 0xFF;
    }

    if (address <= 0x03FF) {
        return read_rom(0, address);
    }

    if (address <= 0x3FFF) {
        return read_rom(mapper_.effective_rom_bank_for_slot(0), static_cast<std::uint16_t>(address - 0x0000));
    }

    if (address <= 0x7FFF) {
        return read_rom(mapper_.effective_rom_bank_for_slot(1), static_cast<std::uint16_t>(address - 0x4000));
    }

    if (address <= 0xBFFF) {
        // The EEPROM answers at $8000 alone; the rest of slot 2 stays ROM.
        if (uses_serial_eeprom_ && eeprom_selected_ && address == 0x8000) {
            return eeprom_.read_lines();
        }
        // Never true on an EEPROM cart: its $FFFC writes never reach the mapper.
        if (mapper_.slot2_ram_enabled()) {
            // Battery-backed cartridge RAM overrides ROM banking in slot 2.
            const auto offset = static_cast<std::size_t>(mapper_.selected_ram_bank()) * kBankSize +
                                static_cast<std::size_t>(address - 0x8000);
            return offset < cart_ram_.size() ? cart_ram_[offset] : 0xFF;
        }
        return read_rom(mapper_.effective_rom_bank_for_slot(2), static_cast<std::uint16_t>(address - 0x8000));
    }

    return 0xFF;
}

void Cartridge::write(std::uint16_t address, std::uint8_t value) noexcept {
    if (has_xterminator() && xterm_active_ && address <= 0xBFFF) {
        if (address >= 0x2000 && address <= 0x3FFF) {
            xterm_ram_[address & 0x1FFF] = value;
        }
        return;
    }
    if (kind_ == MapperKind::codemasters) {
        switch (address) {
            case 0x0000:
                codemasters_banks_[0] = value;
                return;
            case 0x4000:
                // Bit 7 of the slot 1 latch pages the on-cart RAM in over
                // A000-BFFF; the low bits still select the ROM bank.
                codemasters_ram_enabled_ = (value & 0x80) != 0;
                codemasters_banks_[1] = static_cast<std::uint8_t>(value & 0x7F);
                return;
            case 0x8000:
                codemasters_banks_[2] = value;
                return;
            default:
                break;
        }

        if (codemasters_ram_enabled_ && address >= 0xA000 && address <= 0xBFFF) {
            codemasters_ram_[static_cast<std::size_t>(address - 0xA000)] = value;
        }
        return;
    }

    if (kind_ != MapperKind::sega && write_korean(address, value)) {
        return;
    }

    // On an EEPROM cart, $FFFC is the chip's control register (bit 3 selects
    // it at $8000, bit 7 resets its logic) and $8000 is its three wires.
    // $FFFD-$FFFF are the ordinary Sega bank registers.
    if (uses_serial_eeprom_) {
        if (address == MapperState::kControlRegisterAddress) {
            eeprom_selected_ = (value & 0x08) != 0;
            if ((value & 0x80) != 0) {
                eeprom_.reset();
            }
            return;
        }
        if (address == 0x8000 && eeprom_selected_) {
            if (eeprom_.write_lines(value, cart_ram_.data())) {
                battery_dirty_ = true;
            }
            return;
        }
    }

    // Writes into slot 2 land in cartridge RAM whenever it is paged in.
    if (address >= 0x8000 && address <= 0xBFFF && mapper_.slot2_ram_enabled()) {
        const auto offset = static_cast<std::size_t>(mapper_.selected_ram_bank()) * kBankSize +
                            static_cast<std::size_t>(address - 0x8000);
        if (offset < cart_ram_.size()) {
            cart_ram_[offset] = value;
            battery_dirty_ = true;
        }
        return;
    }

    // A cartridge of 32KB or less is all there in the first two slots and has
    // no bank chip: writes to those two registers reach nothing. FA Tetris
    // (issue #77) clears RAM up to $FFFF as it starts, and lost its second
    // 16KB to the zero that left in $FFFE. $FFFC and slot 2 stay as they were:
    // a small homebrew game can still page save RAM in there.
    if (rom_.bytes.size() <= 2 * kBankSize && (address == MapperState::kSlot0RegisterAddress ||
                                               address == MapperState::kSlot1RegisterAddress)) {
        return;
    }

    if (mapper_.handles_register(address)) {
        mapper_.write_register(address, value);
    }
}

bool Cartridge::write_korean(std::uint16_t address, std::uint8_t value) noexcept {
    auto& pages = korean_pages_;
    switch (kind_) {
        case MapperKind::korean_a000:
            // Only $A000 itself; the Sega registers are not wired.
            if (address == 0xA000) {
                mapper_.write_register(MapperState::kSlot2RegisterAddress, value);
            }
            return true;
        case MapperKind::korean_16k:
            if (address == 0x4000) {
                mapper_.write_register(MapperState::kSlot1RegisterAddress, value);
                return true;
            }
            if (address == 0x8000) {
                mapper_.write_register(MapperState::kSlot2RegisterAddress, value);
                return true;
            }
            return false;  // $FFFC-$FFFF and cartridge RAM as on a Sega cartridge
        case MapperKind::msx_16k:
            if (address >= 0x8000 && address <= 0xBFFF) {
                mapper_.write_register(MapperState::kSlot2RegisterAddress, value);
            }
            return true;
        case MapperKind::janggun:
            switch (address) {
                case 0x4000: pages[2] = value; break;
                case 0x6000: pages[3] = value; break;
                case 0x8000: pages[4] = value; break;
                case 0xA000: pages[5] = value; break;
                case 0xFFFE:
                    // A 16KB pair. Bit 6 lands in bit 7, the reversal switch.
                    pages[2] = static_cast<std::uint8_t>(value << 1);
                    pages[3] = static_cast<std::uint8_t>((value << 1) + 1);
                    break;
                case 0xFFFF:
                    pages[4] = static_cast<std::uint8_t>(value << 1);
                    pages[5] = static_cast<std::uint8_t>((value << 1) + 1);
                    break;
                default:
                    break;
            }
            return true;
        case MapperKind::msx:
        case MapperKind::msx_nemesis:
            switch (address) {
                case 0x0000: pages[4] = value; break;
                case 0x0001: pages[5] = value; break;
                case 0x0002: pages[2] = value; break;
                case 0x0003: pages[3] = value; break;
                default: break;
            }
            return true;
        case MapperKind::multi_4x8k:
            if (address == 0x2000) {
                pages[2] = static_cast<std::uint8_t>(value ^ 0x1F);
                pages[3] = static_cast<std::uint8_t>(value ^ 0x1E);
                pages[4] = static_cast<std::uint8_t>(value ^ 0x1D);
                pages[5] = static_cast<std::uint8_t>(value ^ 0x1C);
            }
            return true;
        case MapperKind::four_pak: {
            const auto set_bank = [&pages](std::size_t window, unsigned bank) {
                pages[window] = static_cast<std::uint16_t>(bank * 2);
                pages[window + 1] = static_cast<std::uint16_t>(bank * 2 + 1);
            };
            switch (address) {
                case 0x3FFE: set_bank(0, value); break;
                case 0x7FFF: set_bank(2, value); break;
                case 0xBFFF:
                    // The game's own bank number, inside the 256KB block the
                    // $3FFE bank sits in.
                    set_bank(4, ((pages[0] / 2) & 0x30u) + value);
                    break;
                default: break;
            }
            return true;
        }
        case MapperKind::hicom:
            // Bank n of 32KB at $0000. $8000 stays the menu's first 16KB: each
            // game's reset jumps in there, to code that writes 0 here and so
            // brings the menu back.
            if (address == 0xFFFF) {
                for (unsigned page = 0; page < 4; ++page) {
                    pages[page] = static_cast<std::uint16_t>(value * 4u + page);
                }
            }
            return true;
        default:
            return false;
    }
}

std::uint8_t Cartridge::read_8k_window(std::uint16_t address) const noexcept {
    const auto page_count = (rom_size_bytes() + kWindowSize - 1) / kWindowSize;
    if (page_count == 0) {
        return 0xFF;
    }
    const auto window = static_cast<std::size_t>(address >> 13);
    const auto page = static_cast<std::size_t>(korean_pages_[window]) % page_count;
    const auto index = page * kWindowSize + (address & 0x1FFF);
    auto value = index < rom_.bytes.size() ? rom_.bytes[index] : std::uint8_t{0xFF};
    if (kind_ == MapperKind::janggun && address >= 0x4000) {
        // Each 16KB half reads reversed while bit 7 of its first window's
        // bank is set (Genesis Plus GX: fcr[2] for $4000, fcr[0] for $8000).
        const auto switch_window = address >= 0x8000 ? 4 : 2;
        if ((korean_pages_[switch_window] & 0x80) != 0) {
            value = reverse_bits(value);
        }
    }
    return value;
}

std::array<std::uint8_t, 4> Cartridge::mapper_registers() const noexcept {
    return mapper_.registers();
}

std::array<std::size_t, 3> Cartridge::visible_banks() const noexcept {
    const auto bank_count = rom_bank_count();
    if (bank_count == 0) {
        return {0, 0, 0};
    }

    const auto normalize_bank = [bank_count](std::uint16_t value) -> std::size_t {
        return static_cast<std::size_t>(value % bank_count);
    };

    if (kind_ == MapperKind::codemasters) {
        return {
            normalize_bank(codemasters_banks_[0]),
            normalize_bank(codemasters_banks_[1]),
            normalize_bank(codemasters_banks_[2]),
        };
    }

    if (uses_8k_windows(kind_)) {
        // The 16KB bank holding each slot's first 8KB window, for the probes.
        const auto page_count = (rom_size_bytes() + kWindowSize - 1) / kWindowSize;
        return {
            normalize_bank(static_cast<std::uint16_t>((korean_pages_[0] % page_count) / 2)),
            normalize_bank(static_cast<std::uint16_t>((korean_pages_[2] % page_count) / 2)),
            normalize_bank(static_cast<std::uint16_t>((korean_pages_[4] % page_count) / 2)),
        };
    }

    return {
        normalize_bank(mapper_.effective_rom_bank_for_slot(0)),
        normalize_bank(mapper_.effective_rom_bank_for_slot(1)),
        normalize_bank(mapper_.effective_rom_bank_for_slot(2)),
    };
}

std::string Cartridge::describe() const {
    std::ostringstream out;
    out << "Cartridge: ";

    if (!loaded()) {
        out << "no ROM loaded";
        return out.str();
    }
    if (has_xterminator()) {
        out << "X-Terminator (" << (xterm_active_ ? "answering" : "game answering") << ", switch "
            << (xterm_action_ ? "ACTION" : "NORMAL") << ") in front of ";
        if (rom_.empty()) {
            out << "an empty slot";
            return out.str();
        }
    }

    const auto banks = visible_banks();

    out << rom_size_bytes() << " bytes, "
        << rom_bank_count() << " logical banks, "
        << "visible banks [" << banks[0] << ", " << banks[1] << ", " << banks[2] << "], "
        << mapper_.describe();
    if (kind_ != MapperKind::sega) {
        out << ", mapper " << mapper_name(kind_);
    }
    if (uses_8k_windows(kind_)) {
        out << " 8KB windows [";
        for (std::size_t index = 0; index < korean_pages_.size(); ++index) {
            out << (index == 0 ? "" : ", ") << korean_pages_[index];
        }
        out << "]";
    }
    return out.str();
}

std::uint8_t Cartridge::read_rom(std::uint16_t bank, std::uint16_t offset) const noexcept {
    const auto bank_count = rom_bank_count();
    if (bank_count == 0) {
        return 0xFF;
    }

    const auto normalized_bank = static_cast<std::size_t>(bank % bank_count);
    const auto rom_index = normalized_bank * kBankSize + offset;

    if (rom_index >= rom_.bytes.size()) {
        return 0xFF;
    }

    return rom_.bytes[rom_index];
}

}  // namespace mercury::gamegear
