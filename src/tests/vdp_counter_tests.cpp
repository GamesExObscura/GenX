// The Mega Drive VDP's V counter, as the 68000 reads it, pinned - and, at the
// end, when a line takes its horizontal scroll mode (Toy Story, issue #21),
// and where the DMA source registers are left after a transfer (issue #22).
//
// Interlace mode 2 reports the line number doubled, with the bit shifted out
// rotated back in at bit 0. Combat Cars (issue #19) times its two-player
// split by polling for that value - it rotates the line number itself before
// comparing - so a plain line number put the split at the wrong line and
// left the two woven fields holding different pictures.

#include "mercury/genesis/vdp.hpp"

#include <cstdio>
#include <vector>

namespace {

int failures = 0;

void check_value(unsigned got, unsigned want, const char* what) {
    const bool ok = got == want;
    std::printf("%-4s %-56s got 0x%02X want 0x%02X\n", ok ? "ok" : "FAIL", what, got, want);
    if (!ok) {
        ++failures;
    }
}

// The V counter at the start of a given line, in a fresh machine with the
// given value in register 12 (mode set 4).
unsigned v_counter_at(unsigned line, std::uint8_t mode4) {
    mercury::genesis::Vdp vdp;
    vdp.reset();
    vdp.write_control(0x8104);  // mode 5, display off
    vdp.write_control(static_cast<std::uint16_t>(0x8C00 | mode4));
    vdp.advance_cycles(line * mercury::genesis::Vdp::kM68kCyclesPerLine + 4);
    return vdp.read_hv_counter() >> 8;
}

}  // namespace

int main() {
    // Progressive: the line number itself.
    check_value(v_counter_at(104, 0x81), 0x68, "progressive, line 104");
    check_value(v_counter_at(200, 0x81), 0xC8, "progressive, line 200");

    // Interlace mode 2 (register 12 bits 1-2 both set): doubled, rotated.
    check_value(v_counter_at(104, 0x87), 0xD0, "interlace mode 2, line 104 (Combat Cars' split)");
    check_value(v_counter_at(120, 0x87), 0xF0, "interlace mode 2, line 120");
    check_value(v_counter_at(200, 0x87), 0x91, "interlace mode 2, line 200: bit 7 comes back at bit 0");

    // Interlace mode 1 is left as it was - see read_hv_counter.
    check_value(v_counter_at(104, 0x83), 0x68, "interlace mode 1 is unchanged");

    // Bram Stoker's Dracula reads the counter late in line 224, from its V-int
    // handler, and needs the $E1 a console has there by then.
    for (const bool at_hblank : {false, true}) {
        using mercury::genesis::Vdp;
        Vdp vdp;
        vdp.reset();
        vdp.set_v_counter_steps_at_hblank(at_hblank);
        vdp.write_control(0x8104);
        vdp.write_control(0x8C81);
        vdp.advance_cycles(224 * Vdp::kM68kCyclesPerLine + 350);
        check_value(vdp.read_hv_counter() >> 8, 0xE0, "V counter before the blank of line 224");
        vdp.advance_cycles(60);
        check_value(vdp.read_hv_counter() >> 8, at_hblank ? 0xE1 : 0xE0,
                    at_hblank ? "...and in it, stepped as the console does" : "...and in it, by default");
        vdp.advance_cycles(37 * Vdp::kM68kCyclesPerLine);
        check_value(vdp.read_hv_counter() >> 8, at_hblank ? 0x00 : 0xFF, "...and in the last line of the frame");
    }

    // THE LINE COUNTER COUNTS AS EACH OF LINES 0 TO 224 BEGINS, AND RELOADS IN
    // THE INSTANT IT RAISES. A value the handler writes to register 10 is
    // therefore for the interrupt after the next. The V-interrupt handler
    // writes `first` to register 10, every H-interrupt handler `then`.
    const auto h_interrupts = [](std::uint8_t first, std::uint8_t then) {
        using mercury::genesis::Vdp;
        Vdp vdp;
        vdp.reset();
        vdp.write_control(0x8014);  // H-interrupt enabled
        vdp.write_control(0x8104);
        std::vector<unsigned> lines;
        for (int line = 1; line < 262 * 2; ++line) {
            vdp.advance_cycles(Vdp::kM68kCyclesPerLine);  // into line % 262
            if (vdp.horizontal_interrupt_pending()) {
                vdp.acknowledge_horizontal_interrupt();
                vdp.write_control(static_cast<std::uint16_t>(0x8A00 | then));
                if (line >= 262) lines.push_back(vdp.read_hv_counter() >> 8);
            }
            if (line % 262 == 225) vdp.write_control(static_cast<std::uint16_t>(0x8A00 | first));
        }
        return lines;
    };
    {
        // Marvel Land: 32, then 133. Its handler looks for line $20 to write
        // the 133 and for line $C7 to recolour the status bar.
        const auto lines = h_interrupts(32, 133);
        check_value(static_cast<unsigned>(lines.size()), 3, "Marvel Land: H-interrupts a frame");
        check_value(lines.size() > 0 ? lines[0] : 0, 0x20, "...the first on line 32");
        check_value(lines.size() > 1 ? lines[1] : 0, 0x41, "...the second still 33 lines on");
        check_value(lines.size() > 2 ? lines[2] : 0, 0xC7, "...the third on the status bar");
        // 3 Ninjas Kick Back writes 255 from the first and needs a second.
        check_value(static_cast<unsigned>(h_interrupts(13, 255).size()), 2, "3 Ninjas Kick Back: H-interrupts a frame");
        // Every line, from line 0; and every other line, which must not leave
        // one over at the start of the vertical blank (Addams Family Values).
        const auto all = h_interrupts(0, 0);
        check_value(all.empty() ? 0xFF : all[0], 0x00, "register 10 at 0: the first on line 0");
        check_value(static_cast<unsigned>(all.size()), 225, "...and one for every line to 224");
        const auto other = h_interrupts(1, 1);
        check_value(static_cast<unsigned>(other.size()), 112, "register 10 at 1: one for every other line");
        check_value(other.empty() ? 0 : other.back(), 0xDF, "...the last on line 223");
    }

    // A LINE'S WHOLE-SCREEN SCROLL IS TAKEN AS IT BEGINS, before the handler of
    // that line's interrupt: OutRun's road and Contra - Hard Corps' title write
    // it on every line, each time for the line after.
    {
        using mercury::genesis::Vdp;
        Vdp vdp;
        vdp.reset();
        vdp.write_control(0x8104);  // mode 5
        vdp.write_control(0x8D30);  // horizontal scroll table at $C000
        vdp.write_control(0x8B00);  // whole-screen scroll, both ways
        vdp.write_control(0x8F02);
        const auto set_scroll = [&vdp](std::uint16_t value) {
            vdp.write_control(0x4000);
            vdp.write_control(0x0003);
            vdp.write_data(value);
        };
        set_scroll(0x111);
        vdp.advance_cycles(10 * Vdp::kM68kCyclesPerLine + 4);  // line 10 has begun
        set_scroll(0x222);
        vdp.advance_cycles(2 * Vdp::kM68kCyclesPerLine);
        check_value(vdp.line_records()[10].hscroll_a, 0x111, "a scroll written in line 10 leaves line 10 alone");
        check_value(vdp.line_records()[11].hscroll_a, 0x222, "...and moves line 11");
    }

    // THE HORIZONTAL SCROLL MODE IS TAKEN WHEN THE LINE BEGINS. Toy Story
    // switches register 11 to per-line scroll from its H-interrupt handler,
    // which runs after the chip has fetched that line's scroll. The line must
    // still use the whole-screen value; the per-line table starts on the next.
    {
        using mercury::genesis::Vdp;
        Vdp vdp;
        vdp.reset();
        vdp.write_control(0x8104);  // mode 5
        vdp.write_control(0x8D30);  // horizontal scroll table at $C000
        vdp.write_control(0x8B00);  // whole-screen scroll
        // The table: entry 0 (whole screen) = 0x111, entry 10 = 0x2AA.
        const auto set_entry = [&vdp](unsigned line, std::uint16_t value) {
            const unsigned address = 0xC000 + line * 4;
            vdp.write_control(static_cast<std::uint16_t>(0x4000 | (address & 0x3FFF)));
            vdp.write_control(static_cast<std::uint16_t>((address >> 14) & 0x03));
            vdp.write_data(value);
        };
        set_entry(0, 0x111);
        set_entry(10, 0x2AA);
        set_entry(11, 0x2BB);
        vdp.advance_cycles(10 * Vdp::kM68kCyclesPerLine + 4);  // line 10 has begun
        vdp.write_control(0x8B03);  // the handler switches to per-line scroll
        vdp.advance_cycles(2 * Vdp::kM68kCyclesPerLine);  // lines 10 and 11 drawn
        check_value(vdp.line_records()[10].hscroll_a, 0x111,
                    "the line already begun keeps the whole-screen scroll");
        check_value(vdp.line_records()[11].hscroll_a, 0x2BB,
                    "the next line takes its own entry");
    }

    // A DATA-PORT WRITE UNDER A READ COMMAND STORES NOTHING. OutRunners'
    // H-interrupt handler runs one line past its table, picks up the command
    // 0000 0000 (read VRAM at 0) and writes a colour; that colour used to land
    // in tile 0, the sky's tile - a white dot in every tile.
    {
        using mercury::genesis::Vdp;
        Vdp vdp;
        vdp.reset();
        vdp.write_control(0x8104);  // mode 5
        vdp.write_control(0x8F02);  // auto-increment 2
        vdp.write_control(0x0000);  // VRAM read, address 0
        vdp.write_control(0x0000);
        vdp.write_data(0x00A0);
        check_value(vdp.vram()[1], 0x00, "a write under a VRAM read command is dropped");
        // The same write under a write command does land.
        vdp.write_control(0x4000);  // VRAM write, address 0
        vdp.write_control(0x0000);
        vdp.write_data(0x00A0);
        check_value(vdp.vram()[1], 0xA0, "a write under a VRAM write command lands");
    }

    // ADDRESS BITS 15-14 COME FROM A LATCH (issue #34). A lone first command
    // word takes them from the last second word, not from where the data port
    // has counted the address up to. mona.md.bin resets its pointer to $2000
    // with a lone $6000 before each 32KB copy.
    {
        using mercury::genesis::Vdp;
        Vdp vdp;
        vdp.reset();
        vdp.write_control(0x8104);  // mode 5
        vdp.write_control(0x8F02);  // auto-increment 2
        vdp.write_control(0x6000);  // VRAM write $2000 - second word 0: latch 0
        vdp.write_control(0x0000);
        for (int i = 0; i < 0x4000; ++i) {  // 32KB: the address counts up to $A000
            vdp.write_data(0x1111);
        }
        vdp.write_control(0x6000);  // a lone first word
        vdp.write_data(0xBEEF);
        check_value((vdp.vram()[0x2000] << 8) | vdp.vram()[0x2001], 0xBEEF,
                    "a lone first word goes back to $2000 (the latch's top bits)");
        check_value((vdp.vram()[0xA000] << 8) | vdp.vram()[0xA001], 0x0000,
                    "...not to $A000 (the counted-up address's top bits)");
        // A full command sets the latch: $A000, then a lone first word lands
        // in the same quarter.
        vdp.write_control(0x6000);
        vdp.write_control(0x0002);
        vdp.write_control(0x4010);  // lone first word, address bits 13-0 = $0010
        vdp.write_data(0xCAFE);
        check_value((vdp.vram()[0x8010] << 8) | vdp.vram()[0x8011], 0xCAFE,
                    "the second word's top bits stay latched for the next lone first word");
    }

    // A NAME TABLE SPANS 8KB AT MOST. Trouble Shooter's intro sets plane size
    // 128x64 - more than 4096 cells - and scrolls plane A down 256 lines to
    // reach its portrait. On hardware row 32 of a 128-wide plane wraps back to
    // row 0; read as a real 64-row plane it ran on into plane B's table and the
    // centre portrait was missing.
    {
        using mercury::genesis::Vdp;
        Vdp vdp;
        vdp.reset();
        vdp.write_control(0x8144);  // display on, mode 5
        vdp.write_control(0x8C81);  // H40
        vdp.write_control(0x8230);  // plane A at $C000
        vdp.write_control(0x8407);  // plane B at $E000
        vdp.write_control(0x9013);  // 128 x 64 cells: over the 8KB a table can span
        vdp.write_control(0x8F02);  // auto-increment 2
        vdp.write_control(0xC002);  // CRAM entry 1 ...
        vdp.write_control(0x0000);
        vdp.write_data(0x000E);     // ... bright red
        vdp.write_control(0x4020);  // tile 1, every pixel colour 1
        vdp.write_control(0x0000);
        for (int i = 0; i < 16; ++i) vdp.write_data(0x1111);
        vdp.write_control(0x4000);  // plane A, row 0, column 0 -> tile 1
        vdp.write_control(0x0003);
        vdp.write_data(0x0001);
        vdp.write_control(0x4000);  // VSRAM plane A = 256: row 32 at the top
        vdp.write_control(0x0010);
        vdp.write_data(0x0100);
        vdp.advance_cycles(Vdp::kM68kCyclesPerLine + 4);  // line 0 drawn
        const auto& rgb = vdp.frame_pixels();
        check_value(rgb.size() >= 3 ? rgb[0] : 0, 0xFF,
                    "row 32 of a 128x64 plane wraps to row 0 (red pixel, not plane B)");
    }

    // THE DMA SOURCE REGISTERS COUNT ALONG WITH THE TRANSFER. Charles
    // MacDonald's 1536 colour demo (issue #22) sets R21-R23 once a frame, then
    // on every line reloads only the length and DMAs four colours into CRAM.
    // Each DMA must carry on from where the last one stopped; with the
    // registers left unchanged, every line got the same four colours.
    {
        using mercury::genesis::Vdp;
        Vdp vdp;
        vdp.reset();
        static const std::uint16_t colours[8] = {0x002, 0x004, 0x006, 0x008, 0x00A, 0x00C, 0x00E, 0x020};
        vdp.set_memory_reader([](std::uint32_t address) -> std::uint16_t {
            const std::uint32_t n = (address - 0x00051E) / 2;
            return n < 8 ? colours[n] : 0x0EEE;
        });
        vdp.write_control(0x8114);  // mode 5, DMA enabled, display off
        vdp.write_control(0x8F02);  // auto-increment 2
        vdp.write_control(0x958F);  // source $00051E (word address $00028F)
        vdp.write_control(0x9602);
        vdp.write_control(0x9700);
        vdp.write_control(0x9304);  // four words
        vdp.write_control(0x9400);
        vdp.write_control(0xC008);  // CRAM colour 4, DMA
        vdp.write_control(0x0080);
        check_value(vdp.cram()[4], 0x002, "first DMA: colour 4 from $00051E");
        check_value(vdp.cram()[7], 0x008, "first DMA: colour 7 from $000524");
        check_value(vdp.registers()[0x15], 0x93, "R21 points past the block ($000526)");
        check_value(vdp.registers()[0x16], 0x02, "R22 points past the block");
        check_value(vdp.registers()[0x17], 0x00, "R23 is left alone");
        vdp.write_control(0x9304);  // the next line: only the length is reloaded
        vdp.write_control(0x9400);
        vdp.write_control(0xC010);  // CRAM colour 8, DMA
        vdp.write_control(0x0080);
        check_value(vdp.cram()[8], 0x00A, "second DMA carries on: colour 8 from $000526");
        check_value(vdp.cram()[11], 0x020, "second DMA carries on: colour 11 from $00052C");
    }

    // A VRAM COPY LEAVES ITS SOURCE PAST THE COPIED BYTES TOO.
    {
        using mercury::genesis::Vdp;
        Vdp vdp;
        vdp.reset();
        vdp.write_control(0x8114);  // mode 5, DMA enabled
        vdp.write_control(0x8F02);
        vdp.write_control(0x5000);  // VRAM write at $1000: AA BB CC DD
        vdp.write_control(0x0000);
        vdp.write_data(0xAABB);
        vdp.write_data(0xCCDD);
        vdp.write_control(0x8F01);  // auto-increment 1 for the copy
        vdp.write_control(0x9500);  // copy source $1000
        vdp.write_control(0x9610);
        vdp.write_control(0x97C0);  // VRAM copy mode
        vdp.write_control(0x9302);  // two bytes
        vdp.write_control(0x9400);
        vdp.write_control(0x2000);  // destination $2000, copy
        vdp.write_control(0x00C0);
        check_value(vdp.vram()[0x2000], 0xAA, "first copy: byte $2000");
        check_value(vdp.vram()[0x2001], 0xBB, "first copy: byte $2001");
        check_value(vdp.registers()[0x15], 0x02, "copy source R21 points past the block ($1002)");
        check_value(vdp.registers()[0x16], 0x10, "copy source R22 points past the block");
        vdp.write_control(0x9302);  // only the length is reloaded
        vdp.write_control(0x9400);
        vdp.write_control(0x2002);  // destination $2002, copy
        vdp.write_control(0x00C0);
        check_value(vdp.vram()[0x2002], 0xCC, "second copy carries on: byte $2002");
        check_value(vdp.vram()[0x2003], 0xDD, "second copy carries on: byte $2003");
    }

    // SHADOW/HIGHLIGHT: A HIGH-PRIORITY TILE KEEPS FULL BRIGHTNESS EVEN WHERE
    // IT IS TRANSPARENT (issue #24). Plane A is all high-priority tile 0
    // (empty); low-priority plane B shows through it in red. The red must come
    // out at full strength, not halved.
    {
        using mercury::genesis::Vdp;
        const auto red_at_line0 = [](bool plane_a_high) {
            Vdp vdp;
            vdp.reset();
            vdp.write_control(0x8144);  // display on, mode 5
            vdp.write_control(0x8C89);  // H40 + shadow/highlight
            vdp.write_control(0x8230);  // plane A at $C000
            vdp.write_control(0x8407);  // plane B at $E000
            vdp.write_control(0x9001);  // 64x32
            vdp.write_control(0x8F02);
            vdp.write_control(0xC002);  // CRAM entry 1 = bright red
            vdp.write_control(0x0000);
            vdp.write_data(0x000E);
            vdp.write_control(0x4020);  // tile 1: every pixel colour 1
            vdp.write_control(0x0000);
            for (int i = 0; i < 16; ++i) vdp.write_data(0x1111);
            vdp.write_control(0x4000);  // plane A row 0: tile 0, priority as asked
            vdp.write_control(0x0003);
            for (int i = 0; i < 64; ++i) vdp.write_data(plane_a_high ? 0x8000 : 0x0000);
            vdp.write_control(0x6000);  // plane B row 0: tile 1, low priority
            vdp.write_control(0x0003);
            for (int i = 0; i < 64; ++i) vdp.write_data(0x0001);
            vdp.advance_cycles(Vdp::kM68kCyclesPerLine + 4);
            const auto& rgb = vdp.frame_pixels();
            return rgb.size() >= 3 ? static_cast<unsigned>(rgb[0]) : 0u;
        };
        const unsigned shadowed = red_at_line0(false);
        const unsigned under_high = red_at_line0(true);
        check_value(under_high > shadowed ? 1u : 0u, 1u,
                    "S/H: a transparent high-priority plane A tile keeps plane B unshadowed");
    }

    // RULES FROM notaz's PD testsuite (issue #17).
    {
        using mercury::genesis::Vdp;
        const auto fresh = [](Vdp& vdp) {
            vdp.reset();
            vdp.write_control(0x8114);  // mode 5, DMA enabled
            vdp.write_control(0x8F02);
        };
        const auto vram_byte = [](const Vdp& vdp, unsigned a) { return static_cast<unsigned>(vdp.vram()[a]); };

        // A fill: the first word is an ordinary write (swapped at an odd
        // address), each step puts the high byte at the next address XOR 1.
        {
            Vdp vdp;
            fresh(vdp);
            vdp.write_control(0x8F03);  // increment 3
            vdp.write_control(0x9303);  // length 3
            vdp.write_control(0x9400);
            vdp.write_control(0x9780);  // fill
            vdp.write_control(0x4101);  // VRAM $101, DMA
            vdp.write_control(0x0080);
            vdp.write_data(0x1122);
            check_value(vram_byte(vdp, 0x100), 0x22, "fill from $101: the first word is swapped ($100 = $22)");
            check_value(vram_byte(vdp, 0x101), 0x11, "...($101 = $11)");
            check_value(vram_byte(vdp, 0x105), 0x11, "...then $104^1 = $105 gets the high byte");
            check_value(vram_byte(vdp, 0x104), 0x00, "...and $104 does not");
            check_value(vram_byte(vdp, 0x10B), 0x11, "...$10A^1 = $10B the last");
            // The fill counted the source registers on by its length.
            check_value(vdp.registers()[0x15], 0x03, "a fill advances the source registers by its length");
        }

        // VSRAM decodes 64 entries; a write past the 40th lands nowhere visible.
        {
            Vdp vdp;
            fresh(vdp);
            vdp.write_control(0x4050);  // VSRAM write at $50 (entry 40)
            vdp.write_control(0x0010);
            vdp.write_data(0x0123);
            check_value(vdp.vsram_entry(0), 0x000, "a VSRAM write at entry 40 does not wrap onto entry 0");
        }

        // A register write after a VRAM command: the next data write is lost.
        {
            Vdp vdp;
            fresh(vdp);
            vdp.write_control(0x8F00);  // increment 0
            vdp.write_control(0x4100);  // VRAM write $100
            vdp.write_control(0x0000);
            vdp.write_data(0x0304);
            vdp.write_control(0x8144);  // a register write
            vdp.write_data(0x0708);
            check_value(vram_byte(vdp, 0x101), 0x04, "a register write ends the command: the next write is dropped");
        }

        // 128K VRAM mode: low byte only, at the rebuilt address.
        {
            Vdp vdp;
            fresh(vdp);
            vdp.write_control(0x8194);  // 128K mode, DMA enabled
            vdp.write_control(0x4100);  // VRAM write $100
            vdp.write_control(0x0000);
            vdp.write_data(0x5A11);     // $100 -> byte $101
            vdp.write_data(0x5A22);     // $102 -> byte $100
            check_value(vram_byte(vdp, 0x101), 0x11, "128K mode: word at $100 stores its low byte at $101");
            check_value(vram_byte(vdp, 0x100), 0x22, "128K mode: word at $102 stores its low byte at $100");
        }
    }

    // THE WRITE QUEUE: a loop that stores a word every 10 cycles, for 100 lines.
    // The chip takes a VRAM word in two of a line's moments and a colour in one:
    // 18 moments a line with the screen on in 40-cell mode, 205 with it off.
    // Sol-Deace fills VRAM with the screen on and counts on being held to it.
    {
        using mercury::genesis::Vdp;
        const auto words_a_line = [](bool waits, bool screen_on, bool colours) {
            Vdp vdp;
            vdp.reset();
            vdp.set_write_queue_waits(waits);
            vdp.write_control(screen_on ? 0x8144 : 0x8104);
            vdp.write_control(0x8C81);
            vdp.write_control(0x8F00);  // the same place over and over
            vdp.write_control(colours ? 0xC000 : 0x4000);
            vdp.write_control(0x0000);
            vdp.advance_cycles(10 * Vdp::kM68kCyclesPerLine);
            unsigned words = 0;
            std::uint32_t cycles = 0;
            while (cycles < 100 * Vdp::kM68kCyclesPerLine) {
                vdp.write_data(0x0000);
                ++words;
                const std::uint32_t spent = 10 + vdp.take_pending_dma_cycles();
                vdp.advance_cycles(spent);
                cycles += spent;
            }
            return words / 100;
        };
        check_value(words_a_line(true, true, false), 9, "write queue: VRAM words a line, screen on");
        check_value(words_a_line(true, true, true), 18, "write queue: colours a line, screen on");
        check_value(words_a_line(true, false, false), 48, "write queue: screen off, the loop never waits");
        check_value(words_a_line(false, true, false), 48, "write queue off: the loop never waits");
    }

    std::printf("\n%s\n", failures == 0 ? "all V counter checks passed" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
