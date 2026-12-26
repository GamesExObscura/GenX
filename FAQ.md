# GenX FAQ

- [Getting started](#getting-started)
- [Games and BIOS files](#games-and-bios-files)
- [Controls](#controls)
- [Netplay](#netplay)
- [Saves](#saves)
- [Problems](#problems)
- [About the project](#about-the-project)

---

## Getting started

### Windows says "Windows protected your PC" when I run genx.exe

Windows shows this for any program that isn't signed with a paid code-signing
certificate, and GenX isn't. Click **More info → Run anyway**.

Some antivirus programs also flag unsigned emulators for the same reason. If
you'd rather not trust a downloaded exe, the full source is in this repository
and you can [build it yourself](README.md#building-from-source).

### What do I need to run it?

- 64-bit Windows 10 or 11.
- Nothing else for the release download. Unzip it and run `genx.exe`.

If you build GenX yourself with the default settings and get *"MSVCP140.dll was
not found"*, install Microsoft's
[Visual C++ Redistributable (x64)](https://aka.ms/vs/17/release/vc_redist.x64.exe),
or build with the static runtime option shown in the README.

### Does it run on Linux or macOS?

Not natively. GenX is built directly on the Windows APIs. Wine may work, but it
hasn't been tested.

### A 32X game runs slowly

The 32X has two SH-2 processors on top of a whole Genesis, which makes it the
heaviest system GenX emulates. Turn on **View → FPS counter** to check. A fast
desktop CPU holds full speed; an older laptop may not.

## Games and BIOS files

### Where do I get games and BIOS files?

GenX doesn't include or link to any, and the project can't help you find them.
Use dumps of cartridges, discs and consoles you own.

### Which BIOS files do I need?

| System | BIOS |
|---|---|
| Genesis / Mega Drive | None |
| Game Gear / Master System | None |
| 32X | Optional. GenX has its own start-up code. |
| Sega CD / Mega-CD | **Required**, one per region |

**Master System:** if you have a BIOS file with a game built in, such as Alex
Kidd in Miracle World, Hang On & Safari Hunt or Sonic The Hedgehog, open it like
a game.

**32X:**
- To use the real 32X BIOS, put all three files in one folder and choose it in
  **Configure → BIOS**.
- GenX recognises the files by size, so their names don't matter:
  - 256 bytes: Genesis
  - 2,048 bytes: master SH-2
  - 1,024 bytes: slave SH-2

**Sega CD:**
- A disc only boots with the BIOS for its own region: a USA disc needs a USA
  BIOS, and so on.
- If no folder is set in **Configure → BIOS**, GenX looks for a BIOS folder
  near your games.

### My Sega CD game won't start

Go through these in order:

1. **Open the `.cue` file, not a `.bin`.** The `.cue` lists every track. A
   lone `.bin` only holds the data track, so the music is lost.
2. **Check the BIOS region.** **Configure → BIOS** shows which file each region
   will boot from.
3. **Try the US v2.21 BIOS.** It's the most tested version.
4. **Check the file names.** If the disc came as several `.bin` files, keep
   them together and named as the `.cue` expects. GenX tries to match renamed
   files, but it can only guess.

### Sega CD 32X games won't start

Sega CD 32X discs include Night Trap, Corpse Killer, Supreme Warrior, Slam
City and Fahrenheit's second disc. They need the real 32X BIOS as well as the
Sega CD BIOS. Set both folders in **Configure → BIOS**. Without the 32X BIOS,
GenX runs the disc on a Sega CD with no 32X, and the game shows its own "this
game requires a 32X" message.

### Fahrenheit or Surgical Strike asks for the 32X disc

Some Sega CD discs check for a 32X. If they find one, they ask for their 32X
disc instead of playing:
- Fahrenheit's first disc says "Please press Start and insert disc 2".
- Surgical Strike asks which version you want.

To play the Sega CD version, untick **Sega CD → 32X plugged in**. The game
restarts as it would on a Sega CD with no 32X attached. This happens
automatically when GenX has no 32X BIOS.

You don't need a ROM hack for this. If you do use the Fahrenheit hack from
romhacking.net, apply it at the offset for your file type:
- `0x796` for a `.bin` from a `.bin`/`.cue` set.
- `0x786` for an `.iso`.

Patching a `.bin` at `0x786` damages the disc's security code. The BIOS then
treats the disc as a music CD and opens the CD player. A real Sega CD does the
same. That hack is written for Fahrenheit only; Surgical Strike's code at
those offsets is different.

### What file types can I open?

| System | File types |
|---|---|
| Genesis / Mega Drive | `.md`, `.gen`, `.smd`, `.bin`, `.zip` |
| 32X | `.32x`, `.bin`, `.zip` |
| Sega CD | `.cue` (with its `.bin` files), `.iso`, `.chd`, or a real disc in your PC's CD/DVD drive |
| Game Gear / Master System | `.gg`, `.sms`, `.zip` |

### Can I play my real Sega CD discs?

Yes, if your PC has a CD or DVD drive (a USB one works too). Put the disc in,
then choose **File → Open ROM → Sega CD from drive** and pick the drive.

- GenX reads the game and its CD music straight from the disc, and reads
  ahead while you play so the drive keeps up.
- You still need the Sega CD BIOS for the disc's region.
- **Changing discs:** for a game with more than one disc, use
  **Sega CD → Swap to disc in drive**, or just put the next disc in the drive.
  GenX swaps it in as a real Sega CD would.
- A disc in a drive gets its own save states, named after the game's title.
  They aren't shared with save states from an image of the same game.
- From the command line or a front end, `genx.exe E:\` starts the disc in
  drive E:.

## Controls

### How do I set up a controller?

1. Open **Emulation → Configure → Input**.
2. Pick the controller type: 3 button, 6 button, Justifier, Menacer or Miracle
   Piano.
3. Pick the device: Keyboard, XInput, DirectInput or Automatic.
   - Automatic uses whatever is plugged in: an Xbox-style pad first, then any
     other pad, then the keyboard. The line under the picture names the
     controller it picked, such as Xbox controller, DualSense or Switch Pro
     Controller. New installs start player 1 on it.
   - XInput covers Xbox-style pads, including most modern controllers.
   - DirectInput covers older or unusual pads, and PlayStation and Switch
     pads with no extra software. A DualShock 4 or DualSense is recognised
     and gets its buttons laid out like an Xbox pad's: A, B and C on Square,
     Cross and Circle, Start on Options. A Switch Pro Controller gets the
     same places: A, B and C on Y, B and A, Start on Plus.
   - A Switch Pro Controller keeps working when a program built on SDL (Steam
     and many emulators are) has switched it into a mode Windows can't read.
     GenX reads the pad directly then, without changing anything on it.
4. Click a button's box and press what you want for it. Right-click a box to
   clear it.
5. **Save as…** keeps the setup as a profile, so you can switch back to it
   later.

### A game thinks there's a second player

Port 2 has a controller only when player 2 has one. Player 2 needs a gamepad
selected, or at least one button set on the keyboard. Otherwise GenX leaves
port 2 empty, like a console with one controller, and sports games give the
other team to the computer. If a game waits for player 2, check the player 2
settings in **Configure → Input**.

### My controller isn't detected, or it stopped responding

- **Check the status line.** Under the controller picture, the Input tab shows
  "Controller N: connected" or "not found". If it says not found, try the
  other device type (XInput or DirectInput), or Automatic.
- **Check other programs.** Steam Input, DS4Windows and similar tools can take
  a controller over or move it to a different slot. GenX follows a pad that
  reappears in a new slot, but closing those tools rules them out.
- **Write a diagnostic log.** If nothing works at all, press **Ctrl+L**. The
  log names which window had your key presses and what happened to the last
  16 of them.

### Esc closed GenX

**Esc** is the default Quit hotkey. You can rebind or clear it in **Configure →
Hotkeys**. Every hotkey can be changed there, and **Restore defaults** puts
them back.

### A keyboard key does something I didn't bind

- **Hotkeys come first.** Every default hotkey is listed in the README. A key
  used by a hotkey won't reach the game.
- **Plain number keys load save states.** Keys 1 to 0 load states 1 to 10, and
  Shift plus a number saves.
- **Gamepad players don't use keyboard keys.** If a player is set to a
  gamepad, only the gamepad's buttons control that player.

### How do the light guns work?

You aim with the mouse in both cases. Trigger and reload can be any mouse
button or key.

**Menacer:**
- Always plugs into port 2, as the real receiver did.
- Most Menacer games draw their own crosshair. For those that do not, such as
  Mad Dog McCree, GenX draws one.

**Justifier:**
- Shows its own crosshair.
- For two players, set both players to Justifier. Each player gets their own
  mouse, claimed in the order the mice are first moved.
- **Emulation → Re-pair light guns** starts the claiming over.

### How do I play two-player Game Gear games?

**Multiplayer → Gear Link** opens a second Game Gear beside the first, joined
by the link cable, with both running the same game.

Each console takes its own controller. **Multiplayer → Show both consoles /
Show console 1 only / Show console 2 only** chooses which consoles are on
screen.

### Can I use cheats?

Yes. **Cheats → Cheat codes** accepts Game Genie and Pro Action Replay codes
for the Genesis, 32X, Game Gear and Master System, and Action Replay codes for
the Sega CD. Type them as they're published:

| Device | Genesis / 32X / Sega CD | Master System / Game Gear |
|---|---|---|
| Game Genie | `ABCD-EFGH` | `00A-000` or `00A-000-000` |
| Pro Action Replay | `FFxxxx:VVVV` or `FFxxxx:VV` | `00AA-AAVV` |

Action Replay codes that change RAM, such as lives or energy, are written
again every frame, the way the real device does it. Codes are saved, and you
can show only the ones for the loaded game.

A Game Genie code changes a cartridge, so it does nothing in a Sega CD game.

### Can I load a whole file of cheats?

Yes. With the game running, open **Cheats → Cheat codes** and press **Import
a cheat file...**. GenX reads `.cht` files, the kind RetroArch uses. The codes
are added to the loaded game, normally switched off; tick the ones you want.

GenX does not come with cheat files. A large free collection is the
[libretro database](https://github.com/libretro/libretro-database/tree/master/cht),
made by its contributors and shared under CC BY-SA 4.0. If you have RetroArch,
you probably have it already, in RetroArch's `cheats` folder.

Some codes are left out, and GenX says how many: those that need a value filled
in by hand (they contain `??` or `XX`), and those for another console.

### What do I do with the X-Terminator?

The X-Terminator is a Game Gear cheat device that a game cartridge plugs
into. If you have its image, open it like any Game Gear game: GenX asks which
game is plugged into it, then shows the device's own screen, where you type
up to six codes and press Start to play. The three **Cheats → X-Terminator:**
items change the game, set the switch on its side (ACTION = codes on,
NORMAL = off) and press its RESET button, which brings its screen back
mid-game for the code search. Its codes are `00VVLLHH`: value, then the
address with the low byte first, so `0045D0D2` is the same as the Action
Replay code `00D2-D045`.

### How do fast forward, rewind and turbo work?

Hold the hotkey for each:

| Action | Default key |
|---|---|
| Fast forward | `.` |
| Rewind | `,` |
| Turbo (auto-fire) | `/` |

### Can I use hotkeys from my controller?

Yes. In **Configure → Hotkeys**, select an action, press **Assign** and press
a button on player 1's controller. XInput and DirectInput controllers both
work.

- **Combos:** hold one button and press another, such as Back + RB. A combo
  doesn't use up a button the game needs. The game still sees the button you
  hold, but not the one you press while holding it.
- **A single button** becomes the hotkey's: the game stops seeing it. GenX
  tells you when that button is also one of the game's.
- Controller hotkeys only work while GenX is the window in front, and not
  while one of its dialogs is open.
- **Clear** removes both the key and the controller binding.

## Netplay

### How do I play with a friend online?

Both players load **the same game file** first.

**Host:**
1. Choose **Multiplayer → Start netplay**.
2. GenX shows your address, the port (47215 by default) and a new passphrase.
3. Send all three to the other player.
4. To play as player 2, tick **I play as player 2**.

**Joiner:**
1. Choose **Multiplayer → Join netplay**.
2. Enter the host's address, port and passphrase.

**Input delay:**
- The input delay is in frames, from 1 to 20. The default is 4.
- Raise it if the game stutters, or lower it for sharper controls on a good
  connection.

**Game Gear:** both players open **Multiplayer → Gear Link** with the same game
first. Then one player starts netplay and the other joins, and each of you
plays your own console.

### It won't connect

- **On the same network:** use the local address the host's dialog shows.
- **Over the internet:** the host's router must forward **TCP port 47215** (or
  whichever port you chose) to the host's PC. If you'd rather not touch the
  router, a virtual LAN tool that puts both PCs on one private network works
  too. Examples are Tailscale, ZeroTier and Radmin VPN.
- **Firewall:** allow GenX through Windows Firewall when it asks, on the host.
- **Matching files:** both players need the same game file. For Sega CD and
  32X games, they also need the same BIOS. GenX refuses to connect if they
  differ.

### Is netplay safe?

Here is what netplay does and doesn't do:

- **No passphrase, no session.** Nothing gets in without it. GenX makes a new
  passphrase for every session it hosts.
- **The connection is encrypted** with AES-256-GCM, using a key made from the
  passphrase.
- **Incoming game states are checked first.** When you join, you receive the
  host's game state. GenX checks its sizes and value ranges before using it,
  and save-state files from anyone get the same checks. That code was tested
  by feeding it thousands of deliberately broken states.
- **GenX never runs anything it receives.** Only the game state and button
  presses travel between players.

As with any online game, only share your passphrase with the person you're
playing with.

### Will joining a game overwrite my saves?

No. While you're joined you play on the host's save data, and your own comes
back when the session ends.

### The two games drift apart (desync)

Netplay keeps both PCs in lockstep, so drift means something differs between
the two ends:

- Both players should run **the same GenX release**.
- Both should use the same game file and, for Sega CD and 32X, the same BIOS.

If it still drifts, open an issue with the game name and roughly when it
happened.

## Saves

### Where are my saves, save states and settings?

Everything is in `%APPDATA%\GenX`. **File → Open GenX folder** takes you there.

In portable mode, everything is in the `User` folder next to `genx.exe`
instead. Portable mode is on whenever that folder exists.

| Folder or file | What it holds |
|---|---|
| `saves\` | In-game battery saves (`.srm`, `.eep`) and Sega CD backup RAM (`.brm`, one per region) |
| `states\` | Save states, 10 slots per game |
| `profiles\` | Controller profiles |
| `logs\` | Diagnostic logs |
| `settings.txt` | Your settings, as plain text |

To keep battery saves somewhere else, set a save folder in **Configure →
General**. That's useful for sharing them with another emulator.

### Why do all my Sega CD games share one save file?

Because the real console works that way. The Sega CD's backup memory is inside
the console, and every game saves into it. GenX keeps one backup file per
region, so the BIOS's memory manager shows all of them together, just like the
hardware.

## Problems

### How do I report a bug?

Open an [issue](https://github.com/GamesExObscura/GenX/issues) and include:

- The game, its region, and the file type (`.cue`, `.chd`, `.zip` and so on).
- What you expected and what happened, plus a screenshot if it's visual.
- A diagnostic log. Press **Ctrl+L** after the problem appears, then attach the
  newest file from **File → Open log folder**.

**Check the log before posting it.** It includes file paths from your PC,
which may contain your Windows user name.

### A game stops on a black screen or a region message, or runs at the wrong speed

Some cartridges, homebrew especially, only work on one kind of console. A
European game may need a 50 Hz console, for example. GenX picks the console
from the cartridge, and knows the European games that need one. For anything
else, choose it yourself in **Emulation → Region**: USA (60 Hz), Europe
(50 Hz) or Japan (60 Hz). The game restarts on the new console, and the choice
stays until you set it back to **Automatic**. Sega CD discs always use their
BIOS's region.

### The picture looks blurry, or too sharp

Try these View menu options:

- **View → Pixel smoothing** switches between smooth scaling and sharp pixels.
- **View → 1x–4x** sets the window size.
- **View → CRT filter** adds scanlines.

## About the project

### Why build GenX?

Games Ex Obscura is about game preservation, and about making every game
playable. GenX is part of that. I wanted to build a new open-source Sega
emulator for Windows that could match the capabilities of others out there,
such as Kega Fusion, and give the community one place to build on it and
improve it. Most of all, I want fans to be able to play their favorite games,
preserve them, rekindle those memories from childhood and pass them on.

— Games Ex Obscura (Geo)

### Does GenX contain code from other emulators?

No. GenX was written from scratch. Other open-source emulators were read as
references for how the hardware behaves, and the source comments say where a
fact was checked against one. The [credits](README.md#credits) name them.

### Why does the code say "Mercury"?

Mercury was the project's working name. The emulation library kept it, and
only the program you run is called GenX.

### What license is GenX under?

The GNU General Public License, version 3. You can use, study, share and modify
GenX. If you distribute a modified version, it has to stay under the same
license, with its source available. See [LICENSE](LICENSE).
