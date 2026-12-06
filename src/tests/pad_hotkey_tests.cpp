// Controller hotkeys (issue #52), driven with made-up pad readings.
//
// What has to hold, and why each one matters:
//   - a single button fires once per press, not once per frame it is held, or
//     a save-state button would save sixty times a second;
//   - a combo fires only when its press goes down with the hold already down -
//     never when the hold arrives second, and never without the hold;
//   - a combo beats a single-button hotkey on the same input, so Back + RB and
//     RB alone can both be bound;
//   - the press belongs to the hotkey until it is let go, so the game never
//     sees half of a press that paused it;
//   - held actions (fast forward) stop when either half of a combo is let go;
//   - capture binds one button on release and a combo on the second press.

#include "../platform/pad_hotkeys.hpp"

#include <algorithm>
#include <cstdio>
#include <initializer_list>
#include <vector>

namespace {

using genx::PadChord;
using genx::PadChordCapture;
using genx::PadCode;
using genx::PadHotkeyTracker;

int failures = 0;

void check(bool ok, const char* what) {
    std::printf("%-4s %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) {
        ++failures;
    }
}

constexpr PadCode kBack = 1;
constexpr PadCode kStart = 2;
constexpr PadCode kA = 3;
constexpr PadCode kRb = 4;
constexpr PadCode kLb = 5;

// A pad that remembers its last reading, the way the front end does.
struct FakePad {
    std::vector<PadCode> now;
    std::vector<PadCode> before;
    PadHotkeyTracker tracker;

    genx::PadHotkeyEvents read(const std::vector<PadChord>& chords, std::initializer_list<PadCode> down) {
        before = now;
        now.assign(down.begin(), down.end());
        auto is = [this](PadCode c) { return std::find(now.begin(), now.end(), c) != now.end(); };
        auto was = [this](PadCode c) { return std::find(before.begin(), before.end(), c) != before.end(); };
        return tracker.update(chords, is, was);
    }
};

bool fired_only(const genx::PadHotkeyEvents& e, std::initializer_list<int> actions) {
    return e.fired == std::vector<int>(actions);
}

}  // namespace

int main() {
    // 0: Start alone (play / pause). 1: Back + RB (fast forward). 2: RB alone.
    const std::vector<PadChord> chords = {{0, kStart}, {kBack, kRb}, {0, kRb}};

    {
        FakePad pad;
        check(fired_only(pad.read(chords, {kStart}), {0}), "a single button fires on its press");
        check(pad.tracker.owns(kStart), "...and the game does not see it");
        check(fired_only(pad.read(chords, {kStart}), {}), "...once, not every frame it is held");
        const auto up = pad.read(chords, {});
        check(up.released == std::vector<int>{0} && !pad.tracker.owns(kStart),
              "letting go releases it and gives the button back");
        check(fired_only(pad.read(chords, {kStart}), {0}), "the next press fires again");
    }
    {
        FakePad pad;
        check(fired_only(pad.read(chords, {kBack}), {}), "the hold button alone fires nothing");
        check(!pad.tracker.owns(kBack), "...and still reaches the game");
        check(fired_only(pad.read(chords, {kBack, kRb}), {1}), "hold, then press: the combo fires");
        check(pad.tracker.owns(kRb), "...the combo has the press");
        check(fired_only(pad.read(chords, {kBack, kRb}), {}), "...once");
        const auto hold_up = pad.read(chords, {kRb});
        check(hold_up.released == std::vector<int>{1}, "letting go of the hold stops a held action");
        check(pad.tracker.owns(kRb), "...but the press stays the hotkey's until it is let go");
        check(fired_only(hold_up, {}), "...and RB alone does not fire from a press already down");
        pad.read(chords, {});
        check(!pad.tracker.owns(kRb), "letting go of the press gives it back");
    }
    {
        FakePad pad;
        pad.read(chords, {kRb});  // RB alone fires action 2
        check(fired_only(pad.read(chords, {kRb, kBack}), {}), "press first, then hold: no combo");
    }
    {
        FakePad pad;
        pad.read(chords, {kBack});
        const auto e = pad.read(chords, {kBack, kRb});
        check(fired_only(e, {1}), "a combo beats the single-button hotkey on its press");
    }
    {
        FakePad pad;
        check(fired_only(pad.read(chords, {kBack, kRb}), {1}),
              "hold and press in the same reading still makes the combo");
    }
    {
        // Unbinding while a hotkey is down lets go of it.
        FakePad pad;
        pad.read(chords, {kStart});
        std::vector<PadChord> cleared = chords;
        cleared[0] = PadChord{};
        const auto e = pad.read(cleared, {kStart});
        check(e.released == std::vector<int>{0} && !pad.tracker.owns(kStart),
              "a hotkey cleared while held is released");
    }
    {
        // Nothing bound: nothing fires and nothing is taken from the game.
        FakePad pad;
        const std::vector<PadChord> none(3);
        const auto e = pad.read(none, {kStart, kBack, kRb, kA});
        check(e.fired.empty() && pad.tracker.owned().empty(), "no bindings: the pad is all the game's");
    }

    // Capture.
    {
        PadChordCapture capture;
        PadChord out;
        check(!capture.feed(0, false, out), "capture waits for a press");
        check(!capture.feed(kLb, true, out), "the first press does not bind yet");
        check(!capture.feed(0, true, out), "...nor while it is held");
        check(capture.feed(0, false, out) && out == PadChord{0, kLb}, "let go alone: one button");
    }
    {
        PadChordCapture capture;
        PadChord out;
        capture.feed(kBack, true, out);
        check(capture.feed(kRb, true, out) && out == PadChord{kBack, kRb},
              "a second press while the first is held: a combo, first held");
    }
    {
        PadChordCapture capture;
        PadChord out;
        capture.feed(kA, true, out);
        check(!capture.feed(kA, true, out), "the first input again is not a second button");
    }
    {
        PadChordCapture capture;
        PadChord out;
        capture.feed(kA, true, out);
        check(capture.feed(kRb, false, out) && out == PadChord{0, kA},
              "first let go as the second arrives: one button, not a combo");
    }

    std::printf("%s (%d failure%s)\n", failures == 0 ? "PASS" : "FAIL", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
