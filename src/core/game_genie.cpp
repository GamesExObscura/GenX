#include "mercury/core/game_genie.hpp"

#include <cctype>

namespace mercury::core {

namespace {

// The Game Genie's own alphabet. Thirty-two symbols, five bits each, and the
// missing letters are the ones that look like digits: no I (1), no O (0), no
// Q (0), no U (V). A code is eight of these, so forty bits in all.
constexpr char kSymbols[] = "ABCDEFGHJKLMNPRSTVWXYZ0123456789";

int symbol_value(char c) noexcept {
    const auto upper = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (int i = 0; i < 32; ++i) {
        if (kSymbols[i] == upper) {
            return i;
        }
    }
    return -1;
}

int hex_value(char c) noexcept {
    const auto upper = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    if (upper >= '0' && upper <= '9') {
        return upper - '0';
    }
    if (upper >= 'A' && upper <= 'F') {
        return upper - 'A' + 10;
    }
    return -1;
}

// Everything that is not a code character. Separators are for reading and a
// person may type them anywhere, or not at all.
std::string strip(std::string_view text) {
    std::string out;
    for (const char c : text) {
        if (std::isalnum(static_cast<unsigned char>(c)) != 0) {
            out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        }
    }
    return out;
}

// The code written the way the manual writes it, so what goes back on screen
// matches the book it was copied out of.
std::string grouped(const std::string& bare, std::size_t group) {
    std::string out;
    for (std::size_t i = 0; i < bare.size(); ++i) {
        if (i != 0 && i % group == 0) {
            out.push_back('-');
        }
        out.push_back(bare[i]);
    }
    return out;
}

// MEGA DRIVE: forty bits of code into a 24-bit address and a 16-bit word.
//
// The scramble is the point of the device - it stops a code being read off as
// an address - and there is no pattern to reconstruct it from, so each
// symbol's contribution is written out one line at a time exactly as the
// format defines it.
bool decode_mega_drive(const std::string& bare, Cheat& out, std::string& error) {
    if (bare.size() != 8) {
        error = "a Mega Drive code is eight letters, written ABCD-EFGH";
        return false;
    }
    std::uint32_t address = 0;
    std::uint16_t data = 0;
    for (int i = 0; i < 8; ++i) {
        const int n = symbol_value(bare[static_cast<std::size_t>(i)]);
        if (n < 0) {
            error = std::string("'") + bare[static_cast<std::size_t>(i)] +
                    "' is not a Game Genie letter - I, O, Q and U are never used";
            return false;
        }
        const auto v = static_cast<std::uint32_t>(n);
        switch (i) {
            case 0: data |= static_cast<std::uint16_t>(v << 3); break;
            case 1:
                data |= static_cast<std::uint16_t>(v >> 2);
                address |= (v & 3u) << 14;
                break;
            case 2: address |= v << 9; break;
            case 3: address |= ((v & 0xFu) << 20) | ((v >> 4) << 8); break;
            case 4:
                data |= static_cast<std::uint16_t>((v & 1u) << 12);
                address |= (v >> 1) << 16;
                break;
            case 5:
                data |= static_cast<std::uint16_t>(((v & 1u) << 15) | ((v >> 1) << 8));
                break;
            case 6:
                data |= static_cast<std::uint16_t>((v >> 3) << 13);
                address |= (v & 7u) << 5;
                break;
            case 7: address |= v; break;
            default: break;
        }
    }
    // Every one of the forty bits of the code lands in exactly one bit of the
    // address or the data - which is the check that the table above is
    // transcribed right: 24 and 16 make 40, with nothing used twice and
    // nothing left over. So the address is kept exactly as decoded, including
    // bit 0; the word alignment belongs to whoever applies it, not here.
    out.address = address;
    out.value = data;
    out.compare = -1;
    out.word = true;
    out.code = grouped(bare, 4);
    return true;
}

// MASTER SYSTEM AND GAME GEAR: hexadecimal, with the address's top nibble
// inverted and an optional check byte that is rotated and XORed.
//
// Nine digits rather than eight, in three groups of three, and the middle
// digit of the LAST group carries nothing: the check byte is the first and
// third digits of that group. That is not a mistake here - it is how the
// device reads them.
bool decode_master(const std::string& bare, Cheat& out, std::string& error) {
    if (bare.size() != 6 && bare.size() != 9) {
        error = "a Master System or Game Gear code is six or nine digits, written "
                "00A-000 or 00A-000-000";
        return false;
    }
    int digits[9] = {};
    for (std::size_t i = 0; i < bare.size(); ++i) {
        digits[i] = hex_value(bare[i]);
        if (digits[i] < 0) {
            error = std::string("'") + bare[i] + "' is not a hexadecimal digit";
            return false;
        }
    }
    out.value = static_cast<std::uint16_t>((digits[0] << 4) | digits[1]);
    // The first two digits are the value, the next three are the LOW twelve
    // bits of the address, and the sixth is its top nibble - inverted. The
    // top nibble coming last and upside down is the format's own scrambling,
    // such as it is.
    const auto high = static_cast<std::uint32_t>(digits[5] ^ 0xF);
    out.address = (high << 12) | (static_cast<std::uint32_t>(digits[2]) << 8) |
                  (static_cast<std::uint32_t>(digits[3]) << 4) |
                  static_cast<std::uint32_t>(digits[4]);
    out.compare = -1;
    if (bare.size() == 9) {
        // The check byte is the FIRST and THIRD digits of the last group. The
        // middle one carries nothing at all - that is the format, not an
        // omission here.
        auto check = static_cast<std::uint8_t>((digits[6] << 4) | digits[8]);
        // Rotated right two places, then XORed with $BA.
        check = static_cast<std::uint8_t>((check >> 2) | ((check & 0x03u) << 6));
        check ^= 0xBA;
        out.compare = check;
    }
    out.word = false;
    out.code = grouped(bare, 3);
    return true;
}

bool all_hex(const std::string& bare) noexcept {
    for (const char c : bare) {
        if (hex_value(c) < 0) {
            return false;
        }
    }
    return !bare.empty();
}

std::uint32_t hex_number(const std::string& digits) noexcept {
    std::uint32_t v = 0;
    for (const char c : digits) {
        v = (v << 4) | static_cast<std::uint32_t>(hex_value(c));
    }
    return v;
}

// PRO ACTION REPLAY, MEGA DRIVE: AAAAAA:VVVV or AAAAAA:VV, plain hex. Work
// RAM ($E00000 up, which is where its mirrors start) is written every frame;
// anything else is cartridge space and patched like a Game Genie code.
bool decode_action_replay_mega_drive(std::string_view text, Cheat& out, std::string& error) {
    const auto colon = text.find(':');
    if (colon == std::string_view::npos) {
        error = "a Mega Drive Action Replay code is an address and a value, written AAAAAA:VVVV";
        return false;
    }
    const auto address = strip(text.substr(0, colon));
    const auto value = strip(text.substr(colon + 1));
    if (address.empty() || address.size() > 6 || !all_hex(address)) {
        error = "the part before the colon should be a six-digit hexadecimal address";
        return false;
    }
    if ((value.size() != 2 && value.size() != 4) || !all_hex(value)) {
        error = "the part after the colon should be a value of two or four hexadecimal digits";
        return false;
    }
    out.device = Cheat::Device::action_replay;
    out.address = hex_number(address) & 0xFFFFFF;
    out.value = static_cast<std::uint16_t>(hex_number(value));
    out.compare = -1;
    out.ram = out.address >= 0xE00000;
    out.word = value.size() == 4;
    if (!out.ram && !out.word) {
        error = "a cartridge address needs a four-digit value (AAAAAA:VVVV)";
        return false;
    }
    std::string padded(6 - address.size(), '0');
    out.code = padded + address + ":" + value;
    return true;
}

// PRO ACTION REPLAY, MASTER SYSTEM / GAME GEAR: 00AA-AAVV. A byte into RAM
// ($C000 up) every frame; an address below that is the cartridge, and is
// answered on the bus like a Game Genie code with no check byte.
bool decode_action_replay_master(const std::string& bare, Cheat& out, std::string& error) {
    if (bare.size() != 8 || !all_hex(bare)) {
        error = "a Master System or Game Gear Action Replay code is eight hexadecimal digits, "
                "written 00AA-AAVV";
        return false;
    }
    if (bare[0] != '0' || bare[1] != '0') {
        error = "a Master System or Game Gear Action Replay code starts with 00";
        return false;
    }
    out.device = Cheat::Device::action_replay;
    out.address = hex_number(bare.substr(2, 4));
    out.value = static_cast<std::uint16_t>(hex_number(bare.substr(6, 2)));
    out.compare = -1;
    out.word = false;
    out.ram = out.address >= 0xC000;
    out.code = grouped(bare, 4);
    return true;
}

}  // namespace

bool decode_cheat(std::string_view text, CheatFormat format, Cheat& out, std::string& error) {
    const auto bare = strip(text);
    if (bare.empty()) {
        error = "no code";
        return false;
    }
    error.clear();
    // A fresh decode says only what this code is; nothing left over from
    // whatever `out` held before.
    out.device = Cheat::Device::game_genie;
    out.ram = false;
    out.ambiguous = false;
    bool ambiguous = false;
    if (format == CheatFormat::automatic) {
        // The shape settles it. A colon is only ever a Mega Drive Action
        // Replay code. Eight characters is a Mega Drive Game Genie code -
        // unless it is all hexadecimal and starts 00, which is also exactly a
        // Master System / Game Gear Action Replay code.
        if (text.find(':') != std::string_view::npos) {
            format = CheatFormat::action_replay_mega_drive;
        } else if (bare.size() == 8 && all_hex(bare) && bare[0] == '0' && bare[1] == '0') {
            format = CheatFormat::action_replay_master;
            ambiguous = true;
        } else if (bare.size() == 8) {
            format = CheatFormat::mega_drive;
        } else if (bare.size() == 6 || bare.size() == 9) {
            format = CheatFormat::master_system;
        } else {
            error = "that is " + std::to_string(bare.size()) +
                    " characters - a Game Genie code is 8 for the Mega Drive (ABCD-EFGH) or 6 or 9 "
                    "for the Master System / Game Gear (00A-000 or 00A-000-000); an Action Replay "
                    "code is AAAAAA:VVVV for the Mega Drive or 00AA-AAVV for the Master System / "
                    "Game Gear";
            return false;
        }
    }
    bool ok = false;
    switch (format) {
        case CheatFormat::mega_drive: ok = decode_mega_drive(bare, out, error); break;
        case CheatFormat::master_system: ok = decode_master(bare, out, error); break;
        case CheatFormat::action_replay_mega_drive: ok = decode_action_replay_mega_drive(text, out, error); break;
        case CheatFormat::action_replay_master: ok = decode_action_replay_master(bare, out, error); break;
        default: break;
    }
    if (ok) {
        // An 8-digit 00... code is ambiguous however it was asked for: the
        // program may re-decode it the other way for the other machine.
        out.ambiguous = ambiguous || (bare.size() == 8 && all_hex(bare) && bare[0] == '0' &&
                                      bare[1] == '0' && format != CheatFormat::action_replay_mega_drive);
    }
    return ok;
}

std::vector<std::string> split_codes(std::string_view text) {
    std::vector<std::string> out;
    std::string current;
    const auto flush = [&]() {
        // Only the code characters matter; a piece that is all punctuation is
        // the separator itself and not a code.
        if (!strip(current).empty()) {
            out.push_back(current);
        }
        current.clear();
    };
    for (const char c : text) {
        if (c == '+' || c == ',' || c == ';') {
            flush();
            continue;
        }
        current.push_back(c);
    }
    flush();
    return out;
}

}  // namespace mercury::core
