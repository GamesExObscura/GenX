#include "mercury/genesis/io.hpp"

#include <sstream>

namespace mercury::genesis {

namespace {

constexpr std::size_t index_of(Button button) noexcept {
    return static_cast<std::size_t>(button);
}

}  // namespace

void ControllerPort::reset() noexcept {
    pressed_.fill(false);
    for (auto& pad : tap_pressed_) {
        pad.fill(false);
    }
    tap_step_ = 0;
    tap_seen_ = 0x60;
    data_ = 0x00;
    control_ = 0x00;
    th_high_ = true;
    th_edges_ = 0;
    idle_frames_ = 0;
    th_low_until_ = 0;
    piano_.reset();
    catalyst_.reset_link();
}

void ControllerPort::set_button(Button button, bool pressed) noexcept {
    if (button == Button::count) {
        return;
    }
    pressed_[index_of(button)] = pressed;
}

bool ControllerPort::is_pressed(Button button) const noexcept {
    if (button == Button::count) {
        return false;
    }
    return pressed_[index_of(button)];
}

void ControllerPort::set_kind(Kind kind) noexcept {
    // An adapter plugged in now starts from the lines as they are now.
    if (kind == Kind::team_player && kind_ != Kind::team_player) {
        tap_seen_ = tap_lines();
        tap_step_ = (tap_seen_ & 0x40) != 0 ? 0 : 1;
    }
    kind_ = kind;
}

void ControllerPort::set_tap_pad(int pad, Kind kind) noexcept {
    if (pad < 0 || pad >= kTapPads) {
        return;
    }
    // The sockets take pads. Anything else reads as an empty one.
    tap_kinds_[static_cast<std::size_t>(pad)] =
        kind == Kind::pad3 || kind == Kind::pad6 ? kind : Kind::none;
}

ControllerPort::Kind ControllerPort::tap_pad(int pad) const noexcept {
    return pad < 0 || pad >= kTapPads ? Kind::none : tap_kinds_[static_cast<std::size_t>(pad)];
}

void ControllerPort::set_tap_button(int pad, Button button, bool pressed) noexcept {
    if (pad == 0) {
        set_button(button, pressed);
    } else if (pad > 0 && pad < kTapPads && button != Button::count) {
        tap_pressed_[static_cast<std::size_t>(pad - 1)][index_of(button)] = pressed;
    }
}

bool ControllerPort::tap_pressed(int pad, Button button) const noexcept {
    if (pad == 0) {
        return is_pressed(button);
    }
    return pad > 0 && pad < kTapPads && button != Button::count &&
           tap_pressed_[static_cast<std::size_t>(pad - 1)][index_of(button)];
}

// TH and TR as the adapter sees them: what the console drives, and high for
// a pin it has left as an input.
std::uint8_t ControllerPort::tap_lines() const noexcept {
    return static_cast<std::uint8_t>(((data_ & control_) | ~control_) & 0x60);
}

// THE TEAM PLAYER'S CONVERSATION, worked out from the drivers in the games:
// NBA Jam's, and the one of Sega's that Columns III, Mega Bomberman, NBA
// Action '94 and Tiny Toon Adventures: Acme All-Stars share. The adapter
// sends four bits at a time. TH high is the start; TH low begins; and from
// there every change of TR asks for the next four, which are there when TL
// has followed TR. In order:
//   3, then F with TH low    what the adapter is (a pad cannot answer so)
//   0, 0
//   one for each socket      0 a three-button pad, 1 a six-button one, F empty
//   each pad in turn         right left down up, start A C B, and from a
//                            six-button pad mode X Y Z; low is pressed.
//                            An empty socket has none of these.
// NBA Jam compares the first four with $030F0000 as one number and turns the
// adapter down on anything else.
void ControllerPort::update_tap() noexcept {
    const std::uint8_t lines = tap_lines();
    const auto changed = static_cast<std::uint8_t>(lines ^ tap_seen_);
    if (changed == 0) {
        return;
    }
    tap_seen_ = lines;
    if ((lines & 0x40) != 0) {
        tap_step_ = 0;
    } else if ((changed & 0x40) != 0) {
        tap_step_ = 1;
    } else if (tap_step_ < kTapStepLimit) {
        ++tap_step_;
        if (tap_step_ == 2) {
            ++tap_starts_;
        }
        if (tap_step_ == tap_last_step()) {
            ++tap_completions_;
        }
    }
}

// The step that carries the last pad's last buttons.
int ControllerPort::tap_last_step() const noexcept {
    int step = 7;
    for (const Kind kind : tap_kinds_) {
        step += kind == Kind::pad6 ? 3 : kind == Kind::pad3 ? 2 : 0;
    }
    return step;
}

std::uint8_t ControllerPort::tap_nibble(int step) const noexcept {
    if (step < 4) {
        return step == 0 ? 0x03 : step == 1 ? 0x0F : 0x00;
    }
    if (step < 8) {
        const Kind kind = tap_kinds_[static_cast<std::size_t>(step - 4)];
        return kind == Kind::pad3 ? 0x00 : kind == Kind::pad6 ? 0x01 : 0x0F;
    }
    static constexpr Button kBits[3][4] = {
        {Button::up, Button::down, Button::left, Button::right},
        {Button::b, Button::c, Button::a, Button::start},
        {Button::z, Button::y, Button::x, Button::mode},
    };
    int left = step - 8;
    for (int pad = 0; pad < kTapPads; ++pad) {
        const Kind kind = tap_kinds_[static_cast<std::size_t>(pad)];
        const int nibbles = kind == Kind::pad6 ? 3 : kind == Kind::pad3 ? 2 : 0;
        if (left >= nibbles) {
            left -= nibbles;
            continue;
        }
        std::uint8_t value = 0x0F;
        for (int bit = 0; bit < 4; ++bit) {
            if (tap_pressed(pad, kBits[left][bit])) {
                value = static_cast<std::uint8_t>(value & ~(1u << bit));
            }
        }
        return value;
    }
    return 0x0F;  // past the last pad
}

std::uint8_t ControllerPort::tap_value() const noexcept {
    // TL follows TR, whatever TH is doing: before Gauntlet IV starts, it lets
    // TR fall with TH high and waits, for ever if need be, for TL to fall too.
    const bool acknowledge = (tap_seen_ & 0x20) != 0;
    return static_cast<std::uint8_t>(0x60 | (acknowledge ? 0x10 : 0x00) | tap_nibble(tap_step_));
}

void ControllerPort::write_control(std::uint8_t value) noexcept {
    control_ = value;
    // Changing the direction bit changes what the pad sees on TH just as much
    // as changing the level does. A game that writes the data register FIRST
    // and only then makes TH an output was leaving the pin stuck high here,
    // because the level was only ever recomputed on a data write.
    ++control_writes_;
    update_th();
}

void ControllerPort::write_data(std::uint8_t value) noexcept {
    data_ = value;
    // The keyboard is bit-banged, so every single write to the data register
    // is a clock or data edge it has to see. A pad only cares about TH, which
    // is why nothing else here needs the write.
    if (kind_ == Kind::miracle_piano) {
        piano_.write_lines(data_, control_);
    }
    update_th();
}

// TH only means anything when the pin is configured as an output. A game that
// leaves it as an input sees a pad stuck in its TH-high bank.
void ControllerPort::update_th() noexcept {
    if (kind_ == Kind::team_player) {
        update_tap();
    }
    const bool th_is_output = (control_ & 0x40) != 0;
    const bool new_th = th_is_output ? ((data_ & 0x40) != 0) : true;
    // A TH RELEASED WHILE LOW IS STILL LOW FOR A MOMENT. An input floats up,
    // but not at once, and the pad goes on answering with its TH-low half
    // until it has. Trouble Shooter depends on it: it drives TH low, makes it
    // an input, waits two NOPs and reads A and Start. Treating the release as
    // an instant rise handed it the TH-high half instead - B and C where A and
    // Start belong - so C acted as Start and the real A and Start did nothing.
    // Genesis Plus GX models the same window (172 master clocks, measured on
    // a real pad) and only for this case: driving TH clears it.
    if (th_is_output) {
        th_low_until_ = 0;
    } else if (new_th && !th_high_) {
        th_low_until_ = now_ + kThReleaseLatency;
    }
    if (new_th != th_high_) {
        // COUNT ON THE RISING EDGE, AND STOP AT FOUR.
        //
        // This counted the FALLING edge and wrapped modulo four, which put the
        // six-button pad's identifier one read early and then let the sequence
        // repeat for ever. The protocol is: the counter advances when TH goes
        // 0 -> 1, and the reads that matter are the TH-LOW ones - the third of
        // them (counter 2) returns zeros in the low nibble, which is the "I am
        // a six-button pad" answer, and the fourth (counter 3) returns ones.
        // Counting the other edge shifted both one read earlier, so a game
        // comparing successive reads saw a six-button pad answer where
        // hardware gives it plain directions.
        //
        // It also SATURATES at four rather than wrapping: after the sequence
        // the pad goes back to answering normally until the counter is reset,
        // and a wrap walked back into the identifier phases instead.
        // Matches ares's FightingPad, which increments on `!select && bit(6)`
        // and holds at 4, and the published protocol.
        if (new_th && th_edges_ < 4) {
            ++th_edges_;
        }
        th_high_ = new_th;
        idle_frames_ = 0;
    }
}

void ControllerPort::tick_timeout() noexcept {
    ++strobes_per_frame_[th_edges_ < 4 ? th_edges_ : 4];
    // ~1.5ms is under a tenth of a frame, so any frame in which the pad was not
    // strobed is long enough to reset the sequence.
    if (++idle_frames_ >= 1) {
        th_edges_ = 0;
    }
}

std::uint8_t ControllerPort::bank_value(std::uint32_t phase, bool th_high) const noexcept {
    // Buttons are active LOW; a set bit means released.
    const auto bit = [&](Button button, std::uint8_t position) -> std::uint8_t {
        return is_pressed(button) ? 0 : static_cast<std::uint8_t>(1u << position);
    };

    if (th_high) {
        if (kind_ == Kind::pad6 && phase == 3) {
            // Fourth high phase presents the extra buttons in place of the
            // direction pad: ?1CBMXYZ.
            std::uint8_t value = 0x40;
            value |= bit(Button::z, 0);
            value |= bit(Button::y, 1);
            value |= bit(Button::x, 2);
            value |= bit(Button::mode, 3);
            value |= bit(Button::b, 4);
            value |= bit(Button::c, 5);
            return value;
        }
        // ?1CBRLDU
        std::uint8_t value = 0x40;
        value |= bit(Button::up, 0);
        value |= bit(Button::down, 1);
        value |= bit(Button::left, 2);
        value |= bit(Button::right, 3);
        value |= bit(Button::b, 4);
        value |= bit(Button::c, 5);
        return value;
    }

    // TH low. Left and right read as zero here, which is how a game tells a
    // pad from an empty port.
    std::uint8_t value = 0x00;
    value |= bit(Button::a, 4);
    value |= bit(Button::start, 5);
    if (kind_ == Kind::pad6 && phase == 2) {
        // Third low phase drops up/down too - the signature that says "this is
        // a six-button pad, keep strobing".
        return value;
    }
    if (kind_ == Kind::pad6 && phase == 3) {
        // Fourth low phase returns all ones in the low nibble.
        return static_cast<std::uint8_t>(value | 0x0F);
    }
    value |= bit(Button::up, 0);
    value |= bit(Button::down, 1);
    return value;
}

// The Menacer is not a pad and does not use the TH multiplexing: it reports its
// four buttons on the low nibble in one fixed arrangement, with TH always high.
// The order is not the order a pad uses - trigger sits where a pad's B would be
// - which is taken from Genesis Plus GX's menacer_read, the only implementation
// available to copy from. Note the buttons are reported ACTIVE HIGH here, which
// is the opposite of a pad; that is what the reference does.
std::uint8_t ControllerPort::menacer_value() const noexcept {
    std::uint8_t value = 0x40;  // TH reads high
    if (is_pressed(Button::b)) value |= 0x01;
    if (is_pressed(Button::a)) value |= 0x02;  // the trigger
    if (is_pressed(Button::c)) value |= 0x04;
    if (is_pressed(Button::start)) value |= 0x08;
    return value;
}

// The Konami Justifier, which is a different device with a different protocol
// from the Menacer despite doing the same job. It is addressed rather than
// simply read: TH selects whether a gun is talking at all, and TR picks which
// of the two daisy-chained guns answers.
//
// Only bits the game has configured as OUTPUTS count. Genesis Plus GX clears
// the rest before decoding and notes that this is what fixes Lethal Enforcers
// II, so a game leaving TH as an input reads as "gun selected" - the opposite
// of the floating-high a pad would see. Copied deliberately rather than
// reasoned from the pin.
std::uint8_t ControllerPort::justifier_value() const noexcept {
    const auto driven = static_cast<std::uint8_t>(data_ & control_);
    // TH high: nothing selected. The console uses this to detect the device.
    if ((driven & 0x40) != 0) {
        return 0x30;
    }
    // TR picks the gun. Both are emulated: the second one daisy-chains off the
    // first and is how Lethal Enforcers is played two-handed.
    const bool second = (driven & 0x20) != 0;
    const bool trigger = second ? gun2_trigger_ : is_pressed(Button::a);
    const bool start = second ? gun2_start_ : is_pressed(Button::start);
    // ACTIVE LOW, so a released button is a SET bit. An unused second gun has to
    // read 0x73 and not 0x70 - the latter reports its trigger and Start held
    // down for ever, which is a stuck-fire player two.
    std::uint8_t value = 0x70;  // TL, TR and TH read high
    if (!trigger) value |= 0x01;
    if (!start) value |= 0x02;
    return value;
}

std::uint8_t ControllerPort::read_data() const noexcept {
    if (kind_ == Kind::none) {
        // An empty port floats high on every input pin.
        return static_cast<std::uint8_t>((data_ & control_) | (~control_ & 0x7F));
    }
    if (kind_ == Kind::heartbeat_catalyst) {
        // Nothing drives the pad lines: the pads are plugged into the box and
        // come over the serial line with everything else. The driver leaves
        // the port alone, and its pad reader takes an all-ones answer to mean
        // an empty socket.
        ++reads_;
        return static_cast<std::uint8_t>((data_ & control_) | (~control_ & 0x7F));
    }
    if (kind_ == Kind::miracle_piano) {
        ++reads_;
        const auto value = const_cast<MiraclePiano&>(piano_).read_lines(control_);
        return static_cast<std::uint8_t>((data_ & control_) | (value & ~control_));
    }
    if (kind_ == Kind::menacer || kind_ == Kind::justifier) {
        ++reads_;
        const auto value = kind_ == Kind::menacer ? menacer_value() : justifier_value();
        const auto result = static_cast<std::uint8_t>((data_ & control_) | (value & ~control_));
        // Logged like a pad's, so "the game is reading the gun but not acting
        // on it" can be told apart from "the game is not seeing the button".
        ++read_log_[th_high_ ? 0 : 1][result];
        return result;
    }
    if (kind_ == Kind::team_player) {
        ++reads_;
        const auto result = static_cast<std::uint8_t>((data_ & control_) | (tap_value() & ~control_));
        ++read_log_[(tap_seen_ & 0x40) != 0 ? 0 : 1][result];
        return result;
    }
    // The counter saturates at four, so it is the phase directly - no modulo.
    // Phase four answers like phase zero, which is what the mapping below does
    // by falling through.
    const std::uint32_t phase = (kind_ == Kind::pad6) ? th_edges_ : 0;
    // A TH just released from low still reads low - see update_th.
    const bool th_high = th_high_ && !(th_low_until_ != 0 && now_ < th_low_until_);
    const auto value = bank_value(phase, th_high);
    // Pins configured as outputs read back what the CPU last wrote to them.
    const auto result = static_cast<std::uint8_t>((data_ & control_) | (value & ~control_));
    // What the game actually receives, split by which bank it was reading. A
    // pad fault shows up here as a byte the hardware could never produce.
    ++read_log_[th_high ? 0 : 1][result];
    ++reads_;
    return result;
}

std::uint8_t ControllerPort::read_serial(std::uint8_t which) noexcept {
    if (kind_ != Kind::heartbeat_catalyst) {
        return 0;
    }
    switch (which) {
        case kRxData: return catalyst_.read_rx_data();
        case kSerialControl: return catalyst_.read_serial_control();
        default: return 0;
    }
}

void ControllerPort::write_serial(std::uint8_t which, std::uint8_t value) noexcept {
    if (kind_ != Kind::heartbeat_catalyst) {
        return;
    }
    if (which == kTxData) {
        catalyst_.write_tx_data(value);
    } else if (which == kSerialControl) {
        catalyst_.write_serial_control(value);
    }
}

bool ControllerPort::advance_catalyst(std::uint32_t cycles) noexcept {
    using Box = HeartbeatCatalyst;
    Box::Input input;
    const auto held = [&](Button button, std::uint8_t bit) {
        if (is_pressed(button)) {
            input.buttons = static_cast<std::uint8_t>(input.buttons | bit);
        }
    };
    held(Button::up, Box::kUp);
    held(Button::down, Box::kDown);
    held(Button::left, Box::kLeft);
    held(Button::right, Box::kRight);
    held(Button::a, Box::kA);
    held(Button::b, Box::kB);
    held(Button::c, Box::kC);
    held(Button::start, Box::kStart);
    // The four buttons a three-button pad does not have.
    input.slower = is_pressed(Button::x);
    input.faster = is_pressed(Button::y);
    input.heart_up = is_pressed(Button::z);
    input.heart_down = is_pressed(Button::mode);
    return catalyst_.advance(cycles, input);
}

std::string ControllerPort::describe() const {
    std::ostringstream out;
    out << (kind_ == Kind::none        ? "empty"
            : kind_ == Kind::pad6      ? "6-button pad"
            : kind_ == Kind::menacer   ? "Menacer"
            : kind_ == Kind::justifier ? "Justifier"
            : kind_ == Kind::miracle_piano ? "Miracle Piano"
            : kind_ == Kind::heartbeat_catalyst ? "HeartBeat Catalyst"
            : kind_ == Kind::team_player ? "Team Player"
                                       : "3-button pad");
    if (kind_ != Kind::none) {
        out << " [";
        const char* names[] = {"U", "D", "L", "R", "A", "B", "C", "St", "X", "Y", "Z", "M"};
        bool any = false;
        for (std::size_t i = 0; i < pressed_.size(); ++i) {
            if (pressed_[i]) {
                if (any) out << ' ';
                out << names[i];
                any = true;
            }
        }
        if (!any) out << "idle";
        out << "]";
    }
    return out.str();
}

}  // namespace mercury::genesis


