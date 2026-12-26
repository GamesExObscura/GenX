// The serial save chips and the boards they sit on, pinned. Each board puts the
// chip's two pins somewhere else and each kind of chip is told an address in its
// own way; get either wrong and a game's save is filed somewhere it will never
// be read back from. Plus what a save has to survive: RESET, a power cycle, a
// save state - and what it must not: another cartridge going in.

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

void check(bool ok, const std::string& what) {
    std::printf("%-4s %s\n", ok ? "ok" : "FAIL", what.c_str());
    if (!ok) {
        ++failures;
    }
}

bool load(Genesis& machine, const char* serial, bool declares_ram = false) {
    std::vector<std::uint8_t> rom(0x80000, 0x00);
    rom[1] = 0xFF;  // stack at $FFFF00
    rom[2] = 0xFF;
    rom[6] = 0x03;  // entry at $000300: BRA.S *
    rom[0x300] = 0x60;
    rom[0x301] = 0xFE;
    std::memset(&rom[0x100], ' ', 0x100);
    std::memcpy(&rom[0x100], "SEGA GENESIS", 12);
    std::memcpy(&rom[0x180], serial, std::strlen(serial));
    if (declares_ram) {
        static constexpr std::uint8_t kRam[12] = {'R', 'A', 0xF8, 0x20, 0x00, 0x20, 0x00, 0x01, 0x00, 0x20, 0x3F, 0xFF};
        std::memcpy(&rom[0x1B0], kRam, sizeof(kRam));
    }
    const auto path = std::filesystem::temp_directory_path() / "genx_save_chip_test.md";
    {
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(rom.data()), static_cast<std::streamsize>(rom.size()));
    }
    const bool loaded = machine.load_rom(path).loaded;
    std::filesystem::remove(path);
    return loaded;
}

// Sonic & Knuckles with another cartridge plugged into the top of it.
bool load_locked_on(Genesis& machine, const char* serial) {
    std::vector<std::uint8_t> rom(0x400000, 0x00);
    rom[1] = 0xFF;
    rom[2] = 0xFF;
    rom[6] = 0x03;
    rom[0x300] = 0x60;
    rom[0x301] = 0xFE;
    std::memcpy(&rom[0x100], "SEGA GENESIS", 12);
    std::memcpy(&rom[0x180], serial, std::strlen(serial));
    static constexpr std::uint8_t kRam[12] = {'R', 'A', 0xF8, 0x20, 0x00, 0x20, 0x00, 0x01, 0x00, 0x20, 0x03, 0xFF};
    std::memcpy(&rom[0x2001B0], kRam, sizeof(kRam));
    rom[0x200011] = 0x5C;
    const auto path = std::filesystem::temp_directory_path() / "genx_lock_on_test.md";
    {
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(rom.data()), static_cast<std::streamsize>(rom.size()));
    }
    const bool loaded = machine.load_rom(path).loaded;
    std::filesystem::remove(path);
    return loaded;
}

// A 4MB cartridge whose header puts save memory over its own ROM, with or
// without an instruction in it that names the register to switch it.
bool load_ram_over_rom(Genesis& machine, bool names_switch) {
    std::vector<std::uint8_t> rom(0x400000, 0x00);
    rom[1] = 0xFF;
    rom[2] = 0xFF;
    rom[6] = 0x03;
    rom[0x300] = 0x60;
    rom[0x301] = 0xFE;
    std::memcpy(&rom[0x100], "SEGA SSF", 8);
    static constexpr std::uint8_t kRam[12] = {'R', 'A', 0xF8, 0x20, 0x00, 0x20, 0x00, 0x01, 0x00, 0x20, 0x0F, 0xFF};
    std::memcpy(&rom[0x1B0], kRam, sizeof(kRam));
    if (names_switch) {
        static constexpr std::uint8_t kMove[8] = {0x13, 0xFC, 0x00, 0x01, 0x00, 0xA1, 0x30, 0xF1};
        std::memcpy(&rom[0x310], kMove, sizeof(kMove));
    }
    rom[0x200011] = 0x5C;
    const auto path = std::filesystem::temp_directory_path() / "genx_ram_over_rom_test.md";
    {
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(rom.data()), static_cast<std::streamsize>(rom.size()));
    }
    const bool loaded = machine.load_rom(path).loaded;
    std::filesystem::remove(path);
    return loaded;
}

// How a game on each board moves the two lines and looks at the data line.
enum class Board { sega, ea, nba_jam, acclaim };
// How it says an address.
enum class Address { seven_bits, one_byte, paged, two_bytes };

struct Bus {
    Genesis& machine;
    Board board;

    void lines(int data, int clock) {
        switch (board) {
            case Board::sega:
                machine.write8(0x200001, static_cast<std::uint8_t>((clock << 1) | data));
                break;
            case Board::ea:
                machine.write16(0x200000, static_cast<std::uint16_t>((data << 7) | (clock << 6)));
                break;
            case Board::nba_jam:
                machine.write16(0x200000, static_cast<std::uint16_t>((clock << 1) | data));
                break;
            case Board::acclaim:
                machine.write8(0x200001, static_cast<std::uint8_t>(data));
                machine.write8(0x200000, static_cast<std::uint8_t>(clock));
                break;
        }
    }
    int look() {
        switch (board) {
            case Board::ea: return (machine.read16(0x200000) >> 7) & 1;
            case Board::nba_jam: return (machine.read16(0x200000) >> 1) & 1;
            default: return machine.read8(0x200001) & 1;
        }
    }
    void start() { lines(1, 0); lines(1, 1); lines(0, 1); lines(0, 0); }
    void stop() { lines(0, 0); lines(0, 1); lines(1, 1); }
    bool send(int byte) {
        for (int bit = 7; bit >= 0; --bit) {
            const int data = (byte >> bit) & 1;
            lines(data, 0); lines(data, 1); lines(data, 0);
        }
        lines(1, 0); lines(1, 1);
        const bool acknowledged = look() == 0;
        lines(1, 0);
        return acknowledged;
    }
    int receive(bool more) {
        int byte = 0;
        for (int bit = 0; bit < 8; ++bit) {
            lines(1, 0); lines(1, 1);
            byte = (byte << 1) | look();
            lines(1, 0);
        }
        const int data = more ? 0 : 1;
        lines(data, 0); lines(data, 1); lines(data, 0);
        return byte;
    }
};

bool say_address(Bus& bus, Address kind, int cell) {
    switch (kind) {
        case Address::seven_bits: return true;
        case Address::one_byte: return bus.send(0xA0) && bus.send(cell);
        case Address::paged: return bus.send(0xA0 | ((cell >> 7) & 0x0E)) && bus.send(cell & 0xFF);
        case Address::two_bytes: return bus.send(0xA0) && bus.send((cell >> 8) & 0x1F) && bus.send(cell & 0xFF);
    }
    return false;
}

bool store(Bus& bus, Address kind, int cell, int first, int second) {
    bus.start();
    bool ok = kind == Address::seven_bits ? bus.send(cell << 1) : say_address(bus, kind, cell);
    ok = bus.send(first) && ok;
    ok = bus.send(second) && ok;
    bus.stop();
    return ok;
}

int fetch(Bus& bus, Address kind, int cell) {
    bus.start();
    if (kind == Address::seven_bits) {
        bus.send((cell << 1) | 1);
    } else {
        say_address(bus, kind, cell);
        bus.start();
        bus.send(0xA1 | (kind == Address::paged ? (cell >> 7) & 0x0E : 0));
    }
    const int first = bus.receive(true);
    const int second = bus.receive(false);
    bus.stop();
    return (first << 8) | second;
}

struct Cart {
    const char* name;
    const char* serial;
    Board board;
    Address address;
    int size;
};

constexpr Cart kCarts[] = {
    {"Wonder Boy in Monster World", "GM G-4060  -00", Board::sega, Address::seven_bits, 128},
    {"Rings of Power", "GM T-50176 -00", Board::ea, Address::seven_bits, 128},
    {"NBA Jam", "GM T-081326 01", Board::nba_jam, Address::one_byte, 256},
    {"NFL Quarterback Club 96", "GM T-081586-00", Board::acclaim, Address::paged, 2048},
    {"College Slam", "GM T-81576 -00", Board::acclaim, Address::two_bytes, 8192},
    {"a cartridge nobody listed", "GM T-000000-00", Board::sega, Address::one_byte, 256},
};

}  // namespace

int main() {
    for (const auto& cart : kCarts) {
        const std::string name = cart.name;
        Genesis machine;
        if (!load(machine, cart.serial)) {
            check(false, name + ": loads");
            continue;
        }
        Bus bus{machine, cart.board};
        const int last = cart.size - 2;
        const int middle = cart.size / 2 + 5;
        check(store(bus, cart.address, 3, 0x12, 0xA5) && store(bus, cart.address, middle, 0x5A, 0x34) &&
                  store(bus, cart.address, last, 0xC3, 0x7E),
              name + ": the chip acknowledges every byte");
        const auto all_there = [&] {
            return fetch(bus, cart.address, 3) == 0x12A5 && fetch(bus, cart.address, middle) == 0x5A34 &&
                   fetch(bus, cart.address, last) == 0xC37E;
        };
        check(all_there(), name + ": ...and gives each one back from where it was put");
        if (std::string(cart.serial).find("000000") != std::string::npos) {
            continue;  // no save file for a chip that is only guessed at
        }
        const auto file = machine.battery_snapshot();
        check(machine.battery_is_eeprom() && static_cast<int>(file.size()) == cart.size && file[3] == 0x12 &&
                  file[static_cast<std::size_t>(last)] == 0xC3,
              name + ": the save file is the chip");
        machine.soft_reset();
        const bool after_reset = all_there();
        machine.reset();
        check(after_reset && all_there(), name + ": RESET and a power cycle leave it alone");

        const auto state = machine.save_state_blob();
        store(bus, cart.address, last, 0x00, 0x00);
        std::string error;
        check(machine.load_state_blob(state, error) && all_there(), name + ": a save state holds all of it");

        if (cart.size > 256) {
            // A state from before GenX knew the chip: made with nothing saved,
            // and without the media bit that says the whole chip is in it.
            Genesis before;
            load(before, cart.serial);
            auto old_state = before.save_state_blob();
            old_state[14] &= static_cast<std::uint8_t>(~Genesis::kMediaLargeSaveChip);
            check(machine.load_state_blob(old_state, error) && all_there(),
                  name + ": an older GenX's save state leaves the save alone");
            check(machine.battery_snapshot() == file, name + ": ...every byte of it");
        }

        Genesis next;
        load(next, cart.serial);
        next.restore_battery(file);
        Bus other{next, cart.board};
        check(fetch(other, cart.address, middle) == 0x5A34, name + ": the file comes back on another day");
    }

    {
        Genesis machine;
        load(machine, "GM T-111111-00", true);
        machine.write8(0x200011, 0x77);
        check(machine.read8(0x200011) == 0x77, "ordinary save memory works");
        load(machine, "GM T-222222-00", true);
        check(machine.read8(0x200011) == 0xFF, "...and does not show up in the next cartridge");
        load(machine, "GM T-50286 -00");
        machine.write8(0x200005, 0x12);
        check(machine.read8(0x200005) == 0x12, "Buck Rogers has the memory its header leaves out");
    }

    {
        Genesis machine;
        load_locked_on(machine, "GM MK-1563 -00");
        check(machine.read8(0x200011) == 0x5C, "Sonic 3 & Knuckles: the top cartridge's ROM can be read");
        machine.write8(0xA130F1, 0x01);
        machine.write8(0x200011, 0x77);
        check(machine.read8(0x200011) == 0x77, "...and its save memory is there once it is asked for");
        machine.write8(0xA130F1, 0x00);
        check(machine.read8(0x200011) == 0x5C, "...and out of the way again after");
        load_locked_on(machine, "GM T-111111-00");
        machine.write8(0xA130F1, 0x01);
        machine.write8(0x200011, 0x77);
        check(machine.read8(0x200011) == 0x5C, "...which no other 4MB cartridge gets");
    }

    {
        // Issue #81: Sonic Robo Blast 32X adds up its whole ROM before it has
        // touched the register.
        Genesis machine;
        load_ram_over_rom(machine, true);
        check(machine.read8(0x200011) == 0x5C, "save memory over ROM: the ROM shows first");
        machine.write8(0xA130F1, 0x01);
        machine.write8(0x200011, 0x77);
        check(machine.read8(0x200011) == 0x77, "...the save memory once the game switches it in");
        machine.write8(0xA130F1, 0x00);
        check(machine.read8(0x200011) == 0x5C, "...and the ROM again after");
        load_ram_over_rom(machine, false);
        machine.write8(0x200011, 0x77);
        check(machine.read8(0x200011) == 0x77, "a game that never names the switch has its save memory from the start");
    }

    std::printf("%s (%d failure%s)\n", failures == 0 ? "PASS" : "FAIL", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
