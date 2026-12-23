// Sega's Team Player, pinned (issue #70): what the adapter says nibble by
// nibble, which port each kind of cartridge gets one in, and that a save state
// puts it back the way it was. And NBA Jam's save chip, which that game needs
// an answer from before it will start.

#include "mercury/genesis/genesis.hpp"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

using mercury::genesis::Button;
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

std::vector<std::uint8_t> image(const char* serial, const char* devices) {
    std::vector<std::uint8_t> rom(0x80000, 0x00);
    rom[1] = 0xFF;  // stack at $FFFF00
    rom[2] = 0xFF;
    rom[6] = 0x03;  // entry at $000300: BRA.S *
    rom[0x300] = 0x60;
    rom[0x301] = 0xFE;
    std::memset(&rom[0x100], ' ', 0x100);
    std::memcpy(&rom[0x100], "SEGA GENESIS", 12);
    std::memcpy(&rom[0x180], serial, std::strlen(serial));
    std::memcpy(&rom[0x190], devices, std::strlen(devices));
    return rom;
}

bool load(Genesis& machine, const std::vector<std::uint8_t>& rom) {
    const auto path = std::filesystem::temp_directory_path() / "genx_team_player_test.md";
    {
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(rom.data()), static_cast<std::streamsize>(rom.size()));
    }
    const bool loaded = machine.load_rom(path).loaded;
    std::filesystem::remove(path);
    return loaded;
}

// Read the adapter as the games do: TH high, TH low, then TR up and down with
// a nibble after each change. TL (bit 4) has to follow TR (bit 5).
std::string read_adapter(ControllerPort& port, int nibbles, bool& acknowledged) {
    std::string out;
    acknowledged = true;
    const auto take = [&] {
        const auto value = port.read_data();
        out += "0123456789ABCDEF"[value & 0x0F];
        acknowledged = acknowledged && ((value >> 4) & 1) == ((value >> 5) & 1);
    };
    port.write_control(0x60);
    port.write_data(0x60);
    take();
    port.write_data(0x20);
    take();
    for (int i = 2; i < nibbles; ++i) {
        port.write_data((i & 1) == 0 ? 0x00 : 0x20);
        take();
    }
    port.write_data(0x60);
    return out;
}

// NBA Jam's own way of writing: bit 0 is data, bit 1 the clock, a word each.
void chip(Genesis& machine, int data, int clock) {
    machine.write16(0x200000, static_cast<std::uint16_t>((clock << 1) | data));
}

// Start, the device address and the clock the chip answers on. What comes back
// while that clock is high.
std::uint16_t chip_answer(Genesis& machine, std::uint8_t device) {
    chip(machine, 1, 0);
    chip(machine, 1, 1);
    chip(machine, 0, 1);
    chip(machine, 0, 0);
    for (int bit = 7; bit >= 0; --bit) {
        const int data = (device >> bit) & 1;
        chip(machine, data, 0);
        chip(machine, data, 1);
        chip(machine, data, 0);
    }
    chip(machine, 1, 0);
    chip(machine, 1, 1);
    return machine.read16(0x200000);
}

}  // namespace

int main() {
    // --- the conversation ---
    {
        ControllerPort port;
        port.set_kind(Kind::team_player);
        bool acknowledged = false;
        // 3 F 0 0, four three-button pads, two nibbles of nothing held each.
        check(read_adapter(port, 16, acknowledged) == "3F000000FFFFFFFF", "four three-button pads, nothing held");
        check(acknowledged, "TL follows TR all the way");

        port.set_tap_pad(1, Kind::pad6);
        port.set_tap_pad(2, Kind::none);
        port.set_button(Button::start, true);
        port.set_tap_button(1, Button::left, true);
        port.set_tap_button(1, Button::mode, true);
        port.set_tap_button(2, Button::a, true);  // nobody there
        port.set_tap_button(3, Button::up, true);
        port.set_tap_button(3, Button::b, true);
        // Types 0 1 F 0. Pad 1: start. Pad 2: left, then mode. Pad 4: up, b.
        check(read_adapter(port, 15, acknowledged) == "3F0001F0F7BF7EE", "a six-button pad, an empty socket and held buttons");
        check(read_adapter(port, 15, acknowledged) == "3F0001F0F7BF7EE", "...and the same when it is read again");
        check(port.tap_completions() == 3, "every read got to the last pad");
    }

    // --- which games get one ---
    {
        const auto port_of = [](const char* serial, const char* devices) {
            return Genesis::team_player_port_of(image(serial, devices));
        };
        check(port_of("GM T-000000-00", "J") == 0, "no adapter for a game that lists only the pad");
        check(port_of("GM T-000000-00", "J6") == 0, "...or the six-button pad");
        check(port_of("GM T-000000-00", "J4") == 1, "port 1 for a game that lists the Team Player");
        check(port_of("GM T-000000-00", "J64") == 1, "...wherever in the list it is");
        check(port_of("GM T-000000-00", "4") == 0, "none without a pad in the list (Jeopardy!)");
        check(port_of("GM T-23056 -00", "J4") == 2 && port_of("GM MK-1234 -00", "J4") == 2,
              "port 2 for Columns III and ATP Tour");
        check(port_of("GM T-48123 -00", "J") == 1, "port 1 for Gauntlet IV, which does not list it");
        check(port_of("GM T-172196-00", "J4") == 0 && port_of("GM T-172176-00", "J4") == 0,
              "none for Madden 98 and NHL 98, which list it for nothing");
        check(Genesis::team_player_port_of({}) == 0, "none for no image at all");
    }

    // --- save states ---
    {
        const auto rom = image("GM T-000000-00", "J4");
        Genesis with;
        Genesis without;
        check(load(with, rom) && load(without, rom), "test cartridge loads twice");
        with.port1().set_kind(Kind::team_player);
        with.port2().set_kind(Kind::none);
        without.port1().set_kind(Kind::pad6);
        without.port2().set_kind(Kind::pad3);
        const auto in = with.save_state_blob();
        const auto out = without.save_state_blob();
        std::string error;
        check(without.load_state_blob(in, error) && without.port1().kind() == Kind::team_player &&
                  without.port2().kind() == Kind::none,
              "a state made with the adapter plugs it in");
        check(without.port1().tap_pad(0) == Kind::pad6 && without.port1().tap_pad(1) == Kind::pad3,
              "...with the two pads in its first sockets");
        check(without.load_state_blob(out, error) && without.port1().kind() == Kind::pad6 &&
                  without.port2().kind() == Kind::pad3,
              "a state made without it puts the pads back in the ports");
        without.port1().set_kind(Kind::pad3);
        without.port2().set_kind(Kind::menacer);
        check(without.load_state_blob(in, error) && without.port2().kind() == Kind::menacer,
              "a light gun stays where it is");
    }

    // --- NBA Jam's save chip ---
    {
        Genesis jam;
        check(load(jam, image("GM T-081326 01", "J4")), "an NBA Jam-shaped image loads");
        check((chip_answer(jam, 0xA0) & 0x0002) == 0, "its chip answers on bit 1");
        chip(jam, 1, 0);
        check((jam.read16(0x200000) & 0x0002) != 0, "...and lets go of the line afterwards");
        Genesis other;
        check(load(other, image("GM T-000000-00", "J")) && (chip_answer(other, 0xA0) & 0x0003) == 0x0002,
              "any other cartridge's answers on bit 0, as before");
    }

    std::printf("%s (%d failure%s)\n", failures == 0 ? "PASS" : "FAIL", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
