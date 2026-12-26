#include "mercury/genesis/cartridge.hpp"

#include "mercury/core/path_text.hpp"
#include "mercury/core/zip_archive.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <iomanip>

namespace mercury::genesis {

namespace {

constexpr std::size_t kHeaderOffset = 0x100;
constexpr std::size_t kSmdHeaderBytes = 512;
constexpr std::size_t kSmdBlockBytes = 16 * 1024;

std::string trimmed(const std::vector<std::uint8_t>& rom, std::size_t offset, std::size_t length) {
    if (offset + length > rom.size()) {
        return {};
    }
    std::string text(reinterpret_cast<const char*>(rom.data() + offset), length);
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = text.find_last_not_of(" \t\r\n\0");
    return text.substr(first, last - first + 1);
}

std::uint32_t read_be32(const std::vector<std::uint8_t>& rom, std::size_t offset) {
    if (offset + 4 > rom.size()) {
        return 0;
    }
    return (static_cast<std::uint32_t>(rom[offset]) << 24) |
           (static_cast<std::uint32_t>(rom[offset + 1]) << 16) |
           (static_cast<std::uint32_t>(rom[offset + 2]) << 8) |
           static_cast<std::uint32_t>(rom[offset + 3]);
}

// A .smd image is 512 header bytes followed by whole 16KB blocks. The header's
// third byte is 0x03 for a Genesis dump, but the size/shape test below is the
// reliable signal: a linear ROM is a power-of-two multiple of 512, an .smd is
// 512 + N*16384.
bool looks_like_smd(const std::vector<std::uint8_t>& raw, const std::filesystem::path& path) {
    auto extension = core::path_text(path.extension());
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (raw.size() <= kSmdHeaderBytes) {
        return false;
    }
    const auto payload = raw.size() - kSmdHeaderBytes;
    const bool block_aligned = (payload % kSmdBlockBytes) == 0;
    if (extension == ".smd") {
        return block_aligned;
    }
    // Some dumps carry the interleave without the extension. Require both the
    // block alignment and the copier's marker bytes before assuming it, so a
    // normal .bin is never mangled.
    return block_aligned && raw[8] == 0xAA && raw[9] == 0xBB;
}

}  // namespace

void deinterleave_smd_block(const std::uint8_t* source, std::uint8_t* destination) noexcept {
    // First half of the block is every even byte of the original, second half
    // every odd byte. Undo by weaving them back together.
    constexpr std::size_t half = kSmdBlockBytes / 2;
    for (std::size_t i = 0; i < half; ++i) {
        destination[i * 2 + 1] = source[i];
        destination[i * 2 + 0] = source[half + i];
    }
}

// A DUMP OF THE CHIPS, NOT OF WHAT THE 68000 SEES. QuackShot (Rev A), serial
// "GM 00004054-01", is wired as two 256KB halves: the first at $000000 and the
// second at $100000, with nothing in between - the header's ROM range runs to
// $13FFFF. Most dumps store that 1.25MB picture of the bus; the 512KB one stores
// the chip contents back to back, and loaded flat its second half sits at
// $040000 where the game never looks, so it never gets past a black screen
// (issue #11). Rebuilt here into the bus picture, which comes out byte for byte
// the same as the 1.25MB dump (MD5 3d79d2fc...), the gap zero-filled as that
// dump has it. Genesis Plus GX special-cases the same cartridge.
//
// Triple Play 96 (serial "GM T-172026") and Triple Play - Gold Edition
// ("GM T-172116") are the same shape at a larger size (issue #8): 3MB of ROM
// with the battery RAM in the middle of the bus. The 68000 sees the first 2MB
// at $000000, the save RAM at $200000 and the last megabyte at $300000 - the
// header's ROM range runs to $3FFFFF. The 4MB dumps store that bus picture,
// with whatever the save RAM held when they were made in the gap ("May  2
// 1996" on its odd bytes, repeated every 64KB). The 3MB ones store the chips
// back to back; loaded flat, the last megabyte sits at $200000 under the save
// RAM, $300000 is empty, and the game never gets past a black screen.
// Rebuilt into the bus picture, the gap 0xFF as blank battery RAM reads.
static void rebuild_split_chip_dump(std::vector<std::uint8_t>& rom, const RomHeader& header) {
    if (rom.size() == 0x80000 && header.serial.find("00004054-01") != std::string::npos &&
        header.rom_end == 0x13FFFF) {
        std::vector<std::uint8_t> bus(0x140000, 0x00);
        std::copy(rom.begin(), rom.begin() + 0x40000, bus.begin());
        std::copy(rom.begin() + 0x40000, rom.end(), bus.begin() + 0x100000);
        rom = std::move(bus);
        return;
    }
    const bool triple_play = header.serial.find("T-172026") != std::string::npos ||
                             header.serial.find("T-172116") != std::string::npos;
    if (rom.size() == 0x300000 && triple_play && header.rom_end == 0x3FFFFF) {
        std::vector<std::uint8_t> bus(0x400000, 0xFF);
        std::copy(rom.begin(), rom.begin() + 0x200000, bus.begin());
        std::copy(rom.begin() + 0x200000, rom.end(), bus.begin() + 0x300000);
        rom = std::move(bus);
    }
}

bool Cartridge::load(const std::filesystem::path& path, std::string& error) {
    // read_rom_file unwraps a .zip transparently, so everything below sees the
    // cartridge image whether or not it arrived compressed.
    std::vector<std::uint8_t> raw;
    if (!mercury::core::read_rom_file(path, raw, error)) {
        return false;
    }
    // The 68000 needs only its two reset vectors to start. Size-coding entries
    // are far smaller than a header - "mona" (issue #34) is 344 bytes with its
    // code starting inside the vector table - so anything that holds the
    // vectors is tried; plausible() still has to accept them.
    const auto size = raw.size();
    if (size < 8) {
        error = "file is too small to be a Mega Drive ROM";
        return false;
    }

    if (looks_like_smd(raw, path)) {
        layout_ = RomLayout::interleaved;
        const auto payload = raw.size() - kSmdHeaderBytes;
        rom_.assign(payload, 0);
        const auto blocks = payload / kSmdBlockBytes;
        for (std::size_t block = 0; block < blocks; ++block) {
            deinterleave_smd_block(raw.data() + kSmdHeaderBytes + block * kSmdBlockBytes,
                                   rom_.data() + block * kSmdBlockBytes);
        }
    } else {
        layout_ = RomLayout::linear;
        rom_ = std::move(raw);
    }

    parse_header();
    if (plausible()) {
        rebuild_split_chip_dump(rom_, header_);
        return true;
    }

    // The layout guess was wrong, or the image is not a Mega Drive ROM. Try the
    // other interleaving before giving up - the size test alone cannot always
    // tell them apart, and a wrong guess scrambles every word.
    if (layout_ == RomLayout::linear && raw.size() > kSmdHeaderBytes &&
        ((raw.size() - kSmdHeaderBytes) % kSmdBlockBytes) == 0) {
        std::vector<std::uint8_t> attempt(raw.size() - kSmdHeaderBytes, 0);
        const auto blocks = attempt.size() / kSmdBlockBytes;
        for (std::size_t block = 0; block < blocks; ++block) {
            deinterleave_smd_block(raw.data() + kSmdHeaderBytes + block * kSmdBlockBytes,
                                   attempt.data() + block * kSmdBlockBytes);
        }
        auto keep = std::move(rom_);
        rom_ = std::move(attempt);
        layout_ = RomLayout::interleaved;
        parse_header();
        if (plausible()) {
            rebuild_split_chip_dump(rom_, header_);
            return true;
        }
        rom_ = std::move(keep);
        layout_ = RomLayout::linear;
        parse_header();
    }

    // Last chance, reached only when every test above has failed: a header-less
    // image may start below $200 - Sega Art Tool (issue #59) has no header and
    // starts at $0000C0, in the vector table's unused tail. The stack test
    // still has to pass. Anything that loaded before never gets here.
    if (layout_ == RomLayout::linear && plausible(true)) {
        return true;
    }

    error = "not a recognisable Mega Drive image: no SEGA signature at 0x100 and "
            "the reset vector (" + [&] {
                std::ostringstream out;
                out << std::hex << std::uppercase << reset_vector();
                return out.str();
            }() + ") does not point into the ROM";
    return false;
}

// Early Electronic Arts carts - Budokan, Populous and friends - predate the
// standard header and carry no SEGA signature at all, so requiring one rejects
// perfectly good ROMs. The reset vector is the better test: it has to be even
// and point inside the image, which a scrambled interleave essentially never
// manages.
std::uint32_t Cartridge::reset_vector() const noexcept {
    return read_be32(rom_, 0x04);
}

bool Cartridge::plausible(bool any_start) const noexcept {
    if (header_.console.find("SEGA") != std::string::npos) {
        return true;
    }
    // Only 24 address lines leave the 68000, so the top byte of the start
    // address means nothing to the bus ($80000008 starts at $000008). And an
    // image too small for a header can start anywhere after the two vectors;
    // a full-size one normally has its header in the way below $200.
    const auto pc = reset_vector() & 0xFFFFFFu;
    const auto sp = read_be32(rom_, 0x00);
    const std::uint32_t lowest = (any_start || rom_.size() < 0x200) ? 0x08u : 0x200u;
    const bool pc_ok = (pc & 1) == 0 && pc >= lowest && pc < rom_.size();
    // The stack lives in work RAM at FF0000-FFFFFF, or occasionally in the
    // mirror at E00000; either way the top byte is set.
    const bool sp_ok = (sp & 1) == 0 && (sp & 0xFF0000) >= 0xE00000;
    if (!any_start) {
        return pc_ok && sp_ok;
    }
    // The last-chance test also wants the exception vectors - bus error to
    // line F, $08-$2C - to point at code in the image, as a real program's do
    // (Sega Art Tool: all $000150). Without it, a CD audio track that opens on
    // near-silence reads as a cartridge (Panic! tracks 12 and 21: stack
    // $FEFF0100, start $000100), and the GUI hands any .bin to this loader
    // before the Game Gear one.
    for (std::size_t vector = 0x08; vector <= 0x2C; vector += 4) {
        if (rom_.size() < vector + 4) {
            return false;
        }
        const auto target = read_be32(rom_, vector) & 0xFFFFFFu;
        if ((target & 1) != 0 || target < 0x08 || target >= rom_.size()) {
            return false;
        }
    }
    return pc_ok && sp_ok;
}

// Whether the program holds the address of the save memory switch, $A130F1, as
// an instruction would: a long word on an even address.
static bool names_sram_switch(const std::vector<std::uint8_t>& rom) noexcept {
    for (std::size_t at = 0; at + 4 <= rom.size(); at += 2) {
        if (rom[at] == 0x00 && rom[at + 1] == 0xA1 && rom[at + 2] == 0x30 && rom[at + 3] == 0xF1) {
            return true;
        }
    }
    return false;
}

void Cartridge::parse_header() noexcept {
    header_ = RomHeader{};
    if (rom_.size() < kHeaderOffset + 0x100) {
        return;
    }
    header_.console = trimmed(rom_, kHeaderOffset + 0x00, 16);
    header_.copyright = trimmed(rom_, kHeaderOffset + 0x10, 16);
    header_.domestic_title = trimmed(rom_, kHeaderOffset + 0x20, 48);
    header_.overseas_title = trimmed(rom_, kHeaderOffset + 0x50, 48);
    header_.serial = trimmed(rom_, kHeaderOffset + 0x80, 14);
    header_.checksum = static_cast<std::uint16_t>((rom_[kHeaderOffset + 0x8E] << 8) |
                                                   rom_[kHeaderOffset + 0x8F]);
    header_.rom_start = read_be32(rom_, kHeaderOffset + 0xA0);
    header_.rom_end = read_be32(rom_, kHeaderOffset + 0xA4);
    header_.ram_start = read_be32(rom_, kHeaderOffset + 0xA8);
    header_.ram_end = read_be32(rom_, kHeaderOffset + 0xAC);

    // "RA" at 0x1B0 marks external SRAM, with its window in the next two longs.
    if (rom_[kHeaderOffset + 0xB0] == 'R' && rom_[kHeaderOffset + 0xB1] == 'A') {
        header_.has_sram = true;
        header_.sram_start = read_be32(rom_, kHeaderOffset + 0xB4);
        header_.sram_end = read_be32(rom_, kHeaderOffset + 0xB8);
        // Save memory lying over the cartridge's own ROM: the board starts with
        // the ROM showing, and the game brings the save memory in through
        // $A130F1 when it wants it. Sonic Robo Blast 32X adds its whole ROM up
        // first, and stops on a red screen if part of it is missing (issue
        // #81). A game that never mentions the register has no such board, and
        // finds its save memory there from the start: both Triple Plays, whose
        // ROM leaves the gap for it (rebuild_split_chip_dump).
        header_.sram_starts_off = rom_.size() > header_.sram_start && names_sram_switch(rom_);
    } else if (constexpr std::size_t kLockOn = 0x200000;
               header_.serial.find("MK-1563") != std::string::npos &&
               rom_.size() >= kLockOn + kHeaderOffset + 0x100 &&
               rom_[kLockOn + kHeaderOffset + 0xB0] == 'R' &&
               rom_[kLockOn + kHeaderOffset + 0xB1] == 'A') {
        // Sonic & Knuckles with another cartridge on top of it. The save memory
        // is the other cartridge's, so its header is the one that declares it:
        // Sonic 3 & Knuckles saves into Sonic 3. It lies over that cartridge's
        // own ROM, header included, which Sonic & Knuckles reads to see what it
        // has been given - so it is out of the way until $A130F1 asks for it.
        header_.has_sram = true;
        header_.sram_starts_off = true;
        header_.sram_start = read_be32(rom_, kLockOn + kHeaderOffset + 0xB4);
        header_.sram_end = read_be32(rom_, kLockOn + kHeaderOffset + 0xB8);
    }
    header_.region = trimmed(rom_, kHeaderOffset + 0xF0, 3);
}

std::uint16_t Cartridge::compute_checksum() const noexcept {
    // Sum of every word from 0x200 to the end, 16-bit wrapping. The header's
    // own checksum field is excluded because it sits below 0x200.
    std::uint16_t sum = 0;
    for (std::size_t offset = 0x200; offset + 1 < rom_.size(); offset += 2) {
        sum = static_cast<std::uint16_t>(sum + ((rom_[offset] << 8) | rom_[offset + 1]));
    }
    return sum;
}

std::uint16_t Cartridge::read16(std::uint32_t address) const noexcept {
    // In 64 bits: `address + 1` in 32 wraps 0xFFFFFFFF round to zero, which
    // passes the test and reads four gigabytes past the end of the ROM. No
    // game can produce that address, but a crafted save state could.
    if (std::uint64_t{address} + 1 >= rom_.size()) {
        return 0xFFFF;
    }
    return static_cast<std::uint16_t>((rom_[address] << 8) | rom_[address + 1]);
}

std::uint8_t Cartridge::read8(std::uint32_t address) const noexcept {
    if (address >= rom_.size()) {
        return 0xFF;
    }
    return rom_[address];
}

std::uint16_t Cartridge::patch16(std::uint32_t address, std::uint16_t value) noexcept {
    if (std::uint64_t{address} + 1 >= rom_.size()) {  // 64 bits: see read16
        return 0xFFFF;
    }
    const auto was = static_cast<std::uint16_t>((rom_[address] << 8) | rom_[address + 1]);
    rom_[address] = static_cast<std::uint8_t>(value >> 8);
    rom_[address + 1] = static_cast<std::uint8_t>(value);
    return was;
}

std::string Cartridge::describe() const {
    std::ostringstream out;
    out << "Cartridge: " << (header_.overseas_title.empty() ? header_.domestic_title
                                                            : header_.overseas_title)
        << "\n  console   : " << header_.console
        << "\n  serial    : " << header_.serial
        << "\n  region    : " << header_.region
        << "\n  layout    : " << (layout_ == RomLayout::interleaved ? "interleaved (.smd, de-interleaved on load)"
                                                                    : "linear (.bin)")
        << "\n  size      : " << rom_.size() << " bytes"
        << "\n  rom range : " << std::hex << std::uppercase << std::setw(6) << std::setfill('0')
        << header_.rom_start << "-" << std::setw(6) << header_.rom_end << std::dec
        << "\n  sram      : " << (header_.has_sram ? "yes" : "no")
        << "\n  checksum  : header " << std::hex << std::setw(4) << std::setfill('0') << header_.checksum
        << ", computed " << std::setw(4) << compute_checksum() << std::dec;
    return out.str();
}

}  // namespace mercury::genesis
