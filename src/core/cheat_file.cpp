#include "mercury/core/cheat_file.hpp"

#include <cctype>
#include <map>

namespace mercury::core {

namespace {

constexpr std::size_t kMaxFileBytes = 4u * 1024u * 1024u;
constexpr int kMaxCheats = 20000;

std::string_view trim(std::string_view text) noexcept {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    return text;
}

// The value of a line: what is between the quotes, or the bare word.
std::string_view value_of(std::string_view text) noexcept {
    text = trim(text);
    if (text.size() >= 2 && text.front() == '"') {
        const auto end = text.rfind('"');
        return end > 0 ? text.substr(1, end - 1) : text.substr(1);
    }
    return text;
}

// The database was made from web pages and some of their marks were left in.
std::string plain(std::string_view text) {
    static constexpr struct {
        std::string_view mark;
        char character;
    } kMarks[] = {{"&amp;", '&'}, {"&quot;", '"'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&#39;", '\''}, {"&#039;", '\''}};
    std::string out;
    for (std::size_t i = 0; i < text.size();) {
        bool replaced = false;
        for (const auto& mark : kMarks) {
            if (text.substr(i, mark.mark.size()) == mark.mark) {
                out.push_back(mark.character);
                i += mark.mark.size();
                replaced = true;
                break;
            }
        }
        if (!replaced) {
            // A line of the library holds one code, so nothing may break it.
            const auto c = static_cast<unsigned char>(text[i++]);
            out.push_back(c < 0x20 ? ' ' : static_cast<char>(c));
        }
    }
    return std::string(trim(out));
}

bool is_hex(char c) noexcept { return std::isxdigit(static_cast<unsigned char>(c)) != 0; }

// PUBLISHED WITH A HOLE IN IT: FFFE80:??, 00C6-990X, 00C6-99XX. The player is
// meant to fill in a value. X is also a Game Genie letter, so the last two
// would decode as a Mega Drive code and quietly patch something at random:
// only the Master System shape (00, then hex, then X at the end) is taken.
bool needs_a_value(std::string_view code, CheatSystem system) {
    if (code.find('?') != std::string_view::npos) {
        return true;
    }
    const auto colon = code.find(':');
    if (colon != std::string_view::npos) {
        return code.find_first_of("Xx", colon) != std::string_view::npos;
    }
    std::string bare;
    for (const char c : code) {
        if (std::isalnum(static_cast<unsigned char>(c)) != 0) {
            bare.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
        }
    }
    if (system == CheatSystem::mega_drive || bare.size() != 8 || bare[0] != '0' || bare[1] != '0' ||
        bare[7] != 'X') {
        return false;
    }
    for (std::size_t i = 2; i < 6; ++i) {
        if (!is_hex(bare[i])) {
            return false;
        }
    }
    return bare[6] == 'X' || is_hex(bare[6]);
}

// The consoles a decoded code is for.
CheatSystem system_of(const Cheat& cheat) noexcept {
    if (cheat.ambiguous) {
        return CheatSystem::unknown;  // both; the running game settles it
    }
    if (cheat.device == Cheat::Device::action_replay && cheat.ram) {
        return cheat.address >= 0xE00000 ? CheatSystem::mega_drive : CheatSystem::master_system;
    }
    return cheat.word ? CheatSystem::mega_drive : CheatSystem::master_system;
}

struct RawCheat {
    std::string description;
    std::string code;
    bool enabled = false;
};

}  // namespace

bool read_cheat_file(std::string_view text, CheatSystem system, CheatFile& out, std::string& error) {
    out = CheatFile{};
    error.clear();
    if (text.size() > kMaxFileBytes) {
        error = "it is far too big to be a cheat file";
        return false;
    }
    if (text.substr(0, 3) == "\xEF\xBB\xBF") {
        text.remove_prefix(3);
    }
    std::map<int, RawCheat> raw;
    while (!text.empty()) {
        const auto end = text.find('\n');
        auto line = trim(text.substr(0, end));
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        // cheat<number>_<field> = <value>
        if (line.substr(0, 5) != "cheat") {
            continue;
        }
        line.remove_prefix(5);
        int index = 0;
        std::size_t digits = 0;
        while (digits < line.size() && digits < 6 && line[digits] >= '0' && line[digits] <= '9') {
            index = index * 10 + (line[digits] - '0');
            ++digits;
        }
        const auto equals = line.find('=');
        if (digits == 0 || index >= kMaxCheats || equals == std::string_view::npos ||
            digits >= line.size() || line[digits] != '_' || equals < digits) {
            continue;
        }
        const auto field = trim(line.substr(digits + 1, equals - digits - 1));
        const auto value = value_of(line.substr(equals + 1));
        if (field == "desc") {
            raw[index].description = plain(value);
        } else if (field == "code") {
            raw[index].code = std::string(value);
        } else if (field == "enable") {
            raw[index].enabled = value == "true" || value == "1";
        }
    }
    if (raw.empty()) {
        error = "it has no codes in it";
        return false;
    }
    for (const auto& [index, cheat] : raw) {
        const auto pieces = split_codes(cheat.code);
        if (pieces.empty()) {
            // A heading or a note between the codes ("Note", "--- Player 1").
            continue;
        }
        CheatFileEntry entry;
        entry.description = cheat.description;
        entry.enabled = cheat.enabled;
        bool good = true;
        for (const auto& piece : pieces) {
            if (needs_a_value(piece, system)) {
                ++out.need_a_value;
                good = false;
                break;
            }
            Cheat part;
            std::string ignored;
            if (!decode_cheat(piece, CheatFormat::automatic, part, ignored)) {
                ++out.unreadable;
                good = false;
                break;
            }
            const auto meant_for = system_of(part);
            if (system != CheatSystem::unknown && meant_for != CheatSystem::unknown && meant_for != system) {
                ++out.other_console;
                good = false;
                break;
            }
            entry.parts.push_back(part);
        }
        if (good) {
            out.cheats.push_back(std::move(entry));
        }
    }
    return true;
}

std::string cheat_file_game(std::string_view file_stem) {
    for (const std::string_view ending : {" (Action Replay)", " (Game Genie)"}) {
        if (file_stem.size() > ending.size() &&
            file_stem.substr(file_stem.size() - ending.size()) == ending) {
            return std::string(file_stem.substr(0, file_stem.size() - ending.size()));
        }
    }
    return std::string(file_stem);
}

}  // namespace mercury::core
