#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

#include "mercury/genesis/heartbeat_catalyst.hpp"
#include "mercury/genesis/miracle_piano.hpp"

namespace mercury::genesis {

enum class Button : std::uint8_t {
    up, down, left, right, a, b, c, start,
    // Six-button pad only.
    x, y, z, mode,
    count
};

// One controller port. The Mega Drive pad is not a latch you read - it is a
// multiplexer driven by the TH line, and the six-button pad counts TH edges to
// decide which of four banks to present. Software drives TH by writing the data
// port, so the port has to remember the last value written and how many times
// it has flipped.
class ControllerPort {
public:
    // The two light guns a Mega Drive game can actually read. The Master
    // System's Light Phaser used to sit here too and has been dropped: no Mega
    // Drive cartridge reads it, so offering it was offering a device that could
    // never do anything. The Konami Justifier took its place - that is what
    // Lethal Enforcers, Lethal Enforcers II and Snatcher use, and those are the
    // gun games that draw no crosshair of their own.
    enum class Kind : std::uint8_t { none, pad3, pad6, menacer, justifier, miracle_piano, heartbeat_catalyst, team_player };

    // A light gun is aimed at the screen, so anything that would hide or grab
    // the mouse pointer has to leave it alone.
    [[nodiscard]] static constexpr bool is_light_gun(Kind kind) noexcept {
        return kind == Kind::menacer || kind == Kind::justifier;
    }

    void reset() noexcept;
    void set_kind(Kind kind) noexcept;
    [[nodiscard]] Kind kind() const noexcept { return kind_; }

    void set_button(Button button, bool pressed) noexcept;
    [[nodiscard]] bool is_pressed(Button button) const noexcept;

    // SEGA'S TEAM PLAYER (issue #70): four pads on one port. Pad 0 is the
    // port's own (set_button above); 1-3 are the other three sockets. Each
    // is a three- or six-button pad or nothing at all, and a game is told
    // which.
    static constexpr int kTapPads = 4;
    void set_tap_pad(int pad, Kind kind) noexcept;
    [[nodiscard]] Kind tap_pad(int pad) const noexcept;
    void set_tap_button(int pad, Button button, bool pressed) noexcept;
    [[nodiscard]] bool tap_pressed(int pad, Button button) const noexcept;
    // Diagnostic: how many times a game started reading the adapter, and how
    // many of those it read to the last button of the last pad.
    [[nodiscard]] std::uint64_t tap_starts() const noexcept { return tap_starts_; }
    [[nodiscard]] std::uint64_t tap_completions() const noexcept { return tap_completions_; }

    // Where a light gun is pointed, in the VDP's own pixel coordinates, and
    // whether it is pointed at the screen at all. Off screen the gun never
    // sees the beam, which is how a game tells that the player has aimed away
    // - several of them use that deliberately as the reload gesture.
    void set_aim(std::uint32_t x, std::uint32_t y, bool on_screen) noexcept {
        aim_x_ = x;
        aim_y_ = y;
        aim_on_screen_ = on_screen;
    }
    [[nodiscard]] std::uint32_t aim_x() const noexcept { return aim_x_; }
    [[nodiscard]] std::uint32_t aim_y() const noexcept { return aim_y_; }
    [[nodiscard]] bool aim_on_screen() const noexcept { return aim_on_screen_; }

    // The Justifier's second gun. It is not a second PORT - it daisy-chains off
    // the first gun's cable and answers on the same port, with the console
    // choosing between the two by driving TR. So one port holds two aims, and
    // only the selected one is looking at the screen at any moment.
    void set_gun2_aim(std::uint32_t x, std::uint32_t y, bool on_screen) noexcept {
        gun2_x_ = x;
        gun2_y_ = y;
        gun2_on_screen_ = on_screen;
    }
    void set_gun2_trigger(bool pressed) noexcept { gun2_trigger_ = pressed; }
    void set_gun2_start(bool pressed) noexcept { gun2_start_ = pressed; }
    [[nodiscard]] std::uint32_t gun2_aim_x() const noexcept { return gun2_x_; }
    [[nodiscard]] std::uint32_t gun2_aim_y() const noexcept { return gun2_y_; }
    [[nodiscard]] bool gun2_on_screen() const noexcept { return gun2_on_screen_; }

    // Whether a second gun is plugged into the first. With only one, the port
    // must not multiplex at all - see selected_gun.
    void set_gun2_present(bool present) noexcept { gun2_present_ = present; }
    [[nodiscard]] bool gun2_present() const noexcept { return gun2_present_; }

    // Which of the two the console is talking to, from the TR line it drives.
    // Always gun one for anything that is not a Justifier.
    //
    // AND always gun one when no second gun is plugged in, which is not a
    // shortcut but the fix for a real regression. The game drives TR constantly
    // to alternate between the two guns - measured on Lethal Enforcers, 8,794
    // reads with it low against 10,500 with it high. The light pulse, though,
    // happens at ONE scanline per frame, and whether TR is low at that instant
    // is chance. Letting selection gate the pulse therefore threw away the
    // position on roughly half of all frames for a player with one gun, and
    // that is what stopped the shots landing.
    [[nodiscard]] int selected_gun() const noexcept {
        if (kind_ != Kind::justifier || !gun2_present_) {
            return 0;
        }
        return ((data_ & control_) & 0x20) != 0 ? 1 : 0;
    }
    [[nodiscard]] std::uint32_t selected_aim_x() const noexcept {
        return selected_gun() == 1 ? gun2_x_ : aim_x_;
    }
    [[nodiscard]] std::uint32_t selected_aim_y() const noexcept {
        return selected_gun() == 1 ? gun2_y_ : aim_y_;
    }
    [[nodiscard]] bool selected_on_screen() const noexcept {
        return selected_gun() == 1 ? gun2_on_screen_ : aim_on_screen_;
    }

    // The H counter value the VDP should latch for this aim point.
    //
    // The counter advances once per two pixels, so the position within the line
    // is x/2 - but that is an INDEX into the line, not the counter value. The
    // counter runs 0x00..0xB6 and then jumps to 0xE5..0xFF, 210 steps in all,
    // and the visible screen does not begin at step zero. h_offset_ is where it
    // does begin, and the index wraps around the line the way the real counter
    // does. Getting this wrong does not tilt the aim, it OFFSETS it: the game's
    // own crosshair sits half a screen to the right of the pointer and wraps
    // round the edge, which is exactly what T2 showed.
    //
    // A Menacer game is not handled that way, because no two of them agree on
    // what the counter means: each has its own rule for turning a step into a
    // pixel (see GunAlignment), and handing it the plain position leaves its
    // sight beside the pointer. So the rule is run backwards here - which step
    // makes THIS game arrive at the pixel the player is pointing at?
    [[nodiscard]] std::uint32_t light_gun_h(bool wide) const noexcept {
        const std::uint32_t steps = wide ? 210u : 171u;
        // The counter's own numbering: contiguous, then the blanking jump.
        const std::uint32_t last = wide ? 0xB6u : 0x93u;
        const std::uint32_t after = wide ? 0xE5u : 0xE9u;
        const std::uint32_t aim = selected_aim_x();
        std::uint32_t index = 0;
        if (kind_ == Kind::menacer && !h_offset_given_) {
            const auto& rule = menacer_alignment_;
            const auto step_for = [&rule](std::uint32_t pixel) {
                return (pixel * 1000u + rule.step / 2u) / rule.step;
            };
            index = step_for(aim + rule.start);
            if (rule.straight) {
                return std::min(index, 0xFFu);
            }
            if (index > last && rule.jump != 0) {
                // The line ends where this game's picture does: no wrapping.
                index = std::min(step_for(aim + rule.start - rule.jump), steps - 1u);
                if (index <= last) {
                    // A pixel the jump skips: whichever side of it is nearer.
                    const std::uint32_t middle =
                        ((2u * last + 1u) * rule.step + rule.jump * 1000u) / 2u;
                    index = (aim + rule.start) * 1000u < middle ? last : last + 1u;
                }
            }
            index %= steps;
        } else {
            const std::uint32_t x = kind_ == Kind::menacer ? (aim * 289u) / 320u : aim;
            index = (x / 2u + (wide ? h_offset_wide_ : h_offset_narrow_)) % steps;
        }
        return index <= last ? index : (after + (index - last - 1u));
    }

    // How one Menacer game reads the gun:
    //     pixel across = counter step * step / 1000 - start
    //     line down    = counter line - lines
    // A real Menacer is lined up by the player, on the game's own calibration
    // screen, for their own television - so the games never had to agree, and
    // they do not. These are measured: the aim was swept across the screen and
    // the position read back out of each game's memory, where its own sight is
    // drawn from.
    struct GunAlignment {
        std::uint32_t start = 146;
        std::uint32_t step = 2250;  // thousandths of a pixel
        std::int32_t lines = 0;
        // Pixels a game adds on the far side of the counter's blanking jump.
        std::uint32_t jump = 0;
        // The game's table takes no notice of that jump: it carries on with the
        // numbers the counter skips and calls the ones after it "not on the
        // screen". Such a game is handed the numbers it knows.
        bool straight = false;
    };
    // Genesis sets the running game's own (kMenacerGames). Until then, and for a
    // game that has not been measured, this is Corpse Killer's rule across the
    // screen and no shift down it.
    void set_menacer_alignment(const GunAlignment& alignment) noexcept {
        menacer_alignment_ = alignment;
    }
    // The raster line on which the selected gun sees the beam. Only a Menacer
    // game's own rule can make it another line than the one aimed at.
    [[nodiscard]] std::uint32_t light_gun_line() const noexcept {
        const auto line = static_cast<std::int32_t>(selected_aim_y()) +
                          (kind_ == Kind::menacer ? menacer_alignment_.lines : 0);
        return line < 0 ? 0u : static_cast<std::uint32_t>(line);
    }

    // Where the visible screen starts along the scanline for a Justifier, in H
    // counter steps.
    //
    // 256-wide, which is what every Justifier game runs in: 0, meaning no
    // offset at all. Getting here took three steps. Scaling a 320-wide value by
    // line length gave 110 and put the shot half a screen away. Firing at
    // Lethal Enforcers and finding which aim hits a target narrowed it to about
    // 168, but that oracle is only good to ten pixels or so, because the impact
    // mark is centred on the ENEMY SPRITE rather than on the bullet - two
    // different targets disagreed by fourteen pixels. The player then reported
    // the shot landing slightly left of the sight, which needs a few steps
    // MORE, and 168 plus three steps wraps to exactly 0.
    //
    // 320-wide: no Justifier game to measure. 136 lined up the CORNER of T2's
    // sight, a Menacer game's; it is kept for want of anything better.
    static constexpr std::uint32_t kDefaultHOffsetWide = 136;
    static constexpr std::uint32_t kDefaultHOffsetNarrow = 0;
    // For the calibration tools: a fixed origin for either gun and either video
    // mode, in place of the game's own rule. kOwnAlignment goes back to that.
    static constexpr std::uint32_t kOwnAlignment = 0xFFFFFFFF;
    void set_light_gun_h_offset(std::uint32_t offset) noexcept {
        if (offset == kOwnAlignment) {
            h_offset_wide_ = kDefaultHOffsetWide;
            h_offset_narrow_ = kDefaultHOffsetNarrow;
            h_offset_given_ = false;
            return;
        }
        h_offset_wide_ = offset % 210u;
        h_offset_narrow_ = offset % 171u;
        h_offset_given_ = true;
    }

    void write_data(std::uint8_t value) noexcept;
    void write_control(std::uint8_t value) noexcept;
    // The 68000's running cycle count at the access about to be made. Set by
    // the console before every read and write - only the TH release window
    // below needs it.
    void set_time(std::uint64_t cycles) noexcept { now_ = cycles; }
    // How long a TH line RELEASED while low (made an input) still reads low
    // to the pad, in 68000 cycles. Genesis Plus GX: 172 master clocks,
    // "verified on MK-1650 model" - 172 / 7 rounded up.
    static constexpr std::uint64_t kThReleaseLatency = 25;

    // The keyboard on this port, if one is plugged in. Held here rather than
    // as a separate device because it IS the controller: the game reaches it
    // through the same data and control registers a pad uses.
    [[nodiscard]] MiraclePiano& piano() noexcept { return piano_; }
    [[nodiscard]] const MiraclePiano& piano() const noexcept { return piano_; }

    // The exercise box, if that is what is plugged in (issue #71). It talks
    // through the port's serial registers, which nothing else GenX emulates
    // uses: with any other device they read zero and ignore writes, as they
    // did before there was one that answered.
    [[nodiscard]] HeartbeatCatalyst& catalyst() noexcept { return catalyst_; }
    [[nodiscard]] const HeartbeatCatalyst& catalyst() const noexcept { return catalyst_; }
    [[nodiscard]] std::uint8_t read_serial(std::uint8_t which) noexcept;
    void write_serial(std::uint8_t which, std::uint8_t value) noexcept;
    enum SerialRegister : std::uint8_t { kTxData = 0, kRxData = 1, kSerialControl = 2 };
    // Run the box for this many 68000 cycles. True when it raised the
    // port's interrupt. Only for Kind::heartbeat_catalyst.
    [[nodiscard]] bool advance_catalyst(std::uint32_t cycles) noexcept;

    [[nodiscard]] std::uint64_t control_writes() const noexcept { return control_writes_; }
    [[nodiscard]] std::uint64_t reads() const noexcept { return reads_; }
    [[nodiscard]] const std::array<std::uint64_t, 256>& read_log(int bank) const noexcept {
        return read_log_[bank];
    }
    [[nodiscard]] std::uint8_t read_data() const noexcept;
    [[nodiscard]] std::uint8_t control() const noexcept { return control_; }
    // Diagnostic: how many frames saw 0, 1, 2, 3 and 4+ TH rising edges - how
    // often a game strobes the pad per frame. A game that strobes more than
    // once is one a six-button pad's counter can catch out.
    [[nodiscard]] const std::array<std::uint64_t, 5>& strobes_per_frame() const noexcept {
        return strobes_per_frame_;
    }

    // Called once per frame: the six-button counter times out after roughly
    // 1.5ms of no TH activity, which is what stops a game that only reads once
    // per frame from walking off the end of the sequence.
    void tick_timeout() noexcept;

    [[nodiscard]] std::string describe() const;

private:
    [[nodiscard]] std::uint8_t bank_value(std::uint32_t phase, bool th_high) const noexcept;
    [[nodiscard]] std::uint8_t menacer_value() const noexcept;
    [[nodiscard]] std::uint8_t justifier_value() const noexcept;
    [[nodiscard]] std::uint8_t tap_lines() const noexcept;
    void update_tap() noexcept;
    [[nodiscard]] int tap_last_step() const noexcept;
    [[nodiscard]] std::uint8_t tap_nibble(int step) const noexcept;
    [[nodiscard]] std::uint8_t tap_value() const noexcept;

  public:
    // The TH line's latched state, not the buttons: which half of the pad the
    // game is part-way through reading matters if a state is saved mid-read.
    // The button bits themselves come from whoever is holding the pad.
    template <typename Archive>
    void visit_state(Archive& ar) {
        ar(control_);
        ar(th_high_);
        ar(th_edges_);
    }
    // The Team Player's place in its conversation. Apart from the above, and
    // only in a state made with one plugged in (Genesis::kMediaTeamPlayer).
    template <typename Archive>
    void visit_tap_state(Archive& ar) {
        ar(tap_step_);
        ar(tap_seen_);
        if constexpr (Archive::loading()) {
            tap_step_ = tap_step_ > kTapStepLimit ? kTapStepLimit : tap_step_;
            tap_seen_ &= 0x60;
        }
    }

  private:
    Kind kind_ = Kind::pad3;
    std::uint32_t aim_x_ = 0;
    std::uint32_t aim_y_ = 0;
    std::uint32_t h_offset_wide_ = kDefaultHOffsetWide;
    std::uint32_t h_offset_narrow_ = kDefaultHOffsetNarrow;
    bool h_offset_given_ = false;
    GunAlignment menacer_alignment_{};
    std::uint32_t gun2_x_ = 0;
    std::uint32_t gun2_y_ = 0;
    bool gun2_present_ = false;
    bool gun2_on_screen_ = false;
    bool gun2_trigger_ = false;
    bool gun2_start_ = false;
    bool aim_on_screen_ = false;
    std::array<bool, static_cast<std::size_t>(Button::count)> pressed_{};
    // The Team Player: what is in each socket, what sockets 1-3 are holding,
    // how many nibbles into its sequence the game is, and TH and TR as the
    // adapter last saw them (bits 6 and 5).
    static constexpr std::uint8_t kTapStepLimit = 31;
    std::array<Kind, kTapPads> tap_kinds_{Kind::pad3, Kind::pad3, Kind::pad3, Kind::pad3};
    std::array<std::array<bool, static_cast<std::size_t>(Button::count)>, kTapPads - 1> tap_pressed_{};
    std::uint8_t tap_step_ = 0;
    std::uint8_t tap_seen_ = 0x60;
    std::uint64_t tap_starts_ = 0;
    std::uint64_t tap_completions_ = 0;
    std::uint8_t data_ = 0x00;
    std::uint8_t control_ = 0x00;
    MiraclePiano piano_{};
    HeartbeatCatalyst catalyst_{};
    void update_th() noexcept;
    std::uint64_t control_writes_ = 0;
    mutable std::uint64_t reads_ = 0;
    mutable std::array<std::array<std::uint64_t, 256>, 2> read_log_{};
    bool th_high_ = true;
    std::uint32_t th_edges_ = 0;
    std::uint32_t idle_frames_ = 0;
    std::array<std::uint64_t, 5> strobes_per_frame_{};
    // See kThReleaseLatency. Not in save states: the window is a few
    // instructions long and states are taken between frames.
    std::uint64_t now_ = 0;
    std::uint64_t th_low_until_ = 0;
};

}  // namespace mercury::genesis


