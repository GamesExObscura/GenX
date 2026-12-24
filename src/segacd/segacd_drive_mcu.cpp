// The Sega CD's drive: the microcontroller inside the CD mechanism, and the
// mechanism it drives.
//
// WHAT IT DOES. The sub CPU never touches the disc. It sends the drive a
// command - ten 4-bit nibbles written to $FF8042-$FF804B - and 75 times a
// second the drive answers with ten nibbles of status at $FF8038-$FF8041 and
// interrupts it (level 4, when HOCK in $FF8037 lets it). The first status
// nibble says what the mechanism is doing; the second says which REPORT the
// rest carries - where the head is (absolute or within its track), which
// track that is, or a line of the table of contents. The last nibble is a
// checksum: the low four bits of the complement of the sum of the other nine.
//
// While it PLAYS, one block passes under the head every tick: a data block
// goes to the data controller (segacd_lc8951.cpp) with its header, an audio
// block to the speakers through the fader ($FF8034). A READ is a seek and
// then play; a SEEK is a seek and then pause.
//
// THE HEAD. drive_.sector is the block under it, numbered so that block 0 is
// MSF 00:02:00. -150..-1 are the two-second pause before track 1; anything
// lower is the lead-in, where the table of contents is and there is no time
// to report. A disc going in starts the head in the lead-in, three ticks a
// table entry before the program area, and it reads its way out to the first
// track and pauses there.
//
// WHERE THE RULES COME FROM. The command and report formats, the status
// codes, the pre-roll and the table-of-contents behaviour are as BlastEm
// (cdd_mcu.c and notes/cdd_mcu_notes.txt, GPLv3) and ares (md/mcd/cdd.cpp,
// ISC licence) describe them - read for behaviour, not copied. Where the two
// differ, the choice made here and why:
//   - pause: ares holds the head still, BlastEm keeps it circling one
//     revolution behind. Held still here: a game that pauses and asks where
//     it is gets the block it asked for.
//   - SEEK parks on the requested block; READ starts three blocks early so
//     the block asked for is never the first one the decoder sees (both).
//   - nibble 8 of a time report: ares's data flag (4 on a data track).
//   - a track report is the number and zeros after it, as ares has it.
//     BlastEm adds the subcode's control nibble and ADR 1; tried here, Final
//     Fight CD never started its intro - it reads the track as a longword.
//   - PAUSE from a stop pauses where the head is (ares); BlastEm goes back
//     to track 1 first, which kept Robo Aleste's loader waiting a second.
//   - a track jump (TRACK_SKIP) does not move the head and is over at the
//     next tick (ares: the BIOS follows it with the seek it really wants).
//   - STOP parks the pickup at the start of the program area (neither source
//     moves it). A stopped drive's next read is then a short seek from the
//     inside edge: with the pickup left far out, Robo Aleste's loader - stop,
//     pause, read near the start - waited a second longer than on 1.1.7.
//   - a checksum that does not add up: both refuse the command. Here it is
//     carried out anyway - the BIOS always computes it, a refused command
//     would only leave a game waiting for ever, and the gate array clears
//     the last command word (nibbles 8 and 9) as it hands the command over,
//     so the checksum is not there to check (see segacd.cpp, $FF804A).
//   - a gate-array peripheral reset ($FF8001 bit 0) starts the drive over as
//     at power-on (ares; BlastEm leaves it alone). The sub BIOS resets the
//     peripherals each time it starts, and when a game hands back to it - as
//     Dracula Unleashed does with START held at its title - it reads the
//     drive's status once and starts itself again unless that is a drive
//     just switched on. Left alone, the drive still said "paused in the
//     middle of the disc", and the BIOS went round its start for ever: a
//     black screen where the CD player should be.
// And what GenX's own library needs:
//   - a seek takes at least 12 ticks (Radical Rex reads the same file over
//     and over if the drive comes back sooner); further takes longer, by how
//     far the head moves across the disc's radius, since the blocks of the
//     outer edge are spread round more of it.
//   - while seeking the status is "seek" with NOTHING to report (F). The BIOS
//     clears its own state on seeing that (BlastEm's note says the same).
//   - once the seek is over it reports what was asked for again, never F
//     (Lunar: The Silver Star waits for a real report).

#include "mercury/segacd/segacd.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace mercury::segacd {

namespace {

constexpr int kLeadPause = 150;          // blocks between MSF 00:00:00 and block 0
constexpr int kReadPreRoll = 3;          // READ starts this far ahead of its block
constexpr int kPlayPreRoll = 4;          // PLAY from a stop starts this far ahead of track 1
constexpr int kTicksPerTocEntry = 3;     // the lead-in holds each entry several times over
constexpr int kShortestSeek = 12;        // ticks - see the header (Radical Rex)
constexpr double kSeekAcrossDisc = 110;  // further ticks for a seek from edge to edge
constexpr int kScanStep = 10;            // blocks per tick fast-forwarding or rewinding
constexpr int kSwapTrayTicks = 75;       // a disc swap holds the tray open this long
constexpr int kSpinUpTicks = 12;         // stopped, between the tray closing on command and the lead-in

// The report types (status nibble 1, and nibble 3 of a report request).
enum Report : std::uint8_t {
    kAbsolute = 0,     // the head's time from the start of the disc
    kRelative = 1,     // its time from the start of its track
    kTrackNumber = 2,  // which track it is in
    kDiscLength = 3,   // where the lead-out starts
    kTrackRange = 4,   // the first and last track numbers
    kTrackStart = 5,   // where one track starts
    kErrorReport = 6,
    kNothing = 0x0F,   // "not ready": no report to make
};

bool is_toc_report(std::uint8_t report) noexcept {
    return report == kDiscLength || report == kTrackRange || report == kTrackStart;
}

bool drive_logging() {
    static const bool on = [] {
        const char* e = std::getenv("MERCURY_SCD_CDD_LOG");
        return e != nullptr && *e != '0';
    }();
    return on;
}

// How far out the head is for a block, 0 at the inner edge of the program
// area and 1 at the outer edge of a full 79-minute disc. The spiral runs at a
// constant speed along the track, so the radius grows with the square root
// of the time played - the program area runs from 24mm to 58mm.
double radius_at(int sector) noexcept {
    constexpr double kInner = 24.0;
    constexpr double kOuter = 58.0;
    constexpr double kFullDisc = 79.0 * 60.0 * 75.0;
    const double played = std::clamp((sector + kLeadPause) / kFullDisc, 0.0, 1.0);
    return (std::sqrt(kInner * kInner + (kOuter * kOuter - kInner * kInner) * played) - kInner) / (kOuter - kInner);
}

using Nibbles = std::array<std::uint8_t, 10>;

// A count of blocks as minutes, seconds and frames, two BCD digits each, in
// nibbles 2-7.
void put_time(Nibbles& out, int blocks) noexcept {
    blocks = std::max(blocks, 0);
    const int minutes = std::min(blocks / (60 * 75), 99);
    const int seconds = (blocks / 75) % 60;
    const int frames = blocks % 75;
    out[2] = static_cast<std::uint8_t>(minutes / 10);
    out[3] = static_cast<std::uint8_t>(minutes % 10);
    out[4] = static_cast<std::uint8_t>(seconds / 10);
    out[5] = static_cast<std::uint8_t>(seconds % 10);
    out[6] = static_cast<std::uint8_t>(frames / 10);
    out[7] = static_cast<std::uint8_t>(frames % 10);
}

std::uint8_t bcd(int value) noexcept {
    return static_cast<std::uint8_t>(((value / 10) << 4) | (value % 10));
}

}  // namespace

bool SegaCd::swap_disc(const std::filesystem::path& image, std::string& error) {
    // The tray goes out, the disc changes, and it comes back in by itself a
    // second later and reads the new disc's table of contents - which is
    // what a game waiting for "insert disc 2" watches for. Nothing else is
    // touched: the sub CPU, its RAM and the backup RAM carry on.
    if (!disc_.open(image, error)) {
        disc_.close();  // the old disc is gone either way; say so honestly
        drive_power();
        return false;
    }
    drive_.state = kTrayOpen;
    drive_.busy_ticks = kSwapTrayTicks;
    drive_report();
    return true;
}

void SegaCd::drive_power() noexcept {
    drive_.busy_ticks = 0;
    drive_.scan = 0;
    drive_.then = kPause;
    drive_.report = kAbsolute;
    drive_.toc_track = 1;
    if (!disc_.loaded()) {
        drive_.state = kNoDisc;
        drive_.sector = -kLeadPause;
    } else {
        drive_.state = kReadingToc;
        drive_.sector = -kLeadPause - kTicksPerTocEntry * (disc_.track_count() + 2);
    }
    drive_.target = drive_.sector;
    drive_report();
}

void SegaCd::drive_seek(int target, std::uint8_t then) noexcept {
    target = std::clamp(target, -kLeadPause, std::max(-kLeadPause, disc_.lead_out() - 1));
    const double across = std::abs(radius_at(target) - radius_at(drive_.sector));
    drive_.busy_ticks = kShortestSeek + static_cast<int>(std::lround(kSeekAcrossDisc * across));
    drive_.target = target;
    drive_.then = then;
    drive_.state = kSeek;
}

bool SegaCd::drive_deliver() noexcept {
    const int sector = drive_.sector;
    const int track = disc_.track_at(sector);
    if (sector < -kLeadPause || track >= disc_.track_count()) {
        return false;  // nothing is recorded here
    }
    const auto type = disc_.track(track).type;
    if (type != Disc::TrackType::audio) {
        // The header the decoder finds at the front of the block: where it
        // is, in BCD, and the sector mode.
        const int at = sector + kLeadPause;
        const std::uint32_t header = (static_cast<std::uint32_t>(bcd(at / (60 * 75))) << 24) |
                                     (static_cast<std::uint32_t>(bcd((at / 75) % 60)) << 16) |
                                     (static_cast<std::uint32_t>(bcd(at % 75)) << 8) |
                                     (type == Disc::TrackType::mode1 ? 1u : 2u);
        cdc_decode_block(header);
        return false;
    }
    std::array<std::int16_t, 1176> block{};
    (void)disc_.read_audio(sector, block.data());
    // The fader: 12 bits written to $FF8034's top, $400 = as recorded.
    const std::int32_t gain = fader_ & 0x7FF;
    for (const std::int16_t sample : block) {
        cdda_.push_back(static_cast<std::int16_t>(std::clamp((sample * gain) >> 10, -32768, 32767)));
    }
    return true;
}

void SegaCd::drive_tick() noexcept {
    bool sounding = false;
    switch (drive_.state) {
        case kStop:
            // Only a tray just closed on command goes on by itself.
            if (drive_.busy_ticks > 0 && --drive_.busy_ticks == 0) {
                drive_.state = kReadingToc;
            }
            break;
        case kTrayOpen:
            // Only a swap closes the tray on its own (see swap_disc).
            if (drive_.busy_ticks > 0 && --drive_.busy_ticks == 0) {
                drive_power();
            }
            break;
        case kReadingToc:
            // Reading outwards through the lead-in; at its end the table is
            // known and the head goes to track 1 and waits.
            if (++drive_.sector >= -kLeadPause) {
                drive_seek(disc_.track(0).start, kPause);
            }
            break;
        case kSeek:
        case kTracking:
            if (--drive_.busy_ticks <= 0) {
                drive_.busy_ticks = 0;
                drive_.sector = drive_.target;
                drive_.state = drive_.then;
            }
            break;
        case kPlay:
            if (drive_.sector >= disc_.lead_out()) {
                drive_.state = kDiscEnd;
                break;
            }
            sounding = drive_deliver();
            ++drive_.sector;
            break;
        case kScan: {
            // Skipping through the disc at ten times speed, playing a block
            // of the music here and there as it goes.
            const int next = drive_.sector + drive_.scan;
            if (next < disc_.track(0).start) {
                drive_.sector = disc_.track(0).start;  // rewound to the start: play from there
                drive_.state = kPlay;
                break;
            }
            if (next >= disc_.lead_out()) {
                drive_.sector = disc_.lead_out();
                drive_.state = kDiscEnd;
                break;
            }
            drive_.sector = next;
            if (disc_.track(disc_.track_at(next)).type == Disc::TrackType::audio) {
                sounding = drive_deliver();
            }
            break;
        }
        default:
            break;  // stopped, paused, at the end: the head waits
    }
    // $FF8036 bit 8: the audio output is muted unless music is coming off
    // the disc this moment.
    set_hi(0x1B, static_cast<std::uint8_t>((hi(0x1B) & 0xFE) | (sounding ? 0 : 1)));
    drive_report();
}

void SegaCd::drive_report() noexcept {
    // Until the sub CPU has sent its first command the drive says nothing:
    // the registers keep the all-zero status they reset to.
    if (!drive_.spoken_to) {
        return;
    }
    Nibbles out{};
    std::uint8_t report = drive_.report;
    const bool has_disc = disc_.loaded() && drive_.state != kNoDisc && drive_.state != kTrayOpen;
    if (!has_disc) {
        out[0] = drive_.state;
        report = kNothing;
    } else if (is_toc_report(report)) {
        // Asked for the table of contents, the drive says it is reading it.
        out[0] = kReadingToc;
        const int tracks = disc_.track_count();
        if (report == kDiscLength) {
            put_time(out, disc_.lead_out() + kLeadPause);
        } else if (report == kTrackRange) {
            out[2] = 0;
            out[3] = 1;
            out[4] = static_cast<std::uint8_t>(tracks / 10);
            out[5] = static_cast<std::uint8_t>(tracks % 10);
        } else if (drive_.toc_track >= 1 && drive_.toc_track <= tracks) {
            const auto& track = disc_.track(drive_.toc_track - 1);
            put_time(out, track.start + kLeadPause);
            if (track.type != Disc::TrackType::audio) {
                out[6] |= 0x08;
            }
            out[8] = static_cast<std::uint8_t>(drive_.toc_track % 10);
        } else {
            report = kNothing;  // no such track
        }
    } else if (drive_.state == kSeek) {
        out[0] = kSeek;
        report = kNothing;
    } else {
        out[0] = drive_.state;
        if (report <= kTrackNumber && drive_.sector < -kLeadPause) {
            report = kNothing;  // in the lead-in: no time and no track yet
        } else if (report <= kTrackNumber) {
            const int sector = drive_.sector;
            const int index = disc_.track_at(sector);
            const bool past_end = index >= disc_.track_count();
            const bool data = !past_end && disc_.track(index).type != Disc::TrackType::audio;
            if (report == kAbsolute) {
                put_time(out, sector + kLeadPause);
                out[8] = data ? 4 : 0;
            } else if (report == kRelative) {
                // Counting up through a track, and down to its start through
                // the pause before it.
                const int start = past_end ? disc_.lead_out() : disc_.track(index).start;
                put_time(out, std::abs(sector - start));
                out[8] = data ? 4 : 0;
            } else {
                // The track number and nothing after it (see the header:
                // Final Fight CD).
                const int number = past_end ? 0xAA : index + 1;
                out[2] = static_cast<std::uint8_t>(past_end ? 0x0A : number / 10);
                out[3] = static_cast<std::uint8_t>(past_end ? 0x0A : number % 10);
            }
        } else if (report != kErrorReport) {
            report = kNothing;
        }
    }
    out[1] = report;
    if (report == kNothing) {
        std::fill(out.begin() + 2, out.begin() + 9, std::uint8_t{0});
    }
    int sum = 0;
    for (int i = 0; i < 9; ++i) {
        sum += out[static_cast<std::size_t>(i)];
    }
    out[9] = static_cast<std::uint8_t>(~sum & 0x0F);
    for (std::size_t word = 0; word < 5; ++word) {
        regs_[(0x38 >> 1) + word] = static_cast<std::uint16_t>((out[word * 2] << 8) | out[word * 2 + 1]);
    }
}

void SegaCd::drive_command() noexcept {
    Nibbles in{};
    for (std::size_t i = 0; i < in.size(); ++i) {
        const std::uint16_t word = regs_[(0x42 >> 1) + i / 2];
        in[i] = static_cast<std::uint8_t>(((i & 1) != 0 ? word : word >> 8) & 0x0F);
    }
    drive_.spoken_to = true;
    ++cdd_commands_;
    const auto two_digits = [&](std::size_t at) { return in[at] * 10 + in[at + 1]; };
    const bool has_disc = disc_.loaded() && drive_.state != kNoDisc && drive_.state != kTrayOpen;
    const bool from_rest = drive_.state == kStop || drive_.state == kReadingToc || drive_.sector < -kLeadPause;
    const bool moving = drive_.state == kSeek || drive_.state == kTracking;
    // Moving the head ends a table-of-contents report.
    const auto back_to_time = [&] {
        if (is_toc_report(drive_.report)) drive_.report = kAbsolute;
    };
    switch (in[0]) {
        case 0x0:  // nothing: only the status is wanted
            break;
        case 0x1:  // stop - and the pickup goes home, to the start of the program area
            if (has_disc) {
                // A seek in flight is abandoned with everything else; its
                // left-over count would otherwise sit in the state for ever.
                drive_.state = kStop;
                drive_.busy_ticks = 0;
                drive_.scan = 0;
                if (drive_.sector >= -kLeadPause) drive_.sector = -kLeadPause;
                drive_.target = drive_.sector;
            }
            drive_.report = kAbsolute;
            break;
        case 0x2:  // which report to send
            if (in[3] <= kErrorReport) {
                drive_.report = in[3];
                if (in[3] == kTrackStart) {
                    drive_.toc_track = static_cast<std::uint8_t>(two_digits(4));
                }
            }
            break;
        case 0x3:    // read: seek, then play
        case 0x4: {  // seek: seek, then pause
            if (!has_disc) break;
            back_to_time();
            const int block = msf_to_lba(two_digits(2), two_digits(4), two_digits(6));
            if (block >= disc_.lead_out()) {
                if (drive_logging()) std::fprintf(stderr, "[cdd] block %d is past the end of the disc\n", block);
                break;
            }
            if (in[0] == 0x3) {
                drive_seek(block - kReadPreRoll, kPlay);
            } else {
                drive_seek(block, kPause);
            }
            break;
        }
        case 0x6:  // pause
            if (!has_disc) break;
            back_to_time();
            if (drive_.sector < -kLeadPause) {
                drive_seek(disc_.track(0).start, kPause);  // out of the lead-in first
            } else if (moving) {
                drive_.then = kPause;
            } else {
                drive_.state = kPause;
            }
            break;
        case 0x7:  // play from where the head is
            if (!has_disc) break;
            back_to_time();
            if (from_rest) {
                drive_seek(disc_.track(0).start - kPlayPreRoll, kPlay);
            } else if (moving) {
                drive_.then = kPlay;
            } else {
                drive_.state = kPlay;
            }
            break;
        case 0x8:  // fast forward
        case 0x9:  // rewind
            if (!has_disc || from_rest || moving) break;
            back_to_time();
            drive_.scan = in[0] == 0x8 ? kScanStep : -kScanStep;
            drive_.state = kScan;
            break;
        case 0xA:  // jump turns of the spiral (nibble 3 the direction, 4-7 how many)
            if (!has_disc || (drive_.state != kPlay && drive_.state != kPause && drive_.state != kDiscEnd)) break;
            back_to_time();
            drive_.target = drive_.sector;
            drive_.then = kPause;
            drive_.busy_ticks = 1;
            drive_.state = kTracking;
            break;
        case 0xC:  // close the tray
            // The BIOS waits up to ten seconds for the drive to say "stopped"
            // before it goes on to the table of contents (its own table of
            // what each command is answered with: 0 for this one). Told
            // "reading" at once, as at power-on, it gave the disc up and
            // opened the tray again - Fahrenheit's "insert disc 2".
            if (drive_.state == kTrayOpen) {
                drive_power();
                if (drive_.state == kReadingToc) {
                    drive_.state = kStop;
                    drive_.busy_ticks = kSpinUpTicks;
                }
            }
            break;
        case 0xD:  // open the tray
            drive_.state = kTrayOpen;
            drive_.busy_ticks = 0;
            drive_.report = kAbsolute;
            break;
        default:
            break;  // B (cue) and the numbers no command uses
    }
    if (drive_logging() && in[0] != 0) {
        char text[11] = {};
        for (std::size_t i = 0; i < in.size(); ++i) text[i] = "0123456789ABCDEF"[in[i]];
        std::fprintf(stderr, "[cdd] f%d cmd=%s lba=%d status=%X\n", static_cast<int>(now_ / (kSubClockHz / 60)), text,
                     drive_.sector, drive_.state);
    }
    drive_report();
}

}  // namespace mercury::segacd
