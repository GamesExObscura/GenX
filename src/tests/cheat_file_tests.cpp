// Reading cheat files (.cht, issue #80). The text here was written for these
// tests in the shape the published files have, their oddities included.

#include "mercury/core/cheat_file.hpp"

#include <cstdio>
#include <string>

namespace {

int failures = 0;

void check(const char* what, bool ok) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

void check_equal(const char* what, long actual, long expected) {
    if (actual != expected) {
        std::printf("FAIL %-52s got %ld, expected %ld\n", what, actual, expected);
        ++failures;
    }
}

using mercury::core::Cheat;
using mercury::core::CheatFile;
using mercury::core::CheatSystem;
using mercury::core::read_cheat_file;

void test_a_plain_file() {
    CheatFile file;
    std::string error;
    const char* text =
        "cheats = 4\n"
        "\n"
        "cheat0_desc = \"Infinite health\"\n"
        "cheat0_code = \"FFA057:0064\"\n"
        "cheat0_enable = false\n"
        "\n"
        "cheat1_desc = \"No clock &amp; no traps\"\n"
        "cheat1_code = \"FFEBA5:0000+FFEBA7:0000+FFFF0B:0000\"\n"
        "cheat1_enable = true\n"
        "\n"
        "cheat2_desc = \"Start on level 2\"\n"
        "cheat2_code = \"AFJT-EVSG\"\n"
        "cheat2_enable = false\n"
        "\n"
        "cheat3_desc = \"Byte\"\n"
        "cheat3_code = \"FF0410:63\"\n"
        "cheat3_enable = false\n";
    check("a file is read", read_cheat_file(text, CheatSystem::mega_drive, file, error));
    check_equal("every code in it", static_cast<long>(file.cheats.size()), 4);
    check_equal("nothing left out", file.left_out(), 0);
    if (file.cheats.size() != 4) {
        return;
    }
    check("the description", file.cheats[0].description == "Infinite health");
    check("the code", file.cheats[0].parts.size() == 1 && file.cheats[0].parts[0].code == "FFA057:0064");
    check("off, as the file says", !file.cheats[0].enabled);
    check("on, as the file says", file.cheats[1].enabled);
    check("web page marks are made plain", file.cheats[1].description == "No clock & no traps");
    check_equal("a code of three parts stays one code", static_cast<long>(file.cheats[1].parts.size()), 3);
    check("a Game Genie code", file.cheats[2].parts[0].device == Cheat::Device::game_genie);
    check("a byte code", !file.cheats[3].parts[0].word && file.cheats[3].parts[0].value == 0x63);
}

void test_odd_files() {
    CheatFile file;
    std::string error;
    // Windows line ends, a byte order mark, no spaces, fields out of order, a
    // number skipped, no quotes, and a last line with no end.
    const std::string text =
        "\xEF\xBB\xBF" "cheats=2\r\n"
        "cheat7_code=\"FFFE12:0009\"\r\n"
        "cheat7_desc=\"Lives | nine\"\r\n"
        "cheat2_desc = \"First\"\r\n"
        "cheat2_code = FFFE13:0009\r\n"
        "cheat2_enable = 1";
    check("an untidy file is read", read_cheat_file(text, CheatSystem::mega_drive, file, error));
    check_equal("both codes", static_cast<long>(file.cheats.size()), 2);
    if (file.cheats.size() == 2) {
        check("in the file's own order", file.cheats[0].description == "First" && file.cheats[0].enabled);
        check("without quotes", file.cheats[0].parts[0].code == "FFFE13:0009");
        check("a bar in the description is kept", file.cheats[1].description == "Lives | nine");
        check("a code that says nothing about it is off", !file.cheats[1].enabled);
    }
    check("other text is not a cheat file", !read_cheat_file("hello\nworld\n", CheatSystem::unknown, file, error));
    check("and that is said", !error.empty());
    check("nor is nothing at all", !read_cheat_file("", CheatSystem::unknown, file, error));
    check("nor lines that only look like it",
          !read_cheat_file("cheat = 1\ncheats = 4\ncheat_desc = \"x\"\ncheat99999999999_code = \"y\"\ncheat1\n"
                           "cheat1_\ncheat1=\n",
                           CheatSystem::unknown, file, error));
    check("a heading with no code under it is not an error",
          read_cheat_file("cheat0_desc = \"--- Player 1 ---\"\ncheat0_code = \"\"\n", CheatSystem::unknown, file,
                          error) &&
              file.cheats.empty() && file.left_out() == 0);
}

void test_codes_left_out() {
    CheatFile file;
    std::string error;
    const char* mega =
        "cheat0_code = \"FFFE80:??\"\n"
        "cheat1_code = \"FF1234:00XX\"\n"
        "cheat2_code = \"00C2-4605\"\n"       // both machines: kept
        "cheat3_code = \"3A2-6AC-2A2\"\n"     // Game Gear
        "cheat4_code = \"nonsense\"\n"
        "cheat5_code = \"FF0001:0001+FFFE80:??\"\n"  // one part unusable: the whole code
        "cheat6_code = \"SCGA-BL0X\"\n";      // X is a letter of the Mega Drive's alphabet
    check("a Mega Drive file", read_cheat_file(mega, CheatSystem::mega_drive, file, error));
    check_equal("codes with a value to fill in", file.need_a_value, 3);
    check_equal("codes for the other console", file.other_console, 1);
    // "nonsense" is eight letters, four of them not in the alphabet.
    check_equal("codes that are not codes", file.unreadable, 1);
    check_equal("the rest", static_cast<long>(file.cheats.size()), 2);

    const char* gear =
        "cheat0_code = \"00C6-990X\"\n"
        "cheat1_code = \"00C6-99XX\"\n"
        "cheat2_code = \"00C4-884?\"\n"
        "cheat3_code = \"00C6-9900\"\n"
        "cheat4_code = \"3EA-06C-6EA+01A-07C-E62+00A-08C-C4A\"\n"
        "cheat5_code = \"FFFE12:0005\"\n";
    check("a Game Gear file", read_cheat_file(gear, CheatSystem::master_system, file, error));
    check_equal("codes with a value to fill in", file.need_a_value, 3);
    check_equal("codes for the other console", file.other_console, 1);
    check_equal("the rest", static_cast<long>(file.cheats.size()), 2);

    check("with no game to go by", read_cheat_file(gear, CheatSystem::unknown, file, error));
    check_equal("nothing is the wrong console's", file.other_console, 0);
    check_equal("and the holes are still seen", file.need_a_value, 3);
}

void test_whose_file() {
    using mercury::core::cheat_file_game;
    check("a plain name", cheat_file_game("Columns (USA, Europe)") == "Columns (USA, Europe)");
    check("the Action Replay file of a game",
          cheat_file_game("Columns (USA, Europe) (Action Replay)") == "Columns (USA, Europe)");
    check("the Game Genie file of a game",
          cheat_file_game("Columns (USA, Europe) (Game Genie)") == "Columns (USA, Europe)");
    check("a name that is only that", cheat_file_game(" (Game Genie)") == " (Game Genie)");
}

}  // namespace

int main() {
    test_a_plain_file();
    test_odd_files();
    test_codes_left_out();
    test_whose_file();
    if (failures == 0) {
        std::printf("cheat_file_tests: all checks passed\n");
        return 0;
    }
    std::printf("cheat_file_tests: %d failures\n", failures);
    return 1;
}
