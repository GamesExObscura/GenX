// Controller hotkeys (issue #52): the part that decides, reading by reading,
// which hotkeys a pad is asking for. Kept apart from the window code, with no
// Windows in it, so it can be driven by a test with made-up pad readings -
// nothing on a build machine can press a real controller's buttons.
//
// A pad input is the front end's own code for it (an XInput bit or a
// DirectInput button / hat / axis number), 0 meaning none. This file never
// looks inside one; it only asks whether a code is down now and whether it was
// down in the reading before.

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace genx {

using PadCode = std::uint32_t;

// One controller binding. `press` fires it. `hold`, when set, has to be down
// already when `press` goes down: a combo, the controller's version of
// Ctrl + key, so a hotkey need not take a button away from the game.
struct PadChord {
    PadCode hold = 0;
    PadCode press = 0;
    [[nodiscard]] bool bound() const { return press != 0; }
    bool operator==(const PadChord&) const = default;
};

// What one reading did.
struct PadHotkeyEvents {
    std::vector<int> fired;     // chords that just went down, by index
    std::vector<int> released;  // chords that were down and no longer are
};

class PadHotkeyTracker {
public:
    // One reading. `chords` is indexed by action; `is_down` and `was_down` say
    // whether a code is down in this reading and in the one before.
    //
    // A chord fires on its `press` going down - never on the hold button
    // arriving second, so pressing B and then Back does not fire Back + B. A
    // combo that fires takes its press from any single-button hotkey on the
    // same input, so Back + RB and RB alone can both be bound.
    template <class IsDown, class WasDown>
    PadHotkeyEvents update(const std::vector<PadChord>& chords, IsDown is_down, WasDown was_down) {
        if (latched_.size() != chords.size()) {
            latched_.assign(chords.size(), false);
            engaged_.assign(chords.size(), false);
        }
        PadHotkeyEvents events;
        for (std::size_t i = 0; i < chords.size(); ++i) {
            if (!latched_[i]) {
                continue;
            }
            const PadChord& chord = chords[i];
            const bool press_down = chord.bound() && is_down(chord.press);
            const bool hold_down = chord.hold == 0 || is_down(chord.hold);
            // Held actions (fast forward and the like) stop when EITHER half
            // of a combo is let go...
            if (engaged_[i] && !(press_down && hold_down)) {
                engaged_[i] = false;
                events.released.push_back(static_cast<int>(i));
            }
            // ...but the press stays the hotkey's until it is released, or
            // letting go of the hold button first would hand the game a press
            // it never saw begin.
            if (!press_down) {
                latched_[i] = false;
            }
        }
        std::vector<PadCode> taken;
        for (const bool combos : {true, false}) {
            for (std::size_t i = 0; i < chords.size(); ++i) {
                const PadChord& chord = chords[i];
                if (!chord.bound() || latched_[i] || (chord.hold != 0) != combos) {
                    continue;
                }
                if (!is_down(chord.press) || was_down(chord.press)) {
                    continue;
                }
                if (chord.hold != 0 && !is_down(chord.hold)) {
                    continue;
                }
                if (!combos && contains(taken, chord.press)) {
                    continue;
                }
                latched_[i] = true;
                engaged_[i] = true;
                taken.push_back(chord.press);
                events.fired.push_back(static_cast<int>(i));
            }
        }
        owned_.clear();
        for (std::size_t i = 0; i < chords.size(); ++i) {
            if (latched_[i]) {
                owned_.push_back(chords[i].press);
            }
        }
        return events;
    }

    // An input a hotkey has at the moment. The game must not see it: a button
    // that pauses the emulator should not also press Start in the game.
    [[nodiscard]] bool owns(PadCode code) const { return code != 0 && contains(owned_, code); }
    [[nodiscard]] const std::vector<PadCode>& owned() const { return owned_; }

    // Forget everything: the bindings or the pad changed under it.
    void reset() {
        latched_.clear();
        engaged_.clear();
        owned_.clear();
    }

private:
    static bool contains(const std::vector<PadCode>& codes, PadCode code) {
        for (const PadCode c : codes) {
            if (c == code) {
                return true;
            }
        }
        return false;
    }

    std::vector<bool> latched_;  // fired, and its press not yet let go
    std::vector<bool> engaged_;  // fired, and still held as a whole chord
    std::vector<PadCode> owned_;
};

// Binding a chord from the pad. The first input pressed starts it; then either
// that input is let go - one button - or a second one goes down while it is
// held - a combo, the first being the one held.
class PadChordCapture {
public:
    // `fresh` is an input that went down since the last call (0 for none) and
    // `first_down` says whether the first input is still down. True, with
    // `out` filled in, when the chord is complete.
    bool feed(PadCode fresh, bool first_down, PadChord& out) {
        if (first_ == 0) {
            first_ = fresh;
            return false;
        }
        // A combo needs the first input still held when the second goes down;
        // let go of first, it was one button, whatever came after.
        if (first_down && fresh != 0 && fresh != first_) {
            out = PadChord{first_, fresh};
            first_ = 0;
            return true;
        }
        if (!first_down) {
            out = PadChord{0, first_};
            first_ = 0;
            return true;
        }
        return false;
    }
    [[nodiscard]] PadCode first() const { return first_; }
    void reset() { first_ = 0; }

private:
    PadCode first_ = 0;
};

}  // namespace genx
