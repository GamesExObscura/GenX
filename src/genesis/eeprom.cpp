#include "mercury/genesis/eeprom.hpp"

namespace mercury::genesis {

void SerialEeprom::insert(Chip chip) noexcept {
    chip_ = chip;
    storage_.fill(0xFF);
    reset();
    used_ = false;
}

void SerialEeprom::reset() noexcept {
    phase_ = Phase::idle;
    scl_ = true;
    sda_ = true;
    acknowledging_ = false;
    reading_ = false;
    shift_ = 0;
    out_bit_ = 1;
    counter_ = 0;
    address_ = 0;
    page_ = 0;
}

void SerialEeprom::begin_transfer() noexcept {
    phase_ = Phase::device;
    counter_ = 0;
    shift_ = 0;
    acknowledging_ = false;
    reading_ = false;
}

void SerialEeprom::finish_byte() noexcept {
    switch (phase_) {
        case Phase::device:
            reading_ = (shift_ & 0x01) != 0;
            if (chip_ == Chip::kX24c01) {
                // The address itself, and no device to name.
                address_ = static_cast<std::uint8_t>(shift_ >> 1);
                phase_ = reading_ ? Phase::read_data : Phase::write_data;
                break;
            }
            // 1010xxxR. The low bit picks direction; the 1010 is not checked,
            // because a cart only ever has the one device on it.
            if (chip_ == Chip::k24c16) {
                page_ = static_cast<std::uint8_t>((shift_ >> 1) & 0x07);
            }
            phase_ = reading_                 ? Phase::read_data
                     : chip_ == Chip::k24c65 ? Phase::address_high
                                              : Phase::address;
            break;
        case Phase::address_high:
            page_ = static_cast<std::uint8_t>(shift_ & 0x1F);
            phase_ = Phase::address;
            break;
        case Phase::address:
            address_ = shift_;
            phase_ = Phase::write_data;
            break;
        case Phase::write_data:
            storage_[cell()] = shift_;
            next_cell();
            break;
        case Phase::read_data:
            next_cell();
            break;
        case Phase::idle:
        default:
            break;
    }
    shift_ = 0;
}

void SerialEeprom::write_lines(bool sda, bool scl) noexcept {
    used_ = true;

    if (scl_ && scl) {
        // Both edges of interest happen while the clock is held high.
        if (sda_ && !sda) {
            begin_transfer();
        } else if (!sda_ && sda) {
            phase_ = Phase::idle;
            acknowledging_ = false;
        }
    } else if (!scl_ && scl) {
        // Rising edge: the bit on the line is valid and gets sampled.
        if (phase_ != Phase::idle) {
            const bool device_talks = (phase_ == Phase::read_data);
            if (counter_ < 8) {
                if (!device_talks) {
                    shift_ = static_cast<std::uint8_t>((shift_ << 1) | (sda ? 1 : 0));
                }
                ++counter_;
            } else if (counter_ == 8) {
                ++counter_;  // this is the acknowledge clock
            }
        }
    } else if (scl_ && !scl) {
        // Falling edge. The acknowledge has to be ASSERTED here, one clock
        // after the eighth bit, and held through the ninth clock - the master
        // samples it while the clock is high, so releasing it on the ninth
        // rising edge means it is never seen.
        const bool device_talks = (phase_ == Phase::read_data);
        if (counter_ == 8) {
            acknowledging_ = !device_talks;
        } else if (counter_ == 9) {
            counter_ = 0;
            acknowledging_ = false;
            finish_byte();
        }
        if (phase_ == Phase::read_data && counter_ < 8) {
            const auto byte = storage_[cell()];
            out_bit_ = static_cast<std::uint8_t>((byte >> (7 - counter_)) & 1);
        }
    }

    scl_ = scl;
    sda_ = sda;
}

bool SerialEeprom::device_drives_low() const noexcept {
    if (acknowledging_) {
        return true;
    }
    // The eighth bit stays on the line until its clock falls. The count is
    // already 8 while that clock is high, which is when the games look: letting
    // go by the count alone read every byte back with its lowest bit set.
    return phase_ == Phase::read_data && out_bit_ == 0 && (counter_ < 8 || (counter_ == 8 && scl_));
}

std::uint8_t SerialEeprom::read_byte() const noexcept {
    // Wired-AND: the game sees a low if either side is pulling the line down.
    // Everything else on the byte floats high, which matters because some games
    // test the whole byte rather than isolating bit 0.
    return static_cast<std::uint8_t>(level() ? 0xFF : 0xFE);
}

}  // namespace mercury::genesis
