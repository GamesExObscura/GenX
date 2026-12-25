<p align="center">
  <img src="res/genx.png" alt="GenX" width="360">
</p>

# GenX

GenX is a Sega emulator for Windows, written from scratch in C++20. One program
plays:

- **Genesis / Mega Drive**
- **32X**
- **Sega CD / Mega-CD**
- **Game Gear**
- **Master System**

It also has netplay, light guns, the Miracle Piano and cheat codes.

GenX does not come with any games or BIOS files. You need your own.

**[Download the latest release](https://github.com/GamesExObscura/GenX/releases/latest)** · [FAQ](FAQ.md) · [Changelog](CHANGELOG.md) · [Report a bug](https://github.com/GamesExObscura/GenX/issues)

---

## Features

**Systems**
- Genesis / Mega Drive cartridges. That includes battery and EEPROM saves and
  the SVP chip used by Virtua Racing.
- 32X. GenX has its own start-up code, so the three 32X BIOS files are
  optional.
- Sega CD / Mega-CD from `.cue`/`.bin`, `.iso` or `.chd`, or straight from a
  real disc in your PC's CD/DVD drive. Disc swapping works, and you can boot
  the BIOS with no disc to reach its CD player and memory manager. Sega CD 32X
  discs work too. A cartridge can also run with a disc in the Sega CD under
  it (**Sega CD → Disc under the cartridge**), which is how Pier Solar plays
  its Enhanced Soundtrack disc.
- Game Gear, and Master System through the same core.
- ROMs can be loaded straight from `.zip` files.

**Playing**
- 10 save states per game.
- Rewind and fast forward while a key is held.
- Turbo (auto-fire).
- Keyboard, XInput (Xbox-style) and DirectInput controllers. DualShock 4,
  DualSense, DualShock 3 and Switch Pro controllers are recognised and set up
  for you, and **Configure → Input** names the controller each player is on.
- **Automatic** controller choice: GenX uses whatever pad is plugged in, and the
  keyboard when there's none.
- 3-button and 6-button pads, with a saved controller profile for each player.
- **Up to four players** with Sega's Team Player adapter, in the games made for
  it. Give player 3 or 4 a controller and GenX plugs the adapter in by itself.
- Master System Light Phaser, Paddle Control and Sports Pad, played with the
  mouse.
- **Light guns.** The Menacer and the Justifier are aimed with the mouse. Two
  players can each use their own mouse with a Justifier.
- **Miracle Piano Teaching System**, with an on-screen keyboard. The keyboard
  can be opened in its own window and played with a mouse, or by touch on a
  touch screen like a tablet.
- **HeartBeat Catalyst**, the exercise box of Outback Joey and three other
  games. It plugs itself in, and Y, X, Z and Mode on a six-button pad stand in
  for the bike and the pulse clip.
- **Cheat codes**, kept per game: Game Genie for cartridges, and Pro Action
  Replay for all five consoles, Sega CD included. Cheat files (`.cht`) can be
  imported.

**Multiplayer**
- **Netplay.** Two players over a network or the internet, on Genesis, 32X and
  Sega CD games. The session is encrypted with a passphrase, and controller
  types and light guns are carried over.
- **Gear Link.** Two Game Gears side by side, joined by the link cable, for
  two players on the same PC. Gear Link also works over netplay, with each
  player on their own PC.

**Display and sound**
- Window scale from 1x to 4x, plus fullscreen.
- Aspect ratio: stretch, 4:3, 16:9 or a custom size.
- CRT scanline filter and pixel smoothing.
- FPS counter, and dark or light theme.
- The console's own low-pass output filter (optional) and a volume control.
- Mute switches for each sound chip, and recording to WAV.

**Diagnostics**
- One key (Ctrl+L) writes a diagnostic log covering the loaded game, the
  controllers and where your key presses went.

## Compatibility

GenX is tested with automated checks. Each game is started and checked to
reach its title screen or gameplay, and its save states are saved and loaded
back.

Every Genesis / Mega Drive, 32X, Sega CD (including Sega CD 32X) and Game Gear
game tested so far starts. Master System support is newer and has had less
testing.

Starting isn't the same as being perfect, so bug reports are welcome.

## Getting started

1. Download `GenX-<version>-win64.zip` from
   [Releases](https://github.com/GamesExObscura/GenX/releases) and unzip it
   anywhere. There's no installer.
2. Run `genx.exe`. If Windows SmartScreen warns about an unknown publisher,
   choose **More info → Run anyway**. The [FAQ](FAQ.md) explains why.
3. Load a game with **File → Open ROM** and pick the system.
4. Set up controls in **Emulation → Configure → Input**.
5. **Sega CD only:** point **Configure → BIOS** at the folder holding your
   Sega CD BIOS images. A disc only boots with the BIOS for its own region.

Settings, saves, save states and logs live in `%APPDATA%\GenX`. **File → Open
GenX folder** takes you there.

**Portable mode:** make a folder named `User` next to `genx.exe`, and GenX
keeps everything in it instead, so the whole thing can live on a USB stick. To
bring your current setup with you, copy what's in `%APPDATA%\GenX` into the
`User` folder.

**Updates:** when GenX starts, it asks GitHub whether there's a newer release
and tells you if there is. **Help → Check for updates** checks at any time. To
stop the startup check, untick **Check for updates when GenX starts** in
**Emulation → Configure → General**. GenX doesn't check when a front end such as
LaunchBox starts it with a game, and the check sends nothing about you or your
games.

## Command line

- `genx.exe "path\to\game.zip"` starts a game straight away. That's all a
  front end such as LaunchBox needs.
- `genx.exe E:\` starts the Sega CD disc in drive E:.
- `genx.exe -v` (or `--version`) prints the version, such as `GenX 1.1.3`, and
  exits without opening a window. The version is also in the exe's
  **Properties → Details**.

## Default controls

Everything below can be changed in **Configure → Input** and **Configure →
Hotkeys**.

**Player 1** starts on **Automatic**: a controller if one is plugged in,
otherwise these keys:
- D-pad: arrow keys
- A / B / C: Z / X / C
- X / Y / Z: A / S / D
- Start: Enter
- Mode: Tab
- Game Gear and Master System: button 1 is A, button 2 is B

**Player 2:** uses controller 2, with no keyboard keys set until you choose
some.

**Players 3 and 4** are not set up until you choose a controller or keys for
them, with **Configure → Input → Players 3 and 4...** They work in games made
for Sega's Team Player adapter, such as Gauntlet IV, Mega Bomberman and NBA
Jam. If a game is already running, reset it afterwards. A few games refuse
some of their modes while the adapter is in (Double Dribble's Playoff, for
one): choose **Emulation → Team Player adapter → Unplugged** and reset.

| Action | Key |
|---|---|
| Open Genesis / Mega Drive ROM | Ctrl+G |
| Open Game Gear / Master System ROM | Ctrl+M |
| Open 32X ROM | Ctrl+X |
| Open Sega CD image | Ctrl+C |
| Pause / resume | Ctrl+P |
| Soft reset / hard reset | Ctrl+R / Ctrl+Shift+R |
| Power off | Ctrl+W |
| Fullscreen | Alt+Enter |
| CRT filter | Ctrl+T |
| Save state 1–10 | Shift+1 … Shift+0 |
| Load state 1–10 | 1 … 0 |
| Fast forward (hold) | `.` |
| Rewind (hold) | `,` |
| Turbo (hold) | `/` |
| Miracle Piano keyboard | M |
| Write diagnostic log | Ctrl+L |
| Quit GenX | Esc |

**Hotkeys on a controller:** any hotkey can also be put on player 1's
controller (XInput or DirectInput) in **Configure → Hotkeys**: select the
action, press **Assign**, then press a button. For a combo, hold one button and
press another. None are set out of the box.

## Known issues

- **Sega CD BIOS versions:** US v2.21 is the most tested. If a disc won't
  start, try that BIOS.
- **Platforms:** Windows only. GenX is built directly on the Windows APIs.

## Building from source

**Requirements:**
- Windows 10 or 11 (x64)
- Visual Studio 2022 with the **Desktop development with C++** workload
- CMake 3.20 or newer

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

The emulator is `build\Release\genx.exe`. To run the test suites:

```powershell
ctest --test-dir build -C Release
```

The release builds link the C runtime statically, so the exe doesn't need the
Visual C++ Redistributable. To do the same, add this when configuring:
`-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded`.

**About the source tree:**
- The emulation core is a library called `mercury`. That was the project's
  working name, and only the program you run is branded GenX.
- `src/runtime_win32.cpp` is the Windows front end.
- `src/core` holds the CPUs (68000, Z80, SH-2) and the file formats (ZIP, CHD).
- `src/genesis`, `src/thirtytwox`, `src/segacd` and `src/gamegear` hold the
  systems.
- `src/net` is netplay.
- `src/tests` and `src/tools` hold the test suites and the command-line probes
  used to check the game libraries.

The controller pictures in `res/` are optional. If you remove them, GenX still
builds and draws a plain outline in their place.

## Credits

GenX is written by GamesExObscura.

These projects were used as hardware references while writing GenX:
- Genesis Plus GX
- PicoDrive
- BlastEm
- ares
- Gearsystem
- MAME
- the MiSTer S32X core
- the 240p Test Suite
- ZEXDOC / ZEXALL

Where a source comment names one of these projects, it marks where a hardware
fact was checked.

The Game Gear link cable code (`src/gamegear/system_control.cpp`) follows
Gearsystem's, by Ignacio Sanchez, which is under the GPL version 3 like GenX.
The lists of games that need a particular region, video timing, mapper or
controller come from Genesis Plus GX.

The Sega CD's graphics chip, PCM sound chip, CD drive and data controller
(`src/segacd`) are GenX's own models. BlastEm (GPL version 3) and ares (ISC
licence) were read to learn how the hardware behaves, including timings
measured on real consoles; their code was not copied.

## License

GenX is free software: you can redistribute it and/or modify it under the terms
of the **GNU General Public License, version 3**. See [LICENSE](LICENSE).

Sega, Genesis, Mega Drive, Sega CD, Mega-CD, 32X, Game Gear and Master System
are trademarks of Sega Corporation. GenX is not affiliated with or endorsed by
Sega. Use GenX only with games and BIOS files you own.
