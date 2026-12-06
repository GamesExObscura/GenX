// Switch Pro Controller full-mode reports (platform/switch_pro.hpp). The
// button reports are real ones, captured from a Pro Controller on 2026-12-06
// with each button pressed in turn.
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "../platform/switch_pro.hpp"

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

std::vector<std::uint8_t> bytes(const char* hex) {
    std::vector<std::uint8_t> out;
    const std::string text(hex);
    for (std::size_t i = 0; i + 1 < text.size();) {
        out.push_back(static_cast<std::uint8_t>(std::stoul(text.substr(i, 2), nullptr, 16)));
        i += 3;
    }
    out.resize(49, 0);  // the rest of a real report: motion data, not read
    return out;
}

std::vector<std::uint8_t> sticks(int lx, int ly, int rx, int ry) {
    std::vector<std::uint8_t> out(49, 0);
    out[0] = 0x30;
    out[6] = static_cast<std::uint8_t>(lx & 0xFF);
    out[7] = static_cast<std::uint8_t>(((lx >> 8) & 0x0F) | ((ly & 0x0F) << 4));
    out[8] = static_cast<std::uint8_t>(ly >> 4);
    out[9] = static_cast<std::uint8_t>(rx & 0xFF);
    out[10] = static_cast<std::uint8_t>(((rx >> 8) & 0x0F) | ((ry & 0x0F) << 4));
    out[11] = static_cast<std::uint8_t>(ry >> 4);
    return out;
}

genx::SwitchProState decode(const std::vector<std::uint8_t>& report, genx::SwitchStickCentres& centres) {
    genx::SwitchProState state;
    check(genx::decode_switch_full_report(report.data(), report.size(), centres, state), "report decodes");
    return state;
}

std::uint32_t only(genx::SwitchButton button) { return 1u << button; }

}  // namespace

int main() {
    using namespace genx;
    SwitchStickCentres centres;
    // At rest: nothing pressed, both sticks centred on this first reading.
    const auto rest = decode(bytes("30-4A-40-00-00-00-84-47-75-7A-77-71-09"), centres);
    check(rest.buttons == 0, "rest: no buttons");
    check(!rest.up && !rest.down && !rest.left && !rest.right, "rest: no d-pad");
    check(rest.left_x == 0 && rest.left_y == 0 && rest.right_x == 0 && rest.right_y == 0, "rest: sticks centred");
    check(centres.known && centres.left_x == 0x784 && centres.left_y == 0x754, "rest: left centre taken");
    check(switch_hat(rest) == 0xFFFFFFFFu, "rest: hat centred");

    struct Press {
        const char* report;
        SwitchButton button;
        const char* name;
    };
    const Press presses[] = {
        {"30-7C-40-08-00-00-83-27-75-7A-77-71-09", kSwitchA, "A"},
        {"30-DC-40-04-00-00-83-47-75-7A-87-71-09", kSwitchB, "B"},
        {"30-2D-40-02-00-00-83-47-75-7A-77-71-09", kSwitchX, "X"},
        {"30-75-40-01-00-00-83-47-75-7B-77-71-09", kSwitchY, "Y"},
        {"30-DE-40-00-00-40-83-37-75-7A-F7-70-09", kSwitchL, "L"},
        {"30-1A-40-40-00-00-83-37-75-7C-07-71-09", kSwitchR, "R"},
        {"30-6E-40-00-00-80-84-57-75-7B-27-71-09", kSwitchZL, "ZL"},
        {"30-AD-40-80-00-00-84-47-75-7A-17-71-09", kSwitchZR, "ZR"},
        {"30-70-40-00-01-00-94-27-75-79-27-71-09", kSwitchMinus, "Minus"},
        {"30-1F-40-00-02-00-83-57-75-7C-27-71-09", kSwitchPlus, "Plus"},
    };
    for (const auto& press : presses) {
        const auto state = decode(bytes(press.report), centres);
        check(state.buttons == only(press.button), press.name);
    }
    // The shared byte's other bits, by the documented layout.
    check(decode(bytes("30-00-40-00-08-00-84-47-75-7A-77-71-09"), centres).buttons == only(kSwitchLeftStick),
          "left stick press");
    check(decode(bytes("30-00-40-00-04-00-84-47-75-7A-77-71-09"), centres).buttons == only(kSwitchRightStick),
          "right stick press");
    check(decode(bytes("30-00-40-00-10-00-84-47-75-7A-77-71-09"), centres).buttons == only(kSwitchHome), "Home");
    check(decode(bytes("30-00-40-00-20-00-84-47-75-7A-77-71-09"), centres).buttons == only(kSwitchCapture),
          "Capture");

    // The d-pad, real reports, and its hat.
    const auto up = decode(bytes("30-CA-40-00-00-02-93-07-6F-78-27-71-09"), centres);
    check(up.up && !up.down && !up.left && !up.right && switch_hat(up) == 0, "d-pad up");
    const auto up_right = decode(bytes("30-D9-40-00-00-06-93-D7-6E-7A-37-71-09"), centres);
    check(up_right.up && up_right.right && switch_hat(up_right) == 4500, "d-pad up+right");
    const auto down = decode(bytes("30-18-40-00-00-01-8C-57-6F-79-27-71-09"), centres);
    check(down.down && switch_hat(down) == 18000, "d-pad down");
    const auto left = decode(bytes("30-78-40-00-00-08-8B-27-6F-78-27-71-09"), centres);
    check(left.left && switch_hat(left) == 27000, "d-pad left");
    const auto right = decode(bytes("30-CC-40-00-00-04-8B-47-6F-79-17-71-09"), centres);
    check(right.right && switch_hat(right) == 9000, "d-pad right");

    // Sticks: up is larger in the report, negative here; right is positive.
    SwitchStickCentres fresh;
    decode(sticks(2000, 2000, 2100, 2100), fresh);
    const auto pushed = decode(sticks(2000 + 1400, 2000 + 1400, 2100 - 1400, 2100 - 1400), fresh);
    check(pushed.left_x == 1000 && pushed.left_y == -1000, "left stick right and up");
    check(pushed.right_x == -1000 && pushed.right_y == 1000, "right stick left and down");
    const auto beyond = decode(sticks(4095, 0, 2100, 2100), fresh);
    check(beyond.left_x == 1000 && beyond.left_y == 1000, "stick clamps at the edge");
    const auto half = decode(sticks(2000 + 700, 2000, 2100, 2100), fresh);
    check(half.left_x == 500, "half way is 500");

    // A first reading too far out to be at rest is not taken as the centre.
    SwitchStickCentres held;
    decode(sticks(3900, 2048, 2048, 2048), held);
    check(held.left_x == kSwitchStickMiddle, "held stick: middle used instead");

    // Other reports are not full-mode input.
    SwitchProState untouched;
    untouched.buttons = 7;
    const auto simple = bytes("3F-00-00-08-00-80-00-80-00-80-00-80");
    check(!decode_switch_full_report(simple.data(), simple.size(), fresh, untouched) && untouched.buttons == 7,
          "simple-mode report left alone");
    const auto reply = bytes("21-00-40-00-00-00-84-47-75-7A-77-71-09");
    check(!decode_switch_full_report(reply.data(), reply.size(), fresh, untouched), "reply report left alone");
    check(!decode_switch_full_report(reply.data(), 8, fresh, untouched), "short report left alone");

    if (failures == 0) {
        std::printf("switch_pro_tests: PASS\n");
        return 0;
    }
    std::printf("switch_pro_tests: %d failure(s)\n", failures);
    return 1;
}
