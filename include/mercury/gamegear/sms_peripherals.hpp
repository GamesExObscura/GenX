#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace mercury::gamegear {

// What can sit in a Master System's controller port 1 besides the ordinary
// pad. (A Game Gear has no controller ports; these only mean anything when a
// Master System cartridge is running.)
//
//   Light Phaser - the trigger is TL (button 1). The light sensor pulls TH low
//     while the beam passes near where the gun points, and the VDP latches its
//     H counter on that edge; the game reads the latch to find the shot.
//   Paddle Control - the Japanese HPD-200. Eight bits of position sent four
//     at a time on the direction lines, with TR low for the low nibble; the
//     button is TL.
//   Sports Pad - the trackball (issue #43). The ball's movement, eight bits
//     per axis, sent four bits at a time on the direction lines; every edge
//     the game drives on TH steps to the next nibble (X high, X low, Y high,
//     Y low). Buttons 1 and 2 are TL and TR.
// sports_pad is appended so the values already in use keep their numbers.
enum class SmsPeripheral : std::uint8_t { control_pad, light_phaser, paddle, sports_pad };

struct SmsCartridgeDevice {
    SmsPeripheral peripheral = SmsPeripheral::control_pad;
    // The H counter the Phaser's latch lands on, minus half the aimed X: the
    // delay between the beam passing the sight and the latch, in counter
    // steps. Most games are made for 20; two expect 16.
    int phaser_x_offset = 20;
    // One ROM with a gun game and a pad game in it: Hang-On / Safari Hunt, the
    // cartridge and the BIOS (issue #86). Its first screen starts Hang-On with
    // the pad's button 2 and Safari Hunt with the gun's trigger, so with the
    // gun in, the pad's directions and button 2 still answer. A player would
    // swap the plug over; nothing in Safari Hunt reads those lines.
    bool pad_beside_phaser = false;
    // Made for a European 50Hz console and refusing a 60Hz one in code (issue
    // #12): run it on PAL timing. The header can't say so - "export" covers
    // both.
    bool needs_pal = false;
    // Made for a console whose BIOS runs first, and relying on the VDP state
    // the BIOS hands over - frame interrupts on - instead of setting the VDP
    // up itself before waiting for one (issue #38).
    bool needs_bios_vdp = false;
    // Made for a JAPANESE console and refusing an export one (issue #42):
    // port $00 bit 6 reads 0. Filled in for Game Gear cartridges too - see
    // needs_japanese_console.
    bool needs_japanese_console = false;
};

// Does this cartridge (Game Gear or Master System) only work on a Japanese
// console? By CRC32, like the rest.
[[nodiscard]] bool needs_japanese_console(const std::vector<std::uint8_t>& rom) noexcept;

[[nodiscard]] std::uint32_t crc32(const std::uint8_t* data, std::size_t size) noexcept;

// The device a Master System cartridge was made for, by the CRC32 of its ROM.
// Every other cartridge gets the control pad.
[[nodiscard]] SmsCartridgeDevice sms_device_for_rom(const std::vector<std::uint8_t>& rom) noexcept;

}  // namespace mercury::gamegear
