#include "mercury/genesis/heartbeat_catalyst.hpp"

#include <algorithm>

namespace mercury::genesis {

namespace {

// The 68000's clock on an NTSC console. A PAL one runs under one per cent
// slower, which is well inside what a serial line tolerates.
constexpr std::uint32_t kCpuClock = 7'670'453;
constexpr std::uint32_t kCyclesPerMinute = kCpuClock * 60u;
// How often the ride is updated: sixty times a second.
constexpr std::uint32_t kRideTick = kCpuClock / 60u;

// S-CTRL. The top five bits read back as written.
constexpr std::uint8_t kTxFull = 0x01;
constexpr std::uint8_t kRxReady = 0x02;
constexpr std::uint8_t kRxError = 0x04;
constexpr std::uint8_t kRxInterrupt = 0x08;
constexpr std::uint8_t kSerialOut = 0x10;
constexpr std::uint8_t kSerialIn = 0x20;

// A message that stops half way is dropped after this long, so a console
// reset in the middle of one does not leave the box taking the next command
// for the rest of the last. A quarter of a second; bytes are 4ms apart.
constexpr std::uint32_t kArgumentTimeout = kCpuClock / 4u;

// How far the pulse buttons can move the pulse from what the pedals make it.
constexpr int kMaxHeartOffset = 200;

// The games take one interrupt per byte and wait for ever if one goes
// missing. A console that has interrupts off for longer than a byte takes
// would lose one; here the next byte waits for the last to be read, up to
// this many bytes' time, and only then runs over it.
constexpr std::uint32_t kHoldBytes = 8;

constexpr std::uint8_t kRestingHeartRate = 68;
constexpr std::uint8_t kMaxPedalSpeed = 200;
constexpr int kMinHeartRate = 40;
constexpr int kMaxHeartRate = 220;

constexpr std::array<std::uint8_t, 8> kFileMagic{'G', 'X', 'H', 'B', 'C', 'A', 'T', '1'};
// Magic, memory, "memory lost", the clock's five bytes, then the time the
// file was written (seconds since 1970, eight bytes, low byte first).
constexpr std::size_t kFileSize =
    kFileMagic.size() + HeartbeatCatalyst::kMemorySize + 1 + 5 + 8;

std::uint8_t days_in_month(std::uint32_t year, std::uint32_t month) noexcept {
    constexpr std::array<std::uint8_t, 12> kDays{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) {
        return 31;
    }
    const std::uint32_t full = 1900 + year;
    const bool leap = (full % 4 == 0 && full % 100 != 0) || full % 400 == 0;
    return month == 2 && leap ? 29 : kDays[month - 1];
}

// How many bytes of arguments each command takes.
std::uint8_t arguments_of(std::uint8_t command) noexcept {
    switch (command) {
        case HeartbeatCatalyst::kPeek: return 2;
        case HeartbeatCatalyst::kReadBlock: return 1;
        case HeartbeatCatalyst::kWriteBlock: return 1 + HeartbeatCatalyst::kBlockSize;
        case HeartbeatCatalyst::kSetClock: return 5;
        case HeartbeatCatalyst::kFillMemory: return 1;
        case HeartbeatCatalyst::kHello: return 19;        // "(C) HEARTBEAT CORP."
        case HeartbeatCatalyst::kFactoryReset: return 9;  // "RESET RAM"
        default: return 0;
    }
}

}  // namespace

HeartbeatCatalyst::HeartbeatCatalyst() noexcept {
    clear_memory();
    dirty_ = false;
    heart_rate_ = kRestingHeartRate;
}

void HeartbeatCatalyst::reset_link() noexcept {
    serial_control_ = 0;
    tx_data_ = 0;
    tx_cycles_ = 0;
    rx_data_ = 0;
    rx_ready_ = 0;
    rx_error_ = 0;
    command_ = 0;
    argument_count_ = 0;
    arguments_wanted_ = 0;
    argument_age_ = 0;
    reply_next_ = 0;
    reply_size_ = 0;
    reply_cycles_ = 0;
    reply_held_ = 0;
}

void HeartbeatCatalyst::clear_memory() noexcept {
    // All ones: a block the games' map calls free.
    memory_.fill(0xFF);
    memory_lost_ = 1;
    set_clock(Clock{});
    dirty_ = true;
}

// Ten bits to a byte: start, eight of data, stop.
std::uint32_t HeartbeatCatalyst::byte_cycles() const noexcept {
    constexpr std::array<std::uint32_t, 4> kBaud{4800, 2400, 1200, 300};
    return kCpuClock * 10u / kBaud[serial_control_ >> 6];
}

void HeartbeatCatalyst::write_tx_data(std::uint8_t value) noexcept {
    // The pin only belongs to the UART once S-CTRL gives it over, and a byte
    // written while one is still going out has nowhere to go: the games look
    // at the "full" bit first for that reason.
    if ((serial_control_ & kSerialOut) == 0 || tx_cycles_ != 0) {
        return;
    }
    tx_data_ = value;
    tx_cycles_ = byte_cycles();
}

std::uint8_t HeartbeatCatalyst::read_rx_data() noexcept {
    rx_ready_ = 0;
    rx_error_ = 0;
    return rx_data_;
}

std::uint8_t HeartbeatCatalyst::read_serial_control() const noexcept {
    return static_cast<std::uint8_t>((serial_control_ & 0xF8) | (tx_cycles_ != 0 ? kTxFull : 0) |
                                     (rx_ready_ != 0 ? kRxReady : 0) |
                                     (rx_error_ != 0 ? kRxError : 0));
}

bool HeartbeatCatalyst::advance(std::uint32_t cycles, const Input& input) noexcept {
    bool interrupt = false;

    // The box runs whether or not anyone is talking to it.
    ride_cycles_ += cycles;
    while (ride_cycles_ >= kRideTick) {
        ride_cycles_ -= kRideTick;
        ride(input);
    }
    clock_cycles_ += cycles;
    while (clock_cycles_ >= kCyclesPerMinute) {
        clock_cycles_ -= kCyclesPerMinute;
        next_minute();
    }

    // The box to the console, before the console's own byte lands: a reply
    // must not start in the same instant as the command that asked for it.
    if (reply_next_ < reply_size_) {
        if (reply_cycles_ > cycles) {
            reply_cycles_ -= cycles;
        } else if (rx_ready_ != 0 && reply_held_ < kHoldBytes * byte_cycles()) {
            reply_cycles_ = 0;
            reply_held_ += cycles;
        } else {
            if (rx_ready_ != 0) {
                rx_error_ = 1;
                ++activity_.overruns;
            }
            rx_data_ = reply_[reply_next_++];
            reply_cycles_ = byte_cycles();
            reply_held_ = 0;
            if ((serial_control_ & kSerialIn) != 0) {
                rx_ready_ = 1;
                ++activity_.bytes_to_console;
                interrupt = (serial_control_ & kRxInterrupt) != 0;
            }
        }
    }

    if (command_ != 0) {
        argument_age_ += cycles;
        if (argument_age_ >= kArgumentTimeout) {
            end_command();
        }
    }

    if (tx_cycles_ != 0) {
        if (tx_cycles_ > cycles) {
            tx_cycles_ -= cycles;
        } else {
            tx_cycles_ = 0;
            buttons_ = input.buttons;
            receive(tx_data_);
        }
    }
    return interrupt;
}

void HeartbeatCatalyst::receive(std::uint8_t value) noexcept {
    ++activity_.bytes_from_console;
    argument_age_ = 0;
    if (command_ == 0) {
        // The games never ask a second question before the first is answered,
        // so one that arrives early is a console starting again from nothing:
        // whatever was still to be said is not for it.
        reply_next_ = 0;
        reply_size_ = 0;
        if (value == 0 || value > kFactoryReset) {
            ++activity_.unknown_commands;
            return;
        }
        ++activity_.commands[value];
        command_ = value;
        argument_count_ = 0;
        arguments_wanted_ = arguments_of(value);
    } else if (argument_count_ < arguments_.size()) {
        arguments_[argument_count_++] = value;
    }
    if (argument_count_ >= arguments_wanted_) {
        execute();
        end_command();
    }
}

// Nothing of a finished message is left behind: a loaded state has these put
// in order (see sanitize), and must come out the same as it went in.
void HeartbeatCatalyst::end_command() noexcept {
    command_ = 0;
    argument_count_ = 0;
    arguments_wanted_ = 0;
    argument_age_ = 0;
}

void HeartbeatCatalyst::reply(const std::uint8_t* bytes, std::size_t count) noexcept {
    const auto size = std::min(count, reply_.size());
    std::copy(bytes, bytes + size, reply_.begin());
    reply_next_ = 0;
    reply_size_ = static_cast<std::uint8_t>(size);
    // Two bits' time to think, then the first byte.
    reply_cycles_ = byte_cycles() + byte_cycles() / 5u;
    reply_held_ = 0;
}

void HeartbeatCatalyst::execute() noexcept {
    switch (command_) {
        case kSensors: {
            // Six bytes that no game looks at. The same readings, then
            // nothing where the box's sweat sensor would be.
            const std::array<std::uint8_t, 6> bytes{heart_rate_, pedal_speed_, buttons_, 0, 0, 0};
            reply(bytes.data(), bytes.size());
            break;
        }
        case kPoll: {
            ++activity_.polls;
            const std::array<std::uint8_t, 3> bytes{heart_rate_, pedal_speed_, buttons_};
            reply(bytes.data(), bytes.size());
            break;
        }
        case kPeek: {
            const std::size_t address = (static_cast<std::size_t>(arguments_[0]) << 8) | arguments_[1];
            reply_byte(memory_[address % kMemorySize]);
            break;
        }
        case kReadBlock:
            reply(memory_.data() + (arguments_[0] % kBlockCount) * kBlockSize, kBlockSize);
            break;
        case kWriteBlock:
            // A block that is not there cannot be stored, and the games try
            // again on zero.
            if (arguments_[0] >= kBlockCount) {
                reply_byte(0);
                break;
            }
            std::copy(arguments_.begin() + 1, arguments_.end(),
                      memory_.begin() + static_cast<std::ptrdiff_t>(arguments_[0] * kBlockSize));
            dirty_ = true;
            reply_byte(1);
            break;
        case kReadClock:
            reply(clock_.data(), clock_.size());
            break;
        case kSetClock:
            set_clock({arguments_[0], arguments_[1], arguments_[2], arguments_[3], arguments_[4]});
            // The last thing a game does when it sets a new box up, so this is
            // where the box stops saying its memory was lost. A choice: the
            // driver does not show what clears it.
            memory_lost_ = 0;
            dirty_ = true;
            reply_byte(1);
            break;
        case kStatus:
            // Bits 3 and up are a fault: the games ask again until they clear.
            reply_byte(memory_lost_ != 0 ? 1 : 0);
            break;
        case kFillMemory:
            memory_.fill(arguments_[0]);
            dirty_ = true;
            reply_byte(1);
            break;
        case kMemoryShape: {
            const std::array<std::uint8_t, 2> bytes{static_cast<std::uint8_t>(kBlockSize),
                                                    static_cast<std::uint8_t>(kBlockCount)};
            reply(bytes.data(), bytes.size());
            break;
        }
        case kHello: {
            constexpr std::array<std::uint8_t, 18> kAnswer{'(', 'C', ')', ' ', 'H', 'E', 'A', 'R', 'T',
                                                           'B', 'E', 'A', 'T', ' ', 'C', 'O', 'R', 'P'};
            reply(kAnswer.data(), kAnswer.size());
            break;
        }
        case kFactoryReset:
            clear_memory();
            reply_byte(1);
            break;
        default:
            // Command 4 is in the driver's table and nothing sends it.
            reply_byte(0);
            break;
    }
}

// THE RIDE. Nobody has the box, the clip or the bicycle, so the pad stands in:
// two buttons set how fast the pedals turn, and the speed stays where it is
// put, because a workout is twenty minutes long. The heart follows the work
// the way a real one does - it climbs while the pedals turn faster than it can
// keep up with, and comes back down after - which is what makes the games'
// "speed up" and "slow down" mean something. Two more buttons shift it, for a
// rider who is fitter or less fit than this one.
void HeartbeatCatalyst::ride(const Input& input) noexcept {
    ++ride_ticks_;
    if (ride_ticks_ % 2 == 0) {
        if (input.faster && !input.slower && pedal_speed_ < kMaxPedalSpeed) {
            ++pedal_speed_;
        } else if (input.slower && !input.faster && pedal_speed_ > 0) {
            --pedal_speed_;
        }
    }
    if (ride_ticks_ % 6 == 0 && input.heart_up != input.heart_down) {
        const int step = input.heart_up ? 1 : -1;
        const int rate = heart_rate_ + step;
        if (rate >= kMinHeartRate && rate <= kMaxHeartRate) {
            heart_rate_ = static_cast<std::uint8_t>(rate);
            heart_offset_ = static_cast<std::int16_t>(
                std::clamp(heart_offset_ + step, -kMaxHeartOffset, kMaxHeartOffset));
        }
    }
    // Two beats a second towards where this much work would settle.
    if (ride_ticks_ % 30 == 0) {
        const int settle = std::clamp(kRestingHeartRate + pedal_speed_ * 9 / 10 + heart_offset_,
                                      kMinHeartRate, kMaxHeartRate);
        if (heart_rate_ < settle) {
            ++heart_rate_;
        } else if (heart_rate_ > settle) {
            --heart_rate_;
        }
    }
}

HeartbeatCatalyst::Clock HeartbeatCatalyst::clock() const noexcept {
    return {clock_[0], clock_[1], clock_[2], clock_[3], clock_[4]};
}

void HeartbeatCatalyst::set_clock(const Clock& clock) noexcept {
    clock_ = {clock.year, clock.month, clock.day, clock.hour, clock.minute};
    clock_cycles_ = 0;
}

void HeartbeatCatalyst::next_minute() noexcept {
    if (++clock_[4] < 60) return;
    clock_[4] = 0;
    if (++clock_[3] < 24) return;
    clock_[3] = 0;
    if (++clock_[2] <= days_in_month(clock_[0], clock_[1])) return;
    clock_[2] = 1;
    if (++clock_[1] <= 12) return;
    clock_[1] = 1;
    ++clock_[0];
}

void HeartbeatCatalyst::advance_clock(std::uint64_t minutes) noexcept {
    // Ten years at most: a file whose date is nonsense must not stop the
    // program while it counts.
    minutes = std::min<std::uint64_t>(minutes, 60ull * 24 * 366 * 10);
    for (; minutes >= 60 * 24; minutes -= 60 * 24) {
        if (++clock_[2] > days_in_month(clock_[0], clock_[1])) {
            clock_[2] = 1;
            if (++clock_[1] > 12) {
                clock_[1] = 1;
                ++clock_[0];
            }
        }
    }
    for (; minutes > 0; --minutes) {
        next_minute();
    }
}

std::vector<std::uint8_t> HeartbeatCatalyst::snapshot(std::uint64_t now) const {
    std::vector<std::uint8_t> bytes;
    bytes.reserve(kFileSize);
    bytes.insert(bytes.end(), kFileMagic.begin(), kFileMagic.end());
    bytes.insert(bytes.end(), memory_.begin(), memory_.end());
    bytes.push_back(memory_lost_);
    bytes.insert(bytes.end(), clock_.begin(), clock_.end());
    for (int i = 0; i < 8; ++i) {
        bytes.push_back(static_cast<std::uint8_t>(now >> (i * 8)));
    }
    return bytes;
}

bool HeartbeatCatalyst::restore(const std::vector<std::uint8_t>& bytes, std::uint64_t now) noexcept {
    if (bytes.size() != kFileSize || !std::equal(kFileMagic.begin(), kFileMagic.end(), bytes.begin())) {
        return false;
    }
    auto at = bytes.begin() + static_cast<std::ptrdiff_t>(kFileMagic.size());
    std::copy(at, at + static_cast<std::ptrdiff_t>(kMemorySize), memory_.begin());
    at += static_cast<std::ptrdiff_t>(kMemorySize);
    memory_lost_ = *at++ != 0 ? 1 : 0;
    std::copy(at, at + 5, clock_.begin());
    at += 5;
    std::uint64_t written = 0;
    for (int i = 0; i < 8; ++i) {
        written |= static_cast<std::uint64_t>(*at++) << (i * 8);
    }
    clock_cycles_ = 0;
    if (now > written) {
        advance_clock((now - written) / 60);
    }
    dirty_ = false;
    return true;
}

// A state file can say anything; every number that is used as an index or
// counted down is brought back to what the box could hold.
void HeartbeatCatalyst::sanitize() noexcept {
    // The slowest byte the UART can send, 300 baud.
    constexpr std::uint32_t kSlowestByte = kCpuClock * 10u / 300u;
    tx_cycles_ = std::min(tx_cycles_, kSlowestByte);
    if (command_ > kFactoryReset) command_ = 0;
    argument_count_ = static_cast<std::uint8_t>(std::min<std::size_t>(argument_count_, arguments_.size()));
    arguments_wanted_ = arguments_of(command_);
    reply_size_ = static_cast<std::uint8_t>(std::min<std::size_t>(reply_size_, reply_.size()));
    reply_next_ = std::min(reply_next_, reply_size_);
    reply_cycles_ = std::min(reply_cycles_, 2 * kSlowestByte);
    // One byte over: a wait can end part of an instruction late.
    reply_held_ = std::min(reply_held_, (kHoldBytes + 1u) * kSlowestByte);
    argument_age_ = std::min(argument_age_, kArgumentTimeout);
    clock_cycles_ = std::min(clock_cycles_, kCyclesPerMinute);
    ride_cycles_ = std::min(ride_cycles_, kRideTick);
    heart_offset_ = std::clamp<std::int16_t>(heart_offset_, -kMaxHeartOffset, kMaxHeartOffset);
}

}  // namespace mercury::genesis
