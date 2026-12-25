// Action Replay codes into the Mega Drive's memory (issues #48, #90): which
// bytes one writes, and how the game's own reads settle an unclear one.

#include "mercury/genesis/genesis.hpp"

#include <cstdio>
#include <memory>

namespace {

int failures = 0;

void check_equal(const char* what, unsigned long actual, unsigned long expected) {
    if (actual != expected) {
        std::printf("FAIL %-60s got %04lX, expected %04lX\n", what, actual, expected);
        ++failures;
    }
}

using mercury::genesis::Genesis;

unsigned long bytes(Genesis& md, std::uint32_t address) {
    const auto& ram = md.work_ram();
    return static_cast<unsigned long>((ram[address & 0xFFFF] << 8) | ram[(address + 1) & 0xFFFF]);
}

void test_plain_shapes(Genesis& md) {
    md.write16(0xFFA056, 0x1234);
    md.cheat_poke(0xFFA057, 0x0064, true);
    check_equal("an odd address is one byte", bytes(md, 0xFFA056), 0x1264);
    check_equal("and reads back as one", md.cheat_peek(0xFFA057, 0x0064, true), 0x64);
    md.write16(0xFFF760, 0x1234);
    md.cheat_poke(0xFFF761, 0x6411, true);
    check_equal("an odd address with a whole word is the word around it", bytes(md, 0xFFF760), 0x6411);
    md.write16(0xFF0410, 0x1234);
    md.cheat_poke(0xFF0410, 0x63, false);
    check_equal("a two-digit value is a byte", bytes(md, 0xFF0410), 0x6334);
    md.cheat_poke(0xFF0420, 0xC350, true);
    check_equal("four digits are a word", bytes(md, 0xFF0420), 0xC350);
    md.write16(0xFF0000, 0x1111);
    md.cheat_poke(0x000000, 0x2222, true);
    check_equal("a cartridge address is not memory", bytes(md, 0xFF0000), 0x1111);
    check_equal("and says so", md.cheat_is_memory(0x01A3F0) ? 1 : 0, 0);
}

void test_word_until_shown_otherwise(Genesis& md) {
    md.write16(0xFF9000, 0x1234);
    md.cheat_poke(0xFF9000, 0x0009, true);
    check_equal("unread, it is the word it is written as", bytes(md, 0xFF9000), 0x0009);
    for (int frame = 0; frame < 100; ++frame) {
        (void)md.read16(0xFF9000);
        md.cheat_poke(0xFF9000, 0x0009, true);
    }
    check_equal("read as a word, it stays one", bytes(md, 0xFF9000), 0x0009);

    // A clock of 0:16, read a byte at a time.
    md.write16(0xFF9010, 0x0010);
    for (int frame = 0; frame < 100; ++frame) {
        md.cheat_poke(0xFF9010, 0x0009, true);
        (void)md.read8(0xFF9010);
        (void)md.read8(0xFF9011);
    }
    check_equal("a number of two bytes stays a word", bytes(md, 0xFF9010), 0x0009);

    // Read as a byte twice by a routine that copies it, and then as a word.
    md.write16(0xFF9030, 0x0000);
    for (int frame = 0; frame < 100; ++frame) {
        md.cheat_poke(0xFF9030, 0x0009, true);
        if (frame < 2) {
            (void)md.read8(0xFF9030);
        }
        (void)md.read16(0xFF9030);
    }
    check_equal("and one now and then read as a byte", bytes(md, 0xFF9030), 0x0009);

    md.write16(0xFF9020, 0x1234);
    for (int frame = 0; frame < 100; ++frame) {
        md.cheat_poke(0xFF9020, 0x0009, true);
        (void)md.read8(0xFF9021);
    }
    check_equal("only the byte after read, it stays a word", bytes(md, 0xFF9020), 0x0009);
}

void test_byte_when_the_game_says_so(Genesis& md) {
    // Three lives at $FF9416, something else of the game's at $FF9417.
    md.write16(0xFF9416, 0x0342);
    for (int frame = 0; frame < 3; ++frame) {
        md.cheat_poke(0xFF9416, 0x0009, true);
        (void)md.read8(0xFF9416);
    }
    md.cheat_poke(0xFF9416, 0x0009, true);
    check_equal("read only as a byte: nine lives, and its neighbour back", bytes(md, 0xFF9416), 0x0942);
    md.write8(0xFF9417, 0x43);
    md.write8(0xFF9416, 0x08);
    md.cheat_poke(0xFF9416, 0x0009, true);
    check_equal("and the neighbour is the game's from then on", bytes(md, 0xFF9416), 0x0943);

    // Two counters side by side, both read: rocks and boomerangs.
    md.write16(0xFF3EEE, 0x1402);
    for (int frame = 0; frame < 3; ++frame) {
        md.cheat_poke(0xFF3EEE, 0x0063, true);
        (void)md.read8(0xFF3EEE);
        (void)md.read8(0xFF3EEF);
    }
    check_equal("two counters: only the first", bytes(md, 0xFF3EEE), 0x6302);
    // The same, switched on before the game has put anything there.
    md.write16(0xFF3EFE, 0x0000);
    for (int frame = 0; frame < 3; ++frame) {
        md.cheat_poke(0xFF3EFE, 0x0063, true);
        (void)md.read8(0xFF3EFE);
        (void)md.read8(0xFF3EFF);
    }
    md.write8(0xFF3EFF, 0x05);
    md.cheat_poke(0xFF3EFE, 0x0063, true);
    check_equal("and from the start of the game", bytes(md, 0xFF3EFE), 0x6305);

    // The neighbour changing while the code still wrote the word.
    md.write16(0xFF9516, 0x0342);
    md.cheat_poke(0xFF9516, 0x0009, true);
    md.write8(0xFF9517, 0x77);
    md.cheat_poke(0xFF9516, 0x0009, true);
    (void)md.read8(0xFF9516);
    (void)md.read8(0xFF9516);
    md.cheat_poke(0xFF9516, 0x0009, true);
    check_equal("the neighbour comes back as the game last had it", bytes(md, 0xFF9516), 0x0977);
}

void test_netplay(Genesis& md) {
    md.set_cheat_learning(false);
    md.write16(0xFF9616, 0x0342);
    for (int frame = 0; frame < 100; ++frame) {
        md.cheat_poke(0xFF9616, 0x0009, true);
        (void)md.read8(0xFF9616);
    }
    check_equal("over netplay it is always the word", bytes(md, 0xFF9616), 0x0009);
    md.set_cheat_learning(true);
}

}  // namespace

int main() {
    auto md = std::make_unique<Genesis>();
    test_plain_shapes(*md);
    test_word_until_shown_otherwise(*md);
    test_byte_when_the_game_says_so(*md);
    test_netplay(*md);
    if (failures == 0) {
        std::printf("cheat_memory_tests: all checks passed\n");
        return 0;
    }
    std::printf("cheat_memory_tests: %d failures\n", failures);
    return 1;
}
