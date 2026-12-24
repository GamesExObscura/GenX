#include "mercury/genesis/game_quirks.hpp"

#include "mercury/genesis/cartridge.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <string_view>

namespace mercury::genesis {
namespace {

// Serials carry padding and inconsistent spacing between dumps of the same
// game, so compare on the alphanumerics only: "GM T-32063 -00" and
// "GM T-32063-00" have to match each other.
std::string squeeze(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        if (std::isalnum(static_cast<unsigned char>(c)) != 0) {
            out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        }
    }
    return out;
}

struct QuirkEntry {
    std::string_view serial;  // squeezed form
    GameQuirks quirks;
};

// One line per game, with the reason it is here. A game earns a line only after
// a measurement shows the default setting is what breaks it AND that the fix
// makes a difference - an entry that changes nothing is worse than no entry,
// because the next reader believes it.
//
// Games that were CONSIDERED and rejected, so the reasoning is not repeated:
// El. Viento looked like it needed charge_ea_time - it sat on a flat 2-colour
// screen without it - but it was only waiting for a button press, and once the
// test harness pressed one it reached 63.9% coverage either way.
constexpr std::array<QuirkEntry, 26> kTable{{
    // NBA Live 98 (USA), serial "GM T-172186-00". Its header declares no
    // battery RAM - the SRAM tag is two spaces - but the game saves rosters and
    // settings. Without a window mapped it reads its save area as open bus and
    // gets repeating byte patterns back: entering the rules screen faults with
    // an address error on a pointer of $2010201, and deleting a player faults
    // on $1010101. Both are odd addresses, which is what raises the fault.
    //
    // The ROM is exactly 2MB, so it ends at 0x200000 and a window there shadows
    // nothing. The generic undeclared-battery path cannot serve this: it keeps
    // its window two bytes wide on purpose, having shadowed real ROM and broken
    // other games when it was the full 64KB.
    //
    // It also drives its menus from a per-line H-interrupt chain: register 10
    // sits at 0 for the whole active area and the handler writes plane A's
    // vertical scroll on every scanline, which is how the pop-up selectors
    // (arcade/custom/simulation, rookie/starter/all star, the rules and top
    // users screens) get a window into the middle of the plane. At line 219 the
    // chain sets register 10 to 8 to stop the per-line interrupts, and the
    // vblank handler is supposed to set it back to 0 before the next frame.
    //
    // Measured: the V-interrupt IS taken every frame at line 224, but the
    // handler only reaches that write every OTHER frame - so alternate frames
    // run the whole screen at 9-line interrupt spacing instead of 1. At that
    // spacing the scroll window lands 3 lines low: the first list entry loses
    // its top rows and a ghost copy of it appears above the list, which is
    // exactly the "extra arcade near the top" and the corruption over "top
    // users". Frames alternate good/bad, so on screen it reads as both at once.
    //
    // Running the line counter through vblank hands the chain the interrupt it
    // is waiting for and every frame then renders identically and correctly -
    // measured over frames 4350-4355, all six clean. This is a workaround, not
    // the cure: the real defect is whatever delays that vblank write by a frame,
    // and it is worth another look once there is a way to trace the handler.
    // charge_ea_time was tried here too - the comment on ea_cycles() names this
    // game - and it changed which frame was bad without stopping the alternation.
    // Fields must be listed in declaration order - a designated initialiser out
    // of order is a compile error, not a silent misassignment, which is the
    // whole reason this table stopped using positional initialisers.
    {"GMT17218600", GameQuirks{.force_sram = true,
                               .sram_start = 0x200000, .sram_end = 0x20FFFF,
                               .hint_run_in_vblank = true}},

    // Lemmings 2 - The Tribes (USA), serial "GM T-113036-00". Runs with V-int
    // disabled and drives everything from a six-stage H-interrupt chain, which
    // it phase-locks exactly once - by setting register 10 to 1, watching for
    // the V counter to read 0xCF, and only then installing the real handler.
    // After that the chain free-runs: the handler pointer is rewritten 13 times
    // in 1500 frames. Stage 5 blanks the display and sets register 10 to 7,
    // stage 0 un-blanks it and sets 0x2F back.
    //
    // That only holds still if the chain consumes a whole number of interrupts
    // per frame. Under the documented counter rules it gets 4.91, so the chain
    // completes 0.82 cycles a frame and the 8-line blank walks the screen -
    // measured landing on lines 47, 95, 143 and 191, which is the flicker, and
    // 960 of 1225 blanks fell outside the window the game's own code declares
    // safe. Frames went fully black where the blank swallowed the picture.
    //
    // Both switches are needed and neither helps alone: separately the blank
    // still wandered over four lines in 12-14 of 14 sampled frames, together in
    // 5, and the intro renders instead of stalling.
    // Named fields, not positional. A comment saying which field a value is
    // meant for is not checked by anything, and a mismatch here is invisible:
    // the game just behaves as if the switch had never been set.
    // Named fields: the same table used positional initialisers and a
    // mismatch there is invisible - the game simply behaves as if the switch
    // were never set, which cost hours of chasing the wrong subsystem.
    {"GMT11303600", GameQuirks{.hint_reload_on_write = true,
                               .hint_run_in_vblank = true,
                               .blank_display_edges = true,
                               .ignore_midscreen_blank = true}},

    // Fatal Rewind (USA, Europe) (Rev A), serial "GM T-50256 -00". Enables HINT
    // and then VINT on consecutive instructions three scanlines before vblank,
    // and has to reach the code that installs its VINT handler before that
    // vblank arrives - otherwise the handler dispatches through a null pointer
    // and the game jumps to 0x000000. How much of that code fits in three lines
    // is decided by instruction timing.
    {"GMT5025600", GameQuirks{.charge_ea_time = true}},

    // Time Killers (USA), serial "GM T-100046-00". Its H-interrupt raster chain
    // has five stages but only four fit in a frame at the intervals it programs
    // - unless the interrupt is raised on the reload line, which yields one
    // extra interrupt at the previous spacing. Without it the final stage never
    // runs, the tick its whole task scheduler is gated on never advances, and
    // the screen stays black. Applied per-game because Lemmings 2 breaks under
    // the same rule.
    // (charge_ea_time was also tried here - it is reported to "need accurate
    // timing" - and measured to change nothing.)
    {"GMT10004600", GameQuirks{.hint_raise_on_reload = true}},

    // Triple Play - Gold Edition (USA), serial "GM T-172116-00" (issue #8).
    // Its menus are drawn on the far half of a 128-cell plane and scrolled in
    // by an H-interrupt chain read from a table in RAM: each interrupt writes
    // register 10 and jumps to a routine. The vblank leaves register 10 at 0,
    // and the first handler (line 1) sets 45 - so under the reload-and-raise
    // rule the counter, already reloaded with 0, expires again on the very
    // next line, and that is the interrupt that reloads 45. The chain then
    // fires at lines 1, 2, 48 and 193, and the third stage - the menu scroll
    // - lands at line 48. Under the default rule the 0 -> 45 change takes the
    // line-2 interrupt away, every later stage moves up one slot, the menu
    // scroll lands at line 192 and the menu body shows plane A's empty left
    // half: "selections in the menu are missing". Genesis Plus GX counts it
    // the same way (reload and raise on the decrement past zero).
    {"GMT17211600", GameQuirks{.hint_raise_on_reload = true}},
    // Triple Play 96 (USA), serial "GM T-172026-04": the same engine and the
    // same empty Game Setup menu without it.
    {"GMT17202604", GameQuirks{.hint_raise_on_reload = true}},
    // Bram Stoker's Dracula (USA), serial "GM T-93016 -01". Its V-int handler
    // reads the V counter 350-odd cycles in and leaves the screen alone when it
    // is still below $E1 ($019D50). On the console it has just stepped to $E1
    // by then; stepping it at the end of the line gave $E0 every time, so the
    // levels never drew the player or scrolled: a still picture with music.
    {"GMT9301601", GameQuirks{.v_counter_steps_at_hblank = true}},

    // Wheel of Fortune (USA), serial "GM T-83016 -00". Asked how many are to
    // play, it waits for the counter to say $E0 before it shows its pointer.
    // That is line 224's number, and the V-interrupt has the whole of line 224,
    // so the wait only ever ends in the blank of the line before.
    {"GMT8301600", GameQuirks{.v_counter_steps_at_hblank = true}},

    // Shadow of the Beast II (USA, Europe), serial "GM T-50456 -00". The levels
    // showed their top 53 lines and nothing under them: the chain that paints
    // the sky down the screen ran one stage ahead of itself.
    {"GMT5045600", GameQuirks{.hint_raise_on_reload = true}},

    // 3 Ninjas Kick Back (USA), serial "GM T-113076-00". Black for good after
    // choosing a player. Its V-int sets register 10 to 13, and the H-int
    // handler writes 255 there and counts itself ($FFF1B0): the first of a
    // frame only turns the picture on, and the SECOND runs the sound driver.
    // The loader starts a tune and waits at $000ACC for the driver to take it.
    // Under the default rule the 255 replaces the 13 of the second interrupt,
    // which then never comes, so there was no sound driver and no end to the
    // wait.
    {"GMT11307600", GameQuirks{.hint_raise_on_reload = true}},

    // HardBall III (USA) (Unl), serial "GM ACLD012 -00". An Accolade cartridge
    // with battery RAM at 0x200000-0x20FFFF that its header declares as absent.
    // It probes the top of that window at boot - one write to 0x20FFFF and four
    // reads back - and when the value does not survive it reruns first-time
    // setup, prints "First time initialization complete. Press RESET to
    // continue" and waits there forever, because the reset finds nothing saved.
    // The generic undeclared-battery path cannot cover this: it deliberately
    // keeps its window two bytes wide, having shadowed real ROM and broken
    // other games when it was the full 64KB.
    {"GMACLD01200", GameQuirks{.force_sram = true,
                               .sram_start = 0x200000, .sram_end = 0x20FFFF}},

    // NHL 96 (USA, Europe), serial "GM T-172036-00" (issue #29). Like NBA Live
    // 98 above: battery RAM at 0x200000 that the header doesn't declare (its
    // SRAM tag is blank). Without it, choosing teams went to a black screen for
    // good. At $00B4F4 the game reads the team number from $FFC3A2 - built from
    // what it read back from its save area, open bus without the RAM - and
    // looks up a logo pointer with it at $012B84. The number was outside the
    // 28-entry table, the pointer was junk, and the next read through it was at
    // an odd address: an address error, and the game's own error screen, a
    // BRA-to-itself at $023224 with the screen black. Select Team showed empty
    // logo boxes on the way. With the RAM the logos appear and the game goes on
    // to Control Setup (checked with MERCURY_FORCE_SRAM). The ROM is exactly
    // 2MB, so the window shadows nothing.
    {"GMT17203600", GameQuirks{.force_sram = true,
                               .sram_start = 0x200000, .sram_end = 0x20FFFF}},

    // NHL 98 (USA), serial "GM T-172176-00". The same again: battery RAM at
    // 0x200000 and nothing about it in the header. Without it Team Select
    // showed EUROPE against EUROPE, broken logos and "A?TH" for every rating,
    // and going on from there ended at a BRA-to-itself at $02888E with the
    // screen black. With it, the teams are right and the game plays. The ROM
    // is exactly 2MB, so the window shadows nothing.
    {"GMT17217600", GameQuirks{.force_sram = true,
                               .sram_start = 0x200000, .sram_end = 0x20FFFF}},

    // Eight more with battery RAM at 0x200000 that the header leaves out, found
    // by giving every cartridge of 2MB or less that RAM and seeing which ones
    // file something in it (tests/sram_scan). All are 2MB or less, so the
    // window shadows nothing. (Puggsy writes there as well, to catch copiers:
    // that one has to find nothing.)
    //
    // Buck Rogers (USA, Europe) writes its three save slots at power-on and
    // reads them back; without the RAM it prints which byte was wrong and
    // stays in a loop at $0022EC - it never got as far as its title screen.
    {"GMT5028600", GameQuirks{.force_sram = true,
                              .sram_start = 0x200000, .sram_end = 0x20FFFF}},
    // The other seven play without it and forget everything: Might and Magic's
    // party, PGA Tour Golf's players, the records and seasons of the rest.
    // College Football USA 96 also drops "All Time Records" from its menu.
    {"GMT5016601", GameQuirks{.force_sram = true,
                              .sram_start = 0x200000, .sram_end = 0x20FFFF}},
    {"GMT5008602", GameQuirks{.force_sram = true,
                              .sram_start = 0x200000, .sram_end = 0x20FFFF}},
    {"GMT17215601", GameQuirks{.force_sram = true,
                               .sram_start = 0x200000, .sram_end = 0x20FFFF}},
    {"GMT17204600", GameQuirks{.force_sram = true,
                               .sram_start = 0x200000, .sram_end = 0x20FFFF}},
    {"GMT17219600", GameQuirks{.force_sram = true,
                               .sram_start = 0x200000, .sram_end = 0x20FFFF}},
    // Summer Challenge and Winter Challenge (USA, Europe) (Unl), Accolade's
    // like HardBall III: records at $200001, checksummed (Summer's at $006322).
    {"GMACLD01300", GameQuirks{.force_sram = true,
                               .sram_start = 0x200000, .sram_end = 0x20FFFF}},
    {"GMACLD00700", GameQuirks{.force_sram = true,
                               .sram_start = 0x200000, .sram_end = 0x20FFFF}},
    // Starflight (USA, Europe), found by playing it: two saved games of two
    // blocks each, at $200001, $201001, $202001 and $203001 ($037C70, $037CC6).
    {"GMT5021601", GameQuirks{.force_sram = true,
                              .sram_start = 0x200000, .sram_end = 0x20FFFF}},

    // Two whose header declares save RAM, but less of it than the game uses.
    // Barkley Shut Up and Jam 2 (USA) declares $200001-$200FFF and only ever
    // goes to $230001-$230FFF ($009F10): its board looks at no address line
    // between the two, so the same RAM answers. sram_offset keeps the low 16.
    {"GMT11918600", GameQuirks{.force_sram = true,
                               .sram_start = 0x200000, .sram_end = 0x23FFFF}},
    // Jack Nicklaus' Power Challenge Golf (USA, Europe) declares 1KB, up to
    // $2007FF, and writes 1998 bytes, up to $200F9B ($00276A).
    {"GMT11901600", GameQuirks{.force_sram = true,
                               .sram_start = 0x200000, .sram_end = 0x20FFFF}},

    // Pac-Man 2 - The New Adventures (USA), serial "GM T-14126-00" (issue #33).
    // No music on the title screen, and the music gone for good after the
    // hints screen or the map. The 68000 plays the music itself; its V-int
    // routine sequences it from a work area at $FFC000, and skips the music
    // altogether while the byte at $FFC014 is set ($04F776).
    //
    // At every change of screen the main code uploads the Z80 driver (1152
    // bytes, $0501A6), then clears that work area with a 299-long loop at
    // $0501C4 and fills the request slots with $FF ($0501DE). With the EA
    // charge the upload ran lines 160-212, so the clear straddled line 224 and
    // the V-int ran the sequencer on a half-cleared area: it read a request for
    // sound 0, whose track number 0 made the start code ($04F76A) build its
    // record 16 bytes below the first, at $FFC00C - writing 01 01 over $FFC014.
    // The clear had already passed it, so the music stayed off until the next
    // screen did the same again (watched with MERCURY_WATCH_WRITE/LOG).
    //
    // Both loops are charged the manual's 22 cycles; it is everything before
    // them that the EA charge slows down, enough to land the clear on the
    // interrupt. Without it the title plays (1600 key-ons in 30s with no
    // input, 0 with it) and the music survives the hints and map screens
    // (2012 key-ons in a minute of tapping, against 356 that stopped at the
    // first hints screen).
    {"GMT1412600", GameQuirks{.charge_ea_time = false}},

    // Addams Family Values (Europe), serial "GM T-164046-00" (issue #36). The
    // conversation boxes are a raster split driven by an H-interrupt on every
    // other line (register 10 = 1): each interrupt adds 4 to a counter at
    // $0976(A6) and jumps through a table at $188000, and the entries it
    // reaches switch plane A to the box's own table, scroll it by -11 to the
    // five text rows, jump the scroll to the MORE/QUIT row, and switch back.
    //
    // Under the default rule the frame gets a 113th interrupt at the start of
    // vblank, which waits behind the V-interrupt and is taken at line 254 - so
    // every split of the next frame ran one interrupt (two lines) early, and
    // the jump to the MORE row came down on line 119, through the middle of the
    // fifth text row ("EYES STARING FROM HIS" lost its lower half). Drawing at
    // the end of the line also let that scroll write land on the line it was
    // written in on some frames and the next on others - the flashing. Both
    // switches are needed: with either alone the fifth row still loses its
    // bottom line. With both the box is drawn whole and holds still, the MORE
    // row keeps its bottom line, and the stray line of box colour above the
    // top border is gone. The US dump carries the same serial and engine.
    {"GMT16404600", GameQuirks{.hint_count_active_only = true, .render_at_hblank = true}},
}};

// EUROPEAN CARTRIDGES THAT REFUSE A 60Hz CONSOLE (issue #12). Each header lists
// more regions than the game accepts, so the header alone picks a US machine.
// Matched as a part of the squeezed serial, because the "GM " prefix and the
// spacing vary between dumps. A checksum of -1 is not checked.
struct EuropeOnlyEntry {
    std::string_view serial_part;  // squeezed form; empty = no serial check
    int header_checksum;
    int computed_checksum;
};
constexpr std::array<EuropeOnlyEntry, 7> kEuropeOnly{{
    // Back to the Future Part III (Europe), "GM T-69046-50". VERIFIED: the
    // header says "JUE", but at $000312 the game tests bit 6 of the version
    // register ($A10001, set on a 50Hz console) and, if it is clear, branches to
    // $000904: display off, then a branch to itself at $000918 - a black screen
    // for good on a US machine. On a European one it boots and plays. The USA
    // cartridge ("GM T-69046-00") has no such check and is not matched.
    {"T6904650", -1, -1},

    // The rest are Genesis Plus GX's list of cartridges it forces to Europe,
    // added at the user's request without the ROMs to test (2026-11-15).
    // Alisia Dragoon (Europe): the USA cartridge has the same serial
    // ("GM T-45033 -00", checksum 95AA), so only the European checksum counts.
    {"T45033", 0x0F81, -1},
    {"T12010600", -1, -1},  // Brian Lara Cricket
    {"T9712650", -1, -1},   // Williams Arcade's Greatest Hits (Europe)
    {"T11302650", -1, -1},  // Wiz 'n' Liz - The Frantic Wabbit Wescue (Europe)
    {"T7009600", -1, -1},   // Muhammad Ali Heavyweight Boxing (Europe)
    // Radica's Sensible Soccer Plus edition: no serial, header checksum 0,
    // recognised by the image's own sum.
    {"", 0x0000, 0x1F7F},
}};

}  // namespace

bool needs_pal_console(const RomHeader& header, std::uint16_t computed_checksum) noexcept {
    const std::string serial = squeeze(header.serial);
    return std::any_of(kEuropeOnly.begin(), kEuropeOnly.end(), [&](const EuropeOnlyEntry& entry) {
        if (!entry.serial_part.empty() && serial.find(entry.serial_part) == std::string::npos) {
            return false;
        }
        if (entry.header_checksum >= 0 && header.checksum != entry.header_checksum) {
            return false;
        }
        if (entry.computed_checksum >= 0 && computed_checksum != entry.computed_checksum) {
            return false;
        }
        return true;
    });
}

GameQuirks quirks_for(const RomHeader& header) noexcept {
    const std::string serial = squeeze(header.serial);
    const auto match = std::find_if(kTable.begin(), kTable.end(), [&](const QuirkEntry& entry) {
        return entry.serial == serial;
    });
    return match != kTable.end() ? match->quirks : GameQuirks{};
}

}  // namespace mercury::genesis

















