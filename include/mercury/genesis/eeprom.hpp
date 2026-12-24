#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace mercury::genesis {

// Serial (I2C) EEPROM, as fitted to a number of Mega Drive carts in place of
// parallel battery RAM. Its two pins, data and clock, live on bits of ROM space
// - which bits depends on the board, see kSaveChipCarts in genesis.cpp - and
// the game bit-bangs the protocol by hand.
//
// The chips themselves differ in how they are told an address:
//   k24c02   a device byte, 1010xxxR, then an address byte: 256 bytes.
//   k24c16   the same, with three more address bits in the device byte: 2KB.
//   k24c65   a device byte, then two address bytes: 8KB.
//   kX24c01  no device byte. The first byte is seven address bits and the
//            direction, and data follows at once: 128 bytes.
// Taking one kind for another files every byte under the wrong address.
//
// The one detail that has to be right is that I2C is an OPEN DRAIN bus: neither
// side ever drives the line high, they only pull it low against a pull-up. So
// the level a game reads back is the wired-AND of what it is driving and what
// the device is driving. That single rule covers both behaviours games rely on:
//
//   * A cart with no device, or a device that is not talking, reads back
//     whatever the game itself last wrote - which is exactly the write-a-bit,
//     read-it-back test several titles use to detect that saving is available.
//   * During an acknowledge the game releases the line (writes 1) and the
//     device pulls it low, so the game reads 0. Model the line as "whatever was
//     last written" and the acknowledge never arrives; model it as always-high
//     and the detection test fails instead.
class SerialEeprom {
public:
    enum class Chip : std::uint8_t { k24c02, k24c16, k24c65, kX24c01 };
    static constexpr std::size_t kLargest = 8192;

    // A new cartridge: this chip, erased.
    void insert(Chip chip) noexcept;
    // Power-on or RESET. The chip lets go of the bus and keeps what it holds.
    void reset() noexcept;

    // The two lines as the game drives them now.
    void write_lines(bool sda, bool scl) noexcept;
    // The usual board: bit 0 is SDA, bit 1 is SCL.
    void write_byte(std::uint8_t value) noexcept {
        write_lines((value & 0x01) != 0, (value & 0x02) != 0);
    }
    [[nodiscard]] bool scl() const noexcept { return scl_; }
    [[nodiscard]] bool sda() const noexcept { return sda_; }
    // The data line as anything on it sees it.
    [[nodiscard]] bool level() const noexcept { return sda_ && !device_drives_low(); }
    // The level the game reads back: the wired-AND described above.
    [[nodiscard]] std::uint8_t read_byte() const noexcept;
    [[nodiscard]] bool ever_used() const noexcept { return used_; }
    [[nodiscard]] std::size_t size() const noexcept {
        switch (chip_) {
            case Chip::k24c16: return 2048;
            case Chip::k24c65: return 8192;
            case Chip::kX24c01: return 128;
            case Chip::k24c02: break;
        }
        return 256;
    }
    // The stored bytes, size() of them, for writing a battery file out and
    // reading one back in.
    [[nodiscard]] const std::uint8_t* storage() const noexcept { return storage_.data(); }
    void restore_storage(const std::uint8_t* data, std::size_t count) noexcept {
        std::memcpy(storage_.data(), data, count < size() ? count : size());
        used_ = true;
    }

private:
    enum class Phase : std::uint8_t { idle, device, address, write_data, read_data, address_high };

    void begin_transfer() noexcept;
    void finish_byte() noexcept;
    [[nodiscard]] std::size_t cell() const noexcept {
        return ((static_cast<std::size_t>(page_) << 8) | address_) & (size() - 1);
    }
    void next_cell() noexcept {
        if (++address_ == 0) {
            ++page_;
        }
    }
    [[nodiscard]] bool device_drives_low() const noexcept;

  public:
    // keep_contents: loading a state that knows nothing of a chip this large.
    // The 256 bytes it does hold were never this chip's, so all of it stays.
    template <typename Archive>
    void visit_state(Archive& ar, bool keep_contents) {
        std::array<std::uint8_t, 256> low{};
        std::memcpy(low.data(), storage_.data(), low.size());
        ar(low);
        const bool was_used = used_;
        if constexpr (Archive::loading()) {
            if (!keep_contents) {
                std::memcpy(storage_.data(), low.data(), low.size());
            }
        }
        ar(phase_);
        ar(scl_);
        ar(sda_);
        ar(acknowledging_);
        ar(reading_);
        ar(shift_);
        ar(out_bit_);
        ar(counter_);
        ar(address_);
        ar(used_);
        if constexpr (Archive::loading()) {
            used_ = used_ || (keep_contents && was_used);
        }
    }
    // The rest of a chip of more than 256 bytes. States from before GenX knew
    // these chips have no such block; see keep_contents above.
    [[nodiscard]] bool large() const noexcept { return size() > 256; }
    template <typename Archive>
    void visit_large_state(Archive& ar) {
        ar(page_);
        for (std::size_t i = 256; i < size(); ++i) {
            ar(storage_[i]);
        }
    }

  private:
    Chip chip_ = Chip::k24c02;
    std::array<std::uint8_t, kLargest> storage_{};
    Phase phase_ = Phase::idle;
    bool scl_ = true;
    bool sda_ = true;
    bool acknowledging_ = false;
    bool reading_ = false;
    std::uint8_t shift_ = 0;
    std::uint8_t out_bit_ = 1;
    std::uint8_t counter_ = 0;
    std::uint8_t address_ = 0;
    std::uint8_t page_ = 0;  // the address bits above the low eight
    bool used_ = false;
};

}  // namespace mercury::genesis
