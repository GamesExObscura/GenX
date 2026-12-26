// Korean Master System cartridge mappers (issue #49), register by register.
//
// None of these has been run on a real dump yet; this pins the behaviour
// they were built to (Genesis Plus GX's register handling, matching SMS
// Power's mapper notes) so a later change cannot drift from it silently:
//   - each CRC in the list picks its mapper, and anything else stays Sega;
//   - power-on banks: the 16KB ones put page 0 at $8000, the 8KB ones put
//     page 0 in every switched window, Nemesis wires page 15 at $0000;
//   - each mapper answers only its own addresses (writes to the Sega
//     registers do nothing on the ones that lack them);
//   - Janggun's 16KB writes set an 8KB pair, and bit 7 of the $4000 / $8000
//     bank reads that whole half bit-reversed;
//   - the 188 Hap multicart's single $2000 write XORs each window;
//   - a save state brings the windows back.

#include "mercury/core/save_state.hpp"
#include "mercury/gamegear/cartridge.hpp"

#include <cstdio>
#include <vector>

namespace {

using mercury::gamegear::Cartridge;
using Kind = Cartridge::MapperKind;

int failures = 0;

void check(const char* what, bool ok) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) {
        ++failures;
    }
}

void check_byte(const char* what, unsigned actual, unsigned expected) {
    if (actual != expected) {
        std::printf("FAIL %-60s got %02X, expected %02X\n", what, actual, expected);
        ++failures;
        return;
    }
    std::printf("ok   %-60s %02X\n", what, actual);
}

// 512 KB, every byte of 8KB page n reading n (0-63), so a read names the
// page it came from - and a bit-reversed read shows up as a value over 63.
mercury::core::RomImage make_rom() {
    mercury::core::RomImage image;
    image.bytes.resize(64 * 8 * 1024);
    for (std::size_t i = 0; i < image.bytes.size(); ++i) {
        image.bytes[i] = static_cast<std::uint8_t>(i / (8 * 1024));
    }
    return image;
}

Cartridge cartridge_with(Kind kind) {
    Cartridge cart;
    cart.load(make_rom());
    cart.force_mapper(kind);
    return cart;
}

void test_detection() {
    Cartridge cart;
    cart.load(make_rom());
    check("a ROM not in the list keeps the Sega mapper", cart.mapper_kind() == Kind::sega);
    check("Janggun-ui Adeul's CRC is the Janggun mapper",
          Cartridge::korean_mapper_for_crc(0x192949D5) == Kind::janggun);
    check("Game Mo-eumjip 188 Hap v0 is the 4x8KB multicart",
          Cartridge::korean_mapper_for_crc(0x380D7400) == Kind::multi_4x8k);
    check("Game Mo-eumjip 188 Hap v1 is the 4x8KB multicart",
          Cartridge::korean_mapper_for_crc(0xC76601E0) == Kind::multi_4x8k);
    check("128 Hap is the 4x8KB multicart", Cartridge::korean_mapper_for_crc(0xBA5EC0E3) == Kind::multi_4x8k);
    check("Nemesis (KR) has its own mapper", Cartridge::korean_mapper_for_crc(0xE316C06D) == Kind::msx_nemesis);
    check("Penguin Adventure (KR) is the MSX mapper", Cartridge::korean_mapper_for_crc(0x445525E2) == Kind::msx);
    check("Dodgeball King is the $A000 mapper", Cartridge::korean_mapper_for_crc(0x89B79E77) == Kind::korean_a000);
    check("Street Hero is the 16KB Korean mapper", Cartridge::korean_mapper_for_crc(0x9FA727A0) == Kind::korean_16k);
    check("Wonder Kid is the MSX 16KB mapper", Cartridge::korean_mapper_for_crc(0x5E7B18C8) == Kind::msx_16k);
    check("CRC 0 is no Korean mapper", Cartridge::korean_mapper_for_crc(0) == Kind::sega);

    Kind kind = Kind::sega;
    check("the name janggun is understood", Cartridge::mapper_from_name("janggun", kind) && kind == Kind::janggun);
    check("the name multi_4x8k is understood",
          Cartridge::mapper_from_name("multi_4x8k", kind) && kind == Kind::multi_4x8k);
    check("an unknown name is refused", !Cartridge::mapper_from_name("zemina", kind));
    check("no name is refused", !Cartridge::mapper_from_name(nullptr, kind));
}

void test_korean_a000() {
    auto cart = cartridge_with(Kind::korean_a000);
    check_byte("A000 power-on: $0000 is page 0", cart.read(0x0000), 0);
    check_byte("A000 power-on: $4000 is page 2 (16KB bank 1)", cart.read(0x4000), 2);
    check_byte("A000 power-on: $8000 is page 0", cart.read(0x8000), 0);
    cart.write(0xA000, 5);
    check_byte("A000: $A000=5 puts 16KB bank 5 at $8000", cart.read(0x8000), 10);
    check_byte("A000: ...and its second half at $A000", cart.read(0xA000), 11);
    cart.write(0xFFFF, 7);
    cart.write(0xA001, 3);
    check_byte("A000: $FFFF and $A001 change nothing", cart.read(0x8000), 10);
    cart.write(0xFFFE, 7);
    check_byte("A000: $FFFE changes nothing", cart.read(0x4000), 2);
}

void test_korean_16k() {
    auto cart = cartridge_with(Kind::korean_16k);
    check_byte("16K power-on: $8000 is page 0", cart.read(0x8000), 0);
    cart.write(0x4000, 3);
    check_byte("16K: $4000=3 puts 16KB bank 3 at $4000", cart.read(0x4000), 6);
    cart.write(0x8000, 4);
    check_byte("16K: $8000=4 puts 16KB bank 4 at $8000", cart.read(0x8000), 8);
    cart.write(0xFFFF, 9);
    check_byte("16K: the Sega $FFFF works too", cart.read(0x8000), 18);
    cart.write(0xFFFE, 2);
    check_byte("16K: the Sega $FFFE works too", cart.read(0x4000), 4);
}

void test_msx_16k() {
    auto cart = cartridge_with(Kind::msx_16k);
    check_byte("MSX16 power-on: $4000 is page 0", cart.read(0x4000), 0);
    check_byte("MSX16 power-on: $8000 is page 0", cart.read(0x8000), 0);
    cart.write(0x9123, 6);
    check_byte("MSX16: any write in $8000-$BFFF picks the bank there", cart.read(0x8000), 12);
    cart.write(0xFFFF, 3);
    check_byte("MSX16: $FFFF changes nothing", cart.read(0x8000), 12);
}

void test_janggun() {
    auto cart = cartridge_with(Kind::janggun);
    check_byte("Janggun power-on: $2000 is page 1", cart.read(0x2000), 1);
    check_byte("Janggun power-on: $4000 is page 0", cart.read(0x4000), 0);
    check_byte("Janggun power-on: $A000 is page 0", cart.read(0xA000), 0);
    cart.write(0x4000, 5);
    cart.write(0x6000, 6);
    cart.write(0x8000, 7);
    cart.write(0xA000, 8);
    check_byte("Janggun: $4000=5", cart.read(0x4000), 5);
    check_byte("Janggun: $6000=6", cart.read(0x6000), 6);
    check_byte("Janggun: $8000=7", cart.read(0x8000), 7);
    check_byte("Janggun: $A000=8", cart.read(0xA000), 8);
    cart.write(0xFFFE, 3);
    check_byte("Janggun: $FFFE=3 puts page 6 at $4000", cart.read(0x4000), 6);
    check_byte("Janggun: ...and page 7 at $6000", cart.read(0x6000), 7);
    check_byte("Janggun: $8000 untouched by $FFFE", cart.read(0x8000), 7);
    cart.write(0xFFFE, 0x43);
    check_byte("Janggun: $FFFE bit 6 reads page 6 reversed at $4000", cart.read(0x4000), 0x60);
    check_byte("Janggun: ...and page 7 reversed at $6000", cart.read(0x6000), 0xE0);
    check_byte("Janggun: $8000 is not reversed by $FFFE", cart.read(0x8000), 7);
    cart.write(0xFFFF, 0x41);
    check_byte("Janggun: $FFFF bit 6 reads page 2 reversed at $8000", cart.read(0x8000), 0x40);
    check_byte("Janggun: ...and page 3 reversed at $A000", cart.read(0xA000), 0xC0);
    cart.write(0xA000, 9);
    check_byte("Janggun: $A000 follows $8000's reversal switch", cart.read(0xA000), 0x90);
    cart.write(0x8000, 5);
    check_byte("Janggun: an 8KB write without bit 7 turns it off", cart.read(0xA000), 9);
    cart.write(0x8000, 0x85);
    check_byte("Janggun: an 8KB write with bit 7 turns it on", cart.read(0x8000), 0xA0);
    check_byte("Janggun: $0000-$3FFF is never reversed", cart.read(0x2000), 1);
    cart.reset();
    check_byte("Janggun: reset clears the windows", cart.read(0x8000), 0);
}

void test_msx() {
    auto cart = cartridge_with(Kind::msx);
    check_byte("MSX power-on: $0000 is page 0", cart.read(0x0000), 0);
    check_byte("MSX power-on: $2000 is page 1", cart.read(0x2000), 1);
    check_byte("MSX power-on: $6000 is page 0", cart.read(0x6000), 0);
    cart.write(0x0000, 10);
    cart.write(0x0001, 11);
    cart.write(0x0002, 12);
    cart.write(0x0003, 13);
    check_byte("MSX: $0000 picks $8000", cart.read(0x8000), 10);
    check_byte("MSX: $0001 picks $A000", cart.read(0xA000), 11);
    check_byte("MSX: $0002 picks $4000", cart.read(0x4000), 12);
    check_byte("MSX: $0003 picks $6000", cart.read(0x6000), 13);
    check_byte("MSX: $0000 itself still reads page 0", cart.read(0x0000), 0);
    cart.write(0xFFFF, 3);
    cart.write(0x0004, 3);
    check_byte("MSX: $FFFF and $0004 change nothing", cart.read(0x8000), 10);
    cart.write(0x0000, 70);
    check_byte("MSX: a page past the end wraps (70 of 64 -> 6)", cart.read(0x8000), 6);
}

void test_msx_nemesis() {
    auto cart = cartridge_with(Kind::msx_nemesis);
    check_byte("Nemesis: $0000 is page 15", cart.read(0x0000), 15);
    check_byte("Nemesis: $2000 is page 1", cart.read(0x2000), 1);
    cart.write(0x0000, 4);
    check_byte("Nemesis: $0000=4 picks $8000", cart.read(0x8000), 4);
    check_byte("Nemesis: ...and $0000 stays page 15", cart.read(0x0000), 15);
}

void test_multi_4x8k() {
    auto cart = cartridge_with(Kind::multi_4x8k);
    check_byte("4x8K power-on: $4000 is page 0 (no XOR yet)", cart.read(0x4000), 0);
    check_byte("4x8K power-on: $A000 is page 0", cart.read(0xA000), 0);
    cart.write(0x2000, 0x00);
    check_byte("4x8K: $2000=00 -> $4000 page 1F", cart.read(0x4000), 0x1F);
    check_byte("4x8K: $2000=00 -> $6000 page 1E", cart.read(0x6000), 0x1E);
    check_byte("4x8K: $2000=00 -> $8000 page 1D", cart.read(0x8000), 0x1D);
    check_byte("4x8K: $2000=00 -> $A000 page 1C", cart.read(0xA000), 0x1C);
    cart.write(0x2000, 0x20);
    check_byte("4x8K: $2000=20 -> $4000 page 3F", cart.read(0x4000), 0x3F);
    check_byte("4x8K: $2000=20 -> $A000 page 3C", cart.read(0xA000), 0x3C);
    cart.write(0x2001, 0x00);
    cart.write(0xFFFF, 0x00);
    check_byte("4x8K: $2001 and $FFFF change nothing", cart.read(0x4000), 0x3F);
    check_byte("4x8K: $0000-$3FFF stays the first 16KB", cart.read(0x2000), 1);

    std::vector<std::uint8_t> blob;
    mercury::core::StateWriter writer(blob);
    cart.visit_state(writer);
    cart.visit_korean_state(writer);
    auto copy = cartridge_with(Kind::multi_4x8k);
    mercury::core::StateReader reader(blob.data(), blob.size());
    copy.visit_state(reader);
    copy.visit_korean_state(reader);
    check("4x8K: state read back cleanly", reader.ok());
    check_byte("4x8K: the state brings the windows back", copy.read(0x6000), 0x3E);
}

// The 4 PAK All Action board (issue #63). 16KB bank n reads 8KB pages 2n and
// 2n+1 here, so bank 5 reads 10 then 11.
void test_four_pak() {
    check("4 PAK All Action's CRC is the 4 PAK board", Cartridge::korean_mapper_for_crc(0xA67F2A5C) == Kind::four_pak);
    Kind kind = Kind::sega;
    check("the name four_pak is understood", Cartridge::mapper_from_name("four_pak", kind) && kind == Kind::four_pak);

    auto cart = cartridge_with(Kind::four_pak);
    check_byte("4PAK power-on: $0000 is bank 0", cart.read(0x0000), 0);
    check_byte("4PAK power-on: $4000 is bank 1", cart.read(0x4000), 2);
    check_byte("4PAK power-on: $8000 is bank 2", cart.read(0x8000), 4);
    // The menu starting Twin Mouse: $3FFE=$18, $7FFF=$19, then JP $0000.
    // The test ROM has 32 banks, so $18 is bank 24 -> pages 48/49.
    cart.write(0x3FFE, 0x18);
    cart.write(0x7FFF, 0x19);
    check_byte("4PAK: $3FFE=$18 puts bank $18 at $0000 (no fixed 1KB)", cart.read(0x0000), 48);
    check_byte("4PAK: ...the whole slot, $2000 too", cart.read(0x2000), 49);
    check_byte("4PAK: $7FFF=$19 puts bank $19 at $4000", cart.read(0x4000), 50);
    // Twin Mouse writes its bank + 8 to $BFFF; the board adds bits 4-5 of
    // the $3FFE bank ($10), so bank 2 of the game is $1A.
    cart.write(0xBFFF, 0x0A);
    check_byte("4PAK: $BFFF=$0A with $3FFE=$18 -> bank $1A at $8000", cart.read(0x8000), 52);
    check_byte("4PAK: ...and $A000 is its second half", cart.read(0xA000), 53);
    cart.write(0xFFFF, 0x03);
    cart.write(0xFFFE, 0x03);
    cart.write(0xFFFD, 0x03);
    cart.write(0xBFFE, 0x03);
    cart.write(0x3FFF, 0x03);
    check_byte("4PAK: $FFFD-$FFFF, $BFFE, $3FFF change nothing ($0000)", cart.read(0x0000), 48);
    check_byte("4PAK: ... ($4000)", cart.read(0x4000), 50);
    check_byte("4PAK: ... ($8000)", cart.read(0x8000), 52);
    // A game in the first 256KB block: no offset added.
    cart.write(0x3FFE, 0x05);
    cart.write(0xBFFF, 0x07);
    check_byte("4PAK: $3FFE=$05, $BFFF=$07 -> bank 7 at $8000", cart.read(0x8000), 14);

    std::vector<std::uint8_t> blob;
    mercury::core::StateWriter writer(blob);
    cart.visit_state(writer);
    cart.visit_korean_state(writer);
    auto copy = cartridge_with(Kind::four_pak);
    mercury::core::StateReader reader(blob.data(), blob.size());
    copy.visit_state(reader);
    copy.visit_korean_state(reader);
    check("4PAK: state read back cleanly", reader.ok());
    check_byte("4PAK: the state brings the banks back", copy.read(0x8000), 14);
    cart.reset();
    check_byte("4PAK: reset puts bank 0 back at $0000", cart.read(0x0000), 0);
}

// Hi-Com's 3-in-1 and 8-in-1 (issues #88, #89): $FFFF is the 32KB bank at
// $0000, and $8000 stays the menu's first 16KB.
void test_hicom() {
    for (const std::uint32_t crc : {0x98AF0236u, 0xFBA94148u, 0x8333C86Eu, 0x00E9809Fu, 0x6EBFE1C3u, 0x81A36A4Fu,
                                    0x8D2D695Du, 0x82C09B57u, 0x4088EEB4u}) {
        char what[64];
        std::snprintf(what, sizeof what, "CRC %08X is the Hi-Com board", static_cast<unsigned>(crc));
        check(what, Cartridge::korean_mapper_for_crc(crc) == Kind::hicom);
    }
    Kind kind{};
    check("the name hicom is understood", Cartridge::mapper_from_name("hicom", kind) && kind == Kind::hicom);

    auto cart = cartridge_with(Kind::hicom);
    check_byte("Hi-Com power-on: $0000 is the menu", cart.read(0x0000), 0);
    check_byte("Hi-Com power-on: ...all 32KB of it", cart.read(0x6000), 3);
    check_byte("Hi-Com power-on: $8000 is the first 16KB again", cart.read(0x8000), 0);
    check_byte("Hi-Com power-on: ...both halves", cart.read(0xA000), 1);
    cart.write(0xFFFF, 0x03);
    check_byte("Hi-Com: $FFFF=3 puts 32KB bank 3 at $0000 (no fixed 1KB)", cart.read(0x0000), 12);
    check_byte("Hi-Com: ...the whole 32KB", cart.read(0x6000), 15);
    check_byte("Hi-Com: $8000 still reads the menu", cart.read(0x8000), 0);
    cart.write(0xFFFE, 0x05);
    cart.write(0xFFFD, 0x05);
    cart.write(0xFFFC, 0x08);
    cart.write(0x8000, 0x05);
    check_byte("Hi-Com: nothing else switches ($0000)", cart.read(0x0000), 12);
    check_byte("Hi-Com: ... ($4000)", cart.read(0x4000), 14);
    check_byte("Hi-Com: ... ($8000)", cart.read(0x8000), 0);
    cart.write(0xFFFF, 0x13);
    check_byte("Hi-Com: a bank past the end wraps round the ROM", cart.read(0x0000), 12);

    std::vector<std::uint8_t> blob;
    mercury::core::StateWriter writer(blob);
    cart.visit_state(writer);
    cart.visit_korean_state(writer);
    auto copy = cartridge_with(Kind::hicom);
    mercury::core::StateReader reader(blob.data(), blob.size());
    copy.visit_state(reader);
    copy.visit_korean_state(reader);
    check("Hi-Com: state read back cleanly", reader.ok());
    check_byte("Hi-Com: the state brings the bank back", copy.read(0x4000), 14);
    cart.reset();
    check_byte("Hi-Com: reset brings the menu back", cart.read(0x0000), 0);
}

// The Master System's own ROM (issues #85, #86, #87): port $3E bit 3 takes it
// off the bus, and nothing is in the slots behind it.
void test_console_rom() {
    for (const std::uint32_t crc : {0x0072ED54u, 0xB3D854F8u, 0x48D44A13u, 0x91E93385u, 0x8EDF7AC6u, 0xE79BB689u,
                                    0xCF4A09EAu, 0x9C5BAD91u, 0x81C3476Bu}) {
        char what[64];
        std::snprintf(what, sizeof what, "CRC %08X is a console's own ROM", static_cast<unsigned>(crc));
        check(what, Cartridge::is_console_rom(crc));
    }
    check("CRC 0 is not", !Cartridge::is_console_rom(0));

    Cartridge cart;
    cart.load(make_rom());
    cart.write_memory_control(0xEB);
    check("a cartridge is not a console ROM", !cart.has_console_rom());
    check_byte("a cartridge stays put whatever $3E says ($4000)", cart.read(0x4000), 2);
    cart.write_memory_control(0xFF);
    check_byte("a cartridge stays put with every bit set ($0000)", cart.read(0x0000), 0);

    cart.force_console_rom();
    check_byte("console ROM: there at power-on", cart.read(0x4000), 2);
    // The writes the Hang On and Sonic BIOSes make, in order.
    cart.write_memory_control(0xEB);
    check_byte("console ROM: $EB, everything off", cart.read(0x4000), 0xFF);
    cart.write_memory_control(0xCB);
    check_byte("console ROM: $CB, card slot on, and it is empty", cart.read(0x7FF0), 0xFF);
    cart.write_memory_control(0xAB);
    check_byte("console ROM: $AB, cartridge slot on, and it is empty", cart.read(0x7FF0), 0xFF);

    std::vector<std::uint8_t> blob;
    mercury::core::StateWriter writer(blob);
    cart.visit_state(writer);
    cart.visit_console_rom_state(writer);
    Cartridge copy;
    copy.load(make_rom());
    copy.force_console_rom();
    mercury::core::StateReader reader(blob.data(), blob.size());
    copy.visit_state(reader);
    copy.visit_console_rom_state(reader);
    check("console ROM: state read back cleanly", reader.ok());
    check_byte("console ROM: the state remembers it was off", copy.read(0x4000), 0xFF);

    cart.write(0xFFFF, 0x07);
    cart.write_memory_control(0xE3);
    check_byte("console ROM: $E3 switches it back on", cart.read(0x4000), 2);
    check_byte("console ROM: its bank registers were listening", cart.read(0x8000), 14);
    cart.write_memory_control(0xEB);
    cart.reset();
    check_byte("console ROM: on again after a reset", cart.read(0x4000), 2);
}

void test_sega_unchanged() {
    Cartridge cart;
    cart.load(make_rom());
    check_byte("Sega power-on: $8000 is 16KB bank 2", cart.read(0x8000), 4);
    cart.write(0xA000, 5);
    cart.write(0x2000, 0);
    check_byte("Sega: $A000 and $2000 change nothing", cart.read(0x8000), 4);
    cart.write(0xFFFF, 5);
    check_byte("Sega: $FFFF=5 still works", cart.read(0x8000), 10);
}

}  // namespace

int main() {
    test_detection();
    test_korean_a000();
    test_korean_16k();
    test_msx_16k();
    test_janggun();
    test_msx();
    test_msx_nemesis();
    test_multi_4x8k();
    test_four_pak();
    test_hicom();
    test_console_rom();
    test_sega_unchanged();
    std::printf("%s (%d failure%s)\n", failures == 0 ? "PASS" : "FAIL", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
