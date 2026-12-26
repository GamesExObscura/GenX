// Where a Menacer game thinks the gun points (issue #83).
//
// Every one of these games turns the beam position into a pixel by a rule of
// its own, and the port has to run that rule backwards. A rule that is a little
// off is invisible from the outside - the game takes the gun, and the shots
// land beside the pointer - so the round trip is pinned here: aim, take the
// counter value the game would be handed, do the game's own sum, and see
// whether the same pixel comes back.

#include "mercury/genesis/genesis.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace {

using mercury::genesis::ControllerPort;
using mercury::genesis::Genesis;
using Kind = mercury::genesis::ControllerPort::Kind;

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("%-4s %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) {
        ++failures;
    }
}

// A program that stands still, under the title the game is known by.
bool load(Genesis& machine, const char* title) {
    std::vector<std::uint8_t> rom(0x80000, 0x00);
    rom[1] = 0xFF;  // stack at $FFFF00
    rom[2] = 0xFF;
    rom[6] = 0x03;  // entry at $000300: BRA.S *
    rom[0x300] = 0x60;
    rom[0x301] = 0xFE;
    std::memset(&rom[0x100], ' ', 0x100);
    std::memcpy(&rom[0x100], "SEGA GENESIS", 12);
    std::memcpy(&rom[0x150], title, std::strlen(title));
    const auto path = std::filesystem::temp_directory_path() / "genx_menacer_test.md";
    {
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(rom.data()), static_cast<std::streamsize>(rom.size()));
    }
    const bool loaded = machine.load_rom(path).loaded;
    std::filesystem::remove(path);
    return loaded;
}

// The counter's value back to a step along the line: contiguous, then the jump.
int step_of(std::uint32_t h, bool wide) {
    const int last = wide ? 0xB6 : 0x93;
    const int after = wide ? 0xE5 : 0xE9;
    return static_cast<int>(h) <= last ? static_cast<int>(h) : static_cast<int>(h) - after + last + 1;
}

// The furthest any aim across the picture comes back from where it was put.
int worst_miss(ControllerPort& port, bool wide, double step, double start, int jump) {
    const int width = wide ? 320 : 256;
    const int steps = wide ? 210 : 171;
    int worst = 0;
    for (int x = 0; x < width; ++x) {
        port.set_aim(static_cast<std::uint32_t>(x), 100, true);
        int at = step_of(port.light_gun_h(wide), wide);
        if (at * step - start < -4) {
            at += steps;  // round the end of the line
        }
        const int last = wide ? 0xB6 : 0x93;
        const double back = at * step - start + (at > last && at < steps ? jump : 0);
        const int miss = std::abs(static_cast<int>(back + 0.5) - x);
        worst = miss > worst ? miss : worst;
    }
    return worst;
}

// The raster line the gun answers on, or -1 for a frame without an answer.
int answering_line(Genesis& machine, std::uint32_t aim_y) {
    machine.port2().set_aim(100, aim_y, true);
    machine.run_frame();
    const auto before = machine.vdp().light_gun_latches();
    const auto frame = machine.vdp().frames_elapsed();
    while (machine.vdp().frames_elapsed() == frame) {
        (void)machine.step();
        if (machine.vdp().light_gun_latches() != before) {
            return static_cast<int>(machine.vdp().scanline());
        }
    }
    return -1;
}

}  // namespace

int main() {
    std::printf("Menacer alignment\n");
    {
        auto machine = std::make_unique<Genesis>();
        check(load(*machine, "T2 ; THE ARCADE GAME"), "a cartridge with T2's title loads");
        machine->port2().set_kind(Kind::menacer);
        check(worst_miss(machine->port2(), true, 2.229, 296, 0) <= 2,
              "T2: every aim across comes back within two pixels");
        check(answering_line(*machine, 100) == 92, "T2: the gun answers eight lines early");
        check(answering_line(*machine, 5) == 0, "T2: an aim near the top answers on the first line");

        machine->port2().set_kind(Kind::justifier);
        machine->port2().set_gun2_present(false);
        check(answering_line(*machine, 100) == 100, "a Justifier answers on the line it is aimed at");
        machine->port2().set_aim(0, 100, true);
        check(machine->port2().light_gun_h(true) == ControllerPort::kDefaultHOffsetWide,
              "and keeps its own origin whatever game is in");
    }
    {
        auto machine = std::make_unique<Genesis>();
        check(load(*machine, "MENACER"), "a cartridge with the 6-Game Cartridge's title loads");
        machine->port2().set_kind(Kind::menacer);
        check(worst_miss(machine->port2(), true, 2.255, 186, 0) <= 2,
              "Menacer 6-Game Cartridge: every aim across comes back within two pixels");
        check(answering_line(*machine, 100) == 100, "and the lines are the lines");
        check(answering_line(*machine, 223) == 223, "down to the last one");
        check(answering_line(*machine, 224) == -1, "below the picture there is nothing to see");
    }
    {
        auto machine = std::make_unique<Genesis>();
        check(load(*machine, "WHO SHOT JOHNNY ROCK?"), "a title with Johnny Rock's rule loads");
        machine->port2().set_kind(Kind::menacer);
        check(answering_line(*machine, 100) == 129, "a game that reads low is answered lower down");
        check(answering_line(*machine, 210) == 223, "but never from below the picture");
    }
    {
        // Mad Dog McCree: 256 wide, and the counter's jump inside the picture.
        ControllerPort port;
        port.set_kind(Kind::menacer);
        port.set_menacer_alignment({96, 2000, 0, 10});
        // Ten pixels at the jump are out of the game's reach: six at the most
        // from the nearer side.
        check(worst_miss(port, false, 2.0, 96, 10) <= 6, "the picture carries on across the jump");
        port.set_aim(230, 100, true);
        check(step_of(port.light_gun_h(false), false) * 2 - 96 + 10 == 230,
              "and is exact again on the far side");

        port.set_light_gun_h_offset(64);
        port.set_aim(0, 100, true);
        check(port.light_gun_h(false) == 64, "a calibration tool can put a fixed origin in its place");
        port.set_light_gun_h_offset(ControllerPort::kOwnAlignment);
        check(port.light_gun_h(false) == 48, "and hand it back to the game's own rule");
    }
    {
        // Corpse Killer's table carries straight on over the counter's jump:
        // in the plain Sega CD version, 256 wide, a quarter of the picture
        // lies beyond it (issue #83).
        auto machine = std::make_unique<Genesis>();
        check(load(*machine, "CORPSE KILLER"), "a title with Corpse Killer's rule loads");
        auto& port = machine->port2();
        port.set_kind(Kind::menacer);
        int worst = 0;
        for (int x = 0; x < 256; ++x) {
            port.set_aim(static_cast<std::uint32_t>(x), 100, true);
            const double back = static_cast<int>(port.light_gun_h(false)) * 2.25 - 146;
            worst = std::max(worst, std::abs(static_cast<int>(std::lround(back)) - x));
        }
        check(worst <= 2, "Corpse Killer: every aim across the narrow picture comes back within two pixels");
    }
    {
        // Swapping cartridges takes the last game's rule out again.
        auto machine = std::make_unique<Genesis>();
        check(load(*machine, "T2 ; THE ARCADE GAME") && load(*machine, "SOMETHING ELSE"),
              "another cartridge goes in after T2");
        machine->port2().set_kind(Kind::menacer);
        check(answering_line(*machine, 100) == 100, "and T2's eight lines are gone");
    }
    std::printf(failures == 0 ? "all passed\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
