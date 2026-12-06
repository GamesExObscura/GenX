#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>

namespace genx {

// NINTENDO SWITCH PRO CONTROLLER (USB IDs 057E:2009), read from its own input
// reports.
//
// Over Bluetooth the pad starts in a simple mode (report 0x3F) that Windows'
// HID driver understands, and DirectInput reads it like any other pad. A
// program that switches it to full mode (report 0x30) - anything built on SDL
// does, the moment it sees the pad - leaves Windows with reports it cannot
// parse: DirectInput still lists the pad, but it never changes again until the
// pad reconnects. So GenX reads the full-mode reports itself, alongside
// whatever switched it, and never sends the pad anything.
//
// The layout is Nintendo's, as written up in the community's Switch reverse
// engineering notes (dekuNukem/Nintendo_Switch_Reverse_Engineering):
//   byte 0      0x30
//   byte 1      timer
//   byte 2      battery and connection
//   byte 3      Y X B A SR SL R ZR          (bit 0 first)
//   byte 4      - + Rstick Lstick Home Capture
//   byte 5      Down Up Right Left SR SL L ZL
//   bytes 6-8   left stick, two 12-bit values: X, then Y (up is larger)
//   bytes 9-11  right stick, the same
// Checked against a real pad on 2026-12-06: each button pressed in turn.
//
// Buttons are numbered in the simple-mode report's order, which is also the
// order DirectInput gives them while the pad is in simple mode, so a binding
// names the same button whichever mode the pad is in.
enum SwitchButton : int {
    kSwitchB,
    kSwitchA,
    kSwitchY,
    kSwitchX,
    kSwitchL,
    kSwitchR,
    kSwitchZL,
    kSwitchZR,
    kSwitchMinus,
    kSwitchPlus,
    kSwitchLeftStick,
    kSwitchRightStick,
    kSwitchHome,
    kSwitchCapture,
    kSwitchButtonCount
};

struct SwitchProState {
    std::uint32_t buttons = 0;  // bit n = SwitchButton n
    bool up = false;
    bool down = false;
    bool left = false;
    bool right = false;
    // -1000 to 1000, left and up negative (DirectInput's way round).
    int left_x = 0;
    int left_y = 0;
    int right_x = 0;
    int right_y = 0;
};

// Where each stick rests. The pad's own calibration is in its flash memory and
// reading it means sending the pad commands, which would step on the program
// that put it in full mode. A stick at rest reads within a couple of hundred
// of the middle of its 0-4095 range, so the first reading is taken as the
// centre unless it is too far out to be a stick at rest.
struct SwitchStickCentres {
    bool known = false;
    int left_x = 2048;
    int left_y = 2048;
    int right_x = 2048;
    int right_y = 2048;
};

constexpr int kSwitchStickMiddle = 2048;
constexpr int kSwitchStickRestSlack = 600;  // further out than this is not "at rest"
constexpr int kSwitchStickTravel = 1400;    // centre to edge, near enough for every pad

inline int switch_stick_value(int raw, int centre, bool flip) {
    long scaled = static_cast<long>(raw - centre) * 1000 / kSwitchStickTravel;
    if (flip) {
        scaled = -scaled;
    }
    if (scaled > 1000) {
        scaled = 1000;
    }
    if (scaled < -1000) {
        scaled = -1000;
    }
    return static_cast<int>(scaled);
}

inline int switch_rest_centre(int raw) {
    return std::abs(raw - kSwitchStickMiddle) <= kSwitchStickRestSlack ? raw : kSwitchStickMiddle;
}

// Decodes one full-mode report. False for any other report, which leaves out
// untouched.
inline bool decode_switch_full_report(const std::uint8_t* data, std::size_t size, SwitchStickCentres& centres,
                                      SwitchProState& out) {
    if (data == nullptr || size < 12 || data[0] != 0x30) {
        return false;
    }
    const std::uint8_t right_side = data[3];
    const std::uint8_t shared = data[4];
    const std::uint8_t left_side = data[5];
    SwitchProState state;
    const auto set = [&state](bool down, SwitchButton button) {
        if (down) {
            state.buttons |= 1u << button;
        }
    };
    set((right_side & 0x04) != 0, kSwitchB);
    set((right_side & 0x08) != 0, kSwitchA);
    set((right_side & 0x01) != 0, kSwitchY);
    set((right_side & 0x02) != 0, kSwitchX);
    set((left_side & 0x40) != 0, kSwitchL);
    set((right_side & 0x40) != 0, kSwitchR);
    set((left_side & 0x80) != 0, kSwitchZL);
    set((right_side & 0x80) != 0, kSwitchZR);
    set((shared & 0x01) != 0, kSwitchMinus);
    set((shared & 0x02) != 0, kSwitchPlus);
    set((shared & 0x08) != 0, kSwitchLeftStick);
    set((shared & 0x04) != 0, kSwitchRightStick);
    set((shared & 0x10) != 0, kSwitchHome);
    set((shared & 0x20) != 0, kSwitchCapture);
    state.down = (left_side & 0x01) != 0;
    state.up = (left_side & 0x02) != 0;
    state.right = (left_side & 0x04) != 0;
    state.left = (left_side & 0x08) != 0;

    const auto stick_x = [](const std::uint8_t* p) { return p[0] | ((p[1] & 0x0F) << 8); };
    const auto stick_y = [](const std::uint8_t* p) { return (p[1] >> 4) | (p[2] << 4); };
    const int lx = stick_x(data + 6);
    const int ly = stick_y(data + 6);
    const int rx = stick_x(data + 9);
    const int ry = stick_y(data + 9);
    if (!centres.known) {
        centres.known = true;
        centres.left_x = switch_rest_centre(lx);
        centres.left_y = switch_rest_centre(ly);
        centres.right_x = switch_rest_centre(rx);
        centres.right_y = switch_rest_centre(ry);
    }
    state.left_x = switch_stick_value(lx, centres.left_x, false);
    state.left_y = switch_stick_value(ly, centres.left_y, true);
    state.right_x = switch_stick_value(rx, centres.right_x, false);
    state.right_y = switch_stick_value(ry, centres.right_y, true);
    out = state;
    return true;
}

// The d-pad as a DirectInput hat: hundredths of a degree clockwise from
// north, or centred.
inline std::uint32_t switch_hat(const SwitchProState& state) {
    const bool up = state.up && !state.down;
    const bool down = state.down && !state.up;
    const bool left = state.left && !state.right;
    const bool right = state.right && !state.left;
    if (up) {
        return right ? 4500u : left ? 31500u : 0u;
    }
    if (down) {
        return right ? 13500u : left ? 22500u : 18000u;
    }
    if (right) {
        return 9000u;
    }
    if (left) {
        return 27000u;
    }
    return 0xFFFFFFFFu;
}

}  // namespace genx
