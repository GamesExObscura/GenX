// Unusual cartridge hardware, pinned: Realtec's board (Whac-a-Critter,
// issue #30), Rockman X3 (Taiwan)'s protection read (issue #27) and the
// 3MB Triple Play dumps' split ROM (issue #8).
//
// The last 8KB of the ROM is a boot program with its own vectors and a "SEGA"
// at its own $100. From power-on or reset the board shows only that block,
// repeated over the whole cartridge space; the boot program then writes
// $402000 (how many 128KB blocks), $404000 and $400000 (where they start),
// and the write to $400000 switches the board over to them.

#include "mercury/genesis/genesis.hpp"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

using mercury::genesis::Genesis;

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("%-4s %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) {
        ++failures;
    }
}

void put32(std::vector<std::uint8_t>& rom, std::size_t at, std::uint32_t v) {
    rom[at] = static_cast<std::uint8_t>(v >> 24);
    rom[at + 1] = static_cast<std::uint8_t>(v >> 16);
    rom[at + 2] = static_cast<std::uint8_t>(v >> 8);
    rom[at + 3] = static_cast<std::uint8_t>(v);
}

// A 512KB image laid out like Whac-a-Critter: no header at $100, the boot
// block in the last 8KB, and marker words where the tests look.
std::vector<std::uint8_t> realtec_image() {
    std::vector<std::uint8_t> rom(0x80000, 0x00);
    std::memset(&rom[0x100], 0xFF, 0x100);  // the game's own header is blank
    put32(rom, 0x000, 0x00FFFF00);
    put32(rom, 0x004, 0x00000300);
    rom[0x300] = 0x60;  // BRA.S *
    rom[0x301] = 0xFE;
    rom[0x010000] = 0x12;  // block 1
    rom[0x010001] = 0x34;
    rom[0x020000] = 0x56;  // block 2
    rom[0x020001] = 0x78;
    const std::size_t boot = 0x7E000;
    put32(rom, boot, 0x00FFFF00);
    put32(rom, boot + 4, 0x00000300);
    std::memcpy(&rom[boot + 0x100], "SEGA ", 5);
    rom[boot + 0x300] = 0x60;  // the boot program spins too
    rom[boot + 0x301] = 0xFE;
    rom[boot + 0x400] = 0xAB;
    rom[boot + 0x401] = 0xCD;
    return rom;
}

std::filesystem::path write_rom(const char* name, const std::vector<std::uint8_t>& rom) {
    const auto path = std::filesystem::temp_directory_path() / name;
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(rom.data()), static_cast<std::streamsize>(rom.size()));
    return path;
}

}  // namespace

int main() {
    const auto image = realtec_image();
    check(Genesis::is_realtec_image(image), "the Whac-a-Critter layout is the board");
    {
        auto with_header = image;
        std::memcpy(&with_header[0x100], "SEGA MEGA DRIVE ", 16);
        check(!Genesis::is_realtec_image(with_header), "...not when the game has its own SEGA header");
        auto no_boot = image;
        no_boot[0x7E100] = 0x00;
        check(!Genesis::is_realtec_image(no_boot), "...nor without SEGA in the boot block");
        auto bad_stack = image;
        put32(bad_stack, 0x7E000, 0x00001000);
        check(!Genesis::is_realtec_image(bad_stack), "...nor when the boot block has no stack in RAM");
    }

    const auto path = write_rom("genx_realtec_test.md", image);
    Genesis machine;
    check(machine.load_rom(path).loaded, "test cartridge loads");
    check(machine.realtec_board(), "load_rom finds the board");
    check(machine.realtec_booting(), "power-on: the boot block is showing");
    check(machine.read16(0x000004) == 0x0000 && machine.read16(0x000006) == 0x0300,
          "the reset vector comes from the boot block");
    check(machine.read16(0x000400) == 0xABCD, "the boot block at $000000");
    check(machine.read16(0x002400) == 0xABCD, "...again every 8KB");
    check(machine.read16(0x3F0400) == 0xABCD, "...up to the top of the cartridge space");
    check(machine.read16(0x010000) != 0x1234, "the game's own blocks are hidden");

    // Whac-a-Critter's boot program: four 128KB blocks from the start.
    machine.write8(0x402000, 0x04);
    machine.write8(0x404000, 0x00);
    check(machine.realtec_booting(), "size and low bits alone do not switch");
    machine.write8(0x400000, 0x01);
    check(!machine.realtec_booting(), "the write to $400000 switches");
    check(machine.read16(0x000000) == 0x00FF && machine.read16(0x000006) == 0x0300,
          "the game's own vectors at $000000");
    check(machine.read16(0x010000) == 0x1234 && machine.read16(0x020000) == 0x5678,
          "512KB shown flat");
    check(machine.read16(0x090000) == 0x1234, "...and mirrored above it");

    // The save state carries the switch (version 9).
    const auto blob = machine.save_state_blob();
    {
        Genesis restored;
        (void)restored.load_rom(path);
        std::string error;
        const bool loaded = restored.load_state_blob(blob, error);
        check(loaded && !restored.realtec_booting() && restored.read16(0x010000) == 0x1234,
              "a save state keeps the board switched");
    }

    // One 128KB block from 128KB in.
    machine.write8(0x402000, 0x01);
    machine.write8(0x404000, 0x01);
    machine.write8(0x400000, 0x01);
    check(machine.read16(0x000000) == 0x5678, "a base of 128KB shows block 2 at $000000");
    check(machine.read16(0x020000) == 0x5678, "...and a 128KB size repeats it");

    // RESET puts the boot block back: the boot program is what sets the
    // board up.
    machine.soft_reset();
    check(machine.realtec_booting() && machine.read16(0x000400) == 0xABCD, "RESET shows the boot block again");

    // An ordinary cartridge is not touched.
    {
        auto plain = image;
        std::memcpy(&plain[0x100], "SEGA MEGA DRIVE ", 16);
        const auto plain_path = write_rom("genx_realtec_plain.md", plain);
        Genesis other;
        check(other.load_rom(plain_path).loaded && !other.realtec_board() && !other.realtec_booting(),
              "a cartridge with its own header is not the board");
        other.write8(0x400000, 0x01);
        check(other.read16(0x010000) == 0x1234, "...and $400000 writes change nothing on it");
        std::filesystem::remove(plain_path);
    }
    std::filesystem::remove(path);

    // Rockman X3 (Taiwan): a 2MB image with no header checksum whose own word
    // sum is $9D0E reads $000C at $A13000, the value its decoder wants.
    {
        std::vector<std::uint8_t> rx3(0x200000, 0x00);
        put32(rx3, 0x000, 0x00FFFF00);
        put32(rx3, 0x004, 0x00000300);
        rx3[0x300] = 0x60;  // BRA.S *
        rx3[0x301] = 0xFE;
        // Word sum from $200 up: $60FE from the BRA, and this makes $9D0E.
        const std::uint16_t rest = static_cast<std::uint16_t>(0x9D0E - 0x60FE);
        rx3[0x1000] = static_cast<std::uint8_t>(rest >> 8);
        rx3[0x1001] = static_cast<std::uint8_t>(rest);
        const auto rx3_path = write_rom("genx_rx3_test.md", rx3);
        Genesis protected_cart;
        check(protected_cart.load_rom(rx3_path).loaded, "Rockman X3-shaped image loads");
        check(protected_cart.read16(0xA13000) == 0x000C, "the protection chip answers $000C at $A13000");
        check(protected_cart.read8(0xA13001) == 0x0C && protected_cart.read8(0xA13000) == 0x00,
              "...on the low byte lane");
        std::filesystem::remove(rx3_path);

        rx3[0x1001] ^= 0x01;  // any other image: no chip
        const auto plain_path = write_rom("genx_rx3_plain.md", rx3);
        Genesis plain_cart;
        (void)plain_cart.load_rom(plain_path);
        check(plain_cart.read16(0xA13000) != 0x000C, "...and no other cartridge has one");
        std::filesystem::remove(plain_path);
    }

    // Triple Play (issue #8): a 3MB dump stores the chips back to back, but the
    // console sees the last megabyte at $300000 with the save RAM below it.
    {
        std::vector<std::uint8_t> tp(0x300000, 0x00);
        std::memcpy(&tp[0x100], "SEGA GENESIS    ", 16);
        std::memcpy(&tp[0x180], "GM T-172116-00", 14);
        put32(tp, 0x000, 0x00FFFF00);
        put32(tp, 0x004, 0x00000300);
        put32(tp, 0x1A0, 0x00000000);
        put32(tp, 0x1A4, 0x003FFFFF);
        tp[0x300] = 0x60;  // BRA.S *
        tp[0x301] = 0xFE;
        tp[0x1FFFFE] = 0x11;  // the end of the first 2MB
        tp[0x1FFFFF] = 0x22;
        tp[0x200000] = 0x33;  // the start of the last megabyte
        tp[0x200001] = 0x44;
        tp[0x2FFFFE] = 0x55;  // and its end
        tp[0x2FFFFF] = 0x66;
        const auto tp_path = write_rom("genx_triple_play_test.md", tp);
        Genesis cart;
        check(cart.load_rom(tp_path).loaded, "3MB Triple Play-shaped image loads");
        check(cart.read16(0x1FFFFE) == 0x1122, "the first 2MB stay at $000000");
        check(cart.read16(0x300000) == 0x3344 && cart.read16(0x3FFFFE) == 0x5566,
              "the last megabyte is at $300000");
        check(cart.read16(0x200000) == 0xFFFF && cart.read16(0x280000) == 0xFFFF,
              "...and nothing of it below, where the save RAM is");
        std::filesystem::remove(tp_path);

        auto other = tp;  // another game of the same shape is left flat
        std::memcpy(&other[0x180], "GM T-999999-00", 14);
        const auto other_path = write_rom("genx_triple_play_other.md", other);
        Genesis flat;
        check(flat.load_rom(other_path).loaded && flat.read16(0x200000) == 0x3344,
              "...but only for the two Triple Play serials");
        std::filesystem::remove(other_path);
    }

    std::printf("%s (%d failure%s)\n", failures == 0 ? "PASS" : "FAIL", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
