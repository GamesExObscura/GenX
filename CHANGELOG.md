# Changelog

## v1.2.3 (2026-12-30)

### Changed

- **Netplay needs both players on 1.2.3.**

### Fixed

- **Virtua Fighter Animation** (Game Gear, issue #91): in the **Large** and
  **Realtime** sizes the fighters were broken up into loose pieces. The game
  draws them with double-size sprites, which GenX did not do on the Game Gear
  and Master System.
- The same fault in five more Game Gear games: the title logos of **X-Men**,
  **X-Men: Gamemaster's Legacy** and **X-Men: Mojo World**, the status bar in
  **Earthworm Jim**, and the menu highlight in **NBA Jam**.

## v1.2.2 (2026-12-28)

### Fixed

- **Sega CD and 32X games: sound effects were drowned out by the music**
  (reported in issue #90, in Popful Mail). Sound from the disc, from the Sega
  CD's own sound chip and from the 32X was mixed about four times too loud
  against the Genesis's sound chips, where many games keep their effects. Now
  the two sides are in balance in all of these games.
- **Ten 32X games were much too quiet**, among them Virtua Racing Deluxe, NFL
  Quarterback Club, Pitfall and BC Racers. They play everything on the
  Genesis's own sound chips, and v1.2.1 turned those up less with a 32X than
  without. They are now as loud as Genesis games. 32X games that do use the
  32X's sound are up to 4 dB quieter than in v1.2.1.
- Recordings (**Tools**) of Sega CD and 32X games have the new balance too, and
  are quieter than before. Genesis cartridges sound as before.

## v1.2.1 (2026-12-26)

### Added

- **Cheat codes for Sega CD and 32X games** (issue #90). 32X cartridges take
  Game Genie and Action Replay codes like any Genesis cartridge. Sega CD games
  take Action Replay codes, and the codes can also reach the Sega CD's own
  memory (`000000`-`07FFFF` and `200000`-`23FFFF`), where many of its games
  keep their lives and energy.
- **Cheat files** (issue #80). **Cheats → Cheat codes → Import a cheat
  file...** reads the `.cht` files that RetroArch and others use and adds their
  codes for the loaded game with their descriptions, switched off unless the
  file says otherwise. Codes of several parts stay together and are switched
  on and off as one. GenX says
  how many codes it left out and why. It does not come with any cheat files.

### Changed

- **Genesis, Sega CD and 32X games are louder** (issue #79). They were far
  quieter than Game Gear and Master System games. The loudest moments are held
  just under the limit instead of being cut off, so nothing distorts. If you
  had turned GenX up in the Windows volume mixer to make up for it, turn it
  down again first. Game Gear and Master System games sound as before.
- Several codes can be selected at once in the cheat list, to remove them or to
  use them for the loaded game.
- Netplay needs both players on this version.

### Fixed

- **Sonic Robo Blast 32X v0.2a** stopped on a red screen (issue #81). It adds
  up its own ROM first, and GenX had the cartridge's save memory lying over part
  of it. Save memory that shares its place with ROM now starts switched off, as
  on a real cartridge, for games that switch it themselves.
- **Master System BIOS files with a built-in game start it** (issues #85, #86
  and #87): Hang On & Safari Hunt, Sonic The Hedgehog and Alex Kidd in Miracle
  World stopped at "software error" or at the Sega screen. A BIOS first looks
  for a cartridge, and GenX showed it its own file in the cartridge slot. A
  BIOS without a game now shows its "insert a cartridge" screen.
- **The Best Game Collection** by Hi-Com, the Korean 3-in-1, 8-in-1 and their
  sister cartridges (issues #88 and #89): the games crashed or were missing
  from the menu. Their way of switching between games is now supported.
- **Hang On** could not be started from the Hang On & Safari Hunt cartridge or
  BIOS, because GenX plugs the Light Phaser in for Safari Hunt and the pad did
  nothing beside it. Now the pad's directions and button 2 work next to the
  gun.
- **Corpse Killer (32X CD)** stayed black after the Sega screen whenever a
  Menacer was plugged in (issue #82), which GenX does by itself for this game.
  The 32X announces that it is ready with a short message; reading the gun kept
  the console busy just long enough to miss it.
- **Menacer shots landed beside the pointer** (issue #83). Corpse Killer was off
  by half a screen, so its gun looked as if it did not work at all. Each
  Menacer game reads the gun in its own way, and GenX now knows how for Corpse
  Killer, Crime Patrol, Mad Dog McCree, Mad Dog II, Who Shot Johnny Rock?, the
  Menacer 6-Game Cartridge and T2: The Arcade Game. A save state made
  after calibrating the gun inside a game keeps that calibration, so do it
  again there. In the 32X version of Corpse Killer the sight stops a little
  short of the right edge of the picture; that is in the game itself.

## v1.2.0 (2026-12-24)

### Added

- **The HeartBeat Catalyst exercise box** (issue #71), so **Outback Joey**,
  **Outworld 2375 A.D.** and the Catalyst versions of **NHLPA Hockey** and
  **PGA Tour Golf II** start and can be played; they were a black screen
  before. The real box sat between the console and an exercise bike, with a
  clip for the player's pulse, and the pad plugged into it. GenX plugs it in
  by itself for these four games, and the pad stands in for the bike:
  **Y** pedals faster, **X** slower, **Z** raises the pulse and **Mode**
  lowers it (S, A, D and Tab on the keyboard). The pedals keep turning at the
  speed they are left at, the pulse follows the work, and the title bar shows
  both while they change. In the menus, A accepts. If player 1 has a
  three-button pad, GenX uses a six-button one while the game runs and puts
  the old choice back afterwards.
  The box has its own memory, shared by the four games: a player made in
  Outback Joey is there in Outworld 2375 A.D. too. It is kept in
  `HeartBeat Catalyst.sav` with the Genesis saves, and its clock keeps time
  while GenX is closed. How the box talks was worked out from the games
  themselves; no real one was available to compare with, so how fast the
  speed and pulse change is GenX's own choice. Netplay works, with both
  sides on this version.
- **Four players on one console, with Sega's Team Player adapter** (issue
  #70). Set up a controller or keys for player 3 or 4 under **Configure →
  Input → Players 3 and 4...** and GenX plugs the adapter in when a game that
  was made for it starts or is reset: Gauntlet IV, Mega Bomberman, NBA Jam,
  NBA Action, Columns III, ATP Tour Championship Tennis, NFL Quarterback Club
  and about thirty more, on cartridge, 32X and Sega CD. It goes in the port
  the game expects, which is port 1 for nearly all of them. Other games never
  see it. **Emulation → Team Player adapter** can unplug it or put it in a
  port by hand.
  A save state puts the adapter back the way it was when the state was made,
  because many games look for it only once, at power-on.
  Electronic Arts' older sports games use EA's own 4 Way Play adapter, which
  is a different device and is not covered. Netplay is still two players.

### Fixed

- **5-in-1 Megadrive Portable** (issue #66) and **Super 15-in-1** (issue
  #67) only started their first game (Tiny Toon Adventures and Shove It!);
  every other choice went back to the menu. These multicarts switch games
  with a register on the cartridge: the menu writes to an address from
  $A13000 up, and the address says where in the ROM the chosen game is.
  GenX now has that register for these two carts, and every entry on both
  menus starts its game. The console's RESET button goes back to the menu,
  which is how such boards usually behave; that part is not checked on a
  real cartridge.
- **Squirrel King (Taiwan)** (issue #68): as soon as a game started, the
  squirrel jumped by itself, fell through the floor and lost a life, over
  and over. The cartridge has a small chip that gives back the byte last
  written to it, and the game uses it to set the stage number when it
  starts up; with no chip the stage number came out as -1, and the game
  read the wrong level data. GenX now has that chip for this cartridge, and
  the game plays normally.
- **The King of Fighters '99 (Taiwan)** (issue #69): a black screen from
  power-on. The cartridge checks one of its own chips before the game
  starts; GenX did not answer, so the game showed an error for a moment and
  then crashed. GenX now gives this cartridge the answer it looks for, and
  it goes through the intro, title, team select and fights normally.
- **Star Odyssey** (issue #72) was a black screen. Its cartridge has its own
  way of switching ROM banks and of turning its save memory on, and the game
  uses both in its very first instructions. GenX now has that board: the
  intro, title, menus and game run, and its three save slots are kept in a
  save file like any other game's.
- **Earth Defense** (issue #74) stopped on its second screen, the picture of
  the fighter. It is on Realtec's board, like Whac-a-Critter: a small program
  at the end of the ROM runs first and leaves a value in memory that the game
  waits for. GenX only looked for that board in ROMs with no header, and this
  one has a header. The game now starts and plays. It also showed that GenX
  answered the video chip at one address only, where a real console repeats
  it over a whole range: the game turns off a layer through one of the
  repeats, and without it the title stayed on the screen during the stages.
- **FA Tetris (Korea)** for the Master System (issue #77) was a black screen.
  It is a 32KB cartridge with no bank switching, and it clears the memory up
  to the very end when it starts, where bigger cartridges have their bank
  registers. GenX took that as an order to switch and swapped out half of the
  game. Cartridges of 32KB and less now keep their ROM where it is.
- **Gunfight 3 in 1 (Taiwan)** (issue #78) went black after a few stages:
  Gopher at stage 2 and Terminator at stage 3. Falling Star never dropped a
  star, and any of the three could freeze after a long time. The cartridge
  checks a protection chip at each of those points; GenX now gives the answers
  the game wants. The 512KB dump of the same cartridge, a black screen until
  now, works as well.
- **NBA Jam** never got past its opening logos: the screen went black and
  stayed black. Its save chip answers on a different line from the ones in
  other cartridges, and the game waits for that answer before its title
  screen. It now plays, with its records saved, and takes four players with
  the Team Player adapter.
- **NHL 98** showed the wrong teams with broken pictures on Team Select and
  went to a black screen after it. The cartridge has save memory that its
  header doesn't mention; with it, the game plays and saves.
- **Games that never got into play.** GenX was checked up to now by comparing
  each version with the one before, which cannot find a game that never
  worked. Every game is now also run by itself, with buttons pressed, and
  looked at. These were broken in every version so far:
  - **3 Ninjas Kick Back**: a black screen after choosing a player.
  - **Bram Stoker's Dracula**: a still picture with music, and no player.
  - **Gargoyles**: the first level stayed black and all lives were lost.
  - **Shadow of the Beast II**: only the top quarter of the levels was drawn.
  - **Wheel of Fortune**: no pointer, so the first question could not be
    answered.
  - **Zany Golf**: hung when asking which controller to use. This was a fault
    in the 68000: a borrow was lost when taking a number apart in pieces.
- **Broken lines, bars and roads in many games.** The video chip can interrupt
  the game on a chosen line so that it can change colours or scrolling
  partway down the picture. GenX did this one line late and took the scroll
  one line early. In most games the two cancelled out; in the rest something
  was wrong in every version so far:
  - Stripes in the sky of **OutRun**, and broken roads in **Road Rash II**,
    **Road Rash 3**, **Skitchin'** and **Outlander**.
  - Torn or misplaced menus in **NBA Live 95**, **96** and **97** and
    **FIFA 95**, **96** and **97**, and the pause menu of **FIFA
    International Soccer**.
  - Stray lines or bands of wrong colour in **Bonanza Bros.**, **Burning
    Force**, **Dashin' Desperadoes**, **Deadly Moves**, **Jennifer Capriati
    Tennis**, **The Lawnmower Man**, **Marvel Land**, **Mighty Morphin Power
    Rangers**, **NBA Live 98**, **Newman Haas Indy Car**, **Pro
    Quarterback**, **Samurai Shodown**, **Shadow of the Beast** and **Shadow
    of the Beast II**.
  - On the Sega CD: **Road Rash** had no road at all, and the title and menu
    of **BC Racers**, the colours of **Shadow of the Beast II** and the score
    of **Stellar-Fire** were wrong.
- **Dark Wizard** (Sega CD): the title menu could stop answering, on some
  starts and not on others. The disc's two processors take turns at a shared
  mailbox, and reads by the sound processor could upset their order, so that
  one missed the other's answer. Any other disc could have been hit by the
  same fault.
- **Fahrenheit** (Sega CD and 32X), and any disc put in at the console's own
  screen: with the CD tray open, START closed it and the console opened it
  again instead of starting the disc. Fahrenheit opens the tray to ask for its
  second disc, so its 32X version could not be reached that way. This broke in
  1.1.8.
- **Heart of the Alien** (Sega CD) could stop on a black screen when START was
  pressed at the console's own title screen. It reads a register of which a
  console drives only one bit, and the rest is left over from the program
  itself; GenX took that from an empty cartridge slot instead.
- **Sol-Deace** had a black band across the Earth in its opening and a gap in
  its title. It writes to the video chip faster than the chip can store, and
  a console makes it wait.
- **32X games without the BIOS files.** Motocross Championship, Tempo and
  Toughman Contest were a black screen, World Series Baseball went black and
  Shadow Squadron froze, unless the three BIOS files were there. GenX starts
  the machine by itself when they are not, and did it much faster than the
  real one, before the games were ready for it. It now takes as long.
- **NBA Jam Tournament Edition for the 32X** stayed on a black screen after
  its first pictures, with or without the BIOS files. It now plays and saves.
- **NFL Quarterback Club for the 32X** had streaks across the top of its
  menus where the logo belongs. The 32X's picture is now laid correctly over
  a Genesis screen that is 256 dots wide instead of 320.
- **Saved games.**
  - Cartridges that save on a small chip instead of battery memory got
    their data back damaged or not at all: Evander Holyfield's Boxing,
    Greatest Heavyweights, Wonder Boy in Monster World, Sports Talk
    Baseball, Rings of Power, NHLPA Hockey 93, the '93 John Madden games,
    Bill Walsh College Football, NFL Quarterback Club and Quarterback Club
    96, NBA Jam Tournament Edition, Frank Thomas Baseball and College Slam,
    and on the 32X NBA Jam Tournament Edition and NFL Quarterback Club.
    Each now has the right chip, connected the way its cartridge does it.
    Their saves are kept in a file ending in `.eep`, the bare contents of
    the chip, instead of `.srm`. The two 32X games have "(32X)" in the name,
    so that they and the Genesis versions don't overwrite each other's save.
  - **Sonic 3 & Knuckles** as one cartridge never saved.
  - Cartridges whose header says nothing about their save memory, or not
    all of it, now have it: Starflight, Buck Rogers, Barkley Shut Up and Jam
    2 and Jack Nicklaus' Power Challenge Golf among them.
  - Pressing RESET wiped the save chip, and starting another game without
    closing GenX could carry the last game's save memory over into it.
  - Save states from earlier versions still load in the games with the larger
    chips. Those versions didn't know the chip, so the save in it stays as it
    is.

### Changed

- **Save states are version 14**, which adds Squirrel King's chip and what is
  waiting to be written to the video memory. Older states still load. Netplay
  needs both players on this version.

## v1.1.9 (2026-12-20)

### Fixed

- **Soul Blade (Taiwan)** (issue #53) froze on "FIGHT!" at the start of the
  first round. The cartridge has a protection chip that the game checks while
  setting up the fight; with no answer, the game took a wrong turn and stopped.
  GenX now gives the chip's answers for this cartridge, and the fights play.
- **Super Bubble Bobble (Taiwan)** (issue #54) never left its first screen.
  It checks two answers from a protection chip before the title; GenX now
  gives them, and the title, player select and game follow.
- **Top Fighter 2000 MK VIII, Mulan and Gunfight 3 in 1 (Taiwan)** (issues
  #55, #56, #57) went to a black screen. The three share a cartridge board
  with a bank register: the game writes a value anywhere from $700000 up,
  and while it is set, the cartridge serves a different part of the ROM.
  GenX now has that register for these carts. Top Fighter also checks a
  protection chip five times (title, player select, every fight), and GenX
  gives those answers. Top Fighter plays its fights, Mulan starts a new game
  and Gunfight reaches its game select and plays.
- **Sega Art Tool** (issue #59) would not load ("not a recognisable Mega
  Drive image"). It has no header and starts at $0000C0, where a normal
  cartridge keeps its header. GenX now accepts such an image when its
  exception vectors point into it, and only after every usual test has
  failed, so nothing that loaded before is affected. It shows its title
  screen and then waits for the development hardware it was made to talk
  to over the console's third (EXT) port, as on a real console with nothing
  plugged in there.
- **3-in-1 Flashback - World Champ. Soccer - Tecmo World Cup 92** and
  **3-in-1 Road Rash - Ms. Pac-Man - Block Out** (issue #61) only ever
  started their first game. These cartridges have no menu: the console's
  RESET button moves on to the next game, and turning the power off and on
  starts over at the first. Flashback is followed by World Championship
  Soccer and then Tecmo World Cup '92; Road Rash by Block Out and then
  Ms. Pac-Man. In GenX that is Emulation > Soft Reset (Ctrl+R) for the next
  game and Hard Reset (Ctrl+Shift+R) for the first. This is worked out from
  the cartridge images (MAME treats both carts the same way), not checked on
  real ones, and the order of the second and third games is not known for
  certain.
- **4 PAK All Action (Australia)** (issue #63) went back to its own menu
  whichever game was picked. The cartridge pages its games in with its own
  registers at $3FFE, $7FFF and $BFFF instead of the usual $FFFD-$FFFF, and
  starts each game at $0000 in that game's own bank. GenX now has that board
  for this cartridge. Adventure Kid, Power Block, Twin Mouse and Cave Dude all
  start and play. At Power Block's "PUSH START", press button 1: Start is the
  Master System's PAUSE button, and this game's own pause code leaves the
  console's interrupts off, so it stops for good (as it would on a console).
- **X-Terminator (Japan) (v2.1)** (issue #62) showed only a black screen. It
  is not a game but a Game Gear cheat device: a game cartridge plugs into its
  top, and its own screen comes first - six codes to type in, and a search for
  new ones - before it starts the game. GenX now has the device. Opening its
  file asks which game is plugged into it (Cancel leaves it empty), and the
  Cheats menu has three new items: **X-Terminator: game plugged in...**
  changes the game, **X-Terminator: switch on ACTION (codes on)** is the
  switch on its side (off = NORMAL, the game runs untouched), and
  **X-Terminator: RESET button** brings its screen back with the game's
  memory as it is, for the code search (GenX holds the button down until the
  device answers, so a press while the game is loading is not lost). On its
  code screen, button 1 and button 2 change a digit, left and right move
  along the code, up and down pick the code line, and Start goes on. A code
  is 8 digits: "00", the value, then the address with the low byte first -
  0045D0D2 writes $45 to $D2D0. The game keeps its own battery save; its
  save states and cheat list are kept apart from the game's own ("<game>
  (X-Terminator)"), and netplay does not take the device. It is recognised
  by its image: the Japanese v2.1 (tested), and the US v2.1 by the checksum
  MAME lists for it (not tested). GenX does not include either.
- **The window's position and maximized state were not kept** (issue #64).
  The settings were written for the last time after the window had already
  closed, and a closed window has no position and is never maximized - so
  `window_maximized=0` went into the settings file every time, and a window
  that had only been moved was never saved where it was. GenX now notes where
  the window is as it closes, and opens there next time, maximized if it was
  (minimized from maximized counts as maximized). Loading a game, or a game
  changing its picture size, no longer resizes a maximized window; choosing
  View > a scale does bring it down to that size.

### Changed

- **Save states are version 12**, which adds the game a multicart is on.
  Older states still load. Netplay needs both players on this version.

## v1.1.8 (2026-12-09)

### Changed

- **The Sega CD hardware is GenX's own.** The models of the Sega CD's
  graphics chip, PCM sound chip, CD drive and data controller came from
  Genesis Plus GX. They are now GenX's own, written from how the hardware
  behaves; BlastEm and ares were read as references for that, including
  timings measured on real consoles. Every disc in the test library starts
  and plays as it did in 1.1.7, with every Sega CD BIOS tested, and so do
  the Sega CD 32X discs. Some load a moment sooner or later than before.
- **Sega CD save states from 1.1.7 and earlier can't be loaded.** The new
  hardware models keep different state, so GenX turns an older Sega CD save
  state away with a message rather than load it wrongly. Saves made inside
  games (the Sega CD's backup RAM) are not affected, and neither are save
  states of cartridge games.
- **Credits.** The README now names Gearsystem, whose Game Gear link cable
  code GenX's follows, and MAME, and says that the lists of games needing a
  particular region, video timing, mapper or controller come from Genesis
  Plus GX.

## v1.1.7 (2026-12-06)

### Added

- **Hotkeys on a controller** (issue #52). The Hotkeys page only took
  keyboard keys; controllers were never connected to it. Every hotkey can
  now have a button on player 1's controller (XInput or DirectInput) as
  well as a key, shown in a new **Controller** column. Press **Assign**, then
  press a button for a single-button hotkey, or hold one button and press
  another for a combo, so a hotkey doesn't have to take a button away from
  the game. Fast forward, rewind and turbo run while the button is held.
  Play / pause works from the controller while the game is paused, and the
  Open ROM hotkeys work before a game is loaded. Controller hotkeys only
  act while GenX is the window in front. None are set out of the box, and
  a settings file without them is read and saved exactly as before.
- **Switch Pro Controller.** GenX recognises it, names its buttons (B, A, Y,
  X, L, R, ZL, ZR, Minus, Plus, Home, Capture) and gives it a Mega Drive
  layout in the same places as the Xbox and PlayStation ones, with Plus as
  Start. It also works while a program built on SDL is running: such a
  program switches the pad into a mode Windows can't read, and DirectInput
  then sees a pad that never changes. GenX now reads the pad's own reports
  in that mode, without sending the pad anything.
- **Which controller you're on.** Configure → Input names each player's
  controller: Switch Pro Controller, DualSense, DualShock 4, DualShock 3,
  Xbox controller, or what any other pad calls itself.

### Fixed

- **Analog sticks on DirectInput pads.** GenX never set the range of a
  DirectInput pad's axes, so a stick at rest counted as held right and down,
  and left and up never registered.
- **D-pad diagonals on DirectInput pads.** A hat pressed exactly on a
  diagonal counted as neither direction.

## v1.1.6 (2026-11-30)

### Fixed

- **Triple Play Gold Edition and Triple Play 96: the 3 MB dumps load**
  (issue #8). They stayed on a black screen. These cartridges hold 3 MB
  of game, but the console doesn't see it in one piece: the first 2 MB
  come first, then the battery RAM for saves, and the last megabyte comes
  after that. The 4 MB dumps store that picture, with the save RAM's
  contents in the gap, and always worked. The 3 MB dumps store the game's
  three megabytes back to back, so the game couldn't find its last one.
  GenX now lays a 3 MB dump out the way the console sees it, and it plays
  exactly like the 4 MB one.
- **World Series Baseball (Game Gear): the original release loads** (issue
  #14). It stayed on a black screen; only Rev 1 worked. This cartridge
  saves to a small EEPROM chip, not battery RAM. GenX gives the chip to
  the three games that have one by reading the product code in the
  cartridge header, but it read the revision number along with it, so
  only Rev 1 matched. Without the chip the game hangs before the SEGA
  logo. GenX now ignores the revision, so every release of World Series
  Baseball, World Series Baseball '95 and The Majors gets its chip.

## v1.1.5 (2026-11-30)

### Added

- **Emulation → Region** (issue #35). Choose the console a cartridge runs
  on: Automatic (by game, the default), USA (60 Hz), Europe (50 Hz) or
  Japan (60 Hz). This is for homebrew and other cartridges that need a
  console their header doesn't ask for. For example, chaekopan needs a
  50 Hz console. The choice applies to Mega Drive and Master System
  cartridges. A game that's running restarts on the new console, and the
  choice is saved. A Game Gear is always 60 Hz. Sega CD discs keep the
  region their BIOS needs.
- **Pro Action Replay codes** (issue #48), in **Cheats → Cheat codes** next
  to the Game Genie ones. Mega Drive codes are written `FFxxxx:VVVV` (or
  `:VV` for a single byte), and Master System and Game Gear codes
  `00AA-AAVV`. Codes that change RAM, such as lives, energy or time, are
  written again every frame, as the real device does. Codes for cartridge
  addresses patch the game like a Game Genie code. A `00AA-AAVV` code also
  happens to look like a Mega Drive Game Genie code, so GenX reads it for
  whichever console is running. The diagnostic log (**Ctrl+L**) lists the
  RAM codes in force and what each address holds.
- **Korean Master System cartridges** (issues #49, #45). Many Korean
  cartridges switch their banks in their own way, not Sega's, so on the
  Sega mapper they showed broken graphics or nothing at all. GenX now
  recognises 22 such dumps by their contents and gives each its own
  mapper:
  - Janggun-ui Adeul, including the banks it reads bit-reversed;
  - the 128 Hap and Game Mo-eumjip 188 Hap multicarts;
  - the Korean MSX ports (Penguin Adventure, F-1 Spirit, Knightmare II,
    Nemesis, Nemesis 2, Street Master, Wonsiin, Cyborg Z, Super Boy 3);
  - Dodgeball King, Jang Pung II and 3, Sangokushi 3;
  - Street Battle, Street Hero, and the Wonder Kid prototype.

  These are built from the published documentation of the mappers and
  have not yet been tried on the actual cartridges. The Korean Galaxian
  (issue #44) needs no mapper; see below.
- **Master System Sports Pad** (issue #43), the trackball. Move the mouse
  over the picture to roll the ball; the pad's directions roll it too.
  The left and right mouse buttons (or the pad's buttons 1 and 2) are its
  two buttons. GenX plugs it in by itself for Great Ice Hockey, Sports Pad
  Football and Sports Pad Soccer. It can also be chosen from **Emulation →
  Master System controller → Sports Pad**. The diagnostic log (**Ctrl+L**)
  shows what is in port 1. This is built from documentation and has not yet
  been tried with the three games.
- **A Sega CD disc under a cartridge** (issue #28), in **Sega CD → Disc
  under the cartridge**. With a cartridge running, pick a disc. The console
  then starts the cartridge as usual, with the Sega CD attached underneath
  for the cartridge to use. This is how Pier Solar plays its Enhanced
  Soundtrack disc: it finds the Sega CD, starts it, and streams its music
  from the disc in place of the cartridge's own. The BIOS is the one for
  the console's region, from the same folder as for discs. Choosing the
  item again takes the disc out. Both are a restart, as on the console.
  Save states made this way need the same disc under the cartridge to load.
  The diagnostic log (**Ctrl+L**) now has a Sega CD section that says
  which way a disc is in and what the Sega CD is doing.

- **NHL 96: no more black screen after choosing teams** (issue #29). The
  cartridge has battery RAM for its records, but its header doesn't say
  so, and GenX gave it none. Reading its save area back as junk, the game
  ended up with a team number past the end of its team list and stopped on
  its own error screen, which is black. GenX now gives it the battery RAM,
  as it does NBA Live 98. The team logos on Select Team are back too.
- **Pac-Man 2 - The New Adventures: the music is back** (issue #33). The
  title screen had no music, and after the hints screen or the map the
  music never came back. Every time the screen changes, the game clears
  its music data. In GenX that clear was still running when the next frame
  began, so the music code ran on half-cleared data and switched itself
  off. GenX now runs this game's processor with the timing that finishes
  the clear in time, and the music plays throughout.
- **Desert Strike (Master System): Pause brings up the map** (issue #39).
  Pressing Pause froze the game, apart from the odd lucky press. The
  console's Pause button interrupts the processor, and Desert Strike
  ends its pause routine with an instruction (RETI) that, on the real
  processor, switches the game's other interrupts back on. GenX's
  processor left them off, so the game stopped. It now behaves like the
  real chip, and Pause opens the map and resumes every time.
- **F-16 Fighter: the flight is drawn properly** (issue #46). The Master
  System's video chip still has the older display modes of the SG-1000's
  chip, and F-16 Fighter, a conversion of an MSX game, flies in one of
  them. GenX only knew the Master System's own mode, so the cockpit came
  out as stripes. All four older modes are in now, with their sprites
  and fixed colours. The heading tape, altitude ladder, gunsight, enemy
  planes and instrument panel all show.
- **Galaxian (Korea) is no longer a black screen** (issue #44). This Korean
  cartridge draws everything in one of those same older modes, so the
  change above brings up its title screen and the game plays.
- **The Nyan Cat demo is no longer a black screen** (issue #40). It draws in
  another of the older modes, the chunky-pixel Multicolor mode, and now
  animates with its rainbow and stars.
- **Wanted: Light Phaser shots land where you aim** (issue #25). Shots
  counted about nine pixels left of the sight. GenX had Wanted down as
  reading the gun's position earlier than other games, as Gangster Town
  does, following Genesis Plus GX's list. Measured on Wanted's level
  select screen, it reads it like the rest: at the usual setting each
  LEVEL box takes the shots aimed inside it and no others. Gangster
  Town, measured the same way on its name entry screen, keeps its own
  setting.
- **Sonic's Edusoft (prototype) now starts** (issue #38). On a real Master
  System the BIOS runs before the cartridge and leaves the video chip set
  up, with its frame interrupt switched on. This prototype counts on that:
  it waits for its first frame interrupt before setting anything up
  itself. GenX starts cartridges without a BIOS, so the interrupt never
  came and the screen stayed black. GenX now starts this game with the
  video chip as the US/European BIOS v1.3 leaves it, values read off the
  BIOS itself, and it plays.
- **Micro Machines (Game Gear): no more glitchy track when driving up the
  screen** (issue #41). The Game Gear's screen shows the middle 144 lines
  of the picture. In the taller 224-line mode that Micro Machines races in,
  GenX showed lines 16 too high. That put the strip where the game draws
  the next stretch of track, still half-drawn, at the top of the screen.
  The window is now centred, as on a Game Gear. Cosmic Spacehead and the
  two Star Trek games use the same mode and are framed the same way now.
  The Advanced Holodeck Tutorial's opening screen, for one, now shows its
  bottom lines.
- **Pop Breaker: START works on the title screen** (issue #42). The game
  reads the port that holds START and the console's region, and takes the
  press only if the whole port reads zero: START held, on a Japanese
  console. GenX was always an export console and set the port's unused
  low bits, so the game never started. Those bits now read 0, as on the
  console. Pop Breaker, a Japan-only cartridge, now runs on a Japanese
  Game Gear when **Emulation → Region** is on Automatic. Choosing USA or
  Europe there gives an export console, on which it doesn't start.
  Choosing Japan gives a Japanese console for any game.
- **Addams Family Values: the conversation boxes are drawn whole and hold
  still** (issue #36). The boxes are built by switching the picture partway
  down the screen, timed by an interrupt every other line. GenX gave each
  frame one interrupt too many at the start of the blank between frames,
  so every switch came two lines early. The jump to the MORE line cut the
  fifth line of text in half, and the cut wavered by a line from frame to
  frame, which was the flashing. For this game GenX now counts those
  interrupts as Genesis Plus GX does and takes each line's scroll where
  the console does. The fifth line, the MORE and QUIT lines and the top of
  the box are all complete and steady.
- **Whac-a-Critter: no more "This is illegal copy cartridge"** (issue #30).
  The cartridge is on Realtec's board. From power-on the board shows only
  the last 8KB of the ROM, a boot program that puts up the REALTEC logo,
  leaves a value in memory for the game to find, and then switches the
  board over to the game. GenX mapped the ROM straight, so the game started
  without the boot program, didn't find that value and took itself for a
  copy. GenX now emulates the board: the logo, the intro and the game all
  run. The title screen's "PRESS ANY KEY" means the direction pad; the game
  ignores the other buttons there.
- **Rockman X3 (Taiwan): no more "DECODE ERROR"** (issue #27). The
  cartridge carries a protection chip. Before it unpacks itself into
  memory, the game reads the chip, and with no answer it printed DECODE
  ERROR and stopped. GenX now gives this cartridge the chip's answer, and
  the intro, the title, the boss select and the stages all run. Other
  protection checks in the game are already bypassed in the cartridge's
  own code.
- **mona.md.bin loads and paints the Mona Lisa** (issue #34). The 344-byte
  size-coding entry was refused by the loader: GenX wanted at least a full
  512-byte header, and a start address above it. Images that small are
  now accepted when their start-up vectors make sense. Running, it then
  drew noise. The program points the video chip's write address back to
  the start of its picture before each pass, setting only the lower part
  of the address. GenX took the upper part from where the previous pass
  had ended, so every pass after the first landed further up and wrote
  over the screen layout. GenX now keeps that upper part from the last
  full address, as the hardware does, and the painting builds up stroke
  by stroke as it should.

## v1.1.4 (2026-11-15)

### Added

- **Light gun games get their gun by themselves.** Open a Mega Drive or
  Sega CD game made for a light gun and GenX plugs that gun into port 2 for
  as long as the game runs, aimed with the mouse: the Menacer for the Menacer
  6-Game Cartridge, T2: The Arcade Game, Body Count, Corpse Killer, Mad Dog
  McCree, Mad Dog II, Who Shot Johnny Rock?, Crime Patrol, Space Pirates and
  Drug Wars; the Justifier for Lethal Enforcers and Lethal Enforcers II
  (cartridge and CD). Player 1 keeps the pad for the menus. Nothing changes
  if a player has already chosen a gun, and player 2's own controller comes
  back when the game closes. **Emulation → Plug in light guns by game** turns
  it off.
- **A sight for the Sega CD Menacer games that don't draw one.** Mad Dog
  McCree and the other American Laser Games discs, and Corpse Killer, take
  the Menacer but show no crosshair. GenX now draws its own sight for them
  instead of hiding the pointer.
- **Master System Light Phaser and Paddle Control** (issue #5). Light Phaser
  games are aimed with the mouse: the pointer becomes a sight, and the left
  button (or the pad's button 1) pulls the trigger. Paddle games follow the
  mouse left and right across the picture, and the pad's left and right turn
  the knob too; the left button is the paddle's button. GenX plugs in the
  right device by itself for the games that need one: Gangster Town, Safari
  Hunt, Shooting Gallery, Marksman Shooting, Operation Wolf, Rambo III,
  Wanted, Assault City, Laser Ghost, Space Gun, Rescue Mission, Missile
  Defense 3-D and 3-D Gunner with the Phaser; Galactic Protector, Woody Pop,
  Alex Kidd BMX Trial and Megumi Rescue with the paddle. **Emulation →
  Master System controller** chooses something else, for example the pad
  for Hang-On on the Hang-On / Safari Hunt cartridge. Both devices are also
  in player 1's list in **Configure → Input**, with their own pictures and
  binding rows: Trigger on the Phaser; Turn left, Turn right and Button on
  the paddle. Mega Drive games keep player 1's pad whichever is chosen.
- **PlayStation controllers, and controllers found automatically** (issue #6).
  - **DualShock 4 and DualSense pads are recognised** when Windows sees them
    through DirectInput, which is how they arrive with no extra software.
    GenX gives them the same Mega Drive layout as an Xbox pad: A, B and C on
    Square, Cross and Circle; X, Y and Z on L1, Triangle and R1; Start on
    Options; Mode on Share (Create on a DualSense); and the d-pad. The Input
    tab names their buttons as printed (Cross, Circle, L2 and so on) and
    says which pad it found, for example "Controller 1 (DualShock 4)".
  - **A DualShock 3** gets its own layout when it comes through DsHidMini
    in its native (SDF) mode. Through any driver that turns a PlayStation
    pad into an Xbox one, such as DS4Windows, it is simply an Xbox pad.
  - **Bindings you set yourself are never replaced.** The PlayStation layout
    is only applied over GenX's untouched defaults.
  - **New: Automatic in the Input tab's device list.** GenX uses whatever is
    plugged in: an Xbox-style (XInput) pad first, then any other pad, then
    the keyboard when there is none. It switches when a pad is plugged in
    or taken out, and the line under the picture says what it picked. A
    new install starts player 1 on Automatic; existing settings keep the
    device they already have. Two Automatic players never take the same pad.
- **Sega CD → 32X plugged in.** Untick it to run Sega CD discs on a console
  with no 32X attached. Fahrenheit's first disc then plays its Sega CD version
  instead of asking for disc 2, and Surgical Strike skips its "Sega CD or 32X"
  question. The game restarts when you change it. The setting is saved.

### Fixed

- **Pier Solar and the Great Architects now plays, and saves** (issue #7). It
  stopped for good on its opening disclaimer screen. Pier Solar's cartridge is
  WaterMelon's own design: a 64-megabit board with its own bank switching, a
  64 KB save chip, and a copy-protection trick that real cartridges pass and
  plain ROM images fail. GenX now emulates the whole board. The game gets
  past the disclaimer and asks for its language on the first run. It plays,
  and its saves are written to the game's save file like any other
  cartridge's.
- **Trouble Shooter and Decap Attack: the buttons now do what they should**
  (issue #9). C was read as Start and B as A, and the real A and Start buttons
  did nothing. Both games read A and Start a moment after letting go of the
  controller's select line, before the line has risen on real hardware. GenX
  treated the line as risen at once, and now waits for it the way a real
  controller does.
- **Trouble Shooter: the intro's centre portraits are back.** Madison's and
  Crystal's large portraits, with Madison's mouth and Crystal's eyes
  animating, were missing from the middle of the screen. Only those animated
  parts showed, floating between the smaller copies. The intro uses a
  background size real hardware doesn't support, which makes its rows wrap
  around, and GenX didn't wrap them. This also removes a strip of stray
  tiles at the top-left of the court in Barkley Shut Up and Jam!.
- **Madou Monogatari I (Game Gear): no more broken line under Arle's
  picture** (issue #16). In the bedroom scene and others like it, the last
  line of the picture above the text box showed blocks of the wrong graphics.
  The game switches to the text box's sprites partway down the screen, and
  changes the sprite size a moment before it changes which sprites to use. On
  a real Game Gear the size change arrives too late to affect the picture's
  last line. GenX applied it to that line, which drew it with the wrong sprite
  size. GenX now settles each line's sprites just before the line starts, as
  the console does.
- **Stray tiles and wrong scrolling gone in Air Diver, Joe Montana II Sports
  Talk Football, NFL Sports Talk Football '93, World Trophy Soccer and
  TaleSpin.** The Mega Drive's vertical-scroll memory has room for 64 values,
  of which only the first 40 scroll anything. These games write past the
  40th, and GenX wrapped those writes back onto the first columns' scroll
  values. Air Diver's map lost its left edge, the two football games showed
  junk along the top, World Trophy Soccer's "First Round" title was missing,
  and TaleSpin had a black band across the top. The extra writes now go where
  they go on a console, out of sight.
- **No more junk line at the top of Contra: Hard Corps' story screens, or dark
  bar beside Madden NFL 97's score.** These come from how a video memory
  "fill" places its bytes. GenX now places them as the console does, which
  notaz's PD testsuite checks (issue #17).
- **More Mega Drive video and sound-CPU rules from notaz's PD testsuite**
  (issue #17), each checked against the whole library:
  - Setting a video register ends the memory command in progress.
  - The 68000 can't write the sound CPU's memory without first taking its bus.
    Joe & Mac, Cosmic Spacehead, ESWAT, James Pond II and Last Action Hero all
    try to, and their sound now behaves as it does in Genesis Plus GX.
  - The rarely used 128K video memory mode is supported.
- **32X details from the same suite** (issue #17):
  - The 32X's data-request registers keep exactly the bits a console does.
  - When GenX runs a 32X game without the BIOS files, the start-up routine
    games can call at $C0 now does its job.
  - A 32X vertical interrupt that arrives while an SH-2 has it switched off
    waits until the end of the vertical blank. If the SH-2 switches it on
    before then, it gets the interrupt.

  All 30 32X games were checked against these. With both sets of changes, the
  suite's score goes from 20 to 33 of 57 tests.
- **Master System timing now matches the console in FluBBa's VDP Test**
  (issue #3). The test's timing page now passes in full:
  - The H counter (port $7F) keeps its value until something latches it.
  - Writing port $3F latches it, as on a console.
  - It counts in the console's exact pattern.
  - The line interrupt, the line counter's change and the frame-interrupt flag
    land at the same points in the line as on a console.

  A horizontal scroll change made in the last moments of a line now takes
  effect a line later, as on a console, so the test's scroll column is
  straight. Three of the test's sprite checks still differ:
  - Two are quirks of the first-model Master System.
  - The third, the exact moment of the collision flag, needs GenX to draw each
    line later in the line than it does now. Fantastic Dizzy's status bar
    relies on the two matching.

  The test's Game Gear and Mega Drive pages check those consoles, not a Master
  System. Game Gear games are unchanged.
- **The 1536-colour demo shows all its colours** (issue #22). Charles
  MacDonald's TEST1536 showed flat bands of the same few colours instead of
  its smooth gradients. It sends four new colours to the video chip on every
  line, and tells the chip where to read them from only once per frame. On a
  real console, the chip remembers where each transfer stopped, so the next
  one picks up from there. GenX started every transfer from the same place,
  so every line got the same four colours. Copies inside the video memory
  now carry on the same way.
- **Shadow and highlight: no more pictures darkened by mistake** (issue #24).
  In shadow/highlight mode, a pixel stays at full brightness when either
  background plane's tile there has its priority bit set. That counts even
  where the tile is see-through, because the bit belongs to the tile. GenX
  only counted the parts of a tile that were drawn, so things seen through
  the gaps, such as the low-priority sun sprite in the report, came out too
  dark. This changes many screens that use the mode:
  - Brutal: Paws of Fury's name entry is no longer dim all over, and its
    letter cursor shows again.
  - The beans in Dr. Robotnik's Mean Bean Machine's wells are no longer dim.
  - WWF Raw's text boxes are dimmed panels on a normal background again.
  - Arcus Odyssey, Haunting, Skitchin', Vectorman, Ultimate Mortal Kombat 3,
    World Cup USA 94, the World Series Baseball games and about 40 others
    lose dark patches that didn't belong.
- **Back to the Future Part III (Europe) now starts, on the Master System
  and the Mega Drive** (issue #12). Both stayed on a black screen. Both
  versions check for a European 50Hz console and stop if they don't find
  one, and GenX gave them a 60Hz one.
  - **Master System:** GenX can now be a European 50Hz Master System,
    with the 313-line frame and the counter values that go with it. The
    game shows its Image Works logo and title, and plays.
  - **Mega Drive:** the cartridge's header says it runs in every region,
    so GenX picked a US console. It now gets a European one. The USA
    cartridge is unchanged.
  - **Other European games known to need the same now get it too:**
    - Mega Drive: Alisia Dragoon, Brian Lara Cricket, Williams Arcade's
      Greatest Hits, Wiz 'n' Liz, Muhammad Ali Heavyweight Boxing, and
      Radica's Sensible Soccer Plus edition.
    - Master System: The Addams Family, Bram Stoker's Dracula, California
      Games II, Home Alone, Power Strike II, Predator 2, RoboCop 3,
      Sensible Soccer, Shadow of the Beast, Sonic the Hedgehog 2, Space
      Harrier (50Hz version), Taito Chase H.Q., and several Brazilian
      releases.
    - These come from Genesis Plus GX's lists and haven't been tried in
      GenX.
- **50Hz games no longer run 20% fast.** GenX showed every game at 60
  frames a second, including the ones running on a European 50Hz
  console: Fantastic Dizzy, European Mega Drive and Sega CD games, and
  the games above. They ran a fifth too fast. They now run at 50.
- **QuackShot (Rev A): no more black screen** (issue #11). The 512 KB dump of
  this cartridge stores its two ROM chips back to back. The game expects the
  second chip at a higher address, so loaded as-is it never started. GenX now
  rebuilds the layout the game expects, the same as the 1.25 MB dump.
- **Triple Play Gold Edition and Triple Play 96: the Game Setup menu is back**
  (issue #8). The menu showed only its heading and an empty box. These games
  slide the menu into view with a chain of mid-screen interrupts, and they
  count on one extra interrupt that GenX's line counter left out. The chain
  ran one step behind, so the menu never scrolled into place. Both games now
  use the counting rule they need. The credits on the title screen, missing
  for the same reason, are back too.
- **Fantastic Dizzy: no more buzzing in the inventory menu** (issue #20). On
  a real console, the FM sound chip is reset whenever the game resets the
  sound processor. Dizzy does that when the menu opens, which silences the
  music. GenX didn't reset the chip, so a note was left hanging at full volume.
  Other games that reset the sound processor between scenes now cut off their
  old notes at that point too, as on a console.
- **OutRunners: no more white dots in the sky** (issue #23). Every line, the
  game sends the next sky colour to the video chip. On the line after its
  colour list ends, it sends a "read" command and then writes anyway. Real
  hardware ignores that write. GenX stored it in the graphics the sky is
  built from, which put one dot in every 8×8 block of sky. GenX now ignores
  it too. This also removes a stray brown square from the top-left corner of
  Mad Dog II's menu (Sega CD).
- **Toy Story: no more stray line across the floor** (issue #21). A one-pixel
  strip near the bottom of the screen slid against the background. The game
  switches the floor's scrolling partway down the screen, and on real hardware
  the line where it switches still scrolls the old way. GenX switched that line
  too early and read a leftover value for it. Burning Force and Deadly Moves
  switch the same way and now match the hardware on that line too.
- **Combat Cars: no more ghost image in two-player mode** (issue #19). The
  game times its split screen by watching the TV line it's on. In its
  high-resolution two-player mode, the console reports that line in a
  different form, and GenX didn't. The split happened in the wrong place on
  every other frame, so two different pictures were laid over each other.
- **ESPN Sunday Night NFL no longer freezes at the coin toss** (issue #13).
  GenX always plugged a controller into port 2, even when player 2 had no
  buttons set. The game then gave the away team to a second player and
  waited for that player to call heads or tails. Port 2 is now empty unless
  player 2 has a controller or at least one button set in **Configure →
  Input**, as on a console with one controller. The computer then plays the
  away team and calls the toss.
- **Sega CD 32X discs no longer show a black screen without the 32X BIOS.**
  With no 32X BIOS, GenX now runs a disc as on a Sega CD with no 32X. Discs
  that need one (Corpse Killer, Night Trap, Slam City, Supreme Warrior) show
  their own "this game requires a 32X" message, and the status bar says the
  32X BIOS is missing. Fahrenheit's first disc and Surgical Strike play their
  Sega CD versions.

## v1.1.3 (2026-11-11)

### Added

- **Play Sega CD discs from your PC's CD/DVD drive.** Choose **File → Open ROM
  → Sega CD from drive** and pick the drive with the disc in it. GenX reads the
  game and its CD music straight from the disc, with a read-ahead cache so the
  drive's seeks don't hold the game up.
  - **Sega CD → Swap to disc in drive** changes discs mid-game. Putting a new
    disc into the drive that's playing swaps it automatically, like opening a
    real Sega CD's tray.
  - The recent files list remembers the drive, and `genx.exe E:\` starts the
    disc in drive E: from the command line or a front end.
  - Save states and logs for a disc in a drive are named after the game's
    title.

## v1.1.2 (2026-11-10)

### Fixed

- **Crash when opening a Sega CD disc.** GenX closed without a message when
  a disc sat near a file or folder whose name has certain characters, such as
  an accent stored as a separate mark (some "Pokémon" names) or Japanese text.
  Names of any kind now work, everywhere GenX reads them.
- **Japanese and Southeast Asian Sega CD BIOSes now start.** GenX always
  presented itself as a US or European console, so these BIOSes stopped on an
  error such as "This is a PAL-compatible Mega CD for exclusive use in
  Southeast Asia". GenX now works out which console a BIOS belongs to and
  becomes that console, including the Southeast Asian model's 50 Hz.
- **Japanese discs get a Japanese BIOS.** When a BIOS folder holds both, a
  Japanese disc now gets a Japanese BIOS rather than the Southeast Asian one.
  Some BIOS packs name the Southeast Asian BIOS `jp_mcd1_9112.bin`, which GenX
  used to pick first.
- The **BIOS** tab in **Configure** now shows the BIOS each region's discs will
  really use.

## v1.1.1 (2026-10-22)

### Added

- **Version for front ends.** `genx.exe -v` (or `--version`) prints the
  version, such as `GenX 1.1.1`, and exits without opening a window. The
  version is also in the exe's **Properties → Details**. Front ends such as
  LaunchBox can use either one to see which version is installed.

## v1.1.0 (2026-10-22)

### Added

- **Portable mode.** Make a folder named `User` next to `genx.exe`, and GenX
  keeps its settings, saves, save states, controller profiles, cheats and logs
  in it instead of in `%APPDATA%\GenX`. The whole thing can then run from a USB
  stick. Without the folder, nothing changes. To bring your current setup with
  you, copy what's in `%APPDATA%\GenX` into the `User` folder.
- **Update check.** When GenX starts, it asks GitHub whether there's a newer
  release. If there is, one message shows your version and the new one, and
  offers to open the download page.
  - **Help → Check for updates** checks at any time.
  - To stop the startup check, untick **Check for updates when GenX starts** in
    **Emulation → Configure → General**.
  - GenX doesn't check when a front end such as LaunchBox starts it with a
    game, and the message never appears over a game.
  - The check sends nothing about you or your games.

## v1.0.0 (2026-10-04)

The first public release.
