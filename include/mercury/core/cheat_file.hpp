#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "mercury/core/game_genie.hpp"

namespace mercury::core {

// CHEAT FILES (.cht), the text files RetroArch's cheat database is made of
// (issue #80), one a game:
//
//   cheats = 27
//   cheat0_desc = "Infinite Gold"
//   cheat0_code = "FFEBF2:C350"
//   cheat0_enable = false
//
// The codes inside are ordinary Game Genie and Action Replay codes; a code of
// several parts has them joined with '+'. GenX does not come with any: the
// player imports the files they have.

// Which codes make sense for the game the file is for. The file does not say,
// but whoever opens it usually knows, and two shapes cannot be told apart
// without it (see CheatFormat).
enum class CheatSystem { unknown, mega_drive, master_system };

struct CheatFileEntry {
    std::string description;
    bool enabled = false;
    // Every part of the code, in order. Never a part of one: a code with a
    // part that cannot be read is left out whole.
    std::vector<Cheat> parts;
};

struct CheatFile {
    std::vector<CheatFileEntry> cheats;
    // Codes left out, by reason, so the player can be told.
    int need_a_value = 0;    // published with ?? or XX for the player to fill in
    int other_console = 0;   // for the other family of consoles
    int unreadable = 0;      // anything else
    [[nodiscard]] int left_out() const noexcept { return need_a_value + other_console + unreadable; }
};

// False, with `error`, when the text is not a cheat file at all.
[[nodiscard]] bool read_cheat_file(std::string_view text, CheatSystem system, CheatFile& out,
                                   std::string& error);

// The game a cheat file is for, from the file's name without its extension:
// the database keeps a game's Action Replay and Game Genie codes in files of
// their own, "<game> (Action Replay)" and "<game> (Game Genie)".
[[nodiscard]] std::string cheat_file_game(std::string_view file_stem);

}  // namespace mercury::core
