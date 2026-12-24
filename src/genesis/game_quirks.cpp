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
constexpr std::array<QuirkEntry, 22> kTable{{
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
    // Fields must be listed in declaration order - a designated initialiser out
    // of order is a compile error, not a silent misassignment, which is the
    // whole reason this table stopped using positional initialisers.
    {"GMT17218600", GameQuirks{.force_sram = true,
                               .sram_start = 0x200000, .sram_end = 0x20FFFF}},

    // Lemmings 2 - The Tribes (USA), serial "GM T-113036-00". Runs with V-int
    // disabled and drives everything from a six-stage H-interrupt chain, which
    // it phase-locks exactly once - by setting register 10 to 1, watching for
    // the V counter to read 0xCF, and only then installing the real handler.
    // After that the chain free-runs: the handler pointer is rewritten 13 times
    // in 1500 frames. Stage 5 blanks the display and sets register 10 to 7,
    // stage 0 un-blanks it and sets 0x2F back.
    //
    // The chain itself needs nothing special. The two switches are for what
    // shows at the edges of the picture and for a blank that comes late: see
    // GameQuirks.
    {"GMT11303600", GameQuirks{.blank_display_edges = true, .ignore_midscreen_blank = true}},

    // Fatal Rewind (USA, Europe) (Rev A), serial "GM T-50256 -00". Enables HINT
    // and then VINT on consecutive instructions three scanlines before vblank,
    // and has to reach the code that installs its VINT handler before that
    // vblank arrives - otherwise the handler dispatches through a null pointer
    // and the game jumps to 0x000000. How much of that code fits in three lines
    // is decided by instruction timing.
    {"GMT5025600", GameQuirks{.charge_ea_time = true}},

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
    // Drawing at the end of the line let that scroll write land on the line it
    // was written in on some frames and the next on others - the flashing, and
    // a fifth text row without its bottom line. The US dump carries the same
    // serial and engine.
    {"GMT16404600", GameQuirks{.render_at_hblank = true}},
    // Sol-Deace (USA), serial "GM T-49206". Its opening copies 6144 words of
    // picture with the screen on, then sets an address for every row, and
    // counts on the chip making it wait (see Vdp::queue_data_write). Without
    // the wait the line interrupt landed between an address and its data: a
    // black band across the Earth, and a gap in the title.
    {"GMT49206", GameQuirks{.write_queue_waits = true}},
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

















