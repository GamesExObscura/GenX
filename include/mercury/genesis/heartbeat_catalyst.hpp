#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace mercury::genesis {

// The HeartBeat Catalyst (the "Personal Trainer" box), on controller port 1.
//
// An exercise machine for the Mega Drive: an ear clip reads the pulse, an
// optical sensor reads how fast the pedals turn, and the pads plug into the
// box rather than the console. Four games were made for it - Outback Joey,
// Outworld 2375 A.D., and versions of NHLPA Hockey and PGA Tour Golf II - and
// none of them starts without it: the first thing each does is ask the box a
// question and wait, for ever, on a black screen (issue #71).
//
// IT IS A SERIAL DEVICE, and the only one known that uses the I/O chip's own
// UART: port 1's TxData, RxData and S-CTRL registers, 2400 baud, with every
// byte received raising the level 2 interrupt. The console sends a command
// number and its arguments and the box sends back a fixed number of bytes.
//
// Everything here was read out of the four games' own driver, which is the
// same code in all of them. About a thousand boxes were made and there is no
// documentation, so what the driver does not show is a choice, and is marked
// as one below.
class HeartbeatCatalyst {
public:
    // The box's memory, kept by a battery: four players' records and their
    // workout history. The games ask for its shape (command 11), and only one
    // fits them. Their reply buffer holds 64 bytes, so a block is at most 64;
    // and loading their block map back copies one byte per BLOCK out of a
    // 64-byte reply, so more than 64 blocks would come back as rubbish.
    static constexpr std::size_t kBlockSize = 64;
    static constexpr std::size_t kBlockCount = 64;
    static constexpr std::size_t kMemorySize = kBlockSize * kBlockCount;

    enum Command : std::uint8_t {
        kSensors = 1,        // 6 bytes back; no game acts on them
        kPoll = 2,           // heart rate, pedal speed, pad buttons
        kPeek = 3,           // address high, low -> that byte of the memory
        kUnused4 = 4,
        kReadBlock = 5,      // block -> 64 bytes
        kWriteBlock = 6,     // block, 64 bytes -> nonzero when stored
        kReadClock = 7,      // -> year - 1900, month, day, hour, minute
        kSetClock = 8,       // the same five -> 1 byte
        kStatus = 9,         // -> bit 0 set: the memory was lost
        kFillMemory = 10,    // value -> nonzero when done
        kMemoryShape = 11,   // -> block size, number of blocks
        kHello = 12,         // "(C) HEARTBEAT CORP." -> 18 bytes
        kFactoryReset = 13,  // "RESET RAM" -> 1 byte
    };

    // The poll's button byte. A set bit is a button held down.
    enum ButtonBit : std::uint8_t {
        kUp = 0x01, kDown = 0x02, kLeft = 0x04, kRight = 0x08,
        kB = 0x10, kC = 0x20, kA = 0x40, kStart = 0x80,
    };

    // What the player is doing, from the pad: the buttons the games know, and
    // four more standing in for the two sensors. In the core rather than in
    // the program around it, so a save state, rewind and netplay all replay
    // the same ride.
    struct Input {
        std::uint8_t buttons = 0;
        bool faster = false;
        bool slower = false;
        bool heart_up = false;
        bool heart_down = false;
    };

    HeartbeatCatalyst() noexcept;

    // The console's RESET or power: the I/O chip's UART goes back to its
    // power-on state and a half-finished exchange is dropped. The box has its
    // own battery, so its memory, its clock and the ride stay.
    void reset_link() noexcept;

    // --- the console's side: port 1's three serial registers ---------------
    void write_tx_data(std::uint8_t value) noexcept;
    [[nodiscard]] std::uint8_t read_rx_data() noexcept;
    [[nodiscard]] std::uint8_t peek_rx_data() const noexcept { return rx_data_; }
    void write_serial_control(std::uint8_t value) noexcept { serial_control_ = value; }
    [[nodiscard]] std::uint8_t read_serial_control() const noexcept;

    // Run for this many 68000 cycles. True when a byte arrived for a console
    // that asked to be interrupted by it.
    [[nodiscard]] bool advance(std::uint32_t cycles, const Input& input) noexcept;

    // --- the ride -----------------------------------------------------------
    [[nodiscard]] std::uint8_t pedal_speed() const noexcept { return pedal_speed_; }
    [[nodiscard]] std::uint8_t heart_rate() const noexcept { return heart_rate_; }

    // --- what outlives the console being switched off ------------------------
    struct Clock {
        std::uint8_t year = 81;  // since 1900, as the games keep it
        std::uint8_t month = 1;
        std::uint8_t day = 1;
        std::uint8_t hour = 0;
        std::uint8_t minute = 0;
    };
    [[nodiscard]] Clock clock() const noexcept;
    void set_clock(const Clock& clock) noexcept;
    // Move the clock on: the time the program spent closed, for instance.
    void advance_clock(std::uint64_t minutes) noexcept;

    // A box fresh from the shop, or one whose battery ran out: nothing in it,
    // and the status that tells a game to set it up.
    void clear_memory() noexcept;
    [[nodiscard]] bool memory_lost() const noexcept { return memory_lost_ != 0; }
    [[nodiscard]] bool dirty() const noexcept { return dirty_; }
    void clear_dirty() noexcept { dirty_ = false; }

    // The memory, the clock and the time it was taken at, as one file.
    // `now` is seconds since 1970 on the player's computer; restoring moves
    // the clock on by however long the file has been lying there. False, and
    // nothing changed, for a file that is not one of these.
    [[nodiscard]] std::vector<std::uint8_t> snapshot(std::uint64_t now) const;
    bool restore(const std::vector<std::uint8_t>& bytes, std::uint64_t now) noexcept;

    // Diagnostics, for a "nothing happens" report: whether the game talks to
    // the box at all, and what it asked last.
    struct Activity {
        std::uint64_t bytes_from_console = 0;
        std::uint64_t bytes_to_console = 0;
        std::uint64_t polls = 0;
        std::uint64_t overruns = 0;
        std::array<std::uint64_t, 16> commands{};
        std::uint64_t unknown_commands = 0;
    };
    [[nodiscard]] const Activity& activity() const noexcept { return activity_; }

    template <typename Archive>
    void visit_state(Archive& ar) {
        ar(serial_control_);
        ar(tx_data_);
        ar(tx_cycles_);
        ar(rx_data_);
        ar(rx_ready_);
        ar(rx_error_);
        ar(command_);
        ar(arguments_);
        ar(argument_count_);
        ar(arguments_wanted_);
        ar(argument_age_);
        ar(reply_);
        ar(reply_next_);
        ar(reply_size_);
        ar(reply_cycles_);
        ar(reply_held_);
        ar(memory_);
        ar(memory_lost_);
        ar(clock_);
        ar(clock_cycles_);
        ar(pedal_speed_);
        ar(heart_rate_);
        ar(heart_offset_);
        ar(ride_cycles_);
        ar(ride_ticks_);
        if constexpr (Archive::loading()) {
            sanitize();
        }
    }

private:
    void sanitize() noexcept;
    void receive(std::uint8_t value) noexcept;
    void execute() noexcept;
    void end_command() noexcept;
    void reply(const std::uint8_t* bytes, std::size_t count) noexcept;
    void reply_byte(std::uint8_t value) noexcept { reply(&value, 1); }
    void ride(const Input& input) noexcept;
    void next_minute() noexcept;
    [[nodiscard]] std::uint32_t byte_cycles() const noexcept;

    // The longest message from the console: a block and its number.
    static constexpr std::size_t kMaxArguments = 1 + kBlockSize;

    // The console's UART.
    std::uint8_t serial_control_ = 0;
    std::uint8_t tx_data_ = 0;
    std::uint32_t tx_cycles_ = 0;  // left of the byte on the wire; 0 = idle
    std::uint8_t rx_data_ = 0;
    std::uint8_t rx_ready_ = 0;
    std::uint8_t rx_error_ = 0;

    // The box's side of the conversation.
    std::uint8_t command_ = 0;  // 0 = waiting for one
    std::array<std::uint8_t, kMaxArguments> arguments_{};
    std::uint8_t argument_count_ = 0;
    std::uint8_t arguments_wanted_ = 0;
    std::uint32_t argument_age_ = 0;
    std::array<std::uint8_t, kBlockSize> reply_{};
    std::uint8_t reply_next_ = 0;
    std::uint8_t reply_size_ = 0;
    std::uint32_t reply_cycles_ = 0;
    std::uint32_t reply_held_ = 0;

    std::array<std::uint8_t, kMemorySize> memory_{};
    std::uint8_t memory_lost_ = 1;
    std::array<std::uint8_t, 5> clock_{};
    std::uint32_t clock_cycles_ = 0;

    std::uint8_t pedal_speed_ = 0;
    std::uint8_t heart_rate_ = 0;
    std::int16_t heart_offset_ = 0;
    std::uint32_t ride_cycles_ = 0;
    std::uint32_t ride_ticks_ = 0;

    // Not in save states: the program's own bookkeeping.
    std::uint8_t buttons_ = 0;
    bool dirty_ = false;
    Activity activity_{};
};

}  // namespace mercury::genesis
