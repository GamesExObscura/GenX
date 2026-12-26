#include "mercury/genesis/genesis.hpp"

#include "mercury/genesis/game_quirks.hpp"
#include "mercury/core/save_state.hpp"
#include <algorithm>

#include <cctype>
#include <cstdlib>
#include <sstream>
#include <string_view>

namespace mercury::genesis {

namespace {

constexpr std::uint32_t kRomEnd = 0x3FFFFF;
constexpr std::uint32_t kZ80Base = 0xA00000;
constexpr std::uint32_t kZ80End = 0xA0FFFF;
constexpr std::uint32_t kIoBase = 0xA10000;
constexpr std::uint32_t kIoEnd = 0xA1001F;
constexpr std::uint32_t kZ80BusReq = 0xA11100;
constexpr std::uint32_t kZ80Reset = 0xA11200;
// MERCURY_LOG_Z80_RESET diagnostics, defined with the Z80 address space below.
void log_z80_reset_edge(bool asserted, std::uint64_t clock, std::uint32_t frame, std::uint32_t pc);
// THE VDP ANSWERS ALL OVER $C00000-$DFFFFF: it looks at only some of the
// address bits (110x x000 xxxx xxxx 000p pppp), so its ports repeat. Earth
// Defense (issue #74) turns the window plane off through the copy at $D00004,
// and kept its map screen's title over the whole stage without it.
constexpr bool is_vdp_port(std::uint32_t address) noexcept {
    return (address & 0xE700E0) == 0xC00000;
}
constexpr std::uint32_t kWorkRamBase = 0xE00000;
constexpr std::uint32_t kHiddenSramBase = 0x200000;
// A serial EEPROM answers on two byte addresses, not a 64KB window. Keeping
// the shadow that narrow is both closer to the hardware and far less likely to
// hide ROM the game needs.
constexpr std::uint32_t kHiddenSramEnd = 0x200001;

// UNLICENSED CARTRIDGES WITH A PROTECTION CHIP (issue #27). Each answers a few
// reads with fixed values, and the game will not run without them. Matched on
// the header's checksum word, the image's own checksum and the size. Most of
// these headers carry no checksum (0); Top Fighter's "checksum" is code that
// happens to sit there, which is just as good a fingerprint.
//
// THE "OR" BANK REGISTER (issues #55-#57). Some of these boards also have a
// byte register written anywhere in $700000-$7FFFFF; while it holds V, a
// cartridge read at A comes from A | (V << 15). Each game copies a stub to
// RAM, masks interrupts, writes the register, calls one routine through it
// and writes 0 again:
//   Mulan        writes 1 at $770077, calls $6000  -> the routine at $E000;
//   Gunfight     writes 1 at $777777, calls $2000  -> the routine at $A000;
//   Top Fighter  writes $2A at a random $7xxxxx address (built from the HV
//                counter | $00704567), calls $067000 -> the routine at
//                $177000, which nothing in the ROM calls directly.
// Read flat, each call lands back in the stub (Mulan, Gunfight: the stub
// recurses until the stack eats RAM) or in data (Top Fighter: an address
// error, whose handler faults again for ever). The value only ever lives
// inside that one routine with interrupts masked, so it is not saved.
//
// THE ECHO CHIP (issue #68): four one-byte latches at $400000-$40000F, one
// for each four bytes. A write anywhere in a group stores the byte; a read
// anywhere in it gives the byte back. Its answers depend on what was written,
// so they cannot be a `reads` list, and they are saved (state version 13):
// one write and its read are three frames apart.
struct ProtectedCart {
    std::uint16_t header_checksum;
    std::uint16_t computed_checksum;
    std::uint32_t size;
    std::array<std::pair<std::uint32_t, std::uint16_t>, 6> reads;
    std::size_t count;
    bool or_bank_register;
    bool echo_chip = false;
};
constexpr std::array<ProtectedCart, 9> kProtectedCarts{{
    // Rockman X3 (Taiwan) (Unl). At $0C8AE6 it builds $A13000 in a register,
    // reads the word there twice and keeps the low nibble; anything but $C
    // prints "DECODE ERROR" and jumps into RAM it never filled. With $C it
    // decodes its program into RAM and starts.
    {0x0000, 0x9D0E, 0x200000, {{{0xA13000, 0x000C}}}, 1, false},
    // Soul Blade (Taiwan) (Unl), issue #53. It keeps a pointer to $400000
    // (from $02A99C, at $FF064C) and checks bytes there twice:
    //   $028B52: byte 6 must be $F0 or byte 2 $98, else $FFFC goes to
    //            $FF0434 - copied at the round start to $FF9C00 and used as a
    //            table index ($09E6F0), which reads a garbage pointer and
    //            dies in an address error ("FIGHT!" never goes away);
    //   $028446: byte 4 must be $AA or $C9.
    // Byte reads, so each answer is the word's high byte.
    {0x0000, 0x0C5B, 0x400000, {{{0x400002, 0x9800}, {0x400004, 0xC900}, {0x400006, 0xF000}}}, 3, false},
    // Super Bubble Bobble (Taiwan) (Unl), issue #54. At $0123E6 it checks
    // byte $400000 for $55 and byte $400002 for $0F; either one wrong sets
    // $FF008E, and the game never leaves its first screen.
    {0x0000, 0x16CD, 0x100000, {{{0x400000, 0x5500}, {0x400002, 0x0F00}}}, 2, false},
    // Top Fighter 2000 MK VIII (Taiwan) (Unl), issue #55. Five checks, each
    // two byte writes to the chip and one byte read, with the addresses and
    // the expected byte in the game's own tables:
    //   $177186 (title): table pointer at $019022; $A8 to $6BD241, $98 to
    //     $6BD2D3, $6BD295 must be $50 ($019035, compared at $177264), or
    //     $FF0850 stays 0 and the first START calls the state table's empty
    //     entry - a black screen;
    //   $178C24 (SELECT PLAYER): table $066D60; $7B to $6125B1, $67 to
    //     $6124D3, $612675 must be $DE, or bit 1 of $FF0601 is set;
    //   $04DDE8 (every fighter, every frame): table $195C7A; $4A to $689B81,
    //     $B5 to $6D8B03, $645B45 must be $25 ($04DE30), or the fighter's
    //     update returns early ($04EFE8);
    //   $04C8DA (fight set-up): table $1E2390; $45 to $6BB241, $4A to
    //     $632D23, $6F5345 must be $54, or $04C94E skips the set-up;
    //   $04CBAE (fight set-up, after $1F79CC): table $024BD8; $87 to $66EA71
    //     and $67A333, $6A35D5 must be $E1, or bit 0 of $FF0607 is set.
    // Odd addresses, so each answer is the word's low byte. It also has the
    // OR bank register (above), used for SELECT PLAYER and the fight set-up
    // ($067000 under $2A -> $177000, $025000 under $35 -> $1AD000,
    // $05A000 under $0F -> $07A000).
    {0x4EB9, 0x5D8B, 0x200000,
     {{{0x6BD294, 0x0050}, {0x612674, 0x00DE}, {0x645B44, 0x0025}, {0x6F5344, 0x0054}, {0x6A35D4, 0x00E1}}},
     5, true},
    // Mulan (Taiwan) (Unl), issue #56: the OR bank register only, used as a
    // new game starts. Its header word is code, as on Top Fighter.
    {0x0404, 0x1B40, 0x200000, {}, 0, true},
    // Gunfight 3 in 1 (Taiwan) (Unl), issues #57 and #78: the OR bank
    // register, used at power-on, and four checks. Each writes two bytes to
    // the chip and needs 0 back:
    //   $00AE2E (Gopher, stage 2): $01 to $632101, $01 to $632103; $632105
    //     is added to A1, the VDP control port's address;
    //   $00B89C (Terminator, stage 3): $0F to $644441, $03 to $644443; the
    //     low four bits of $644445 are added to $FF034F, and $00BC3E leaves
    //     the stage through a return address that is not there unless that
    //     is 0;
    //   $00C7BA (Falling Star, start): $80 to $620241, $00 to $620243;
    //     $620245 is added to A0, the VDP data port's address;
    //   $00023C (vertical interrupt, when $FF007A is $E100): $80 to
    //     $62F321, $00 to $62F323; $62F325 is added to A1.
    // The 1MB dump is the 512KB one with an empty ($FF) second half, which
    // adds nothing to the sum.
    {0x0000, 0x6FF8, 0x100000,
     {{{0x632104, 0x0000}, {0x644444, 0x0000}, {0x620244, 0x0000}, {0x62F324, 0x0000}}}, 4, true},
    {0x0000, 0x6FF8, 0x080000,
     {{{0x632104, 0x0000}, {0x644444, 0x0000}, {0x620244, 0x0000}, {0x62F324, 0x0000}}}, 4, true},
    // Squirrel King (Taiwan) (Unl), issue #68: the echo chip. It keeps its
    // pointer at $FF00FA (built at $016A7A as A0 & $FF7CA784 = $400000).
    //   $0003AC: $01 to $400000, then $400002 is the STAGE NUMBER ($FF0044),
    //            which indexes the level tables (($FF0044 - 1) * 4 at
    //            $012DB0) - read as $FF it is -1, the tables are read from
    //            8 bytes early, and the squirrel falls through the floor and
    //            dies as soon as a game starts;
    //   $000DC6: $27 to $400004, and three frames later $400006 is the row
    //            count of the player-select screen's map ($FF: 65536 rows);
    //   $006626 / $00A0CE: $01 then $00 to $400000 around each act's start,
    //            each read back from $400002 in the same frame.
    {0x0000, 0x8EC8, 0x100000, {}, 0, false, true},
    // King of Fighters '99, The (Taiwan) (En) (Unl), issue #69. Its loader
    // ($1FD000, from the reset vector at $1FE014) reads the word at $A13000
    // at $1FD0E2 and keeps the low nibble. 0 goes on to the game; every other
    // value - $F from an unclaimed read - shows "auxiliary memory access
    // failed" in Chinese and then jumps to $000000, runs the vector table as
    // code into an illegal instruction at $000100, and loops for ever in the
    // handler at $000126: a black screen. Nothing else in the image builds an
    // $A130xx address, so this one answer is all it needs.
    {0xDE3D, 0xDE3D, 0x300000, {{{0xA13000, 0x0000}}}, 1, false},
}};

// MULTICARTS THAT CHANGE GAME ON RESET (issue #61). No menu, and nothing in
// the program writes a register: the image holds several whole games, each
// built to run from address 0, and the cartridge's own logic moves on to the
// next one each time the console's RESET button is pressed. A power cycle
// starts over at the first. Not confirmed on a real cartridge - the image is
// the evidence: the first game boots, it is patched only where it checks its
// checksum and region, and the others can only run if something outside the
// program maps them to 0. Each game is (offset, size); a game's addresses
// repeat across its size, which has to be a power of two. Matched like
// kProtectedCarts. MERCURY_NO_MULTICART=1 maps the image flat, for an A/B.
struct ResetMulticart {
    std::uint16_t header_checksum;
    std::uint16_t computed_checksum;
    std::uint32_t size;
    std::array<std::pair<std::uint32_t, std::uint32_t>, 4> games;
    std::uint8_t count;
};
// Both carts below keep their second and third games in the image's last two
// eighths - the same board, by the look of it, and the way MAME models them.
// The order after the first game is not known for certain; it is image order.
constexpr std::array<ResetMulticart, 2> kResetMulticarts{{
    // 3-in-1 Flashback - World Champ. Soccer - Tecmo World Cup 92 [p1]:
    // Flashback (USA) at 0, the header's; World Championship Soccer at
    // $180000 and Tecmo World Cup '92 (Japan) at $1C0000, 256KB each.
    {0x7D68, 0x8B36, 0x200000,
     {{{0x000000, 0x200000}, {0x180000, 0x040000}, {0x1C0000, 0x040000}}}, 3},
    // 3-in-1 Road Rash - Ms. Pac-Man - Block Out [p1]: Road Rash (USA) at 0,
    // the header's (768KB); Block Out at $0C0000 and Ms. Pac-Man at $0E0000,
    // 128KB each.
    {0x1EF5, 0xF690, 0x100000,
     {{{0x000000, 0x100000}, {0x0C0000, 0x020000}, {0x0E0000, 0x020000}}}, 3},
}};

// MULTICARTS WITH A MENU THAT WRITE $A130xx (issues #66, #67). The menu sits
// inside the first game - the header's start vector points at it - and to
// start a game it writes one byte to $A130xx, whose ADDRESS says where the
// game is: the low byte is its offset in 64KB blocks ($A13008 = $080000). It
// then reloads SP and PC from $000000/$000004, which now come from the game.
// The value written is whatever is in the register at the time and means
// nothing. A1-A6 are taken (the cartridge port has no A0), and the ROM's
// unconnected address lines repeat it over the whole 4MB, so a block past
// the end of the image lands back inside it - the 15-in-1's menu has entries
// at $200000-$500000 of a 2MB image, which start its own games again (at
// later stages). RESET clears the register and so shows the menu again, as
// these boards usually do; not confirmed on either cartridge. Matched like
// kProtectedCarts; MERCURY_NO_MULTICART=1 leaves the register out, for an A/B.
struct MenuMulticart {
    std::uint16_t header_checksum;
    std::uint16_t computed_checksum;
    std::uint32_t size;
};
constexpr std::array<MenuMulticart, 2> kMenuMulticarts{{
    // 5-in-1 Megadrive Portable [p1] (issue #66): Tiny Toon Adventures at 0
    // with the menu at $076500, Sonic at $080000, Spider-Man at $100000,
    // Rambo III at $180000, Championship Pro-Am at $1C0000.
    {0xFFF2, 0x4279, 0x200000},
    // Super 15-in-1 [p1] (issue #67): Shove It! at 0 with the menu at
    // $017A20; Ms. Pac-Man at $020000; the rest at $040000-$1C0000. Seven
    // games: Sunset Riders, Rambo III and the racer appear again under other
    // names, which start them at later stages.
    {0xDB77, 0xFC4D, 0x200000},
}};

// How each Menacer game turns the gun's counter readings into a position on
// the screen (ControllerPort::GunAlignment), by the title in its header.
// Measured: thirteen aims across and six down from one moment in play, with the
// position read back from the game's memory.
struct MenacerGame {
    std::string_view title;
    ControllerPort::GunAlignment alignment;  // start, step, lines, jump, straight
};
constexpr std::array<MenacerGame, 7> kMenacerGames{{
    {"MENACER", {186, 2255, 0, 0}},
    {"T2 ; THE ARCADE GAME", {296, 2229, -8, 0}},
    // Issue #83. The whole right-hand strip past pixel 262 reads as "not on the
    // screen": the game's own table is cut short there, and its calibration
    // screen does not change that.
    {"CORPSE KILLER", {146, 2250, -8, 0, true}},
    {"CRIME PATROL", {132, 2133, 0, 0}},
    {"MAD DOG II", {148, 2130, 19, 0}},
    // The one that runs 256 wide, where the counter's blanking jump comes
    // inside the picture.
    {"MAD DOG MCCREE", {96, 2000, 0, 10}},
    {"WHO SHOT JOHNNY ROCK", {114, 2000, 29, 0}},
}};

// The 32X's SH-2s run at 23.01MHz against the 68000's 7.67MHz, which is three
// to one almost exactly.
constexpr std::int64_t kSh2CyclesPer68k = 3;
// How far the 68000 may get ahead before the SH-2s are run to catch up.
//
// This was 64, chosen because it is what PicoDrive uses as its threshold.
// Ares syncs roughly four times more often - every 50 SH-2 cycles, which is
// about 17 of these - and carries a comment saying the value is tuned and
// naming the two cartridges that hang when it is wrong: Brutal Unleashed in
// its attract mode and Chaotix on its intro screen. Both are on the list of
// cartridges that do not run here, which is reason enough to match the
// tighter figure rather than the looser one.
const std::uint32_t kThirtyTwoXQuantum = [] {
    // MERCURY_32X_QUANTUM overrides it for a measurement. See the note above:
    // this is the granularity at which the two sides observe each other, and a
    // startup handshake is a race decided by it.
    const char* e = std::getenv("MERCURY_32X_QUANTUM");
    const long n = e == nullptr ? 64 : std::strtol(e, nullptr, 10);
    return n > 0 ? static_cast<std::uint32_t>(n) : 64u;
}();

}  // namespace

// The 68000's clock, NTSC and PAL: each console's master clock over seven.
// The Sega CD's sub CPU has its own 12.5MHz crystal whichever it is plugged
// into, so the ratio between the two depends on the console.
constexpr std::uint32_t kM68kClockNtsc = 7'670'453;
constexpr std::uint32_t kM68kClockPal = 7'600'489;

Genesis::Genesis()
    : thirtytwox_(std::make_unique<mercury::thirtytwox::ThirtyTwoX>()),
      segacd_(std::make_unique<mercury::segacd::SegaCd>()) {
    attach_buses();
    reset();
}

void Genesis::attach_buses() noexcept {
    mercury::core::M68kBusCallbacks m68k_bus;
    m68k_bus.read16 = [this](std::uint32_t address) { return read16(address); };
    m68k_bus.write16 = [this](std::uint32_t address, std::uint16_t value) { write16(address, value); };
    m68k_bus.read8 = [this](std::uint32_t address) { return read8(address); };
    m68k_bus.write8 = [this](std::uint32_t address, std::uint8_t value) { write8(address, value); };
    m68k_.attach_bus(std::move(m68k_bus));
    // Gargoyles does TAS on a byte in work RAM when the player is hit and takes
    // a set top bit to mean the player is dead ($00137C). With the write done,
    // the second hit killed - in the first two frames of the first level, for
    // all five lives, before the picture had faded in.
    // MERCURY_TAS_WRITES=1 puts the write back, for an A/B.
    m68k_.set_tas_writes_memory(std::getenv("MERCURY_TAS_WRITES") != nullptr);

    mercury::core::Z80BusCallbacks z80_bus;
    z80_bus.read8 = [this](std::uint16_t address) { return z80_read(address); };
    z80_bus.write8 = [this](std::uint16_t address, std::uint8_t value) { z80_write(address, value); };
    // The Mega Drive's Z80 has no I/O devices on its own port space.
    z80_bus.in = [](std::uint8_t) -> std::uint8_t { return 0xFF; };
    z80_bus.out = [](std::uint8_t, std::uint8_t) {};
    z80_.attach_bus(std::move(z80_bus));

    vdp_.set_memory_reader([this](std::uint32_t address) { return read16(address); });
}

void Genesis::set_pal(bool pal) noexcept {
    pal_ = pal;
    vdp_.set_pal(pal);
    // The adapter reports the console it is plugged into, and a 32X game
    // cross-checks the two. See thirtytwox::Vdp::kNotPal.
    thirtytwox_->vdp().set_ntsc(!pal);
}

void Genesis::reset() noexcept {
    reset_internal(/*power_on=*/true);
}

// The RESET button is not a power cycle: it pulses /RESET at the processors and
// the video chip, but nothing clears RAM, and a battery-backed save obviously
// survives. Games rely on the difference - HardBall III writes its save, prints
// "First time initialization complete. Press RESET to continue" and waits,
// because on the way back up it expects to find that data still in place.
void Genesis::soft_reset() noexcept {
    reset_internal(/*power_on=*/false);
}

void Genesis::reset_internal(bool power_on) noexcept {
    if (power_on) {
        std::fill(work_ram_.begin(), work_ram_.end(), std::uint8_t{0});
        std::fill(z80_ram_.begin(), z80_ram_.end(), std::uint8_t{0});
        vdp_.reset();
    } else {
        vdp_.soft_reset();
    }
    vdp_.set_pal(pal_);
    ym2612_.reset();
    psg_.reset();
    port1_.reset();
    port2_.reset();
    ext_.reset();
    // The four HeartBeat games do not start without their box (issue #71), so
    // a machine nobody has set up comes with it. The program around this one
    // plugs in what the player chose straight after a reset, as always.
    port1_.set_kind(wants_catalyst_ ? ControllerPort::Kind::heartbeat_catalyst
                                    : ControllerPort::Kind::pad3);
    port2_.set_kind(ControllerPort::Kind::pad3);
    ext_.set_kind(ControllerPort::Kind::none);
    z80_bus_requested_ = false;
    z80_reset_asserted_ = true;
    z80_bank_ = 0;
    z80_bank_bits_ = 0;
    z80_cycle_debt_ = 0;
    psg_cycle_debt_ = 0;
    z80_in_vblank_ = false;
    z80_interrupt_cycles_ = 0;
    if (power_on) {
        // A power cycle starts the disc's look for a 32X over (set_cd_32x
        // plugs one in or out across exactly this).
        cd_looked_for_32x_ = false;
        // Diagnostic counters measure a whole run; a reset in the middle of one
        // is part of what is being measured, so they are not cleared here.
        m68k_unimplemented_count_ = 0;
        m68k_unimplemented_opcodes_.clear();
        z80_unimplemented_count_ = 0;
        z80_last_bad_pc_ = 0;
        z80_instructions_ = 0;
        z80_interrupts_ = 0;
        m68k_hint_count_ = 0;
        m68k_vint_count_ = 0;
    }
    // A cartridge that declares battery RAM has it live from power-on, unless
    // the RAM lies over its ROM: only those have the $A130F1 register, and they
    // start with the ROM showing (Cartridge::parse_header). Expecting the rest
    // to switch it on first fails the read-write test games run at boot.
    // Banks start as an identity map, so a cartridge that never touches the
    // mapper behaves exactly as a flat ROM.
    for (std::uint32_t slot = 0; slot < rom_banks_.size(); ++slot) {
        rom_banks_[slot] = slot * 0x80000u;
    }
    // Realtec's board comes out of reset showing its boot block again - the
    // RESET button as well as power-on, since the boot program is what sets
    // the board up and then restarts the 68000 itself.
    realtec_boot_ = realtec_board_;
    realtec_regs_ = {};
    block_base_ = 0;
    block_count_ = 0;
    or_bank_ = 0;
    // Save RAM is on and the first 256KB is showing, unlocked.
    sf004_ = {1, 0, 0, 0};
    // The echo chip's latches: every read the game makes follows its own
    // write, so what they hold at power-on is never seen.
    echo_latches_ = {};
    // A reset multicart (kResetMulticarts) moves on to its next game on the
    // RESET button and back to its first on a power cycle - here, before the
    // 68000 fetches its vectors below, so it starts in the new game.
    if (power_on || multicart_count_ == 0) {
        multicart_game_ = 0;
    } else {
        multicart_game_ = static_cast<std::uint8_t>((multicart_game_ + 1) % multicart_count_);
    }
    sram_enabled_ = cartridge_.header().has_sram && !cartridge_.header().sram_starts_off;
    hidden_sram_active_ = false;
    eeprom_.reset();
    // The T-5740's EEPROM is deselected by power-on; the RESET button does
    // not reach it.
    if (power_on) {
        spi_eeprom_.reset();
    }
    // Per-game behaviour switches, applied before the CPU comes out of reset so
    // the very first instruction already runs under them.
    // MERCURY_QUIRKS_OFF=1 runs a game without them, bar its save memory: does
    // it still need them?
    GameQuirks quirks = quirks_for(cartridge_.header());
    if (const char* off = std::getenv("MERCURY_QUIRKS_OFF"); off != nullptr && *off == '1') {
        quirks = GameQuirks{.force_sram = quirks.force_sram, .sram_start = quirks.sram_start, .sram_end = quirks.sram_end};
    }
    // A DISC HAS NO HEADER TO LOOK UP, so the lookup above returns the
    // defaults for one and this has to come from the disc instead. Applied
    // here rather than in load_cd because reset() runs after it and would
    // otherwise put the cartridge default straight back - which it was
    // silently doing, harmlessly only because the two happened to agree.
    core::M68kCpu::set_charge_ea_time(cd_mode_ ? disc_charges_ea_time()
                                               : quirks.charge_ea_time);
    // MERCURY_CONSOLE_RASTER=0 brings back the timing used up to 1.1.9.
    const char* console_raster = std::getenv("MERCURY_CONSOLE_RASTER");
    vdp_.set_console_raster(console_raster == nullptr || *console_raster != '0');
    // MERCURY_V_STEP=1 (or 0) overrides the table, for an A/B.
    const char* v_step = std::getenv("MERCURY_V_STEP");
    vdp_.set_v_counter_steps_at_hblank(v_step != nullptr ? *v_step == '1' : quirks.v_counter_steps_at_hblank);
    vdp_.set_blank_display_edges(quirks.blank_display_edges);
    vdp_.set_ignore_midscreen_blank(quirks.ignore_midscreen_blank);
    vdp_.set_render_at_hblank(cd_mode_ ? disc_renders_at_hblank() : quirks.render_at_hblank);
    // MERCURY_WRITE_QUEUE=1 (or 0) overrides the table, for an A/B.
    const char* write_queue = std::getenv("MERCURY_WRITE_QUEUE");
    vdp_.set_write_queue_waits(write_queue != nullptr ? *write_queue == '1' : quirks.write_queue_waits);
    if (std::getenv("MERCURY_QUIRK_LOG") != nullptr) {
        std::printf("quirks applied: ea=%d edges=%d midscreen_blank_ignored=%d v_step=%d sram=%d(%06X-%06X) render_at_hblank=%d write_queue=%d\n",
                    quirks.charge_ea_time ? 1 : 0, quirks.blank_display_edges ? 1 : 0,
                    quirks.ignore_midscreen_blank ? 1 : 0, quirks.v_counter_steps_at_hblank ? 1 : 0,
                    quirks.force_sram ? 1 : 0, quirks.sram_start, quirks.sram_end,
                    quirks.render_at_hblank ? 1 : 0, quirks.write_queue_waits ? 1 : 0);
    }
    forced_sram_ = quirks.force_sram;
    forced_sram_start_ = quirks.sram_start;
    forced_sram_end_ = quirks.sram_end;
    // MERCURY_FORCE_SRAM=200000-20FFFF: battery RAM in that window for any
    // cartridge. Diagnostics only - it tests whether a game wants save RAM its
    // header doesn't declare before the game is given a quirk entry.
    if (const char* e = std::getenv("MERCURY_FORCE_SRAM"); e != nullptr && *e != '\0') {
        unsigned start = 0;
        unsigned end = 0;
        if (std::sscanf(e, "%x-%x", &start, &end) == 2 && end > start) {
            forced_sram_ = true;
            forced_sram_start_ = start;
            forced_sram_end_ = end;
        }
    }
    // Only Virtua Racing carries an SVP. Attaching the ROM is what arms the DSP;
    // for every other cartridge it stays detached and declines every address.
    if (cartridge_.loaded() && cartridge_.header().serial.find("MK-1229") != std::string::npos) {
        svp_.attach_rom(cartridge_.rom().data(), cartridge_.rom().size());
        // The whole cartridge lags, not just the DSP's DRAM. The SVP and the
        // 68000 share the cartridge bus - the board deliberately staggers them
        // with a delayed, inverted clock "to allow interleaved reads on the
        // external ROM by both the Mega Drive and the SVP" - so a VDP DMA burst
        // reading either the DRAM or the ROM gets the PREVIOUS word back.
        //
        // Virtua Racing compensates in both cases by programming its source two
        // bytes high, and it says so in its own data: every entry in the
        // needle-artwork table at 0x35A86 stores the VDP register values next
        // to the real address, and they differ by exactly 2 -
        //   95 FE 96 B1 97 0E -> 0x1D63FC, alongside 00 1D 63 FA.
        // Covering only the DRAM left every ROM transfer one word early, which
        // shifts each tile row into its neighbour's half and cuts the
        // tachometer needle into offset pieces.
        vdp_.set_dma_lag_range(0x000000, 0x3FFFFF);
    } else if (cd_mode_) {
        svp_.attach_rom(nullptr, 0);
        // Word RAM lags a VDP DMA by one word exactly as the SVP cartridge
        // does: the first word written is whatever was left on the bus, and
        // the last source word is never read. Genesis Plus GX applies the one
        // rule to both, for the same bus reason.
        vdp_.set_dma_lag_range(0x200000, 0x3FFFFF);
    } else if (cd_attached_) {
        svp_.attach_rom(nullptr, 0);
        // The same Word RAM lag, where Mode 1 puts Word RAM.
        vdp_.set_dma_lag_range(0x600000, 0x7FFFFF);
    } else {
        svp_.attach_rom(nullptr, 0);
        vdp_.set_dma_lag_range(0, 0);
    }
    svp_.reset();
    // The CD unit restarts with the console. Power-on clears its RAM; the
    // RESET button leaves RAM and the battery RAM alone.
    if (cd_unit_active()) {
        segacd_->reset(power_on);
    }
    svp_cycle_debt_ = 0;
    // Back to inert: ADEN clear, both SH-2s held. A reset has to put the
    // adapter back where a cartridge expects to find it, or a soft reset
    // would leave the 32X half-started.
    thirtytwox_->reset();
    // With a disc in, the slot is EMPTY and has to keep reading that way: the
    // 32X firmware picks its boot path off nCART, and re-attaching the (now
    // cleared) cartridge here would tell it a cartridge is present again.
    thirtytwox_->attach_rom(cd_mode_ ? nullptr : &cartridge_.rom());
    z80_.reset();
    // The 68000 takes SSP and PC from the first two vectors in the cartridge.
    m68k_.reset();
}

// Whether this disc wants the 68000's effective-address time charged.
//
// A disc has no cartridge header, so there is no quirk table to look it up
// in - and it matters more on a disc than on a cartridge, because the main
// CPU's speed is measured against a sub CPU and a 1x drive rather than only
// against the video chip.
//
// On by default, and that is the accurate setting: against the ProcessorTests
// vectors, off is wrong on 292,752 of 653,265 instructions and on is wrong on
// 59,143. It is also what makes The Lawnmower Man play its intro rather than
// sit on its title screen.
//
// Heart of the Alien used to be the exception, with it off: with the Sega CD
// models GenX had before its own, it held a black screen with it on. With
// GenX's own models it plays with it on - the same intro and title screen,
// the same 123 sectors and its CD audio over 6000 frames - and it has to be
// on now. The BIOS reads each boot block out of the data controller with a
// loop of `move.w (a2),(a0)+ ; nop` that takes no notice of DSR, one word
// every 16 cycles on a real 68000 against the controller's 12; charged
// without its addressing time the loop takes 8, gets ahead of the transfer,
// and half of what it reads is a word not yet there - so the disc header
// never matches and the BIOS gives up on the disc. Kept as a switch for the
// next disc that needs one.
bool Genesis::disc_charges_ea_time() const {
    return true;
}

// The discs whose video needs Vdp::set_render_at_hblank - see there. Only
// Mortal Kombat so far; the other five discs whose picture changed under it in
// the 2026-10-03 sweep came out even against Genesis Plus GX, so they keep the
// timing every other game uses.
bool Genesis::disc_renders_at_hblank() const {
    if (!segacd_->disc().loaded()) {
        return false;
    }
    return segacd_->disc().title().rfind("MORTAL KOMBAT", 0) == 0;
}

Genesis::LoadResult Genesis::load_cd(const std::filesystem::path& disc,
                                     const std::vector<std::uint8_t>& bios) {
    LoadResult result;
    std::string error;
    if (!segacd_->load_bios(bios, error)) {
        result.message = error;
        return result;
    }
    if (disc.empty()) {
        segacd_->eject_disc();
    } else if (!segacd_->insert_disc(disc, error)) {
        result.message = error;
        return result;
    }
    cheat_watches_.clear();
    // No cartridge: the CD unit answers the whole bottom of the map. Taking
    // the cartridge out rather than merely shadowing it keeps the 32X, the
    // SVP and the battery code from finding a stale one.
    cartridge_ = Cartridge{};
    cd_mode_ = true;
    wants_catalyst_ = false;
    team_player_port_ = team_player_port_of(segacd_->disc().header());
    recognise_gun_game();
    save_chip_wiring_ = SaveChipWiring::unknown;
    eeprom_.insert(SerialEeprom::Chip::k24c02);
    cd_attached_ = false;
    t5740_board_ = false;
    realtec_board_ = false;
    menu_multicart_ = false;
    protection_count_ = 0;
    echo_chip_ = false;
    or_bank_board_ = false;
    or_bank_ = 0;
    multicart_count_ = 0;
    multicart_game_ = 0;
    // The 68000's timing comes from the disc rather than a quirk table - see
    // disc_charges_ea_time - and reset() below is what applies it.
    // THE 32X IS STILL PLUGGED IN, and a few discs are "Sega CD 32X" titles
    // that use both add-ons at once (Night Trap, Supreme Warrior, Corpse
    // Killer, Fahrenheit disc 2). The adapter's registers are decoded either
    // way; what those discs need is for the SH-2s to have something to run.
    //
    // A cartridge carries a startup block in its header and GenX synthesises
    // the boot sequence from it. A disc has no such header - the game loads
    // its SH-2 code from the disc itself and expects the adapter's own
    // firmware to be running - so on a disc the REAL 32X BIOS is the only way
    // in, and without it the SH-2s stay parked. PicoDrive draws the same line
    // (it skips the cartridge initial-data-load when no cartridge is in).
    thirtytwox_->attach_rom(nullptr);
    thirtytwox_->attach_bios(disc);
    // AND WITHOUT THAT BIOS THE 32X IS UNPLUGGED, not left attached and dead.
    // A disc that finds a 32X believes it, and a 32X that cannot run is worse
    // than none: Fahrenheit's first disc and Surgical Strike look for one and,
    // finding it, ask for their 32X disc - which then cannot start either. On
    // a Sega CD alone they play their Sega CD versions, which is what a player
    // with no 32X BIOS can actually run. The player can also unplug it on
    // purpose (set_cd_32x) to get those versions with the BIOS present.
    thirtytwox_plugged_ = cd_32x_wanted_ && thirtytwox_->bios_loaded();
    cd_looked_for_32x_ = false;
    // The console is whatever the BIOS belongs to: a Mega-CD and its BIOS are
    // one unit, and the BIOS checks the version register at power-on and
    // refuses to start on any other console. Telling a Japanese BIOS it was on
    // a US machine is what showed "ERROR! THIS IS AN NTSC-COMPATIBLE MEGA-CD
    // FOR EXCLUSIVE USE IN JAPAN..." - and the Southeast Asian one is a
    // Japanese-type console that runs at 50Hz. A BIOS that does not say
    // (no region message, no header letter) falls back to the disc's region.
    char console = segacd_->console_region();
    if (console == 0 && segacd_->disc().loaded()) {
        console = segacd_->disc().region();
    }
    domestic_ = console == 'J' || console == 'A';
    set_pal(console == 'E' || console == 'A');
    reset();
    std::ostringstream message;
    message << segacd_->bios_description();
    if (segacd_->disc().loaded()) {
        message << "\n" << segacd_->disc().title() << "\n" << segacd_->disc().describe();
    } else {
        message << "\nno disc";
    }
    result.loaded = true;
    result.message = message.str();
    return result;
}

// MODE 1 (issue #28). The console boots the cartridge as usual - its vectors,
// its region, its quirks and its battery - and the Sega CD answers above it,
// at $400000-$7FFFFF and $A12000. The cartridge is what starts the CD side:
// it copies the sub CPU's program out of the BIOS (and its own after it) into
// program RAM through the $420000 window, then releases the sub CPU. Nothing
// of the BIOS runs on the 68000 unless the cartridge calls into it.
Genesis::LoadResult Genesis::attach_cd(const std::filesystem::path& disc,
                                       const std::vector<std::uint8_t>& bios) {
    LoadResult result;
    if (cd_mode_ || !cartridge_.loaded()) {
        result.message = "a disc can only go under a cartridge that is already loaded";
        return result;
    }
    std::string error;
    if (!segacd_->load_bios(bios, error)) {
        result.message = error;
        return result;
    }
    if (!segacd_->insert_disc(disc, error)) {
        result.message = error;
        return result;
    }
    cd_attached_ = true;
    reset();
    std::ostringstream message;
    message << "Sega CD under the cartridge (Mode 1)\n"
            << segacd_->bios_description() << "\n"
            << segacd_->disc().title() << "\n"
            << segacd_->disc().describe();
    result.loaded = true;
    result.message = message.str();
    return result;
}

void Genesis::detach_cd() noexcept {
    if (!cd_attached_) {
        return;
    }
    cd_attached_ = false;
    segacd_->eject_disc();
    reset();
}

// THE YM2612'S RESET PIN IS THE Z80'S. On a Mega Drive the chip's /IC is
// wired to the Z80 reset line, so the 68000 putting the Z80 into reset
// silences the FM as well: every register, envelope and the DAC back to
// power-on. Fantastic Dizzy (issue #20) depends on it. Opening the inventory,
// its Z80 driver re-initialises the chip - keys every channel off, then sets
// full volume and release rate 0 - and a few frames later the 68000 resets
// the Z80. Without the chip reset the note that was playing went on at full
// volume with the slowest release there is: a buzz for as long as the menu
// was open, where Kega Fusion goes silent. Genesis Plus GX resets the chip at
// the same moment.
void Genesis::note_z80_reset_asserted() noexcept {
    ++z80_reset_asserts_;
    z80_reset_last_frame_ = vdp_.frames_elapsed();
    // MERCURY_NO_YM_ON_Z80_RESET=1 leaves the chip alone, for an A/B on the
    // same build.
    static const bool keep_chip = [] {
        const char* e = std::getenv("MERCURY_NO_YM_ON_Z80_RESET");
        return e != nullptr && e[0] != '0';
    }();
    if (!keep_chip) {
        ym2612_.reset_chip();
    }
}

// The console a cartridge runs on: the header's choice unless the user picked
// one (issue #35 - homebrew such as chaekopan that needs a 50Hz console its
// header doesn't ask for). A disc is left alone: its region comes from the
// BIOS, and the BIOS refuses a console of the wrong region.
void Genesis::apply_cartridge_region() noexcept {
    if (cd_mode_) {
        return;
    }
    switch (region_override_) {
        case 'E':
            set_pal(true);
            domestic_ = false;
            break;
        case 'U':
            set_pal(false);
            domestic_ = false;
            break;
        case 'J':
            set_pal(false);
            domestic_ = true;
            break;
        default:
            set_pal(cartridge_pal_);
            domestic_ = false;
            break;
    }
}

void Genesis::set_cd_32x(bool wanted) noexcept {
    cd_32x_wanted_ = wanted;
    if (cd_mode_) {
        thirtytwox_plugged_ = wanted && thirtytwox_->bios_loaded();
    }
}

Genesis::LoadResult Genesis::load_rom(const std::filesystem::path& path) {
    LoadResult result;
    std::string error;
    if (!cartridge_.load(path, error)) {
        result.message = error;
        return result;
    }
    cheat_watches_.clear();
    // A cartridge takes the CD unit out of the picture again, and with it
    // the Sega CD's console region: cartridges run on an overseas console.
    // A disc under the previous cartridge goes too (attach_cd puts one back),
    // and its file is let go of.
    if (cd_attached_) {
        segacd_->eject_disc();
    }
    cd_mode_ = false;
    cd_attached_ = false;
    domestic_ = false;
    // WaterMelon's T-5740 board, by product code (Pier Solar is T-574023).
    // Its EEPROM starts erased; a save file, if there is one, is loaded over
    // this by the host afterwards.
    t5740_board_ = cartridge_.header().serial.find("T-5740") != std::string::npos;
    // MERCURY_NO_T5740=1: an ordinary cartridge whatever the serial says, for
    // an A/B on homebrew that borrows Pier Solar's product code.
    if (const char* e = std::getenv("MERCURY_NO_T5740"); e != nullptr && e[0] != '0') {
        t5740_board_ = false;
    }
    // A new cartridge brings its own save memory. The last one's stayed behind
    // here until 1.2.0, so a game with no save file yet was shown the save of
    // whatever had been open before it.
    std::fill(sram_.begin(), sram_.end(), std::uint8_t{0xFF});
    // Realtec's board, from the image (is_realtec_image). MERCURY_NO_REALTEC=1
    // maps the ROM flat instead, for an A/B.
    realtec_board_ = is_realtec_image(cartridge_.rom());
    // The exercise box, for the four games made for it. Their driver sends the
    // box this text and waits for the answer, so a cartridge that has it needs
    // one and a cartridge that does not has no use for one.
    {
        static constexpr std::string_view kHello = "(C) HEARTBEAT CORP.";
        const auto& image = cartridge_.rom();
        wants_catalyst_ = std::string_view(reinterpret_cast<const char*>(image.data()), image.size())
                              .find(kHello) != std::string_view::npos;
    }
    team_player_port_ = team_player_port_of(cartridge_.rom());
    recognise_gun_game();
    find_save_chip();
    // The SF-004 board, by the product code in the header.
    sf004_board_ = cartridge_.header().serial.find("SF-004") != std::string::npos;
    if (const char* e = std::getenv("MERCURY_NO_REALTEC"); e != nullptr && e[0] != '0') {
        realtec_board_ = false;
    }
    // A cartridge always has the 32X under it - the adapter switches itself
    // on from the header, and stays inert for a Mega Drive game.
    thirtytwox_plugged_ = true;
    cd_looked_for_32x_ = false;
    // Region byte drives the machine's timing. 'E' and 'A' are the PAL markers;
    // everything else, including the common "JUE", runs at 60Hz here.
    const auto& region = cartridge_.header().region;
    const bool pal_only = !region.empty() &&
                          region.find('U') == std::string::npos &&
                          region.find('J') == std::string::npos &&
                          (region.find('E') != std::string::npos || region.find('A') != std::string::npos);
    // A few European cartridges list every region in the header but refuse a
    // 60Hz console in code (needs_pal_console). The image's own checksum is
    // only worked out for a header that carries none, the one case that needs
    // it.
    const std::uint16_t computed =
        cartridge_.header().checksum == 0 ? cartridge_.compute_checksum() : cartridge_.header().checksum;
    cartridge_pal_ = pal_only || needs_pal_console(cartridge_.header(), computed);
    // A protection chip's fixed answers, for the unlicensed cartridges that
    // check for one (kProtectedCarts). The image's own sum is worked out only
    // for a cartridge whose header word and size already match an entry - for
    // a header with no checksum, `computed` is that sum already.
    // MERCURY_NO_PROTECTION=1 leaves the chip out, for an A/B.
    protection_count_ = 0;
    or_bank_board_ = false;
    echo_chip_ = false;
    if (const char* e = std::getenv("MERCURY_NO_PROTECTION"); e == nullptr || e[0] == '0') {
        const auto header_checksum = cartridge_.header().checksum;
        for (const auto& cart : kProtectedCarts) {
            if (header_checksum != cart.header_checksum || cartridge_.rom().size() != cart.size) {
                continue;
            }
            const std::uint16_t own = header_checksum == 0 ? computed : cartridge_.compute_checksum();
            if (own == cart.computed_checksum) {
                protection_reads_ = cart.reads;
                protection_count_ = cart.count;
                or_bank_board_ = cart.or_bank_register;
                echo_chip_ = cart.echo_chip;
            }
        }
    }
    // A multicart that changes game on RESET (kResetMulticarts).
    multicart_count_ = 0;
    multicart_game_ = 0;
    menu_multicart_ = false;
    if (const char* e = std::getenv("MERCURY_NO_MULTICART"); e == nullptr || e[0] == '0') {
        for (const auto& cart : kResetMulticarts) {
            if (cartridge_.header().checksum == cart.header_checksum &&
                cartridge_.rom().size() == cart.size &&
                cartridge_.compute_checksum() == cart.computed_checksum) {
                multicart_games_ = cart.games;
                multicart_count_ = cart.count;
            }
        }
        // And one with a menu (kMenuMulticarts).
        for (const auto& cart : kMenuMulticarts) {
            if (cartridge_.header().checksum == cart.header_checksum &&
                cartridge_.rom().size() == cart.size &&
                cartridge_.compute_checksum() == cart.computed_checksum) {
                menu_multicart_ = true;
            }
        }
    }
    apply_cartridge_region();
    // The adapter's own firmware, if it is on disk near the cartridge. Found
    // before the reset so the processors come out of it into real code rather
    // than into the synthesised stand-in. Absent, everything carries on as
    // before - see ThirtyTwoX::attach_bios.
    thirtytwox_->attach_bios(path);
    reset();
    // One cartridge, two buses. The SH-2s see the same ROM the 68000 does,
    // by reference rather than by copy - these are megabytes.
    thirtytwox_->attach_rom(&cartridge_.rom());
    result.loaded = true;
    result.message = cartridge_.describe();
    return result;
}

// --- 68000 address space ---------------------------------------------------

// A cart whose declared battery window is only a byte or two wide does not have
// parallel RAM at all - that is a serial EEPROM, which answers on one or two
// byte addresses. The header has no way to say so, so the width is the tell.
bool Genesis::serial_eeprom_cart() const noexcept {
    if (save_chip_wiring_ != SaveChipWiring::unknown) {
        return true;
    }
    const auto& header = cartridge_.header();
    // The window also has to be where a device would actually sit. Some headers
    // carry a byte-wide window at a nonsense address inside the ROM - Sports
    // Talk Baseball declares $030D41 - and treating that as a device shadows
    // real program data.
    return header.has_sram && (header.sram_end - header.sram_start) < 2 &&
           header.sram_start >= kHiddenSramBase && header.sram_start <= 0x20FFFF;
}

// WHICH SAVE CHIP, AND WHICH PINS. Read out of each game's own routines, as the
// headers say nothing useful: some declare one byte, some a byte in the middle
// of the ROM, most of these nothing at all.
//   sega     $200001: data bit 0, clock bit 1, both ways.
//   ea       words at $200000: data bit 7, clock bit 6 (Rings of Power $42EBA).
//   nba_jam  words at $200000: written as sega, but answered on bit 1. The game
//            asks again until the chip acknowledges, so with the answer on bit
//            0 it waited for ever on a black screen after its logos ($13FA06).
//   acclaim  a byte each: clock at $200000, data at $200001, bit 0 of both.
// The chip follows from how a game addresses it. Acclaim's put address bits 8-10
// in the device byte (NBA Jam TE $AFA), but College Slam and Frank Thomas send
// two address bytes ($12A6); Sega's and EA's send no device byte ($43042).
void Genesis::find_save_chip() noexcept {
    using Chip = SerialEeprom::Chip;
    using Wiring = SaveChipWiring;
    struct SaveChipCart {
        std::string_view serial;
        Wiring wiring;
        Chip chip;
    };
    static constexpr SaveChipCart kSaveChipCarts[] = {
        {"MK-1215", Wiring::sega, Chip::kX24c01},      // Evander Holyfield's Boxing
        {"MK-1228", Wiring::sega, Chip::kX24c01},      // Greatest Heavyweights
        {"G-4060", Wiring::sega, Chip::kX24c01},       // Wonder Boy in Monster World
        {"00001211", Wiring::sega, Chip::kX24c01},     // Sports Talk Baseball
        {"T-50176", Wiring::ea, Chip::kX24c01},        // Rings of Power
        {"T-50396", Wiring::ea, Chip::kX24c01},        // NHLPA Hockey 93
        {"T-50446", Wiring::ea, Chip::kX24c01},        // John Madden Football '93
        {"T-50516", Wiring::ea, Chip::kX24c01},        // ...Championship Edition
        {"T-50606", Wiring::ea, Chip::kX24c01},        // Bill Walsh College Football
        {"T-081326", Wiring::nba_jam, Chip::k24c02},   // NBA Jam
        {"T-081276", Wiring::acclaim, Chip::k24c16},   // NFL Quarterback Club
        {"T-81406", Wiring::acclaim, Chip::k24c16},    // NBA Jam TE, Blockbuster II
        {"T-081586", Wiring::acclaim, Chip::k24c16},   // NFL Quarterback Club 96
        {"T-8104B", Wiring::acclaim, Chip::k24c16},    // NBA Jam TE, 32X
        {"T-8102B", Wiring::acclaim, Chip::k24c16},    // NFL Quarterback Club, 32X
        {"T-81476", Wiring::acclaim, Chip::k24c65},    // Frank Thomas Baseball
        {"T-81576", Wiring::acclaim, Chip::k24c65},    // College Slam
    };
    save_chip_wiring_ = Wiring::unknown;
    auto chip = Chip::k24c02;
    for (const auto& cart : kSaveChipCarts) {
        if (cartridge_.header().serial.find(cart.serial) != std::string::npos) {
            save_chip_wiring_ = cart.wiring;
            chip = cart.chip;
        }
    }
    eeprom_.insert(chip);
}

// A write to the chip's two addresses. The 68000 puts a byte on both halves of
// the bus, so an even address and a word's high byte are the same thing here.
void Genesis::eeprom_write(std::uint32_t address, std::uint16_t value, bool word) noexcept {
    battery_dirty_ = true;
    switch (save_chip_wiring_) {
        case SaveChipWiring::ea:
            eeprom_.write_lines((value & 0x80) != 0, (value & 0x40) != 0);
            return;
        case SaveChipWiring::acclaim:
            if (word) {
                eeprom_.write_lines((value & 0x0001) != 0, (value & 0x0100) != 0);
            } else if ((address & 1) != 0) {
                eeprom_.write_lines((value & 0x01) != 0, eeprom_.scl());
            } else {
                eeprom_.write_lines(eeprom_.sda(), (value & 0x01) != 0);
            }
            return;
        case SaveChipWiring::unknown:
        case SaveChipWiring::sega:
        case SaveChipWiring::nba_jam:
            break;
    }
    eeprom_.write_byte(static_cast<std::uint8_t>(value & 0xFF));
}

void Genesis::log_traced_read(std::uint32_t address) const noexcept {
    static const std::pair<std::uint32_t, std::uint32_t> range = [] {
        const char* e = std::getenv("MERCURY_READ_LOG");
        if (e == nullptr) return std::pair<std::uint32_t, std::uint32_t>{1, 0};
        char* end = nullptr;
        const auto lo = static_cast<std::uint32_t>(std::strtoul(e, &end, 16));
        const auto hi = (end != nullptr && *end == '-') ? static_cast<std::uint32_t>(std::strtoul(end + 1, nullptr, 16)) : lo;
        return std::pair<std::uint32_t, std::uint32_t>{lo, hi};
    }();
    static int logged = 0;
    if (address >= range.first && address <= range.second && logged < 300) {
        ++logged;
        std::fprintf(stderr, "read %06X pc=%06X frame=%u line=%u\n", address & 0xFFFFFF,
                     m68k_.registers().pc & 0xFFFFFF, vdp_.frames_elapsed(), vdp_.scanline());
    }
}

std::uint32_t Genesis::map_rom(std::uint32_t address) const noexcept {
    // A reset multicart's later games (kResetMulticarts); the first is the
    // plain map below.
    if (multicart_game_ != 0) {
        const auto& game = multicart_games_[multicart_game_];
        return game.first + (address & (game.second - 1));
    }
    if (sf004_board_) {
        return sf004_map(address);
    }
    if (realtec_board_ || menu_multicart_) {
        const auto size = static_cast<std::uint32_t>(cartridge_.rom().size());
        if (realtec_boot_) {
            // The last 8KB, repeated every 8KB from $000000 up.
            return (size - 0x2000u) + (address & 0x1FFFu);
        }
        if (block_count_ != 0) {
            const auto block = block_base_ + ((address >> 16) % block_count_);
            return ((block << 16) | (address & 0xFFFFu)) % size;
        }
    }
    // The OR bank register (kProtectedCarts) - zero on every other board.
    if (or_bank_ != 0) {
        address |= static_cast<std::uint32_t>(or_bank_) << 15;
    }
    return rom_banks_[(address >> 19) & 0x07] | (address & 0x7FFFF);
}

// WHICH GAMES GET A TEAM PLAYER, AND WHERE (issue #70). The header says so: at
// $190 it lists the controllers the game was made for by letter, J for the pad
// first, and 4 is the Team Player. Of the 38 in the library that say it, 33
// take players 1 to 4 from the adapter in port 1, and several of those leave
// player 1 with no pad at all when it is in port 2 instead. The rest:
//   ATP Tour and Columns III want player 1 on port 1's own pad and players 2
//     to 4 on an adapter in port 2 - ATP Tour shows a picture of it - and with
//     the adapter in port 1, players 2 to 4 do nothing;
//   Madden NFL 98 and NHL 98 say 4 and have no code for it. Player 1 is dead
//     with one plugged in;
//   Onslaught's header is not laid out like the others, and does not mean it;
//   Jeopardy! on Sega CD says 4 and no J. It reads both ports as plain pads,
//     and whoever's port has the adapter in it cannot play.
// And Gauntlet IV has it without saying so.
void Genesis::recognise_gun_game() {
    std::string title;
    if (cd_mode_) {
        title = segacd_->disc().title();
    } else {
        title = cartridge_.header().overseas_title + " " + cartridge_.header().domestic_title;
    }
    std::transform(title.begin(), title.end(), title.begin(), [](unsigned char c) {
        return static_cast<char>(std::toupper(c));
    });
    ControllerPort::GunAlignment alignment{};
    for (const auto& game : kMenacerGames) {
        if (title.find(game.title) != std::string::npos) {
            alignment = game.alignment;
            break;
        }
    }
    port1_.set_menacer_alignment(alignment);
    port2_.set_menacer_alignment(alignment);
}

int Genesis::team_player_port_of(const std::vector<std::uint8_t>& image) noexcept {
    if (image.size() < 0x200) {
        return 0;
    }
    const auto field = [&image](std::size_t at, std::size_t size) {
        return std::string_view(reinterpret_cast<const char*>(image.data()) + at, size);
    };
    const auto serial = field(0x180, 14);
    const auto is = [&serial](std::string_view code) { return serial.find(code) != std::string_view::npos; };
    if (is("T-48123")) {  // Gauntlet IV
        return 1;
    }
    const auto devices = field(0x190, 16);
    if (devices[0] != 'J' || devices.find('4') == std::string_view::npos ||
        is("T-172196") || is("T-172176")) {  // Madden NFL 98, NHL 98
        return 0;
    }
    return is("T-23056") || is("MK-1234") ? 2 : 1;  // Columns III, ATP Tour
}

// Realtec's board (issue #30): a ROM whose last 8KB starts with a 68000
// vector table and carries "SEGA" at its own $100 - the boot program the
// board shows from reset. Whac-a-Critter has nothing at the game's own $100;
// Earth Defense (issue #74) has a "SEGA" there too, so for a ROM like that
// the boot program must also name all three of the board's registers.
bool Genesis::is_realtec_image(const std::vector<std::uint8_t>& rom) noexcept {
    if (rom.size() < 0x4000 || (rom.size() % 0x2000) != 0) {
        return false;
    }
    const auto text_at = [&rom](std::size_t at) {
        return rom[at] == 'S' && rom[at + 1] == 'E' && rom[at + 2] == 'G' && rom[at + 3] == 'A';
    };
    const std::size_t boot = rom.size() - 0x2000;
    if (!text_at(boot + 0x100)) {
        return false;
    }
    if (text_at(0x100)) {
        for (const std::uint8_t high : {std::uint8_t{0x00}, std::uint8_t{0x20}, std::uint8_t{0x40}}) {
            const std::array<std::uint8_t, 4> reg{0x00, 0x40, high, 0x00};
            if (std::search(rom.end() - 0x2000, rom.end(), reg.begin(), reg.end()) == rom.end()) {
                return false;
            }
        }
    }
    const auto long_at = [&rom](std::size_t at) {
        return (static_cast<std::uint32_t>(rom[at]) << 24) | (static_cast<std::uint32_t>(rom[at + 1]) << 16) |
               (static_cast<std::uint32_t>(rom[at + 2]) << 8) | rom[at + 3];
    };
    // A stack in work RAM and a start address inside the cartridge.
    const auto stack = long_at(boot);
    const auto start = long_at(boot + 4);
    return (stack & 0xFF0000u) == 0xFF0000u && start >= 0x200 && start <= kRomEnd;
}

void Genesis::realtec_write(std::uint32_t address, std::uint8_t value) noexcept {
    switch (address & 0xFFFFFEu) {
        case 0x402000:
            // How many 128KB blocks to show.
            realtec_regs_[1] = value;
            return;
        case 0x404000:
            // The low bits of where they start, in 128KB blocks.
            realtec_regs_[2] = static_cast<std::uint8_t>(value & 0x07);
            return;
        case 0x400000: {
            // The high bits (1 and 2; bit 0 is set on every write), and the
            // switch itself. A size of nothing leaves the board as it was.
            realtec_regs_[0] = static_cast<std::uint8_t>(value & 0x06);
            const std::uint32_t blocks = static_cast<std::uint32_t>(realtec_regs_[1]) * 2u;
            if (blocks != 0) {
                block_base_ = (static_cast<std::uint32_t>(realtec_regs_[2]) << 1) |
                              (static_cast<std::uint32_t>(realtec_regs_[0]) << 3);
                block_count_ = blocks;
                realtec_boot_ = false;
            }
            return;
        }
        default:
            return;
    }
}

// A menu multicart's register (kMenuMulticarts): a write anywhere in
// $A13000-$A1307F, byte or word, whatever the value. A1-A6 of the address are
// the game's offset in 64KB blocks, and the image's own size wraps it. Block 0
// is the plain map the board comes out of reset with.
void Genesis::menu_multicart_write(std::uint32_t address) noexcept {
    const auto size = static_cast<std::uint32_t>(cartridge_.rom().size());
    const std::uint32_t image_blocks = (size + 0xFFFFu) >> 16;
    const std::uint32_t block = image_blocks == 0 ? 0 : (address & 0x7Eu) % image_blocks;
    block_base_ = block;
    // 64 blocks is the whole 4MB, so the window never repeats inside it and
    // only the image size wraps it - see map_rom.
    block_count_ = block == 0 ? 0 : 64;
}

// THE SF-004 BOARD (issue #72): Super Fighter Team's Star Odyssey. Three
// registers, written at $xD00-$xFFF of the first 64KB - in the middle of the
// ROM - with bits 8-11 of the address choosing which:
//   $D  bit 7: save RAM at $200000 on;
//   $E  bits 5-6: what $000000-$1FFFFF shows - 0 the first 256KB over and
//       over (as from reset), 1 the ROM from the chosen bank up to $13FFFF,
//       2 nothing. Bit 7 clear also locks all three until the next reset;
//   $F  bits 4-6: the bank, in 256KB steps. This also shows it (1 above).
// Reading $A130xx gives the bank back in bits 4-6. $200000 up is the whole
// ROM from its start, whatever the registers say.
//
// The game cannot start without any of this. Its first instructions work the
// register addresses out of what $A130xx reads, take more of them from bank
// 6, and leave $0E in save RAM at $206001; then they show bank 1 and start
// the program there, which reads $206001 back to find register $E again.
// The rest is the board as MAME describes it.
void Genesis::sf004_write(std::uint32_t address, std::uint8_t value) noexcept {
    if (sf004_[kSf004Locked] != 0) {
        return;
    }
    switch ((address >> 8) & 0x0F) {
        case 0x0D:
            sf004_[kSf004Ram] = value >> 7;
            return;
        case 0x0E:
            sf004_[kSf004Mode] = (value & 0x20) != 0 ? 2 : (value & 0x40) != 0 ? 1 : 0;
            sf004_[kSf004Locked] = (value & 0x80) != 0 ? 0 : 1;
            return;
        case 0x0F:
            sf004_[kSf004Base] = (value >> 4) & 0x07;
            sf004_[kSf004Mode] = 1;
            return;
        default:
            return;
    }
}

std::uint32_t Genesis::sf004_map(std::uint32_t address) const noexcept {
    constexpr std::uint32_t kNothing = 0xFFFFFFFF;  // reads as open bus
    if (address >= 0x200000) {
        return address & 0x1FFFFF;
    }
    if (sf004_[kSf004Mode] == 0) {
        return address & 0x3FFFF;
    }
    if (sf004_[kSf004Mode] == 1 && address < 0x140000) {
        return (sf004_[kSf004Base] * 0x40000u + address) & 0x1FFFFF;
    }
    return kNothing;
}

std::uint32_t Genesis::sram_offset(std::uint32_t address) const noexcept {
    if (sf004_board_) {
        return address & 0xFFFF;
    }
    const auto base = forced_sram_ ? forced_sram_start_ : cartridge_.header().sram_start;
    return (address - base) & 0xFFFF;
}

bool Genesis::in_sram(std::uint32_t address) const noexcept {
    if (sf004_board_) {
        return sf004_[kSf004Ram] != 0 && (address & 0xFF0000) == 0x200000;
    }
    // A cartridge whose header lies about its battery RAM gets the window from
    // the quirk table instead, and skips the header-derived tests entirely.
    if (forced_sram_) {
        return address >= forced_sram_start_ && address <= forced_sram_end_;
    }
    const auto& header = cartridge_.header();
    return sram_enabled_ && header.has_sram && !serial_eeprom_cart() &&
           address >= header.sram_start && address <= header.sram_end;
}

// Several carts - the Acclaim sports titles in particular - carry a serial
// EEPROM at $200000 but declare nothing in the header. They prove it is there
// at boot by writing a bit and reading it back, and halt in a crash handler if
// the value does not survive.
//
// Shadowing ROM at that address on every cartridge would corrupt any game that
// genuinely reads data there, so the window stays transparent until something
// WRITES to it. A write into ROM space is meaningless on a cart without a
// device, which makes it a safe signal that one is present.
bool Genesis::in_hidden_sram(std::uint32_t address) const noexcept {
    // A cart that declares the device gets it straight away; one that hides it
    // has to write there first, so the window cannot shadow ROM until then.
    if (save_chip_wiring_ != SaveChipWiring::unknown) {
        return address >= kHiddenSramBase && address <= kHiddenSramEnd;
    }
    if (serial_eeprom_cart()) {
        const auto& header = cartridge_.header();
        return address >= header.sram_start && address <= header.sram_start + 1;
    }
    return hidden_sram_active_ && !cartridge_.header().has_sram &&
           address >= kHiddenSramBase && address <= kHiddenSramEnd;
}

// What a read of the save chip's address gives back: its data line, on the bit
// that board has it on, and everything else high.
std::uint8_t Genesis::eeprom_level() const noexcept {
    if (eeprom_.level()) {
        return 0xFF;
    }
    return save_chip_wiring_ == SaveChipWiring::ea        ? 0x7F
           : save_chip_wiring_ == SaveChipWiring::nba_jam ? 0xFD
                                                          : 0xFE;
}

void Genesis::note_hidden_sram_write(std::uint32_t address) noexcept {
    if (!cartridge_.header().has_sram &&
        address >= kHiddenSramBase && address <= kHiddenSramEnd) {
        hidden_sram_active_ = true;
    }
}

namespace {

// What the 32X answers on the 68000's side whether or not it is switched on:
// the adapter's registers, its video registers and palette, and the "MARS"
// signature. (Its frame buffer and cartridge windows exist only once it is
// on, and an unplugged 32X can never be switched on.) This is the whole of
// what a game can look at to find one.
bool thirtytwox_detection_address(std::uint32_t address) noexcept {
    return mercury::thirtytwox::Adapter::decodes(address) ||
           mercury::thirtytwox::ThirtyTwoX::decodes_video(address) ||
           (address >= 0xA130EC && address <= 0xA130EF);
}

}  // namespace

// The two cartridge windows the 68000 gains once the adapter is switched on:
// a fixed 512KB at $880000 and a banked megabyte at $900000, the bank chosen
// by the adapter's bank register. Returns -1 when the address is not one of
// them, which - crucially - is always the case while ADEN is clear, so a
// Mega Drive cartridge never sees these at all.
std::int64_t Genesis::thirtytwox_rom_offset(std::uint32_t address) const noexcept {
    if (!thirtytwox_->adapter().enabled()) {
        return -1;
    }
    // Both windows are views ONTO A CARTRIDGE. A disc system has none, so on a
    // CD they do not exist at all rather than reading an empty vector as zeros.
    if (cd_mode_) {
        return -1;
    }
    if (address >= 0x880000 && address <= 0x8FFFFF) {
        return static_cast<std::int64_t>(address - 0x880000);
    }
    if (address >= 0x900000 && address <= 0x9FFFFF) {
        const auto bank = static_cast<std::uint32_t>(thirtytwox_->adapter().rom_bank());
        return static_cast<std::int64_t>(bank * 0x100000u + (address - 0x900000));
    }
    return -1;
}

std::uint16_t Genesis::read16(std::uint32_t address) noexcept {
    address &= 0xFFFFFF;
    // The Sega CD owns the bottom 4MB and its gate array while a disc system
    // is booted. One boolean for everyone else.
    if (cd_mode_ && mercury::segacd::SegaCd::main_decodes(address)) {
        return segacd_->main_read16(address);
    }
    // Mode 1: the CD unit 4MB up, over the cartridge's top half of the map.
    if (cd_attached_ && mercury::segacd::SegaCd::main_decodes_mode1(address)) {
        return segacd_->main_read16(address);
    }
    // With a 32X switched on, the bottom 256 bytes are the adapter's own
    // 68000 ROM rather than the cartridge. First test in the function because
    // it is also the reset vector fetch; it answers only for a cartridge that
    // declared itself a 32X, so no Mega Drive game can reach it.
    if (std::uint16_t overlay = 0;
        thirtytwox_plugged_ && thirtytwox_->m68k_boot_overlay(address, overlay)) {
        return overlay;
    }
    // The T-5740 board answers the whole $A130xx block with its EEPROM's
    // output on bit 0 (see the byte path).
    if (t5740_board_ && (address & 0xFFFF00) == 0xA13000) {
        return spi_eeprom_.data_out() ? 0x0001 : 0x0000;
    }
    // The SF-004 board gives its bank back anywhere in $A130xx.
    if (sf004_board_ && (address & 0xFFFF00) == 0xA13000) {
        return static_cast<std::uint16_t>(sf004_[kSf004Base] << 4);
    }
    // A protection chip's fixed answers (kProtectedCarts) - none at all for
    // any cartridge not on that list.
    for (std::size_t i = 0; i < protection_count_; ++i) {
        if ((address & 0xFFFFFE) == protection_reads_[i].first) {
            return protection_reads_[i].second;
        }
    }
    // The echo chip (kProtectedCarts): its latch for this group. The game only
    // reads bytes; a word gets the byte in both halves.
    if (echo_chip_ && (address & 0xFFFFF0) == 0x400000) {
        const std::uint16_t latch = echo_latches_[(address >> 2) & 0x03];
        return static_cast<std::uint16_t>((latch << 8) | latch);
    }
    // Only hardware registers are worth tallying; ROM fetches and RAM traffic
    // would bury the signal. 0x300000+ is above every normal cartridge and is
    // where an SVP cart puts its DSP RAM, so it is tallied too, and so is
    // $400000-$9FFFFF, where unlicensed protection chips sit.
    if (trace_reads_ && ((address >= 0x200000 && address < 0x210000) ||
                         (address >= 0x300000 && address < 0xA00000) ||
                         (address >= 0xA00000 && address < 0xE00000))) {
        ++read_tally_[address];
        log_traced_read(address);
    }
    // The SVP cartridge answers above the normal ROM window - DSP DRAM at
    // 0x300000 and its cell-arranged mirrors at 0x390000/0x3A0000 - so this has
    // to be tested before the ROM case. present() is false for every other cart,
    // which is what keeps this from touching the rest of the library.
    if (svp_.present() && Svp::handles(address)) {
        return svp_.read16(address);
    }
    if (address <= kRomEnd) {
        if (in_sram(address)) {
            const auto offset = sram_offset(address);
            return static_cast<std::uint16_t>((sram_[offset] << 8) | sram_[(offset + 1) & 0xFFFF]);
        }
        if (in_hidden_sram(address)) {
            const auto byte = eeprom_level();
            return static_cast<std::uint16_t>((byte << 8) | byte);
        }
        return cartridge_.read16(map_rom(address));
    }
    if (thirtytwox_plugged_ && thirtytwox_->decodes_frame_buffer(address)) {
        return thirtytwox_->frame_buffer_read16(address);
    }
    if (const auto window = thirtytwox_rom_offset(address); window >= 0) {
        return cartridge_.read16(static_cast<std::uint32_t>(window));
    }
    if (address >= kWorkRamBase) {
        const auto offset = address & 0xFFFE;
        if (!cheat_watches_.empty()) {
            note_cheat_read(offset, true);
        }
        return static_cast<std::uint16_t>((work_ram_[offset & 0xFFFF] << 8) |
                                          work_ram_[(offset + 1) & 0xFFFF]);
    }
    if (is_vdp_port(address)) {
        const auto port = address & 0x1F;
        // Which port a game watches to pace itself. A title that drifts against
        // the raster is not being told to wait by whatever it reads here.
        if (port < 0x04) { ++vdp_data_reads_; return vdp_.read_data(); }
        if (port < 0x08) { ++vdp_status_reads_; return vdp_.read_control(); }
        if (port < 0x0C) {
            // Which code polls the raster counter, and what it sees. A game with
            // no V-interrupt has to find vblank here; if it never gets the
            // answer it wants, nothing keeps it locked to the frame.
            ++vdp_hv_reads_;
            const auto pc = m68k_.registers().pc;
            for (auto& e : hv_reader_pcs_) {
                if (e.second == 0 || e.first == pc) { e.first = pc; ++e.second; break; }
            }
            return vdp_.read_hv_counter();
        }
        return 0xFFFF;
    }
    // The 32X adapter's register block. Always decoded, even with the
    // adapter inert, because reading it is how a cartridge detects one - and
    // it sits in a gap no Mega Drive hardware uses, so nothing else changes.
    // With the 32X unplugged (a disc - see load_cd) nothing answers here, and
    // the look is remembered so the shell can say why.
    if (!thirtytwox_plugged_ && thirtytwox_detection_address(address)) {
        cd_looked_for_32x_ = true;
        return 0xFFFF;
    }
    if (mercury::thirtytwox::Adapter::decodes(address)) {
        // A communication port read is the 68000 asking the SH-2s a question.
        // Let them run up to this moment first, or the answer is always one
        // quantum stale and a tight poll loop never sees it change.
        if (address >= mercury::thirtytwox::Adapter::kCommFirst) {
            thirtytwox_catch_up();
        }
        return thirtytwox_->adapter().read16(address);
    }
    // "MARS" at $A130EC - the 32X's codename, and the FIRST thing a 32X
    // cartridge looks for. The 240p Test Suite compares this longword before
    // anything else and drops into a failure path when it does not match,
    // which is what it did here: the 68000 sat restarting every few frames
    // and never reached its real startup. Only answered while the adapter is
    // enabled, so a Mega Drive cartridge reading $A130EC sees what it always
    // saw.
    // The 32X video registers and palette, as the Mega Drive sees them.
    if (mercury::thirtytwox::ThirtyTwoX::decodes_video(address)) {
        return thirtytwox_->video_read16(address);
    }
    if (address >= 0xA130EC && address <= 0xA130EF) {
        // Readable whenever an adapter is attached, which for GenX is always
        // apart from a disc run without one (answered further up - load_cd).
        // NOT gated on the adapter being switched on: this signature is how a
        // cartridge FINDS the adapter, and it looks before it sets ADEN.
        // Gating it meant a cartridge could never discover the 32X it was
        // plugged into, so it never switched it on, so the signature never
        // appeared. It sits in a gap no Mega Drive hardware uses.
        return address < 0xA130EE ? 0x4D41u   // "MA"
                                  : 0x5253u;  // "RS"
    }
    if (address >= kZ80Base && address <= kZ80End) {
        // A word read of Z80 space returns the same byte in both halves - the
        // Z80's bus is only eight bits wide.
        const auto value = z80_read(static_cast<std::uint16_t>(address & 0x7FFF));
        return static_cast<std::uint16_t>((value << 8) | value);
    }
    if (address >= kIoBase && address <= kIoEnd) {
        const auto value = read_io(address);
        return static_cast<std::uint16_t>((value << 8) | value);
    }
    if (address >= kZ80BusReq && address < (kZ80BusReq + 0x100)) {
        // Bit 8 is BUSACK: zero once the 68000 has been granted the Z80's bus.
        // It follows the bus REQUEST only. Folding the reset line in here as
        // well reports "granted" while the Z80 merely sits in reset, and a game
        // that releases the bus and then waits for the bit to go high - which
        // is the normal way to hand the bus back - waits forever.
        //
        // Only that one bit is driven. The rest of the word is whatever was
        // last on the bus - in practice the 68000's own prefetch - and games
        // depend on it in incompatible ways: some TST the whole byte and need
        // it non-zero, others BTST bit 9 and need that clear. No constant
        // satisfies both, but the instruction stream does, because it is what
        // the hardware actually returns.
        //
        // AND A Z80 HELD IN RESET NEVER ACKNOWLEDGES. BUSACK is the Z80's own
        // output, and in reset it answers nothing: the bit stays high however
        // long the bus has been requested. (The opposite fold - "granted"
        // while in reset - is the one described above that hung Flintstones.)
        // The Terminator on Sega CD requests the bus with the Z80 in reset
        // and waits for the bit to read high; reporting "granted" held it on
        // the SEGA screen for ever. Genesis Plus GX: bit clear only when the
        // bus is requested and the Z80 is out of reset.
        //
        // Taken from wherever the program IS, which is not always the
        // cartridge. It was, and code in RAM then read an empty cartridge
        // slot: every undriven bit set. Heart of the Alien (Sega CD) starts
        // from RAM with Sega's own start-up code, minus the line that clears
        // D0, so BTST D0 on this register tests a bit picked by the VDP status
        // read just before - bit 0 as intended, or bit 4 when that read fell
        // in a horizontal blank. The word there is the BNE that follows,
        // $66FC, with bit 4 of its high byte clear; all ones never let the
        // wait end, and the screen stayed black.
        const std::uint32_t pc = m68k_.registers().pc & 0xFFFFFF;
        const bool in_memory = pc < 0xA00000 || pc >= kWorkRamBase;
        const std::uint16_t prefetch = in_memory ? read16(pc & ~1u) : std::uint16_t{0xFFFF};
        const bool granted = z80_bus_requested_ && !z80_reset_asserted_;
        return static_cast<std::uint16_t>((prefetch & 0xFEFF) | (granted ? 0x0000 : 0x0100));
    }
    // Genesis Plus GX returns a random value here as a hack labelled "fix Time
    // Killers", and returning the 68000 prefetch - what the hardware actually
    // leaves on an undriven bus, and what the Z80 bus-request register above
    // already does - was tried as the principled version of it. Measured: Time
    // Killers never reads an unmapped address at all, so it fixes nothing here.
    // Left as the constant rather than change bus behaviour library-wide for no
    // demonstrated gain.
    return 0xFFFF;
}

void Genesis::write16(std::uint32_t address, std::uint16_t value) noexcept {
    address &= 0xFFFFFF;
    if (cd_mode_ && mercury::segacd::SegaCd::main_decodes(address)) {
        segacd_->main_write16(address, value);
        return;
    }
    if (cd_attached_ && mercury::segacd::SegaCd::main_decodes_mode1(address)) {
        segacd_->main_write16(address, value);  // see read16
        return;
    }
    // The adapter's boot page, which is mapped over the bottom of the map
    // while the 32X is on. Almost all of it swallows writes; the horizontal
    // interrupt vector is real storage. See m68k_boot_overlay_write.
    if (thirtytwox_plugged_ &&
        thirtytwox_->m68k_boot_overlay_write(address, static_cast<std::uint8_t>(value >> 8))) {
        thirtytwox_->m68k_boot_overlay_write(address + 1, static_cast<std::uint8_t>(value));
        return;
    }
    // The T-5740 board decodes the address as given, so a word write (always
    // to an even address) lands on none of its odd-numbered registers.
    if (t5740_board_ && (address & 0xFFFF00) == 0xA13000) {
        t5740_write(address, value);
        return;
    }
    // Realtec's registers sit in the 64KB at $400000. The byte that matters
    // is on the low data lines of a word write.
    if (realtec_board_ && (address & 0xFF0000) == 0x400000) {
        realtec_write(address, static_cast<std::uint8_t>(value));
        return;
    }
    // A menu multicart's register (kMenuMulticarts): the address is the data.
    if (menu_multicart_ && (address & 0xFFFF80) == 0xA13000) {
        menu_multicart_write(address);
        return;
    }
    // The echo chip (kProtectedCarts). The game writes bytes; a word's low
    // byte is kept, as on the OR bank register below.
    if (echo_chip_ && (address & 0xFFFFF0) == 0x400000) {
        echo_latches_[(address >> 2) & 0x03] = static_cast<std::uint8_t>(value);
        return;
    }
    // The OR bank register (kProtectedCarts): anywhere in $700000-$7FFFFF.
    // Every game writes it a byte at a time; a word's low byte is the one on
    // the odd address those use.
    if (or_bank_board_ && (address & 0xF00000) == 0x700000) {
        or_bank_ = static_cast<std::uint8_t>(value);
        return;
    }
    // An unplugged 32X (a disc - see load_cd): the write goes nowhere, so the
    // adapter can never be switched on.
    if (!thirtytwox_plugged_ && thirtytwox_detection_address(address)) {
        cd_looked_for_32x_ = true;
        return;
    }
    if (mercury::thirtytwox::Adapter::decodes(address)) {
        // Sync before the write, so the SH-2s see the port's old value for
        // exactly as long as they really would. A FIFO push is the same kind
        // of conversation: the SH-2 side should have drained what it could
        // before the 68000 decides whether there is room.
        //
        // THE COMMAND INTERRUPT REGISTER NEEDS THIS MOST OF ALL. The command
        // interrupt is a LEVEL, not a latch: it stands for exactly as long as
        // the 68000 leaves its bit set in $A15102. Without a sync here the
        // 68000 could set that bit and clear it again inside one quantum - up
        // to 64 of its cycles, and unbounded if nothing else forces a catch-up
        // - and the SH-2s, which only run between quanta, would never sample
        // the line while it was high. The interrupt simply vanished.
        // Star Wars Arcade's master took 2 interrupts in 900 frames because of
        // it and sat in its startup handshake for ever.
        if (address >= mercury::thirtytwox::Adapter::kCommFirst ||
            address == mercury::thirtytwox::Adapter::kDreqFifo ||
            (address & ~1u) == mercury::thirtytwox::Adapter::kInterruptControl) {
            thirtytwox_catch_up();
        }
        thirtytwox_->adapter().write16(address, value);
        return;
    }
    if (mercury::thirtytwox::ThirtyTwoX::decodes_video(address)) {
        thirtytwox_->video_write16(address, value);
        return;
    }
    if (thirtytwox_->decodes_frame_buffer(address)) {
        thirtytwox_->frame_buffer_write16(address, value);
        return;
    }
    if (address >= kWorkRamBase) {
        const auto offset = address & 0xFFFE;
        // MERCURY_WATCH_WRITE=<hex address>: remember which code writes a given
        // work-RAM word. The sprite list is built in work RAM, so this finds
        // the loop that decides how many sprites to emit.
        static const std::uint32_t watched = [] {
            const char* e = std::getenv("MERCURY_WATCH_WRITE");
            return e == nullptr ? 0xFFFFFFFFu
                                : static_cast<std::uint32_t>(std::strtoul(e, nullptr, 16));
        }();
        if ((address & 0xFFFFFE) == (watched & 0xFFFFFE)) {
            watch_write_pc_ = m68k_.registers().pc;
            ++watch_write_count_;
            // Every writer, not just the last: a raster chain that stays in
            // phase must be re-anchored by something, and the anchor is
            // whichever code touches the step counter besides the chain itself.
            {
                const auto pc = m68k_.registers().pc;
                for (auto& e : watch_writer_pcs_) {
                    if (e.second == 0 || e.first == pc) { e.first = pc; ++e.second; break; }
                }
            }
            // MERCURY_WATCH_LOG=1: each write that CHANGES the word, with its
            // value and frame, to stderr (first 300).
            static const bool log = std::getenv("MERCURY_WATCH_LOG") != nullptr;
            static int logged = 0;
            const std::uint16_t before =
                static_cast<std::uint16_t>((work_ram_[offset & 0xFFFF] << 8) | work_ram_[(offset + 1) & 0xFFFF]);
            if (log && before != value && logged < 300) {
                ++logged;
                std::fprintf(stderr, "watch word %06X: %04X -> %04X pc=%06X frame=%u line=%u\n",
                             address & 0xFFFFFE, before, value, m68k_.registers().pc,
                             vdp_.frames_elapsed(), vdp_.scanline());
            }
        }
        work_ram_[offset & 0xFFFF] = static_cast<std::uint8_t>(value >> 8);
        work_ram_[(offset + 1) & 0xFFFF] = static_cast<std::uint8_t>(value & 0xFF);
        return;
    }
    if (svp_.present() && Svp::handles(address)) {
        svp_.write16(address, value);
        return;
    }
    if (is_vdp_port(address)) {
        const auto port = address & 0x1F;
        if (port < 0x04) { vdp_.write_data(value); return; }
        if (port < 0x08) {
            // Which code writes the command that targets the tachometer needle
            // tiles. The game repeats one address thousands of times, so the
            // pointer it should be advancing lives near this PC.
            // Which code triggers the DMA that fills the needle tiles. The
            // source address it programs is computed from the needle angle, so
            // that computation lives just before this PC.
            // MERCURY_CTRL_WATCH=<hex control word>: report which code writes
            // a given VDP command or register. Finding the instruction that
            // blanks the display is the whole question for a raster artefact.
            static const long ctrl_watch = [] {
                const char* e = std::getenv("MERCURY_CTRL_WATCH");
                return e == nullptr ? -1L : std::strtol(e, nullptr, 16);
            }();
            if (ctrl_watch >= 0 && value == static_cast<std::uint16_t>(ctrl_watch)) {
                watch_write_pc_ = m68k_.registers().pc;
                ++watch_write_count_;
                // Which scanline each blanking path fires on. Two different
                // routines blank this game and only their line tells them apart.
                {
                    const auto ln = vdp_.scanline();
                    if (ln < watch_lines_.size()) ++watch_lines_[ln];
                    const auto pc = m68k_.registers().pc;
                    for (auto& e : ctrl_writer_pcs_) {
                        if (e.second == 0 || e.first == pc) { e.first = pc; ++e.second; break; }
                    }
                }
                // The routine that blanks the display lives in work RAM, so its
                // own PC says nothing about who decided to call it. Walk the
                // stack for the return addresses that led here.
                // Only the writes that land mid-screen are interesting; the ones
                // during vblank are the game behaving itself.
                const auto line_now = vdp_.scanline();
                if (watch_stack_.empty() && line_now >= 80 && line_now < 246) {
                    const auto sp = m68k_.registers().a[7];
                    watch_stack_line_ = vdp_.scanline();
                    const auto peek = [this](std::uint32_t a) {
                        return static_cast<std::uint32_t>(work_ram_[a & 0xFFFF]);
                    };
                    for (std::uint32_t i = 0; i < 12; ++i) {
                        const auto at = sp + i * 2;
                        watch_stack_.push_back((peek(at) << 24) | (peek(at + 1) << 16) |
                                               (peek(at + 2) << 8) | peek(at + 3));
                    }
                }
            }
            const auto before = vdp_.d_dma_count();
            const auto pc_here = m68k_.registers().pc;
            vdp_.write_control(value);
            if (vdp_.d_dma_count() != before) {
                needle_cmd_pc_ = pc_here;
                ++needle_cmd_count_;
            }
            return;
        }
        if (port >= 0x10 && port < 0x18) {
            // The PSG lives behind the VDP's address range on the 68000 side.
            psg_.write(static_cast<std::uint8_t>(value & 0xFF));
            return;
        }
        return;
    }
    if (address >= kZ80Base && address <= kZ80End) {
        if (m68k_write_to_z80_ram_dropped(address)) {
            return;
        }
        z80_write(static_cast<std::uint16_t>(address & 0x7FFF), static_cast<std::uint8_t>(value >> 8));
        return;
    }
    if (address >= kIoBase && address <= kIoEnd) {
        write_io(address, static_cast<std::uint8_t>(value & 0xFF));
        return;
    }
    if (address >= kZ80BusReq && address < (kZ80BusReq + 0x100)) {
        note_z80_control_write(address, value, false);
        z80_bus_requested_ = (value & 0x0100) != 0;
        return;
    }
    if (address >= kZ80Reset && address < (kZ80Reset + 0x100)) {
        note_z80_control_write(address, value, false);
        const bool released = (value & 0x0100) != 0;
        if (released && z80_reset_asserted_) {
            z80_.reset();
            z80_.set_stack_pointer(0x0000);
            log_z80_reset_edge(false, io_clock_, vdp_.frames_elapsed(), m68k_.registers().pc);
        }
        if (!released && !z80_reset_asserted_) {
            note_z80_reset_asserted();
            log_z80_reset_edge(true, io_clock_, vdp_.frames_elapsed(), m68k_.registers().pc);
        }
        z80_reset_asserted_ = !released;
        return;
    }
    if (address <= kRomEnd) {
        if (in_sram(address)) {
            const auto offset = sram_offset(address);
            sram_[offset] = static_cast<std::uint8_t>(value >> 8);
            sram_[(offset + 1) & 0xFFFF] = static_cast<std::uint8_t>(value & 0xFF);
            battery_dirty_ = true;
        } else if (sf004_board_) {
            if (address < 0x10000) {
                sf004_write(address, static_cast<std::uint8_t>(value));
            }
        } else {
            note_hidden_sram_write(address);
            if (in_hidden_sram(address)) {
                eeprom_write(address, value, true);
            } else if (trace_reads_) {
                ++dropped_rom_writes_[address];  // see the byte path
            }
        }
        return;  // ROM is not writable
    }
    if (address == 0xA130F1) {
        sram_enabled_ = (value & 0x0001) != 0;
        return;
    }
}

std::uint8_t Genesis::read8(std::uint32_t address) noexcept {
    address &= 0xFFFFFF;
    if (cd_mode_ && mercury::segacd::SegaCd::main_decodes(address)) {
        return segacd_->main_read8(address);
    }
    if (cd_attached_ && mercury::segacd::SegaCd::main_decodes_mode1(address)) {
        return segacd_->main_read8(address);  // see read16
    }
    // Same 68000 boot page as the word path - see read16.
    if (std::uint16_t overlay = 0;
        thirtytwox_plugged_ && thirtytwox_->m68k_boot_overlay(address, overlay)) {
        return static_cast<std::uint8_t>((address & 1) != 0 ? (overlay & 0xFF) : (overlay >> 8));
    }
    // The T-5740 board drives only the low byte lane: its EEPROM output on
    // bit 0 at an odd address, nothing at an even one.
    if (t5740_board_ && (address & 0xFFFF00) == 0xA13000) {
        return (address & 1) != 0 && spi_eeprom_.data_out() ? 0x01 : 0x00;
    }
    for (std::size_t i = 0; i < protection_count_; ++i) {
        if ((address & 0xFFFFFE) == protection_reads_[i].first) {  // see the word path
            const auto word = protection_reads_[i].second;
            return static_cast<std::uint8_t>((address & 1) != 0 ? (word & 0xFF) : (word >> 8));
        }
    }
    if (echo_chip_ && (address & 0xFFFFF0) == 0x400000) {
        return echo_latches_[(address >> 2) & 0x03];  // see the word path
    }
    if (trace_reads_ && ((address >= 0x200000 && address < 0x210000) ||
                         (address >= 0x400000 && address < 0xE00000))) {
        ++read_tally_[address];
        log_traced_read(address);
    }
    if (!thirtytwox_plugged_ && thirtytwox_detection_address(address)) {
        cd_looked_for_32x_ = true;  // see the word path
        return 0xFF;
    }
    if (mercury::thirtytwox::Adapter::decodes(address)) {
        if (address >= mercury::thirtytwox::Adapter::kCommFirst) {
            thirtytwox_catch_up();  // see the word path
        }
        return thirtytwox_->adapter().read8(address);
    }
    if (mercury::thirtytwox::ThirtyTwoX::decodes_video(address)) {
        return thirtytwox_->video_read8(address);
    }
    if (address >= 0xA130EC && address <= 0xA130EF) {
        // See the word path: not gated, because this is the detection route.
        static constexpr char kSignature[] = "MARS";
        return static_cast<std::uint8_t>(kSignature[address - 0xA130EC]);
    }
    if (address >= kZ80Base && address <= kZ80End) {
        return z80_read(static_cast<std::uint16_t>(address & 0x7FFF));
    }
    if (address >= kIoBase && address <= kIoEnd) {
        return read_io(address);
    }
    if (svp_.present() && Svp::handles(address)) {
        const auto word = svp_.read16(address & ~std::uint32_t{1});
        return static_cast<std::uint8_t>((address & 1) ? (word & 0xFF) : (word >> 8));
    }
    if (thirtytwox_->decodes_frame_buffer(address)) {
        return thirtytwox_->frame_buffer_read8(address);
    }
    if (const auto window = thirtytwox_rom_offset(address & ~std::uint32_t{1}); window >= 0) {
        const auto word = cartridge_.read16(static_cast<std::uint32_t>(window));
        return static_cast<std::uint8_t>((address & 1) ? (word & 0xFF) : (word >> 8));
    }
    if (address >= kWorkRamBase) {
        if (!cheat_watches_.empty()) {
            note_cheat_read(address, false);
        }
        return work_ram_[address & 0xFFFF];
    }
    if (address <= kRomEnd) {
        // Byte access to SRAM has to be handled here rather than folded into a
        // word read: most carts map battery RAM on odd bytes only, and a window
        // can be a single byte wide, so the containing word is often not in the
        // SRAM range even when the byte is.
        if (in_sram(address)) {
            return sram_[sram_offset(address)];
        }
        if (in_hidden_sram(address)) {
            return eeprom_level();
        }
        // PIER SOLAR'S COPY PROTECTION (issue #7). On the T-5740 board a byte
        // read of $018100-$0181FF returns the same byte of the first 32KB of
        // the ROM - here, the cartridge header - rather than the ROM data at
        // that address. The game builds the key for its code-in-RAM bank
        // switcher from bytes read there (ADD.B $1B8(A0) with A0 = $018010),
        // so a plain ROM read gives the wrong key, the routine it calls at
        // $FF1920 is garbage, and the game locks up on the disclaimer screen.
        // Genesis Plus GX answers byte reads there the same way; word reads
        // are left alone, as there.
        if (t5740_board_ && (address & 0xFFFF00) == 0x018100) {
            return cartridge_.read8(address & 0x7FFF);
        }
        return cartridge_.read8(map_rom(address));
    }
    const auto word = read16(address & ~std::uint32_t{1});
    return static_cast<std::uint8_t>((address & 1) ? (word & 0xFF) : (word >> 8));
}

// --- Action Replay codes into memory (issues #48, #90) -----------------------

namespace {

// AN ODD ADDRESS IS ONE BYTE. The 68000 cannot write a word to one, and the
// published codes that name one mean the byte that is there: Popful Mail's
// "FFEBA5:0000 + FFEBA7:0000" stops two timers, and writing words at $FFEBA4
// and $FFEBA6 instead would also clear the two bytes in front of them, which
// no part of the code asks for. With more than a byte in the value it can only
// mean the word the odd address is in (Sonic's "FFF761:6411").
struct CheatTarget {
    std::uint32_t address;
    bool word;
};

CheatTarget cheat_target(std::uint32_t address, std::uint16_t value, bool word) noexcept {
    address &= 0xFFFFFF;
    if (word && (address & 1u) != 0) {
        if (value <= 0xFF) {
            return {address, false};
        }
        return {address & ~std::uint32_t{1}, true};
    }
    return {address, word};
}

}  // namespace

Genesis::CheatWatch* Genesis::cheat_watch(std::uint32_t address) noexcept {
    for (auto& watch : cheat_watches_) {
        if (watch.address == (address & 0xFFFE)) {
            return &watch;
        }
    }
    return nullptr;
}

void Genesis::CheatWatch::settle() noexcept {
    const auto rare = [this](std::uint32_t count) {
        return static_cast<std::uint64_t>(count) * 16 < firsts;
    };
    if (firsts < 2 || !rare(words)) {
        byte = false;
    } else if (!byte) {
        byte = rare(seconds) || first_used || !second_used;
    }
}

void Genesis::note_cheat_read(std::uint32_t address, bool word) noexcept {
    if (auto* watch = cheat_watch(address)) {
        auto& count = word ? watch->words : (address & 1u) != 0 ? watch->seconds : watch->firsts;
        if (count != 0xFFFFFFFF) {
            ++count;
        }
    }
}

bool Genesis::cheat_is_memory(std::uint32_t address) const noexcept {
    address &= 0xFFFFFF;
    return address >= 0xE00000 || (cd_mode_ && mercury::segacd::SegaCd::cheat_address(address));
}

void Genesis::cheat_poke(std::uint32_t address, std::uint16_t value, bool word) noexcept {
    const auto target = cheat_target(address, value, word);
    if (!cheat_is_memory(target.address)) {
        return;
    }
    if (target.address >= 0xE00000) {
        if (!target.word) {
            write8(target.address, static_cast<std::uint8_t>(value));
            return;
        }
        if (value > 0xFF || !cheat_learning_) {
            write16(target.address, value);
            return;
        }
        // See CheatWatch.
        auto* watch = cheat_watch(target.address);
        if (watch == nullptr) {
            CheatWatch fresh;
            fresh.address = static_cast<std::uint16_t>(target.address);
            cheat_watches_.push_back(fresh);
            watch = &cheat_watches_.back();
        }
        const std::uint8_t first = work_ram_[target.address & 0xFFFF];
        const std::uint8_t after = work_ram_[(target.address + 1) & 0xFFFF];
        const auto low = static_cast<std::uint8_t>(value);
        // What the game put there, and not what this did a frame ago.
        const bool own_second = !watch->wrote_word || after != low;
        if (own_second) {
            watch->after = after;
        }
        if (!watch->byte) {
            watch->first_used = watch->first_used || first != 0;
            watch->second_used = watch->second_used || (own_second && after != 0);
        }
        watch->settle();
        if (watch->byte) {
            if (watch->wrote_word && after == low) {
                write8(target.address + 1, watch->after);
            }
            watch->wrote_word = false;
            write8(target.address, low);
        } else {
            watch->wrote_word = true;
            write16(target.address, value);
        }
        return;
    }
    if (target.word) {
        segacd_->cheat_write8(target.address, static_cast<std::uint8_t>(value >> 8));
        segacd_->cheat_write8(target.address + 1, static_cast<std::uint8_t>(value));
    } else {
        segacd_->cheat_write8(target.address, static_cast<std::uint8_t>(value));
    }
}

std::uint16_t Genesis::cheat_peek(std::uint32_t address, std::uint16_t value, bool word) noexcept {
    const auto target = cheat_target(address, value, word);
    if (!cheat_is_memory(target.address)) {
        return 0xFFFF;
    }
    if (target.address >= 0xE00000) {
        return target.word ? read16(target.address) : read8(target.address);
    }
    if (!target.word) {
        return segacd_->cheat_read8(target.address);
    }
    return static_cast<std::uint16_t>((segacd_->cheat_read8(target.address) << 8) |
                                      segacd_->cheat_read8(target.address + 1));
}

void Genesis::write8(std::uint32_t address, std::uint8_t value) noexcept {
    address &= 0xFFFFFF;
    if (cd_mode_ && mercury::segacd::SegaCd::main_decodes(address)) {
        segacd_->main_write8(address, value);
        return;
    }
    if (cd_attached_ && mercury::segacd::SegaCd::main_decodes_mode1(address)) {
        segacd_->main_write8(address, value);  // see read16
        return;
    }
    if (thirtytwox_plugged_ && thirtytwox_->m68k_boot_overlay_write(address, value)) {
        return;  // see the word path
    }
    if (t5740_board_ && (address & 0xFFFF00) == 0xA13000) {
        t5740_write(address, value);
        return;
    }
    if (realtec_board_ && (address & 0xFF0000) == 0x400000) {
        realtec_write(address, value);  // see the word path
        return;
    }
    if (menu_multicart_ && (address & 0xFFFF80) == 0xA13000) {
        menu_multicart_write(address);  // see the word path
        return;
    }
    if (echo_chip_ && (address & 0xFFFFF0) == 0x400000) {
        echo_latches_[(address >> 2) & 0x03] = value;  // see the word path
        return;
    }
    if (or_bank_board_ && (address & 0xF00000) == 0x700000) {
        or_bank_ = value;  // see the word path
        return;
    }
    if (!thirtytwox_plugged_ && thirtytwox_detection_address(address)) {
        cd_looked_for_32x_ = true;  // see the word path
        return;
    }
    if (mercury::thirtytwox::Adapter::decodes(address)) {
        if (address >= mercury::thirtytwox::Adapter::kCommFirst ||
            (address & ~1u) == mercury::thirtytwox::Adapter::kDreqFifo ||
            (address & ~1u) == mercury::thirtytwox::Adapter::kInterruptControl) {
            thirtytwox_catch_up();  // see the word path, including the level note
        }
        thirtytwox_->adapter().write8(address, value);
        return;
    }
    if (mercury::thirtytwox::ThirtyTwoX::decodes_video(address)) {
        thirtytwox_->video_write8(address, value);
        return;
    }
    if (thirtytwox_->decodes_frame_buffer(address)) {
        thirtytwox_->frame_buffer_write8(address, value);
        return;
    }
    if (address >= kWorkRamBase) {
        // MERCURY_WATCH_WRITE covers byte writes too (either byte of the word):
        // a flag set with MOVE.B is as much a write as a MOVE.W.
        static const std::uint32_t watched = [] {
            const char* e = std::getenv("MERCURY_WATCH_WRITE");
            return e == nullptr ? 0xFFFFFFFFu
                                : static_cast<std::uint32_t>(std::strtoul(e, nullptr, 16));
        }();
        if ((address & 0xFFFFFE) == (watched & 0xFFFFFE)) {
            watch_write_pc_ = m68k_.registers().pc;
            ++watch_write_count_;
            const auto pc = m68k_.registers().pc;
            for (auto& e : watch_writer_pcs_) {
                if (e.second == 0 || e.first == pc) { e.first = pc; ++e.second; break; }
            }
            // MERCURY_WATCH_LOG=1: each write that CHANGES the byte, with its
            // value and frame, to stderr (first 300).
            static const bool log = std::getenv("MERCURY_WATCH_LOG") != nullptr;
            static int logged = 0;
            if (log && work_ram_[address & 0xFFFF] != value && logged < 300) {
                ++logged;
                std::fprintf(stderr, "watch byte %06X: %02X -> %02X pc=%06X frame=%u line=%u\n",
                             address & 0xFFFFFF, work_ram_[address & 0xFFFF], value, pc,
                             vdp_.frames_elapsed(), vdp_.scanline());
            }
        }
        work_ram_[address & 0xFFFF] = value;
        return;
    }
    if (address >= kZ80Base && address <= kZ80End) {
        if (m68k_write_to_z80_ram_dropped(address)) {
            return;
        }
        z80_write(static_cast<std::uint16_t>(address & 0x7FFF), value);
        return;
    }
    if (address >= kIoBase && address <= kIoEnd) {
        write_io(address, value);
        return;
    }
    if (svp_.present() && Svp::handles(address)) {
        // A byte write lands in the matching half of the word; the DSP's
        // registers are only ever written as words in practice.
        const auto aligned = address & ~std::uint32_t{1};
        const auto word = svp_.read16(aligned);
        svp_.write16(aligned, (address & 1) != 0
                                  ? static_cast<std::uint16_t>((word & 0xFF00) | value)
                                  : static_cast<std::uint16_t>((word & 0x00FF) | (value << 8)));
        return;
    }
    if (address == 0xA130F1) {
        sram_enabled_ = (value & 0x01) != 0;
        return;
    }
    if (address >= 0xA130F3 && address <= 0xA130FF && (address & 1) != 0) {
        const auto slot = static_cast<std::uint32_t>((address - 0xA130F1) >> 1) & 0x07;
        if (slot != 0) {
            rom_banks_[slot] = static_cast<std::uint32_t>(value) * 0x80000u;
        }
        return;
    }
    if (is_vdp_port(address)) {
        const auto port = address & 0x1F;
        if (port >= 0x10 && port < 0x18) {
            psg_.write(value);
            return;
        }
        // A byte write to a 16-bit VDP port duplicates the byte into both
        // halves; software relies on this for the register writes it does with
        // MOVE.b.
        write16(address & ~std::uint32_t{1}, static_cast<std::uint16_t>((value << 8) | value));
        return;
    }
    if (address >= kZ80BusReq && address < (kZ80BusReq + 0x100)) {
        note_z80_control_write(address, value, true);
        z80_bus_requested_ = (value & 0x01) != 0;
        return;
    }
    if (address >= kZ80Reset && address < (kZ80Reset + 0x100)) {
        note_z80_control_write(address, value, true);
        const bool released = (value & 0x01) != 0;
        if (released && z80_reset_asserted_) {
            z80_.reset();
            z80_.set_stack_pointer(0x0000);
            log_z80_reset_edge(false, io_clock_, vdp_.frames_elapsed(), m68k_.registers().pc);
        }
        if (!released && !z80_reset_asserted_) {
            note_z80_reset_asserted();
            log_z80_reset_edge(true, io_clock_, vdp_.frames_elapsed(), m68k_.registers().pc);
        }
        z80_reset_asserted_ = !released;
        return;
    }
    if (address <= kRomEnd) {
        if (in_sram(address)) {
            sram_[sram_offset(address)] = value;
            battery_dirty_ = true;
            return;
        }
        if (sf004_board_) {
            if (address < 0x10000) {
                sf004_write(address, value);
            }
            return;
        }
        note_hidden_sram_write(address);
        if (in_hidden_sram(address)) {
            eeprom_write(address, value, false);
            return;
        }
        // Nothing claimed it. Record where, so a game whose save silently
        // vanishes points at the window it actually wanted.
        if (trace_reads_) {
            ++dropped_rom_writes_[address];
        }
    }
}

// --- I/O -------------------------------------------------------------------

void Genesis::note_io(std::uint32_t reg, std::uint8_t value, bool write) noexcept {
    const auto slot = static_cast<std::uint8_t>(reg >> 1);
    if (write) {
        ++io_activity_.writes[slot];
        io_activity_.last_write[slot] = value;
    } else {
        ++io_activity_.reads[slot];
    }
    if (!io_trace_enabled_ || io_trace_.size() >= io_trace_limit_) {
        return;
    }
    // Frame and scanline as the timebase. A scanline is a few hundred 68000
    // cycles, which is coarse for a bit-banged line - but the ORDER of the
    // accesses is exact, and that is what says which pin is the clock and how
    // many bits go by before the game looks for an answer.
    io_trace_.push_back(IoTraceEntry{
        static_cast<std::uint64_t>(vdp_.frames_elapsed()) * 1000u + vdp_.scanline(),
        slot,
        value,
        write,
    });
}

const char* Genesis::io_register_name(std::size_t slot) noexcept {
    // The Mega Drive's I/O chip: a version register, then three controller
    // ports of data and control, then a UART for each of those three ports.
    static const char* kNames[16] = {
        "version",  "data1",    "data2",    "data3",
        "ctrl1",    "ctrl2",    "ctrl3",    "txdata1",
        "rxdata1",  "sctrl1",   "txdata2",  "rxdata2",
        "sctrl2",   "txdata3",  "rxdata3",  "sctrl3",
    };
    return slot < 16 ? kNames[slot] : "?";
}

std::uint8_t Genesis::read_io(std::uint32_t address) noexcept {
    // The I/O chip sits on the lower half of the data bus and does not decode
    // A0, so the even address and the odd one are the SAME register: $A10002
    // reads the port-1 data register just as $A10003 does. Matching only the
    // odd address makes every even access return zero, and a controller that
    // reads as zero is a controller with every button held down. Awesome Possum
    // reads port 1 as a word from $A10002, sees A+B+C+Start, takes that as its
    // soft-reset combo and restarts itself forever.
    const auto reg = (address & 0x1F) | 1;
    std::uint8_t value = 0x00;
    port1_.set_time(io_clock_);
    port2_.set_time(io_clock_);
    ext_.set_time(io_clock_);
    switch (reg) {
        case 0x01:
            // Version register: overseas/domestic + NTSC/PAL + "no Mega CD
            // attached" + hardware revision zero. Region code here has to agree
            // with the timing actually being run, or games refuse to start.
            // Domestic (bit 7 clear) only for a Japanese or Southeast Asian
            // Sega CD BIOS - see load_cd.
            // Bit 5 is clear on hardware whenever a Mega CD is attached. Only a
            // disc under a cartridge (Mode 1) clears it here: that is the
            // cartridge's way of finding the unit. A booted disc keeps the old
            // value its whole library was verified with; its BIOS does not ask.
            value = static_cast<std::uint8_t>((domestic_ ? 0x00 : 0x80) | (pal_ ? 0x40 : 0x00) |
                                              (cd_attached_ ? 0x00 : 0x20));
            break;
        case 0x03: value = port1_.read_data(); break;
        case 0x05: value = port2_.read_data(); break;
        case 0x07: value = ext_.read_data(); break;
        case 0x09: value = port1_.control(); break;
        case 0x0B: value = port2_.control(); break;
        case 0x0D: value = ext_.control(); break;
        // Port 1's UART. Zero unless something is plugged in that uses it.
        case 0x0F: value = port1_.read_serial(ControllerPort::kTxData); break;
        case 0x11: value = port1_.read_serial(ControllerPort::kRxData); break;
        case 0x13: value = port1_.read_serial(ControllerPort::kSerialControl); break;
        default: break;
    }
    note_io(reg, value, false);
    return value;
}

void Genesis::write_io(std::uint32_t address, std::uint8_t value) noexcept {
    // A0 is not decoded on writes either - see read_io.
    const auto reg = (address & 0x1F) | 1;
    note_io(reg, value, true);
    port1_.set_time(io_clock_);
    port2_.set_time(io_clock_);
    ext_.set_time(io_clock_);
    switch (reg) {
        case 0x03: port1_.write_data(value); return;
        case 0x05: port2_.write_data(value); return;
        case 0x07: ext_.write_data(value); return;
        case 0x09: port1_.write_control(value); return;
        case 0x0B: port2_.write_control(value); return;
        case 0x0D: ext_.write_control(value); return;
        case 0x0F: port1_.write_serial(ControllerPort::kTxData, value); return;
        case 0x13: port1_.write_serial(ControllerPort::kSerialControl, value); return;
        default: return;
    }
}

// --- Z80 address space -----------------------------------------------------

namespace {
// Diagnostics only (MERCURY_LOG_Z80_RESET=1): how long the 68000 holds the Z80
// in reset, to stderr. The YM2612's /IC is on the same line and its data sheet
// asks for at least 192 of its clocks (about 190 68000 cycles) low, so a pulse
// much shorter than that may not clear the chip on a console.
void log_z80_reset_edge(bool asserted, std::uint64_t clock, std::uint32_t frame, std::uint32_t pc) {
    static const bool log = [] {
        const char* e = std::getenv("MERCURY_LOG_Z80_RESET");
        return e != nullptr && e[0] != '0';
    }();
    if (!log) {
        return;
    }
    static std::uint64_t asserted_at = 0;
    static std::uint32_t asserted_frame = 0;
    static std::uint32_t asserted_pc = 0;
    if (asserted) {
        asserted_at = clock;
        asserted_frame = frame;
        asserted_pc = pc;
        return;
    }
    std::fprintf(stderr, "z80 reset frame %u pc=%06X held %llu 68k cycles (released frame %u pc=%06X)\n",
                 asserted_frame, asserted_pc, static_cast<unsigned long long>(clock - asserted_at), frame, pc);
}

struct Z80ControlWrite {
    std::uint32_t address = 0;
    std::uint16_t value = 0;
    std::uint32_t pc = 0;
    std::uint32_t frame = 0;
    bool byte = false;
};
// Diagnostics only (MERCURY_LOG_Z80RAM_DROPS).
std::array<Z80ControlWrite, 8> g_z80_control_log{};
}  // namespace

// THE 68000 REACHES Z80 RAM ONLY THROUGH THE Z80'S BUS. With the Z80 running
// and the bus not requested, a 68000 write to its RAM goes nowhere. notaz's
// PD testsuite ("z80 ram noreq write", issue #17) releases the bus, writes,
// takes the bus back and finds the old byte. Only the RAM is gated here (the
// YM2612 and the rest of the Z80's map are as before), and a Z80 held in
// reset leaves its RAM to the 68000 as it always has.
// MERCURY_Z80RAM_NOREQ_WRITES=1 lets the writes through again.
bool Genesis::m68k_write_to_z80_ram_dropped(std::uint32_t address) noexcept {
    static const bool allow = [] {
        const char* e = std::getenv("MERCURY_Z80RAM_NOREQ_WRITES");
        return e != nullptr && e[0] != '0';
    }();
    if (allow || (address & 0x7FFF) >= 0x4000 || z80_bus_requested_ || z80_reset_asserted_) {
        return false;
    }
    ++z80_ram_writes_dropped_;
    // MERCURY_LOG_Z80RAM_DROPS=1: the first few dropped writes, with the
    // 68000's PC, to stderr.
    static const bool log = [] {
        const char* e = std::getenv("MERCURY_LOG_Z80RAM_DROPS");
        return e != nullptr && e[0] != '0';
    }();
    if (log && z80_ram_writes_dropped_ <= 12) {
        std::fprintf(stderr, "z80ram drop #%llu addr=%06X pc=%06X frame=%u\n",
                     static_cast<unsigned long long>(z80_ram_writes_dropped_), address & 0xFFFFFF,
                     m68k_.registers().pc, vdp_.frames_elapsed());
        if (z80_ram_writes_dropped_ == 1) {
            for (const auto& w : g_z80_control_log) {
                if (w.address != 0) {
                    std::fprintf(stderr, "   earlier %s %06X <- %04X pc=%06X frame=%u\n", w.byte ? "byte" : "word",
                                 w.address, w.value, w.pc, w.frame);
                }
            }
        }
    }
    return true;
}

// MERCURY_LOG_Z80RAM_DROPS: the last eight writes to $A111xx/$A112xx, printed
// with the first dropped write so it shows how the game handled the bus.
void Genesis::note_z80_control_write(std::uint32_t address, std::uint16_t value, bool byte) noexcept {
    static const bool log = [] {
        const char* e = std::getenv("MERCURY_LOG_Z80RAM_DROPS");
        return e != nullptr && e[0] != '0';
    }();
    if (!log) {
        return;
    }
    std::rotate(g_z80_control_log.begin(), g_z80_control_log.begin() + 1, g_z80_control_log.end());
    g_z80_control_log.back() = {address & 0xFFFFFF, value, m68k_.registers().pc, vdp_.frames_elapsed(), byte};
}

std::uint8_t Genesis::z80_read(std::uint16_t address) noexcept {
    if (address < 0x4000) {
        return z80_ram_[address & 0x1FFF];
    }
    if (address < 0x6000) {
        // Only the YM2612 status is readable, and it answers at every address
        // in the block.
        return ym2612_.read_status();
    }
    if (address < 0x8000) {
        return 0xFF;
    }
    // The 32KB window into 68000 space. The bank register supplies the top nine
    // address bits, so the window can reach anywhere in the map - including the
    // VDP, which is how some drivers stream samples.
    const std::uint32_t target = (z80_bank_ << 15) | (address & 0x7FFF);
    if (!cd_unit_active()) {
        return read8(target);
    }
    segacd_->set_z80_on_bus(true);
    const std::uint8_t value = read8(target);
    segacd_->set_z80_on_bus(false);
    return value;
}

void Genesis::z80_write(std::uint16_t address, std::uint8_t value) noexcept {
    if (address < 0x4000) {
        z80_ram_[address & 0x1FFF] = value;
        return;
    }
    if (address < 0x6000) {
        ym2612_.write(static_cast<std::uint8_t>(address & 0x03), value);
        return;
    }
    if (address < 0x6100) {
        // Bank register: one bit per write, shifted in from the top. Nine
        // writes load the full bank.
        z80_bank_ = ((z80_bank_ >> 1) | ((value & 0x01) << 8)) & 0x1FF;
        return;
    }
    if (address >= 0x7F00 && address < 0x8000) {
        if ((address & 0xFF) == 0x11) {
            psg_.write(value);
        }
        return;
    }
    if (address >= 0x8000) {
        const std::uint32_t target = (z80_bank_ << 15) | (address & 0x7FFF);
        if (cd_unit_active()) segacd_->set_z80_on_bus(true);
        write8(target, value);
        if (cd_unit_active()) segacd_->set_z80_on_bus(false);
    }
}

// --- execution -------------------------------------------------------------

mercury::core::M68kStepResult Genesis::step() noexcept {
    m68k_.set_interrupt_level(vdp_.interrupt_level());
    auto result = m68k_.step();
    if (m68k_trace_) {
        m68k_trace_(result, m68k_.registers());
    }
    if (trace_reads_) {
        ++pc_tally_[result.pc_before];
    }
    if (result.unimplemented) {
        ++m68k_unimplemented_count_;
        ++m68k_unimplemented_opcodes_[result.opcode];
    }
    if (result.cycles == 0) {
        result.cycles = 4;  // never stall the clock on an unimplemented opcode
    }
    // A DMA started by this instruction holds the bus for the length of the
    // transfer. Charging it to the instruction stalls the 68000 for the right
    // amount of time and advances the video chip with it, which is what makes a
    // game's vblank budget come out the same as on hardware.
    const auto dma_stall_cycles = vdp_.take_pending_dma_cycles();
    result.cycles += dma_stall_cycles;
    io_clock_ += result.cycles;
    // A byte from the exercise box interrupts the 68000 at level 2, through
    // the same input of the video chip a light gun uses.
    if (port1_.kind() == ControllerPort::Kind::heartbeat_catalyst &&
        port1_.advance_catalyst(result.cycles)) {
        vdp_.raise_external_interrupt();
    }
    // Level 2 belongs here as much as 6 and 4 do. Leaving it out meant a light
    // gun's external interrupt was raised and never retired, so the CPU took it
    // again on the very next instruction and the game stopped making progress -
    // T2 froze the instant a Menacer was selected. An interrupt this emulator
    // can raise must be an interrupt it can also acknowledge.
    // Counted outside the acknowledge, deliberately: these record what the CPU
    // DID, and folding them into the branch that retires the request makes them
    // blind to exactly the failure they are useful for - an interrupt taken
    // over and over because nothing ever retires it.
    if (result.interrupt_serviced == 6) {
        ++m68k_vint_count_;
    } else if (result.interrupt_serviced == 4) {
        ++m68k_hint_count_;
    } else if (result.interrupt_serviced == 2) {
        ++m68k_ext_count_;
    }
    if (result.interrupt_serviced == 6 || result.interrupt_serviced == 4 ||
        result.interrupt_serviced == 2) {
        // The CPU does not name the interrupt it is acknowledging; the VDP
        // retires whichever it is raising most urgently at that instant. That
        // can differ from the level the CPU accepted, and Fatal Rewind depends
        // on the difference.
        vdp_.acknowledge_interrupt();
        vdp_.interrupt_entered();
    } else if (result.opcode == 0x4E73) {
        vdp_.interrupt_left();
    }

    // The Z80 runs from the same master clock divided by fifteen instead of
    // seven, so it gets 7/15 of the 68000's cycles. Carrying the remainder in
    // z80_cycle_debt_ keeps the ratio exact over a frame.
    if (!z80_reset_asserted_ && !z80_bus_requested_) {
        z80_cycle_debt_ += static_cast<std::int64_t>(result.cycles) * 7;
        while (z80_cycle_debt_ >= 15) {
            z80_.set_maskable_interrupt_line(z80_interrupt_cycles_ > 0);
            const auto z80_result = z80_.step();
            const auto spent = z80_result.cycles == 0 ? 4u : z80_result.cycles;
            z80_cycle_debt_ -= static_cast<std::int64_t>(spent) * 15;
            if (z80_interrupt_cycles_ > 0) {
                z80_interrupt_cycles_ -= static_cast<std::int32_t>(spent);
                if (z80_interrupt_cycles_ <= 0) {
                    z80_.set_maskable_interrupt_line(false);
                }
            }
            if (z80_result.cycles == 0) {
                // An unimplemented opcode would otherwise wedge the sound CPU
                // silently for the rest of the run. Count it and step past so
                // the failure is visible and recoverable.
                ++z80_unimplemented_count_;
                z80_last_bad_pc_ = z80_result.pc_before;
                break;
            }
            ++z80_instructions_;
        }
    }

    // The vertical interrupt is wired to both processors. Catching the edge
    // here rather than inside the VDP keeps the VDP unaware of the Z80.
    // active_scanlines(), not screen_height(): in interlace mode 2 the latter is
    // the woven framebuffer's height and twice the number of lines the raster
    // actually draws, which would put vblank off the end of the frame.
    const bool vblank_now = vdp_.scanline() >= vdp_.active_scanlines();
    if (vblank_now && !z80_in_vblank_) {
        // Held for about one scanline, which is 228 Z80 cycles.
        z80_interrupt_cycles_ = 228;
        ++z80_interrupts_;
    }
    z80_in_vblank_ = vblank_now;

    // The Sega CD's sub CPU runs to the same moment after every main-CPU
    // instruction, so a flag or command word one side writes is visible to
    // the other on its very next instruction. The two talk almost entirely by
    // polling those registers; any coarser interleave makes every handshake
    // wait out the slice.
    if (cd_unit_active()) {
        segacd_->advance(result.cycles, pal_ ? kM68kClockPal : kM68kClockNtsc);
    }

    ym2612_.advance_cycles(result.cycles);
    // The PSG's own clock is the Z80's, so it is fed in that domain.
    // The PSG runs in the Z80's clock domain, seven fifteenths of the 68000's.
    // That ratio has to be carried as a remainder, not truncated per call: an
    // instruction of four cycles truncates to one Z80 cycle instead of 1.87,
    // which runs the chip about fifteen percent slow. The audible result is not
    // a pitch error - it is that the PSG produces fewer samples per frame than
    // the FM does, so the tail of every frame has no PSG in it and every PSG
    // voice gets gated at 60Hz.
    psg_cycle_debt_ += static_cast<std::int64_t>(result.cycles) * 7;
    const auto psg_cycles = static_cast<std::uint32_t>(psg_cycle_debt_ / 15);
    psg_cycle_debt_ %= 15;
    if (psg_cycles != 0) {
        psg_.advance_cycles(psg_cycles);
    }
    // The DSP on an SVP cartridge runs at 23MHz against the 68000's 7.67MHz, so
    // three DSP cycles per 68000 cycle. Charging one cycle per instruction is a
    // simplification, but the game synchronises through a handshake word in DSP
    // RAM rather than by counting, so what matters is that the DSP keeps up.
    if (svp_.present()) {
        // 800 DSP cycles per scanline, and a scanline is 488 68000 cycles - the
        // rate Genesis Plus GX runs it at. The chip's nominal 23MHz against the
        // 68000's 7.67MHz suggests three to one, but running it that fast lets
        // the DSP get through "clear the tile buffer, render into it" more than
        // once between the 68000's reads, so the 68000 can DMA a buffer the DSP
        // has already blanked again.
        // 800 is what Genesis Plus GX uses (PicoDrive uses 850). Both were
        // measured here along with 1100, 1500 and 2000: 800 delivers the most
        // tile data to the 68000 of any of them, so this is not a value to
        // fiddle with hoping for more.
        // The real ratio: 23.01 MHz against the 68000's 7.67 MHz is 3 to 1, so
        // three DSP cycles per 68000 cycle, 1464 per scanline.
        //
        // This was 800 for a while, chosen by measurement back when a render
        // cost 1.2M DSP instructions and the DSP could outrun the tile
        // transfer. With the 32-bit ALU fixed a render costs 274K and the halt
        // register is honoured, so the DSP can be clocked properly again. 800,
        // 1464 and 3200 were re-measured across four points in the game and
        // came out within 0.13% of each other - the DSP is no longer the
        // constraint at any of them, so this is now just the accurate value.
        constexpr std::int64_t kSvpCyclesPerLine = 1464;

        constexpr std::int64_t kM68kCyclesPerLine = 488;
        // DMA stall time is INCLUDED. Excluding it - on the theory that the DSP
        // was clearing the tile buffer out from under a transfer - was tried and
        // made things worse: the 68000's non-zero DRAM reads fell from 428,554
        // to 350,948 over the same run. The DSP is short of cycles here, not
        // running ahead of the transfer.
        svp_cycle_debt_ += static_cast<std::int64_t>(result.cycles) * kSvpCyclesPerLine;
        (void)dma_stall_cycles;
        const auto dsp_cycles = svp_cycle_debt_ / kM68kCyclesPerLine;
        svp_cycle_debt_ %= kM68kCyclesPerLine;
        if (dsp_cycles > 0) {
            svp_.run(static_cast<int>(dsp_cycles));
        }
    }
    // DIAGNOSTIC MERCURY_M68K_SCALE=<percent>: scale how much time the rest of
    // the machine thinks an instruction took. A raster chain that drops
    // interrupts because its handler overruns will stop dropping them if the
    // CPU is actually faster than this emulator is charging it for.
    static const long cpu_scale = [] {
        const char* e = std::getenv("MERCURY_M68K_SCALE");
        return e == nullptr ? 100L : std::strtol(e, nullptr, 10);
    }();
    if (cpu_scale != 100) {
        result.cycles = static_cast<int>((static_cast<long>(result.cycles) * cpu_scale) / 100);
    }
    vdp_.advance_cycles(result.cycles);
    service_light_guns();
    // Clock the interrupt-enable pipeline once per instruction, after the
    // instruction that may have written the enable bits has completed.
    vdp_.commit_interrupt_enables();
    return result;
}

// A light gun sees the beam once a frame: when the raster reaches the line it
// is pointed at. That is the whole mechanism - the gun has no idea where it is
// aimed, it only knows WHEN it saw light, and the game works the position out
// from the HV counter it latched at that instant.
//
// Checked once per scanline rather than per instruction, which is both cheaper
// and closer to the truth: the photodiode fires once as the beam sweeps past.
void Genesis::service_light_guns() noexcept {
    const auto line = vdp_.scanline();
    if (line == light_gun_line_) {
        return;
    }
    light_gun_line_ = line;
    bool saw_beam = false;
    for (auto* port : {&port1_, &port2_}) {
        // Only the gun the console currently has SELECTED can report anything.
        // A Justifier's two guns share one signal path, so the one that is not
        // addressed is not looking at the screen as far as the console can
        // tell - which is how a game reads two positions from one port.
        if (!ControllerPort::is_light_gun(port->kind()) || !port->selected_on_screen()) {
            continue;
        }
        // A game that reads the gun lower than it points (Who Shot Johnny Rock,
        // 29 lines) would want an answer from below the picture for an aim near
        // its foot. There is no light there to see: the last line it is.
        const auto lines = vdp_.active_scanlines();
        if (port->selected_aim_y() >= lines ||
            std::min(port->light_gun_line(), lines - 1u) != line) {
            continue;
        }
        saw_beam = true;
        vdp_.latch_light_gun(port->light_gun_h(vdp_.wide_mode()), line);
    }
    if (!saw_beam) {
        // The gun freezes the HV counter on the line it fires whether or not the
        // game asked for a latch, so every other line has to hand the counter
        // back. Leaving it frozen randomises the raster for anything that polls
        // it - which is the bug this exact release fixes in Gunfight 3 in 1
        // upstream.
        vdp_.release_light_gun_latch();
    }
}

std::uint32_t Genesis::run_frame() noexcept {
    const auto start_frame = vdp_.frames_elapsed();
    std::uint32_t cycles = 0;
    // A frame is about 128,000 cycles; the cap is a safety net for a ROM that
    // wedges the VDP rather than a real limit.
    constexpr std::uint32_t kCycleCeiling = 4'000'000;
    while (vdp_.frames_elapsed() == start_frame && cycles < kCycleCeiling) {
        const auto result = step();
        const auto spent = result.cycles == 0 ? 4 : result.cycles;
        cycles += spent;
        // The 32X runs alongside rather than afterwards. See
        // thirtytwox_catch_up - at frame granularity the startup handshake
        // between the two sides can never complete.
        thirtytwox_quantum_ += spent;
        if (thirtytwox_quantum_ >= kThirtyTwoXQuantum) {
            thirtytwox_catch_up();
        }
    }
    // Six-button pads reset their bank counter once a frame goes by without a
    // strobe; doing it here keeps the timeout out of the hot path.
    port1_.tick_timeout();
    port2_.tick_timeout();
    ext_.tick_timeout();

    // The 32X, once a cartridge has switched it on. A frame of SH-2 time is
    // 23.01MHz over roughly 60Hz. Run() returns immediately while the adapter
    // is inert, which is the path every Mega Drive game takes.
    //
    // Once a frame rather than interleaved with the 68000: the two sides talk
    // through a communication port and a frame buffer rather than by racing
    // for the same bus, so this is nothing like the Gear Link's
    // instruction-by-instruction interleave. If a game turns out to need
    // finer granularity, THAT is the moment to pay for it.
    // Pay off whatever is left of the frame, then combine the two pictures.
    thirtytwox_catch_up();
    composite_thirtytwox();
    if (cd_unit_active()) {
        segacd_->end_frame();
    }
    return cycles;
}

void Genesis::thirtytwox_catch_up() noexcept {
    if (!thirtytwox_->active()) {
        // The path every Mega Drive game takes, thousands of times a frame.
        // It has to cost one pointer chase and a comparison.
        thirtytwox_quantum_ = 0;
        thirtytwox_owed_ = 0;
        return;
    }
    // The vertical blank edge, taken from the real beam rather than from a
    // fraction of the frame. The 32X swaps its frame buffer banks here, and
    // its games wait on the interrupt this raises.
    if (const bool blanking = vdp_.in_vblank(); blanking != thirtytwox_vblank_) {
        thirtytwox_vblank_ = blanking;
        if (blanking) {
            thirtytwox_->start_vblank();
        } else {
            thirtytwox_->end_vblank();
        }
    }
    // Scanline edges, for the 32X's own horizontal interrupt. Taken from the
    // real beam like the blanking edge above, rather than counted separately.
    //
    // EVERY LINE CROSSED, NOT JUST THE NEWEST ONE. This used to report a
    // single edge however far the beam had moved, and the 68000 routinely runs
    // past more than one line between two catch-ups - a long instruction, or a
    // stretch with no communication-port access to force a sync. The 32X
    // counts its horizontal interrupt in lines, so every line dropped here is
    // an interrupt the cartridge never gets: Blackthorne asks for one a line
    // and was given 159 of the 224 it should see, which left its master on a
    // different path through its own state machine than ares takes.
    if (const auto line = vdp_.scanline(); line != thirtytwox_last_line_) {
        const int total = static_cast<int>(vdp_.lines_per_frame());
        const int active = static_cast<int>(vdp_.active_scanlines());
        int crossed = static_cast<int>(line) - static_cast<int>(thirtytwox_last_line_);
        if (crossed < 0) {
            crossed += total;  // wrapped round the end of the frame
        }
        for (int step = 1; step <= crossed; ++step) {
            const int at = (static_cast<int>(thirtytwox_last_line_) + step) % total;
            thirtytwox_->scanline(at < active);
        }
        thirtytwox_last_line_ = line;
    }
    thirtytwox_owed_ += static_cast<std::int64_t>(thirtytwox_quantum_) * kSh2CyclesPer68k;
    thirtytwox_quantum_ = 0;
    if (thirtytwox_owed_ <= 0) {
        return;
    }
    // An instruction is not interruptible, so a slice can overshoot. Carrying
    // the difference keeps the two clocks from drifting apart over a frame.
    const auto spent = thirtytwox_->run(static_cast<std::uint32_t>(thirtytwox_owed_));
    thirtytwox_owed_ -= static_cast<std::int64_t>(spent);
}

void Genesis::composite_thirtytwox() noexcept {
    if (!thirtytwox_->active() || !thirtytwox_->vdp().produces_picture()) {
        return;
    }
    auto& rgb = vdp_.frame_pixels_for_overlay();
    const auto& backdrop = vdp_.frame_backdrop();
    const auto width = static_cast<int>(vdp_.screen_width());
    const auto height = static_cast<int>(vdp_.screen_height());
    // The lines of a frame lie 320 dots apart however many of them are shown.
    constexpr auto kStride = static_cast<std::size_t>(mercury::genesis::Vdp::kMaxWidth);
    if (rgb.size() < kStride * static_cast<std::size_t>(height) * 3) {
        return;
    }
    // The 32X's picture is always 320 dots across. NFL Quarterback Club draws
    // its menus with the Mega Drive at 256 and the 32X's logo on top.
    const bool narrow = width < mercury::thirtytwox::Vdp::kWidth;
    std::array<mercury::thirtytwox::Vdp::Pixel, mercury::thirtytwox::Vdp::kWidth> line{};
    std::array<mercury::thirtytwox::Vdp::Pixel, 256> fitted{};
    const bool have_backdrop = backdrop.size() >= kStride * static_cast<std::size_t>(height);
    for (int y = 0; y < height; ++y) {
        const auto row = static_cast<std::size_t>(y) * kStride;
        thirtytwox_->vdp().render_line(y, line.data());
        if (narrow) {
            mercury::thirtytwox::Vdp::fit_to_narrow_screen(line.data(), fitted.data());
        }
        mercury::thirtytwox::Vdp::composite_line(
            narrow ? fitted.data() : line.data(), rgb.data() + row * 3,
            have_backdrop ? backdrop.data() + row : nullptr, width);
    }
}

// --- reporting -------------------------------------------------------------

mercury::core::ModuleStatuses Genesis::module_statuses() const {
    using mercury::core::ModuleState;
    return {
        {"68000 CPU", ModuleState::validated,
         "653,225 of 653,265 SingleStepTests cases; every family bar four at 8065/8065"},
        {"Z80 sub-CPU", ModuleState::validated, "shared core with the Game Gear, zexdoc-clean"},
        {"VDP (Mode 5)", ModuleState::in_progress,
         "planes, window, sprites, DMA and both interrupt sources; no shadow/highlight yet"},
        {"YM2612", ModuleState::in_progress, "six FM channels, DAC and both timers"},
        {"SN76489 PSG", ModuleState::validated, "shared with the Game Gear"},
        {"Controllers", ModuleState::in_progress, "three- and six-button pads on both ports"},
        {"Cartridge", ModuleState::validated, ".bin/.md/.gen and .smd de-interleave, SRAM window"},
    };
}

namespace {
// Bumped whenever visit_state changes shape, so an old file is refused rather
// than read as though its fields still lined up.
constexpr std::uint32_t kStateMagic = 0x58'4E'45'47;  // "GENX"
// 2: the PSG changed from phase accumulators to hardware counters, so its
// channel structs are a different shape and a version 1 state would be read
// with every field one slot out.
// 3: the FM operator gained its SSG-EG inversion flag.
// 4: the VDP records whether an HV latch was taken by a light gun rather than
// by the game, because the two are released at different times.
// 5: the SVP, the 32X and the Sega CD, and a header that names the disc and
// firmware (Genesis::kStateVersion). A version 4 state still loads into a
// plain Mega Drive cartridge - it is exactly a version 5 state with no extra
// blocks - so nobody's existing saves stop working.
// 6: the VDP's raster samples (whether the current line is drawn, and the
// full-screen vertical scroll latched for the next), appended at the very end
// so versions 4 and 5 still load; those rebuild the two from the registers.
constexpr std::uint32_t kOldestLoadableVersion = 4;

std::uint64_t fold64(std::uint64_t hash, std::uint64_t value) noexcept {
    for (int i = 0; i < 8; ++i) {
        hash ^= static_cast<std::uint8_t>(value >> (i * 8));
        hash *= 1099511628211ull;
    }
    return hash;
}
}  // namespace

std::uint8_t Genesis::state_media() const noexcept {
    std::uint8_t media = 0;
    // A disc under a cartridge (Mode 1) is as much CD hardware as a booted one.
    if (cd_unit_active()) {
        media |= kMediaCd;
    }
    // A 32X cartridge always, and anything else once it has switched the
    // adapter on - which is how a Sega CD 32X disc looks.
    if (thirtytwox_->startup().valid || thirtytwox_->adapter().enabled()) {
        media |= kMedia32x;
    }
    if (svp_.present()) {
        media |= kMediaSvp;
    }
    if (port1_.kind() == ControllerPort::Kind::heartbeat_catalyst) {
        media |= kMediaCatalyst;
    }
    if (sf004_board_) {
        media |= kMediaSf004;
    }
    if (port1_.kind() == ControllerPort::Kind::team_player ||
        port2_.kind() == ControllerPort::Kind::team_player) {
        media |= kMediaTeamPlayer;
    }
    if (eeprom_.large()) {
        media |= kMediaLargeSaveChip;
    }
    return media;
}

std::uint64_t Genesis::media_id() const noexcept {
    std::uint64_t hash = 1469598103934665603ull;
    hash = fold64(hash, cd_mode_ ? 1 : (cd_attached_ ? 2 : 0));
    if (cd_unit_active()) {
        hash = fold64(hash, segacd_->disc_id());
        hash = fold64(hash, segacd_->bios_id());
    }
    if (thirtytwox_->startup().valid) {
        hash = fold64(hash, thirtytwox_->firmware_id());
    }
    return hash;
}

bool Genesis::battery_is_eeprom() const noexcept {
    return serial_eeprom_cart();
}

// The T-5740 board's registers, by the low byte of the address. Only the odd
// addresses $01-$09 exist; everything else in the block, including the Sega
// mapper's $A130F1-FF, writes to nothing. (Pier Solar does write $A130F3 and
// $A130FF; on this board those go nowhere, and obeying them would page the
// wrong banks in.)
void Genesis::t5740_write(std::uint32_t address, std::uint16_t value) noexcept {
    switch (address & 0xFF) {
        case 0x03:  // $280000-$2FFFFF
        case 0x05:  // $300000-$37FFFF
        case 0x07:  // $380000-$3FFFFF
        {
            const auto slot = 5u + (((address & 0xFF) - 0x03u) >> 1);
            rom_banks_[slot] = static_cast<std::uint32_t>(value & 0x0F) * 0x80000u;
            return;
        }
        case 0x09:
            if (spi_eeprom_.write(static_cast<std::uint8_t>(value & 0xFF), sram_)) {
                battery_dirty_ = true;
            }
            return;
        default:
            // $01 is a mode register whose bits have no effect anyone has
            // found; the rest decode to nothing.
            return;
    }
}

bool Genesis::battery_backed() const noexcept {
    // The Sega CD's internal 8KB, which every disc saves into.
    if (cd_mode_) {
        return true;
    }
    // The header's own flag, the quirk table's forced window for the carts whose
    // headers lie about it, and "the game has actually driven the EEPROM" - a
    // cart can carry one without the header admitting it.
    return cartridge_.header().has_sram || forced_sram_ || eeprom_.ever_used() || t5740_board_ ||
           sf004_board_;
}

std::vector<std::uint8_t> Genesis::battery_snapshot() const {
    if (cd_mode_) {
        return segacd_->backup_ram();
    }
    if (battery_is_eeprom()) {
        return std::vector<std::uint8_t>(eeprom_.storage(), eeprom_.storage() + eeprom_.size());
    }
    return sram_;
}

void Genesis::restore_battery(const std::vector<std::uint8_t>& bytes) noexcept {
    if (bytes.empty()) {
        return;
    }
    if (cd_mode_) {
        segacd_->restore_backup_ram(bytes);
        return;
    }
    if (battery_is_eeprom()) {
        eeprom_.restore_storage(bytes.data(), bytes.size());
    } else {
        const auto count = bytes.size() < sram_.size() ? bytes.size() : sram_.size();
        std::copy(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(count), sram_.begin());
    }
    // Loading is not a change the host needs to write back out.
    battery_dirty_ = false;
}

std::vector<std::uint8_t> Genesis::save_state_blob() const {
    std::vector<std::uint8_t> blob;
    mercury::core::StateWriter writer(blob);
    writer(kStateMagic);
    writer(kStateVersion);
    // Identity of the cartridge this state belongs to. Loading a state onto a
    // different game would restore RAM and registers that mean nothing there.
    std::uint16_t checksum = cartridge_.header().checksum;
    std::uint32_t rom_size = static_cast<std::uint32_t>(cartridge_.rom().size());
    writer(checksum);
    writer(rom_size);
    // What else is in the machine, and which disc and firmware it is running.
    // Separate fields rather than media_id() so a refusal can say which one
    // is different.
    std::uint8_t media = state_media();
    std::uint64_t disc = cd_unit_active() ? segacd_->disc_id() : 0;
    std::uint64_t cd_bios = cd_unit_active() ? segacd_->bios_id() : 0;
    std::uint64_t x32_firmware = (media & kMedia32x) != 0 ? thirtytwox_->firmware_id() : 0;
    writer(media);
    writer(disc);
    writer(cd_bios);
    writer(x32_firmware);
    // visit_state is not const - it is the same function for both directions -
    // and saving genuinely does not modify anything it touches.
    const_cast<Genesis*>(this)->visit_state(writer, kStateVersion, media);
    return blob;
}

std::uint8_t Genesis::team_player_ports() const noexcept {
    return static_cast<std::uint8_t>((port1_.kind() == ControllerPort::Kind::team_player ? 1 : 0) |
                                     (port2_.kind() == ControllerPort::Kind::team_player ? 2 : 0));
}

void Genesis::put_team_players(std::uint8_t ports) noexcept {
    using Kind = ControllerPort::Kind;
    const auto is_pad = [](Kind kind) { return kind == Kind::pad3 || kind == Kind::pad6; };
    const auto pad_or_3 = [&is_pad](Kind kind) { return is_pad(kind) ? kind : Kind::pad3; };
    if (ports == team_player_ports()) {
        return;
    }
    // Out first: the pads go from its sockets to the ports, player 2's from
    // the second socket if port 2 was left empty for an adapter in port 1.
    if (port2_.kind() == Kind::team_player) {
        port2_.set_kind(pad_or_3(port2_.tap_pad(0)));
    }
    if (port1_.kind() == Kind::team_player) {
        if (port2_.kind() == Kind::none) {
            port2_.set_kind(port1_.tap_pad(1));
        }
        port1_.set_kind(pad_or_3(port1_.tap_pad(0)));
    }
    // Then in, and the pads from the ports to its sockets.
    if ((ports & 1) != 0 && is_pad(port1_.kind())) {
        port1_.set_tap_pad(0, port1_.kind());
        if ((ports & 2) == 0 && is_pad(port2_.kind())) {
            port1_.set_tap_pad(1, port2_.kind());
            port2_.set_kind(Kind::none);
        }
        port1_.set_kind(Kind::team_player);
    }
    if ((ports & 2) != 0 && is_pad(port2_.kind())) {
        port2_.set_tap_pad(0, port2_.kind());
        port2_.set_kind(Kind::team_player);
    }
}

void Genesis::sanitize_loaded() noexcept {
    // Bank registers hold whole 512KB banks, 0-255, and slot 0 never moves -
    // the same values a write to $A130F3-FF can produce, and no others.
    rom_banks_[0] = 0;
    for (auto& bank : rom_banks_) {
        bank &= 0xFFu * 0x80000u;
    }
    // Realtec's board: what its registers can select. The base is at most
    // 7 * 2 | 6 * 8 = 62 blocks of 64KB, and a size byte gives at most 510.
    // The board only exists on a Realtec cartridge, whatever a file says.
    // (A menu multicart's register gives a base below 64 and a count of 0
    // or 64, inside the same bounds; map_rom wraps at the image size anyway.)
    realtec_regs_[0] &= 0x06;
    realtec_regs_[2] &= 0x07;
    block_base_ &= 0x3F;
    if (block_count_ > 510) {
        block_count_ = 0;
    }
    if (!realtec_board_) {
        realtec_boot_ = false;
    }
    // The OR bank register is not in a state (see kProtectedCarts): a loaded
    // machine has it clear, as it is at every point but inside one routine.
    or_bank_ = 0;
    // The SF-004 registers: what a write to them can leave.
    sf004_[kSf004Ram] &= 0x01;
    sf004_[kSf004Mode] = std::min<std::uint8_t>(sf004_[kSf004Mode], 2);
    sf004_[kSf004Base] &= 0x07;
    sf004_[kSf004Locked] &= 0x01;
    // Only a game the cartridge has; zero for every other cartridge.
    if (multicart_game_ >= multicart_count_) {
        multicart_game_ = 0;
    }
    z80_bank_ &= 0x1FF;
    // Cycle debts stay within one instruction's worth between steps; a huge
    // one runs the Z80, the PSG or the DSP for billions of steps in one go.
    const auto bound = [](std::int64_t& debt) {
        constexpr std::int64_t kLimit = 1'000'000;
        if (debt > kLimit || debt < -kLimit) debt = 0;
    };
    bound(z80_cycle_debt_);
    bound(psg_cycle_debt_);
    bound(svp_cycle_debt_);
    if (z80_interrupt_cycles_ < 0 || z80_interrupt_cycles_ > 228) {
        z80_interrupt_cycles_ = 0;
    }
    // The 32X's share of the clock: a few hundred cycles owed either way
    // between catch-ups, and a line number inside one frame. Billions run the
    // SH-2s, or walk the per-line loop, for minutes.
    if (thirtytwox_quantum_ > 1'000'000) thirtytwox_quantum_ = 0;
    if (thirtytwox_owed_ > 10'000'000 || thirtytwox_owed_ < -10'000'000) thirtytwox_owed_ = 0;
    if (thirtytwox_last_line_ >= vdp_.lines_per_frame()) thirtytwox_last_line_ = 0;
}

bool Genesis::load_state_blob(const std::vector<std::uint8_t>& blob, std::string& error) {
    mercury::core::StateReader reader(blob.data(), blob.size());
    std::uint32_t magic = 0;
    std::uint32_t version = 0;
    std::uint16_t checksum = 0;
    std::uint32_t rom_size = 0;
    reader(magic);
    reader(version);
    reader(checksum);
    reader(rom_size);
    if (!reader.ok() || magic != kStateMagic) {
        error = "not a GenX save state";
        return false;
    }
    if (version < kOldestLoadableVersion || version > kStateVersion) {
        error = "save state was written by a different build";
        return false;
    }
    if (checksum != cartridge_.header().checksum ||
        rom_size != static_cast<std::uint32_t>(cartridge_.rom().size())) {
        error = "save state belongs to a different cartridge";
        return false;
    }
    std::uint8_t media = 0;
    std::uint64_t disc = 0;
    std::uint64_t cd_bios = 0;
    std::uint64_t x32_firmware = 0;
    if (version >= 5) {
        reader(media);
        reader(disc);
        reader(cd_bios);
        reader(x32_firmware);
        if (!reader.ok()) {
            error = "save state is truncated or corrupt";
            return false;
        }
    } else if ((state_media() & ~(kMediaInPorts | kMediaLargeSaveChip)) != 0) {
        // A version 4 state never held the SVP, the 32X or the Sega CD, so it
        // cannot put this machine back where it was.
        error = "save state is from a build that could not save this game's extra hardware";
        return false;
    }
    if (version >= 5) {
        if ((media & kMediaCd) != 0 && version < kOldestCdVersion) {
            error = "save state is from an older build whose Sega CD hardware this one cannot restore";
            return false;
        }
        if (((media & kMediaCd) != 0) != cd_unit_active()) {
            error = cd_mode_       ? "save state is from a cartridge, not a Sega CD disc"
                    : cd_attached_ ? "save state was made without the disc under the cartridge"
                                   : "save state was made with a Sega CD disc in";
            return false;
        }
        if (((media & kMediaSvp) != 0) != svp_.present() ||
            ((media & kMediaSf004) != 0) != sf004_board_ ||
            ((media & kMediaLargeSaveChip) != 0 && !eeprom_.large())) {
            error = "save state belongs to a different cartridge";
            return false;
        }
        if (cd_unit_active() && disc != segacd_->disc_id()) {
            error = "save state belongs to a different disc";
            return false;
        }
        if (cd_unit_active() && cd_bios != segacd_->bios_id()) {
            error = "save state was made with a different Sega CD BIOS";
            return false;
        }
        if ((media & kMedia32x) != 0 && x32_firmware != thirtytwox_->firmware_id()) {
            error = x32_firmware == 0 ? "save state was made without the 32X BIOS files"
                                      : "save state was made with different 32X BIOS files";
            return false;
        }
    }
    visit_state(reader, version, media);
    if (!reader.ok()) {
        error = "save state is truncated or corrupt";
        return false;
    }
    return true;
}

std::string Genesis::describe() const {
    std::ostringstream out;
    out << "Mercury - Sega Mega Drive\n"
        << (cartridge_.loaded() ? cartridge_.describe() : std::string("No cartridge loaded"))
        << "\n\n" << vdp_.describe()
        << "\n\nRegion    : " << (pal_ ? "PAL 50Hz" : "NTSC 60Hz")
        << (domestic_ ? ", Japanese-type console" : "")
        << "\nZ80       : " << (z80_reset_asserted_ ? "held in reset"
                                                    : (z80_bus_requested_ ? "bus granted to 68000" : "running"))
        << ", bank " << std::hex << (z80_bank_ << 15) << std::dec
        << "\nPort 1    : " << port1_.describe()
        << "\nPort 2    : " << port2_.describe();
    return out.str();
}

}  // namespace mercury::genesis




















