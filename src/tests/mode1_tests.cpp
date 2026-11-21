// A Sega CD under a cartridge ("Mode 1", issue #28), pinned.
//
// The console boots the cartridge; the CD unit answers 4MB up - BIOS at
// $400000, the program RAM window at $420000, Word RAM at $600000, the gate
// array at $A12000 - and the version register's bit 5 goes low to say a
// Mega CD is attached (Pier Solar tests exactly that before it looks for the
// BIOS). Nothing changes for a cartridge without a disc, or for a disc
// booted on its own.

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

std::filesystem::path write_file(const char* name, const std::vector<std::uint8_t>& bytes) {
    const auto path = std::filesystem::temp_directory_path() / name;
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return path;
}

std::vector<std::uint8_t> cartridge() {
    std::vector<std::uint8_t> rom(0x80000, 0x00);
    rom[0x000] = 0x00; rom[0x001] = 0xFF; rom[0x002] = 0xFE; rom[0x003] = 0x00;  // SSP
    rom[0x006] = 0x02; rom[0x007] = 0x00;                                         // PC $200
    std::memcpy(&rom[0x100], "SEGA MEGA DRIVE ", 16);
    std::memcpy(&rom[0x1F0], "JUE", 3);
    rom[0x200] = 0x60;  // BRA.S *
    rom[0x201] = 0xFE;
    return rom;
}

std::vector<std::uint8_t> bios() {
    std::vector<std::uint8_t> image(0x20000, 0x00);
    std::memcpy(&image[0x100], "SEGA MEGA DRIVE ", 16);
    std::memcpy(&image[0x180], "BR 000006-2.21", 14);
    std::memcpy(&image[0x1F0], "U", 1);
    image[0x1000] = 0xBE;
    image[0x1001] = 0xEF;
    return image;
}

std::vector<std::uint8_t> disc() {
    std::vector<std::uint8_t> iso(40 * 2048, 0x00);
    std::memcpy(&iso[0], "SEGADISCSYSTEM  ", 16);
    return iso;
}

}  // namespace

int main() {
    // Unbuffered: if anything below brings the process down, the lines before
    // it still say how far it got.
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const auto cart_path = write_file("genx_mode1_cart.md", cartridge());
    const auto other_path = write_file("genx_mode1_other.md", cartridge());
    const auto disc_path = write_file("genx_mode1_disc.iso", disc());
    const auto image = bios();

    Genesis machine;
    check(machine.load_rom(cart_path).loaded, "cartridge loads");
    check((machine.read8(0xA10001) & 0x20) != 0, "no disc: the version register says no Mega CD");
    check(!machine.cd_unit_active() && !machine.cd_attached(), "...and no CD unit runs");
    check(machine.read16(0x401000) != 0xBEEF, "...and nothing of a BIOS at $400000");

    const auto attached = machine.attach_cd(disc_path, image);
    check(attached.loaded, "a disc goes in under the cartridge");
    if (!attached.loaded) {
        std::printf("     (%s)\n", attached.message.c_str());
    }
    check(machine.cd_attached() && machine.cd_unit_active() && !machine.cd_mode(),
          "Mode 1: the CD unit runs and the console is still a cartridge console");
    check((machine.read8(0xA10001) & 0x20) == 0, "bit 5 of the version register goes low");
    check(machine.read16(0x000100) == 0x5345 && machine.read16(0x000102) == 0x4741,
          "the cartridge keeps $000000");
    check(machine.read16(0x401000) == 0xBEEF, "the BIOS answers at $400000");
    check(machine.read16(0x400180) == 0x4252, "...with its BR header where Pier Solar looks");
    check(machine.read16(0x441000) == 0xBEEF, "...mirrored every 256KB");
    check((machine.state_media() & Genesis::kMediaCd) != 0, "a save state carries the CD unit");

    const auto blob = machine.save_state_blob();
    {
        Genesis without;
        (void)without.load_rom(cart_path);
        std::string error;
        check(!without.load_state_blob(blob, error), "a Mode 1 state is refused without the disc under the cartridge");
    }
    {
        Genesis with;
        (void)with.load_rom(cart_path);
        (void)with.attach_cd(disc_path, image);
        std::string error;
        check(with.load_state_blob(blob, error), "...and taken with it");
    }

    machine.detach_cd();
    check(!machine.cd_attached() && !machine.cd_unit_active(), "the disc comes out");
    check((machine.read8(0xA10001) & 0x20) != 0, "...and bit 5 is back");

    (void)machine.attach_cd(disc_path, image);
    check(machine.load_rom(other_path).loaded && !machine.cd_attached(),
          "loading another cartridge takes the disc out from under it");
    check(!machine.segacd().disc().loaded(), "...and lets go of the disc");

    {
        Genesis booted;
        check(booted.load_cd(disc_path, image).loaded && booted.cd_mode() && !booted.cd_attached(),
              "a disc on its own boots as before");
        check((booted.read8(0xA10001) & 0x20) != 0, "...with the version register it always had");
        check(!booted.attach_cd(disc_path, image).loaded, "...and there is no cartridge to put one under");
    }

    // Loading the other cartridge let go of the disc file; if anything still
    // held it, Windows would refuse the delete - not a test failure.
    std::error_code ignored;
    std::filesystem::remove(cart_path, ignored);
    std::filesystem::remove(other_path, ignored);
    std::filesystem::remove(disc_path, ignored);
    std::printf("%s (%d failure%s)\n", failures == 0 ? "PASS" : "FAIL", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
