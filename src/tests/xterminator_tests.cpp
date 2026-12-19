// The X-Terminator Game Gear cheat device (issue #62), at the cartridge port.
//
// A made-up 8KB program stands in for the real one (which is checked end to
// end with gg_probe and tests\issues62_64\xterm_code.ps1). This pins:
//   - power on: the device answers - its program over the whole cartridge
//     space, its own RAM at $2000-$3FFF, its RESET button in $0007 bit 0 -
//     and cartridge writes outside its RAM go nowhere;
//   - a read of $0038 hands over: NORMAL to the game (or the device while
//     RESET is held), ACTION swapping sides on every read;
//   - the $FFFC-$FFFF registers reach the game's mapper whichever side answers;
//   - a state brings back its side and its RAM; reset starts it over;
//   - an ordinary cartridge is not touched by any of it.

#include "mercury/core/save_state.hpp"
#include "mercury/gamegear/cartridge.hpp"

#include <cstdio>
#include <vector>

namespace {

using mercury::gamegear::Cartridge;

int failures = 0;

void check(const char* what, bool ok) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) {
        ++failures;
    }
}

void check_byte(const char* what, unsigned actual, unsigned expected) {
    if (actual != expected) {
        std::printf("FAIL %-62s got %02X, expected %02X\n", what, actual, expected);
        ++failures;
        return;
    }
    std::printf("ok   %-62s %02X\n", what, actual);
}

// The device's program: $A5 everywhere, a NOP at $0038, $FF at $0007, and
// $C3 at $0039 so the two sides are told apart at the vector.
std::vector<std::uint8_t> make_program() {
    std::vector<std::uint8_t> program(8 * 1024, 0xA5);
    program[0x0007] = 0xFF;
    program[0x0038] = 0x00;
    program[0x0039] = 0xC3;
    program[0x1FFF] = 0x5A;
    return program;
}

// A 128KB game: every byte of 16KB bank n reads $10 + n.
mercury::core::RomImage make_game() {
    mercury::core::RomImage image;
    image.bytes.resize(8 * 16 * 1024);
    for (std::size_t i = 0; i < image.bytes.size(); ++i) {
        image.bytes[i] = static_cast<std::uint8_t>(0x10 + i / (16 * 1024));
    }
    return image;
}

Cartridge device_with_game() {
    Cartridge cart;
    cart.attach_xterminator(make_program());
    cart.insert_game(make_game());
    return cart;
}

void test_power_on() {
    Cartridge cart;
    check("an empty program is refused", !cart.attach_xterminator({}));
    check("a made-up program goes in", cart.attach_xterminator(make_program()));
    check("it is an X-Terminator", cart.has_xterminator());
    check("with an empty slot", !cart.has_game());
    check("and counts as loaded", cart.loaded());
    check("switch starts on NORMAL", !cart.xterminator_action());
    check("it answers first", cart.xterminator_active());
    check_byte("$0000 is its program", cart.read(0x0000), 0xA5);
    check_byte("$1FFF is its program's last byte", cart.read(0x1FFF), 0x5A);
    check_byte("$5FFF mirrors it", cart.read(0x5FFF), 0x5A);
    check_byte("$2000 is its RAM (blank)", cart.read(0x2000), 0x00);
    cart.write(0x2000, 0x12);
    cart.write(0x3FFF, 0x34);
    check_byte("$2000 keeps a write", cart.read(0x2000), 0x12);
    check_byte("$3FFF keeps a write", cart.read(0x3FFF), 0x34);
    cart.write(0x0000, 0x77);
    cart.write(0x4000, 0x77);
    check_byte("a write to its program goes nowhere", cart.read(0x0000), 0xA5);
    check_byte("$0007 bit 0 set: RESET not held", cart.read(0x0007), 0xFF);
    cart.set_xterminator_reset(true);
    check_byte("$0007 bit 0 clear: RESET held", cart.read(0x0007), 0xFE);
    cart.set_xterminator_reset(false);

    // NORMAL with nothing in the slot: the game side is an open bus.
    check_byte("NORMAL: $0038 hands over (empty slot reads FF)", cart.read(0x0038), 0xFF);
    check("...and the game side answers now", !cart.xterminator_active());
    check_byte("...$2000 too (no RAM there)", cart.read(0x2000), 0xFF);
}

void test_normal() {
    auto cart = device_with_game();
    check("the game is in", cart.has_game());
    check_byte("before $0038: $0000 is still the device", cart.read(0x0000), 0xA5);
    check_byte("NORMAL: reading $0038 returns the GAME's byte", cart.read(0x0038), 0x10);
    check_byte("...then $0000 is the game", cart.read(0x0000), 0x10);
    check_byte("...and $8000 its bank 2", cart.read(0x8000), 0x12);
    cart.write(0x2000, 0x99);
    check_byte("a write to $2000 goes to the game (ROM: no change)", cart.read(0x2000), 0x10);
    check_byte("NORMAL: $0038 again stays on the game", cart.read(0x0038), 0x10);
    cart.set_xterminator_reset(true);
    check_byte("RESET held: $0038 hands back to the device (its NOP)", cart.read(0x0038), 0x00);
    check_byte("...and $0039 is its code", cart.read(0x0039), 0xC3);
    check_byte("...with its RAM still as it was", cart.read(0x2000), 0x00);
    cart.set_xterminator_reset(false);
    check_byte("RESET let go: the next $0038 is the game's", cart.read(0x0038), 0x10);
}

void test_action() {
    auto cart = device_with_game();
    cart.set_xterminator_action(true);
    cart.write(0x20A1, 0x45);
    check_byte("ACTION: the first $0038 swaps to the game", cart.read(0x0038), 0x10);
    check_byte("ACTION: the next swaps back to the device", cart.read(0x0038), 0x00);
    check_byte("...whose RAM kept the code byte", cart.read(0x20A1), 0x45);
    check_byte("ACTION: and the next to the game again", cart.read(0x0038), 0x10);
    cart.set_xterminator_reset(true);
    check_byte("ACTION ignores RESET at $0038: swaps to the device", cart.read(0x0038), 0x00);
    check_byte("...where $0007 shows RESET held", cart.read(0x0007) & 1u, 0x00);
}

void test_mapper_passes_through() {
    auto cart = device_with_game();
    cart.write(0xFFFF, 5);
    check("the device still answers after a $FFFF write", cart.xterminator_active());
    check_byte("$8000 is still the device while it answers", cart.read(0x8000), 0xA5);
    (void)cart.read(0x0038);
    check_byte("$FFFF written while the device answered reached the game", cart.read(0x8000), 0x15);
    cart.write(0xFFFE, 3);
    check_byte("$FFFE on the game side picks bank 3 at $4000", cart.read(0x4000), 0x13);
}

void test_state_and_reset() {
    auto cart = device_with_game();
    cart.set_xterminator_action(true);
    cart.write(0x2345, 0x67);
    (void)cart.read(0x0038);  // to the game

    std::vector<std::uint8_t> blob;
    mercury::core::StateWriter writer(blob);
    cart.visit_state(writer);
    cart.visit_xterminator_state(writer);

    auto copy = device_with_game();
    copy.set_xterminator_action(true);
    mercury::core::StateReader reader(blob.data(), blob.size());
    copy.visit_state(reader);
    copy.visit_xterminator_state(reader);
    check("state read back cleanly", reader.ok());
    check("the state brings back the game side", !copy.xterminator_active());
    check_byte("...and the game answers", copy.read(0x0000), 0x10);
    (void)copy.read(0x0038);  // ACTION: back to the device
    check_byte("...and its RAM", copy.read(0x2345), 0x67);

    copy.reset();
    check("reset: the device answers again", copy.xterminator_active());
    check_byte("reset: its RAM is blank (a cold start)", copy.read(0x2345), 0x00);
    check("reset keeps the switch", copy.xterminator_action());

    copy.insert_game({});
    check("taking the game out leaves the slot empty", !copy.has_game());
    check("...with the device still there", copy.has_xterminator());
}

void test_ordinary_cartridge() {
    Cartridge cart;
    cart.load(make_game());
    check("an ordinary cartridge has no X-Terminator", !cart.has_xterminator());
    check_byte("its $0038 reads the same twice (1)", cart.read(0x0038), 0x10);
    check_byte("its $0038 reads the same twice (2)", cart.read(0x0038), 0x10);
    check_byte("its $2000 is its ROM", cart.read(0x2000), 0x10);
    check("8KB of FF is not an X-Terminator", !Cartridge::is_xterminator(std::vector<std::uint8_t>(8192, 0xFF)));
    check("the wrong size is not an X-Terminator", !Cartridge::is_xterminator(std::vector<std::uint8_t>(16384, 0x00)));

    // Loading an ordinary game after an X-Terminator drops the device.
    Cartridge reused;
    reused.attach_xterminator(make_program());
    reused.load(make_game());
    check("an ordinary load after an X-Terminator drops it", !reused.has_xterminator());
    check_byte("...and reads the game at $0000", reused.read(0x0000), 0x10);
}

}  // namespace

int main() {
    test_power_on();
    test_normal();
    test_action();
    test_mapper_passes_through();
    test_state_and_reset();
    test_ordinary_cartridge();
    std::printf("%s (%d failure%s)\n", failures == 0 ? "PASS" : "FAIL", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
