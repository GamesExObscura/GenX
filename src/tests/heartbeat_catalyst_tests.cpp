// Does the HeartBeat Catalyst answer the way its four games expect?
//
// The games' driver was read out of the cartridges (issue #71): it looks at
// S-CTRL's "full" bit, writes a byte to TxData, and takes the answer one
// level 2 interrupt at a time. These do the same through the controller port,
// so they cover the registers as well as the box behind them.

#include "mercury/core/save_state.hpp"
#include "mercury/genesis/io.hpp"

#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace {

using mercury::genesis::Button;
using mercury::genesis::ControllerPort;
using Box = mercury::genesis::HeartbeatCatalyst;
using Bytes = std::vector<std::uint8_t>;

int g_failures = 0;

void check(bool condition, const std::string& what) {
    if (!condition) {
        ++g_failures;
        std::printf("FAIL: %s\n", what.c_str());
    }
}

void check_equal(unsigned long long actual, unsigned long long expected, const std::string& what) {
    if (actual != expected) {
        ++g_failures;
        std::printf("FAIL: %s (got %llu, expected %llu)\n", what.c_str(), actual, expected);
    }
}

constexpr std::uint8_t kSettings = 0x78;  // what the games write: 2400 baud, both pins, interrupt
constexpr std::uint32_t kByte = 7'670'453u * 10u / 2400u;
constexpr std::uint32_t kStep = 40;  // an instruction or so

ControllerPort plugged_in() {
    ControllerPort port;
    port.set_kind(ControllerPort::Kind::heartbeat_catalyst);
    port.write_serial(ControllerPort::kSerialControl, kSettings);
    return port;
}

void run(ControllerPort& port, std::uint32_t cycles) {
    for (std::uint32_t t = 0; t < cycles; t += kStep) {
        (void)port.advance_catalyst(kStep);
    }
}

// Send a message and collect the answer until the line has been quiet for
// longer than any gap in one.
Bytes ask(ControllerPort& port, const Bytes& message) {
    Bytes answer;
    std::size_t sent = 0;
    for (std::uint32_t quiet = 0; quiet < 4 * kByte; quiet += kStep) {
        if (sent < message.size() && (port.read_serial(ControllerPort::kSerialControl) & 0x01) == 0) {
            port.write_serial(ControllerPort::kTxData, message[sent++]);
            quiet = 0;
        }
        if (port.advance_catalyst(kStep)) {
            check((port.read_serial(ControllerPort::kSerialControl) & 0x02) != 0,
                  "the ready bit is set when the interrupt comes");
            answer.push_back(port.read_serial(ControllerPort::kRxData));
            check((port.read_serial(ControllerPort::kSerialControl) & 0x02) == 0,
                  "reading the byte clears the ready bit");
            quiet = 0;
        }
    }
    check_equal(sent, message.size(), "the whole message went out");
    return answer;
}

Bytes text(std::uint8_t command, const char* words) {
    Bytes bytes{command};
    for (; *words != '\0'; ++words) bytes.push_back(static_cast<std::uint8_t>(*words));
    return bytes;
}

void test_conversation() {
    auto port = plugged_in();
    check_equal(port.read_serial(ControllerPort::kSerialControl), kSettings, "S-CTRL reads back");
    check_equal(ask(port, text(12, "(C) HEARTBEAT CORP.")).size(), 18, "the greeting's answer");
    check(ask(port, {11}) == Bytes{64, 64}, "64 blocks of 64 bytes");
    check(ask(port, {9}) == Bytes{1}, "a new box says its memory was lost");
    check(ask(port, {10, 0}) == Bytes{1}, "memory filled");
    check(ask(port, {5, 3}) == Bytes(64, 0), "and reads back filled");

    Bytes write{6, 3};
    Bytes block;
    for (int i = 0; i < 64; ++i) block.push_back(static_cast<std::uint8_t>(i * 3 + 1));
    write.insert(write.end(), block.begin(), block.end());
    check(ask(port, write) == Bytes{1}, "a block is stored");
    check(ask(port, {5, 3}) == block, "and read back");
    check(ask(port, {5, 2}) == Bytes(64, 0), "without touching the one before");
    check(ask(port, {5, 4}) == Bytes(64, 0), "or the one after");
    check(ask(port, {3, 0, 64 * 3 + 5}) == Bytes{16}, "one byte by address");
    write[1] = 64;
    check(ask(port, write) == Bytes{0}, "a block that is not there is refused");

    check(ask(port, {8, 96, 2, 28, 23, 58}) == Bytes{1}, "the clock is set");
    check(ask(port, {9}) == Bytes{0}, "and the box is set up from then on");
    check(ask(port, {7}) == Bytes{96, 2, 28, 23, 58}, "the clock reads back");
    run(port, 7'670'453u * 125u);
    check(ask(port, {7}) == Bytes{96, 2, 29, 0, 0}, "and runs, through midnight in a leap year");

    // Line speed: a byte out is ten bits, and the "full" bit lasts as long.
    port.write_serial(ControllerPort::kTxData, 9);
    std::uint32_t busy = 0;
    while ((port.read_serial(ControllerPort::kSerialControl) & 0x01) != 0 && busy < 10 * kByte) {
        (void)port.advance_catalyst(kStep);
        busy += kStep;
    }
    check(busy >= kByte && busy < kByte + 2 * kStep, "one byte takes ten bits at 2400 baud");
}

void test_ride() {
    auto port = plugged_in();
    auto poll = ask(port, {2});
    check_equal(poll.size(), 3, "a poll is three bytes");
    check_equal(poll[1], 0, "nobody pedalling");
    check_equal(poll[2], 0, "nothing pressed");
    const auto resting = poll[0];
    check(resting > 40 && resting < 100, "a resting heart");

    const std::pair<Button, std::uint8_t> bits[] = {
        {Button::up, 0x01}, {Button::down, 0x02}, {Button::left, 0x04}, {Button::right, 0x08},
        {Button::b, 0x10},  {Button::c, 0x20},    {Button::a, 0x40},    {Button::start, 0x80}};
    for (const auto& [button, bit] : bits) {
        port.set_button(button, true);
        check_equal(ask(port, {2})[2], bit, "one button, one bit");
        port.set_button(button, false);
    }

    port.set_button(Button::y, true);
    run(port, 7'670'453u * 2u);
    port.set_button(Button::y, false);
    poll = ask(port, {2});
    check(poll[1] >= 55 && poll[1] <= 65, "two seconds of pedalling faster");
    check_equal(poll[2], 0, "which is not a button to the game");
    const auto speed = poll[1];
    run(port, 7'670'453u * 60u);
    poll = ask(port, {2});
    check_equal(poll[1], speed, "the pedals keep turning");
    check(poll[0] > resting + 40, "and the heart works harder");
    port.set_button(Button::x, true);
    run(port, 7'670'453u * 5u);
    port.set_button(Button::x, false);
    check_equal(ask(port, {2})[1], 0, "slower stops at a standstill");
    run(port, 7'670'453u * 60u);
    check_equal(ask(port, {2})[0], resting, "and the heart settles again");
}

// A game that leaves interrupts off for longer than a byte takes gets the byte
// late, not never; a console that stopped listening altogether is not waited
// for.
void test_late_reader() {
    auto port = plugged_in();
    port.write_serial(ControllerPort::kTxData, 2);
    Bytes answer;
    for (std::uint32_t t = 0; t < 30 * kByte && answer.size() < 3; t += kStep) {
        if (port.advance_catalyst(kStep)) {
            run(port, 3 * kByte);
            answer.push_back(port.read_serial(ControllerPort::kRxData));
        }
    }
    check_equal(answer.size(), 3, "a slow reader gets every byte");
    check_equal(port.catalyst().activity().overruns, 0, "with none run over");

    port.write_serial(ControllerPort::kTxData, 2);
    run(port, 60 * kByte);
    check((port.read_serial(ControllerPort::kSerialControl) & 0x04) != 0, "an unread byte is an error");
    (void)port.read_serial(ControllerPort::kRxData);
    check(ask(port, {9}) == Bytes{1}, "and the next question is answered");

    // RESET in the middle of a message.
    port.write_serial(ControllerPort::kTxData, 12);
    run(port, 2 * kByte);
    port.reset();
    port.write_serial(ControllerPort::kSerialControl, kSettings);
    check(ask(port, {11}) == Bytes{64, 64}, "a reset console starts a new message");
}

void test_kept_after_power_off() {
    auto port = plugged_in();
    (void)ask(port, {8, 100, 12, 31, 23, 0});
    Bytes write{6, 63};
    write.resize(66, 0x5A);
    (void)ask(port, write);
    check(port.catalyst().dirty(), "something to write to the file");
    const auto file = port.catalyst().snapshot(1'000'000);

    auto next = plugged_in();
    check(next.catalyst().restore(file, 1'000'000 + 2 * 3600), "the file is read");
    check(!next.catalyst().dirty(), "and does not need writing again");
    check(ask(next, {5, 63}) == Bytes(64, 0x5A), "the block is still there");
    check(ask(next, {9}) == Bytes{0}, "the box is still set up");
    check(ask(next, {7}) == Bytes{101, 1, 1, 1, 0}, "two hours later, in the next year");
    check(next.catalyst().restore(file, 500), "a computer whose clock went back");
    check(ask(next, {7}) == Bytes{100, 12, 31, 23, 0}, "leaves the box's alone");

    auto wrong = file;
    wrong[0] = 'X';
    check(!next.catalyst().restore(wrong, 0), "another file is refused");
    wrong = file;
    wrong.pop_back();
    check(!next.catalyst().restore(wrong, 0), "and so is a short one");
}

// A state taken half way through an answer has to finish it.
void test_state() {
    auto port = plugged_in();
    port.set_button(Button::y, true);
    run(port, 7'670'453u);
    port.set_button(Button::y, false);
    port.write_serial(ControllerPort::kTxData, 2);
    while (!port.advance_catalyst(kStep)) {
    }
    const auto first = port.read_serial(ControllerPort::kRxData);
    check(first > 0, "a heart rate");
    std::vector<std::uint8_t> blob;
    mercury::core::StateWriter writer(blob);
    port.catalyst().visit_state(writer);

    const auto rest = [](ControllerPort& from) {
        Bytes bytes;
        for (std::uint32_t t = 0; t < 6 * kByte; t += kStep) {
            if (from.advance_catalyst(kStep)) bytes.push_back(from.read_serial(ControllerPort::kRxData));
        }
        return bytes;
    };
    auto other = plugged_in();
    mercury::core::StateReader reader(blob.data(), blob.size());
    other.catalyst().visit_state(reader);
    check(reader.ok(), "the state reads back");
    const auto expected = rest(port);
    check_equal(expected.size(), 2, "two bytes were still to come");
    check(rest(other) == expected, "and they come after a load too");

    // Rubbish must not be able to walk off the end of anything.
    for (unsigned seed = 1; seed <= 200; ++seed) {
        auto noise = blob;
        std::uint32_t x = seed * 2654435761u;
        for (auto& byte : noise) {
            x ^= x << 13; x ^= x >> 17; x ^= x << 5;
            byte = static_cast<std::uint8_t>(x);
        }
        auto victim = plugged_in();
        mercury::core::StateReader bad(noise.data(), noise.size());
        victim.catalyst().visit_state(bad);
        run(victim, 4 * kByte);
        victim.reset();
        victim.write_serial(ControllerPort::kSerialControl, kSettings);
        check(ask(victim, {11}) == Bytes{64, 64}, "a box that was fed noise still answers");
    }
}

// Every other device leaves the serial registers as dead as they always were.
// Loading a state must change nothing in a box that was working: netplay
// gives the joiner the host's state and then compares whole machines, so one
// left-over byte put right on loading reads as two games drifting apart.
void test_state_is_exact() {
    ControllerPort port = plugged_in();
    int checked = 0;
    const auto blob_of = [](ControllerPort& from) {
        Bytes blob;
        mercury::core::StateWriter writer(blob);
        from.catalyst().visit_state(writer);
        return blob;
    };
    const auto exact = [&](const std::string& when) {
        const Bytes before = blob_of(port);
        ControllerPort other = plugged_in();
        mercury::core::StateReader reader(before.data(), before.size());
        other.catalyst().visit_state(reader);
        check(blob_of(other) == before, "a loaded box is the same box, " + when);
        ++checked;
    };
    exact("before anything is said");
    Bytes write{Box::kWriteBlock, 3};
    write.resize(2 + 64, 0x5A);
    const std::vector<std::pair<std::string, Bytes>> messages = {
        {"status", {Box::kStatus}},          {"poll", {Box::kPoll}},
        {"write", write},                    {"read", {Box::kReadBlock, 3}},
        {"set clock", {Box::kSetClock, 93, 6, 1, 12, 30}}, {"half a message", {Box::kSetClock, 93}},
    };
    for (const auto& [name, message] : messages) {
        std::size_t sent = 0;
        // Through the message, its answer and well past the time-out for one
        // that is never finished, looking every few hundred instructions.
        for (std::uint32_t t = 0; t < 7'670'453u / 2u; t += kStep) {
            if (sent < message.size() && (port.read_serial(ControllerPort::kSerialControl) & 0x01) == 0) {
                port.write_serial(ControllerPort::kTxData, message[sent++]);
            }
            if (port.advance_catalyst(kStep)) {
                (void)port.read_serial(ControllerPort::kRxData);
            }
            if (t % (kStep * 401) == 0) {
                exact("during " + name);
                if (g_failures > 8) return;
            }
        }
        exact("after " + name);
    }
    check(checked > 1000, "the state was looked at often enough");
}

void test_only_the_box() {
    using Kind = ControllerPort::Kind;
    for (const auto kind : {Kind::none, Kind::pad3, Kind::pad6, Kind::menacer, Kind::justifier,
                            Kind::miracle_piano}) {
        ControllerPort port;
        port.set_kind(kind);
        port.write_serial(ControllerPort::kSerialControl, kSettings);
        port.write_serial(ControllerPort::kTxData, 2);
        check_equal(port.read_serial(ControllerPort::kSerialControl), 0, "S-CTRL is dead");
        check_equal(port.read_serial(ControllerPort::kRxData), 0, "RxData is dead");
        check_equal(port.catalyst().activity().bytes_from_console, 0, "and nothing was sent");
    }
}

}  // namespace

int main() {
    test_conversation();
    test_ride();
    test_late_reader();
    test_kept_after_power_off();
    test_state();
    test_state_is_exact();
    test_only_the_box();
    if (g_failures == 0) {
        std::printf("heartbeat_catalyst_tests: all passed\n");
        return 0;
    }
    std::printf("heartbeat_catalyst_tests: %d failure(s)\n", g_failures);
    return 1;
}
