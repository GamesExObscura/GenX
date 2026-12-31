// The Game Gear / Master System VDP: when a line's sprites are settled.
//
// The VDP picks a line's sprites during the line above and fetches them at
// the end of it, so a write to the sprite settings (R1's size bits, R5, R6)
// late in a line belongs to the line after next, not the next one. Madou
// Monogatari I (issue #16) switches to its text box's sprite table and to
// 8x16 sprites from a line interrupt; its R1 write lands in the last few
// cycles of the line above the split, and taking it there drew the last line
// of Arle's picture with her own sprites at double height.

#include "mercury/gamegear/game_gear.hpp"
#include "mercury/gamegear/vdp.hpp"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

using mercury::gamegear::Vdp;

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("%-4s %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) {
        ++failures;
    }
}

void set_register(Vdp& vdp, unsigned index, unsigned value) {
    vdp.write_control(static_cast<std::uint8_t>(value));
    vdp.write_control(static_cast<std::uint8_t>(0x80 | index));
}

void set_vram_address(Vdp& vdp, unsigned address) {
    vdp.write_control(static_cast<std::uint8_t>(address & 0xFF));
    vdp.write_control(static_cast<std::uint8_t>(0x40 | ((address >> 8) & 0x3F)));
}

// The visible Game Gear rows begin on this scanline (43 blank lines, then the
// 24 lines of the 192 the Game Gear does not show).
constexpr unsigned kFirstVisibleScanline = 43 + 24;

// A machine with one red 8x8 sprite covering visible rows 6-13 in the table at
// $3F00 (R5 = FF), and an empty table at $3700 (R5 = EF).
void build_scene(Vdp& vdp) {
    vdp.reset();
    set_register(vdp, 0, 0x04);  // mode 4
    set_register(vdp, 1, 0x40);  // display on, 8x8 sprites
    set_register(vdp, 2, 0xFF);  // name table $3800 (all tile 0, transparent black)
    set_register(vdp, 5, 0xFF);  // sprite table $3F00
    set_register(vdp, 6, 0xFB);  // sprite patterns at $0000
    set_register(vdp, 10, 0xFF);

    set_vram_address(vdp, 0x0020);  // tile 1: every pixel colour 1
    for (int row = 0; row < 8; ++row) {
        vdp.write_data(0xFF);
        vdp.write_data(0x00);
        vdp.write_data(0x00);
        vdp.write_data(0x00);
    }
    set_vram_address(vdp, 0x3F00);  // table A: sprite 0 at line 30 (visible row 6), then the end marker
    vdp.write_data(29);
    vdp.write_data(0xD0);
    set_vram_address(vdp, 0x3F80);  // sprite 0: x 64 (visible column 16), tile 1
    vdp.write_data(64);
    vdp.write_data(1);
    set_vram_address(vdp, 0x3700);  // table B: empty
    vdp.write_data(0xD0);

    vdp.write_control(0x22);  // CRAM entry 17 (sprite colour 1) = red
    vdp.write_control(0xC0);
    vdp.write_data(0x0F);
    vdp.write_data(0x00);
}

bool red_at(const Vdp& vdp, unsigned row, unsigned column) {
    const auto& rgb = vdp.presented_frame_pixels();
    const auto index = (row * Vdp::kVisibleWidth + column) * 3;
    return index + 2 < rgb.size() && rgb[index] == 0xFF && rgb[index + 1] == 0x00 && rgb[index + 2] == 0x00;
}

// Switch to the empty table at the given cycle of the scanline that draws
// visible row 9, then run on past row 12.
void switch_table_during_row_9(Vdp& vdp, unsigned cycle) {
    build_scene(vdp);
    vdp.advance_cycles((kFirstVisibleScanline + 9) * Vdp::kCpuCyclesPerScanline + cycle);
    set_register(vdp, 5, 0xEF);
    vdp.advance_cycles(4 * Vdp::kCpuCyclesPerScanline);
}

}  // namespace

int main() {
    Vdp vdp;

    build_scene(vdp);
    vdp.advance_cycles((kFirstVisibleScanline + 14) * Vdp::kCpuCyclesPerScanline);
    check(red_at(vdp, 9, 16) && red_at(vdp, 10, 16), "the scene draws its sprite on rows 6-13");

    // Early in the line, the write is in time for the next line.
    switch_table_during_row_9(vdp, 100);
    check(red_at(vdp, 9, 16), "row 9 drawn before the write keeps its sprite");
    check(!red_at(vdp, 10, 16), "a write at cycle 100 empties row 10");

    // After the latch point, the next line's sprites are already settled.
    switch_table_during_row_9(vdp, Vdp::kSpriteLatchCycle + 4);
    check(red_at(vdp, 10, 16), "a write after the latch point leaves row 10 as it was");
    check(!red_at(vdp, 11, 16), "...and takes effect on row 11");

    // The sprite SIZE bit follows the same rule: 8x16 taken late in row 13's
    // line must not stretch the sprite onto row 14.
    build_scene(vdp);
    vdp.advance_cycles((kFirstVisibleScanline + 13) * Vdp::kCpuCyclesPerScanline + Vdp::kSpriteLatchCycle + 4);
    set_register(vdp, 1, 0x42);
    vdp.advance_cycles(3 * Vdp::kCpuCyclesPerScanline);
    check(!red_at(vdp, 14, 16), "8x16 written after the latch point does not reach row 14");
    check(red_at(vdp, 15, 16), "...and does reach row 15 (the sprite's second tile row)");

    // DOUBLE-SIZE SPRITES (issue #91, Virtua Fighter Animation's LARGE
    // fighters): R1 bit 0 makes every pattern pixel two wide and two high.
    build_scene(vdp);
    set_register(vdp, 1, 0x41);
    vdp.advance_cycles((kFirstVisibleScanline + 24) * Vdp::kCpuCyclesPerScanline);
    check(red_at(vdp, 6, 16) && red_at(vdp, 21, 31) && red_at(vdp, 21, 16) && red_at(vdp, 6, 31),
          "a double-size 8x8 sprite covers 16x16 pixels");
    check(!red_at(vdp, 5, 16) && !red_at(vdp, 22, 16) && !red_at(vdp, 6, 15) && !red_at(vdp, 6, 32),
          "...and no more than that");

    // Its pixels are doubled, not its pattern repeated: with only the left
    // half and the top row of the tile set, so is only that of the sprite.
    build_scene(vdp);
    set_vram_address(vdp, 0x0020);
    for (int row = 0; row < 8; ++row) {
        vdp.write_data(row == 0 ? 0xFF : 0xF0);
        vdp.write_data(0x00);
        vdp.write_data(0x00);
        vdp.write_data(0x00);
    }
    set_register(vdp, 1, 0x43);  // 8x16 as well: 16x32 pixels, tile 0 (empty) on top
    vdp.advance_cycles((kFirstVisibleScanline + 40) * Vdp::kCpuCyclesPerScanline);
    check(red_at(vdp, 22, 31) && red_at(vdp, 23, 31) && !red_at(vdp, 24, 24) && red_at(vdp, 24, 23) &&
              red_at(vdp, 37, 16) && !red_at(vdp, 38, 16) && !red_at(vdp, 21, 16),
          "a double-size 8x16 sprite covers 16x32, its second tile in the lower half");

    // TMS9918 GRAPHICS II ON THE MASTER SYSTEM (issue #46, F-16 Fighter):
    // with M4 off the VDP draws the SG-1000 modes, in fixed colours.
    {
        Vdp sms;
        sms.set_display_mode(Vdp::DisplayMode::master_system);
        sms.reset();
        set_register(sms, 0, 0x02);  // M3: Graphics II, M4 off
        set_register(sms, 1, 0x40);  // display on, 8x8 sprites
        set_register(sms, 2, 0x06);  // names at $1800
        set_register(sms, 3, 0xFF);  // colours at $2000
        set_register(sms, 4, 0x03);  // patterns at $0000
        set_register(sms, 5, 0x36);  // sprite table at $1B00
        set_register(sms, 6, 0x07);  // sprite patterns at $3800
        set_register(sms, 7, 0x04);  // backdrop: dark blue
        set_vram_address(sms, 0x1800);  // top-left character: 1
        sms.write_data(1);
        set_vram_address(sms, 0x1900);  // row 8 (the second section): 1
        sms.write_data(1);
        set_vram_address(sms, 0x0008);  // section 0, character 1, row 0
        sms.write_data(0xF0);
        set_vram_address(sms, 0x2008);  // its colours: white on dark red, then
        sms.write_data(0xF6);           // row 1 all transparent
        sms.write_data(0x00);
        set_vram_address(sms, 0x0808);  // section 1, character 1, row 0
        sms.write_data(0x0F);
        set_vram_address(sms, 0x2808);  // medium green on white
        sms.write_data(0x2F);
        set_vram_address(sms, 0x1B00);  // sprite 0: Y 99, X 40, pattern 2,
        sms.write_data(99);             // light red; then the end marker
        sms.write_data(40);
        sms.write_data(2);
        sms.write_data(0x09);
        sms.write_data(0xD0);
        set_vram_address(sms, 0x3810);  // sprite pattern 2: solid
        for (int row = 0; row < 8; ++row) {
            sms.write_data(0xFF);
        }
        sms.advance_cycles((43 + 112) * Vdp::kCpuCyclesPerScanline);
        const auto pixel = [&sms](unsigned row, unsigned column) {
            const auto& rgb = sms.presented_frame_pixels();
            const auto index = (row * Vdp::kMasterSystemWidth + column) * 3;
            return (static_cast<unsigned>(rgb[index]) << 16) | (static_cast<unsigned>(rgb[index + 1]) << 8) |
                   rgb[index + 2];
        };
        check(pixel(0, 0) == 0xFFFFFF, "Graphics II: a set pattern bit is the foreground (white)");
        check(pixel(0, 4) == 0x550000, "...a clear bit the background (dark red)");
        check(pixel(1, 0) == 0x000055, "...colour 0 shows the backdrop (dark blue)");
        check(pixel(64, 0) == 0xFFFFFF && pixel(64, 4) == 0x00AA00,
              "the second section takes its own patterns and colours");
        check(pixel(99, 40) == 0x000055 && pixel(100, 40) == 0xFF0000,
              "a sprite's first row is the line after its Y, in its own colour");
    }

    // A VERSION 4 SAVE STATE STILL LOADS. Version 5 appended the 3-byte sprite
    // latch; a file from before it is the same bytes without them, and the
    // live registers stand in for the latch.
    {
        const auto rom_path = std::filesystem::temp_directory_path() / "genx_gg_vdp_tests.gg";
        {
            std::ofstream rom(rom_path, std::ios::binary);
            const std::vector<char> nops(32 * 1024, 0);
            rom.write(nops.data(), static_cast<std::streamsize>(nops.size()));
        }
        mercury::gamegear::GameGear machine;
        const bool loaded = machine.load_rom(rom_path).ok;
        check(loaded, "test cartridge loads");
        if (loaded) {
            machine.reset();
            for (int i = 0; i < 20000; ++i) {
                (void)machine.step();
            }
            const auto current = machine.save_state_blob();
            auto version4 = current;
            version4.resize(version4.size() - 3);
            const std::uint32_t four = 4;
            std::memcpy(version4.data() + 4, &four, sizeof(four));

            mercury::gamegear::GameGear other;
            (void)other.load_rom(rom_path);
            other.reset();
            std::string error;
            check(other.load_state_blob(version4, error), "a version 4 state (no sprite latch) loads");
            check(other.save_state_blob() == current, "...and comes back as the same machine");
        }
        std::error_code ec;
        std::filesystem::remove(rom_path, ec);
    }

    std::printf("\n%s\n", failures == 0 ? "all Game Gear VDP checks passed" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
