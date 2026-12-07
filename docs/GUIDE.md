# Multivania: player and developer guide

The [README](../README.md) covers what this project is, the disclaimer, getting the ROM and building. This guide covers everything else.

## Controls

Everything is remappable in **Settings**: Multivania ▸ Settings… (⌘,), Game ▸ Settings…, or Esc (or F1) while playing. Esc closes it again. The Settings window opens over the game, full screen included:

- **Controls tab.** Pick a player (1–4) and choose which controller drives them: None, Automatic (controller N for player N), or a specific controller. Each action (Up, Down, Left, Right, Jump, Whip, Start, Select) has two keyboard slots and two controller slots. Click a slot, then press a key or controller button. Esc cancels, Delete clears, and Restore Defaults resets that player. Shift, Control and Option can be bound on their own, left and right separately.
- **Players tab.** How many players can join (up to 4, or 6 or 8 experimental) at the top, then each player's Simon colour: Classic, Red, Crimson, Sunset, Gold, Lime, Green, Forest, Teal, Cyan, Blue, Navy, Indigo, Purple, Pink, Magenta, Brown, Silver, White or Shadow (defaults Classic, Green, Blue, Purple, and Gold, Red, Cyan, Pink for players 5-8). The colour changes his clothes and his dark hair/outline colour; skin stays as it is. That player's label and health bar in the HUD use the same colour. The outline option is here too.
- **Display tab.** Window size (2×–5×), pixel shape (8:7 like a TV, or square), and what's shown on screen: the boss health bar and the FPS counter.
- **Picture tab.** A preset (Original, Vivid, Extra Vivid, Bright Arcade, Retro TV, Dark Castle, Soft Pastel, Old Film, Black & White, also under View ▸ Picture), the colour palette (Standard, TV composite, Sepia, Black & white), saturation, brightness, contrast, midtones (gamma), scanlines, and smooth pixels. Moving any slider makes it Custom. Brightness and contrast keep black black and white white, so the HUD stays clean.
- **Sound & Game tab.** Volume, original sprite flicker, original slowdown and No time limit.
- **Save States tab.** Nine slots, each with a picture of the moment it was saved, its stage, and when. Save, Load (closes Settings and carries on from there) and Delete (asks first) on each slot; the current slot is outlined. Show Folder opens the folder they're kept in (`~/Library/Application Support/Multivania/States`). The States menu has the same slots, with ⌘S / ⌘L for the current one.

Settings are saved between launches, and the game pauses while Settings is open.

Default keyboard layout:

| | Player 1 | Player 2 | Player 3 | Player 4 |
|---|---|---|---|---|
| Move | Arrow keys | W A S D | I J K L | (unbound) |
| Jump (A) | X | G | M | |
| Whip (B) | Z | F | N | |
| Start | Return | 1 | 7 (join) | |
| Select | Tab | 2 | 8 (warp to player 1) | |

By default, controllers 1–4 drive players 1–4. The bottom face button is whip, the right face button is jump, Menu is Start and Options is Select. The D-pad and left stick both move.

Xbox, PlayStation, Switch Pro and other controllers macOS supports are read through Apple's GameController framework. Any other USB or Bluetooth gamepad or joystick (generic USB pads, SNES-style pads, arcade sticks, 8BitDo in D-input mode) is read directly over HID. These are listed after the Apple-supported ones, and their buttons show in Settings as Button 1, Button 2 and so on. On a generic pad, buttons 1 and 3 whip, 2 and 4 jump, 9 is Select and 10 is Start. Remap them if your pad numbers its buttons differently. The line under the Controller menu shows every controller the app can currently see.

Menu shortcuts: ⌘P pause, ⌘R reset, ⌘S quick save, ⌘L quick load (both use the current slot), ⌃⌘1–9 save to a slot, ⌥⌘1–9 load a slot, ⌃⌘F full screen, ⌘3 no time limit, ⇧⌘F FPS counter, ⇧⌘B boss health bar.

**FPS counter.** View ▸ Show FPS (⇧⌘F), or the checkbox in Settings ▸ Display, shows two numbers in the top-left corner: frames shown per second, and game frames per second. The second one counts the game's own frame counter, so it drops when the game itself lags. It turns red below 58.

## Six and eight players (experimental)

Settings ▸ Players ▸ Players: "Up to 6" or "Up to 8". Players 5-8 join like 3 and 4, by pressing Start on their own controller (Automatic gives controller N to player N; keyboard keys for players 5-8 start unbound, assign them under Controls). They run through the same hack player-2 routine as players 3 and 4, so they have everything those players have.

The HUD switches to compact blocks, 64 pixels wide: `P5-3` (player and lives) with a three-cell health bar, and hearts with double/triple shot underneath (`WAIT nn` while down, `START` to join, `OUT` when out of lives). With six players, players 1 and 2 keep their full blocks at the top and players 3-6 share the bottom row. With eight, players 1-4 are at the top and 5-8 at the bottom. Choosing fewer players again sends the extra ones out.

Measured in busy rooms with all eight players: no lagged game frames, about 0.7 ms of Mac CPU time per frame. The catch is gameplay: anyone at a screen edge holds the screen, so with eight players the camera stops more often.

## Four-player co-op

**Save states.** The States menu has nine save slots. Save to Slot and Load from Slot list each slot with the stage, when it was saved, and a small picture of the moment. Quick Save and Quick Load (⌘S / ⌘L) use the slot you last saved to or loaded from. Show Save Folder opens `~/Library/Application Support/Multivania/States`. A save from a different version of the port won't load (the Mac beeps). The single quick save from earlier versions becomes slot 1.

In TWO PLAYERS mode, players 2 (green), 3 (blue) and 4 (purple) join at any time during a stage by pressing Start. Until then their HUD spot shows `PUSH START`. Player 2 waiting to join is held as a downed player whose respawn never comes: off screen, not holding the camera, not chased, and with no lives of their own until they join. Pressing Start lets the hack's own respawn put them on player 1, with three lives. A new game from the title screen starts with player 2 out again.

All four players share one HUD style, drawn with the game's own status-bar font, health-bar cells, heart and subweapon icons. Players 1 and 2 sit in the top bar; players 3 and 4 run along the bottom edge. The game's time and stage line is gone. While the timer is on and under 60, a red `TIME nn` shows under the player 1 and 2 bars (blinking under 30), unless a boss bar is up:

    P1-03 ▮▮▮▮▮▮▮▮▮▮▮▮▮▮▮▮ [icon]        lives, health bar, subweapon
          ♥-05 II                        hearts, double/triple shot

When a player is down, the hearts row shows a `WAIT nn` respawn countdown. When they're out of lives, it shows `GAME OVER` until the next checkpoint. Sprites are clipped at the edges of both HUD bands, so a player who falls into a pit disappears behind them instead of drawing over them.

During a boss fight a `BOSS` health bar appears under the player 1 and 2 bars. Turn it off with View ▸ Show Boss Health (⇧⌘B) or the checkbox in Settings ▸ Display.

This HUD stays up through the stage intro, room and stage changes, and checkpoint restarts. While the game is loading a room it blanks its status bar and resets player 2's numbers for a moment, so the HUD keeps showing the last values until play resumes. In ONE PLAYER mode the game's own status bar is left as it is.

**Outlines.** With "Outline players where they blend into the background" on (Settings ▸ Players, on by default), a background pixel right next to a player whose colour is close to that player's clothes colour is drawn black (white around a dark colour). Simon's own dark edges against a dark background are how the game draws him and are left alone, as is anything that already contrasts, so most of the time nothing changes. The light colours (Silver, White) also use a dark outline colour of their own.

**Player colours, how.** Players 1 and 2 are drawn by the game in sprite palettes 0 and 1, which some enemies share (the zombies' hair is player 2's green). So the sprite builder marks which sprites are the players' (object 0, and what the hack draws after the object loop), and only those pixels are recoloured, by palette: 0 is player 1, 1 is player 2. If the game itself changes those palette entries (a flash), its colours show as usual.

**How it works.** The co-op hack adds player 2 by keeping a copy of all of Simon's variables in the cartridge's extra RAM. Once per frame it swaps that copy in, runs Simon's original code as player 2, and swaps it back (bank 8, `$80E0`). This port gives players 3 and 4 their own copies of player 2's private RAM. Right after the game finishes player 2's frame, it swaps player 3's copy in, runs the hack's own player-2 routine again with player 3's controller, and swaps it back. Then it does the same for player 4.

**What players 3 and 4 get from player 2:**
- Simon's full move set, including stairs, jumps, crouching and knockback.
- Whip, whip upgrades, hearts, subweapons and double/triple shot.
- Their own health and lives, the hack's 10-second respawn, and continue-on-1UP rules.
- Teleporting to player 1 when the room changes.
- Taking a door or a staircase into the next area. Players 2-4 can do this too, not just player 1: the room changes and player 1 is brought along to the same spot. (If player 1 is down, the hack's own rule applies and the player waits at the door.) A player who was dragged sideways by the camera while on a staircase is no longer on the real stairs, so reaching the screen edge that way just sends them back to player 1 instead of loading a floor the stage doesn't have (that is what made boss rooms scroll too far).

**Four-player rules.** The port hooks the hack's own decision points (see `HOOKS` in `tools/recomp.py`) so that they consider all four players:
- **Camera.** Any player can push the camera and any player at the screen edge holds it, just as players 1 and 2 do in the hack. Only one player can scroll per frame, so the game's background loader always stays in step.
- **Stairs.** The camera is never held while player 1 is on a staircase. Stair climbing isn't stopped at the screen edge, so holding the camera there made player 1 walk off the screen, wrap around, and climb into a room that doesn't exist. This is the "come out the other side" bug the hack's README mentions, and four players made it much more likely. Nobody else may push the camera while player 1 is on stairs. Players at the edge get dragged along instead of wrapping.
- **Enemies.** Enemies chase the nearest living player of all four.
- **Downed players don't hold the camera.** A player who goes down stops counting for the camera until they respawn, so the others can keep moving the screen.
- **Death.** When player 1 goes down, the game carries on as long as anyone is still up. The invisible stand-in follows player 2, or player 3 or 4 if player 2 is down too, and player 1 respawns on them. Everyone goes back to the checkpoint only when all four are down. Downed players 3 and 4 come back with everyone else.
- **Lives.** Everyone has their own lives, and nobody can take anyone else's. A player who loses their last life is out: they stay down (the HUD shows `GAME OVER`) while the rest of the team carries on, including player 1.
- **Checkpoints.** Out players come back at the next checkpoint with three spare lives: when the team reaches the next stage section, or when everyone is down and the game goes back to the last checkpoint. The game only ends (GAME OVER, with Continue) when the whole team is out of lives.
- **Item drops.** A whip upgrade drops if any player can still use one. A subweapon drops unless every player already holds it.

The game only knows how to draw one extra player, so the port draws players 3 and 4 itself, from their own saved state, with the same sprite data and in new colors.

When nobody joins, the game is unchanged. In a 20,000-frame regression run, every checkpoint screenshot matched the build without four-player support.

## Title screen

With the English ROM the title screen is the game's own. With the Portuguese version, its title text is shown in
English. Nothing is copied in: when the ROM is loaded, the title text is read from it, three words are swapped
(APERTE START → PUSH START, E → AND, LICENCIADO → LICENSED), and it's written back in exactly the same number of bytes,
so nothing else moves. The translator's credit stays as it is (`xp_patch_rom` in `src/extra_players.c`).

## Windows and Linux

`./build_sdl.sh` builds the same game with SDL2 (`src/main_sdl.c`) into `dist/windows/` or `dist/linux/`. Same runtime, same co-op, same options; only the window, sound and input layer differs.

- **Windows:** run `Multivania.exe`. Keep `SDL2.dll` and `cv.nes` in the same folder. Windows may warn that the app is from an unknown publisher (it isn't signed): More info ▸ Run anyway.
- **Linux:** run `./multivania` with `cv.nes` beside it. Needs SDL2 (`sudo apt install libsdl2-2.0-0`, or your distribution's SDL2 package). Built on Ubuntu 24.04; on an older distribution, rebuild it with `./build_sdl.sh linux` (needs `libsdl2-dev`).

Controls and settings work like the Mac app, with the Settings menu drawn in the game window:

- **Esc** (or F1, or a controller's Guide button, or Back + Start together) opens Settings: Save States, Controls, Players, Display, Picture, Sound & Game, Reset Game, Quit. Arrow keys or the D-pad move, Enter or A chooses or changes, Left/Right change a value, Esc or B goes back. The game pauses while it's open.
- **Save States** shows the nine slots with pictures. Enter/A loads, S/X saves to the selected slot, Delete/Y twice deletes.
- **Controls:** pick a player and their controller (Auto, None, or controller 1–8), then each action's two keyboard and two controller slots. Enter/A then press a key or button (or push a stick or trigger); Backspace clears.
- **Hotkeys:** F5 quick save, F8 (or F9) quick load, F6/F7 previous/next slot, F2 pause, F3 FPS counter, F11 or Alt+Enter full screen.
- Default keys and controller layout are the same as on the Mac (Xbox-style names: A is the bottom face button, so A whips and B jumps). Any controller SDL knows (Xbox, PlayStation, Switch Pro, 8BitDo and most others) is supported; up to eight at once, assigned in the order they're connected.
- Settings are kept in `settings.ini` and save states in `States/`, in `%APPDATA%\Multivania` on Windows and `~/.local/share/Multivania` on Linux. The ini file can be edited while the game is closed.

The menu font (`src/font_sdl.h`) is generated from GNU FreeFont's FreeMono Bold by `tools/mkfont.py`.

The Windows build was cross-compiled and checked for the right DLL imports here, but couldn't be run on a real Windows PC; the Linux build was run and tested (menus, save states, gameplay).

## Performance

The runtime was profiled and tuned; every change was checked to give identical pictures and sound to the build before it:

- The graphics chip only stops at the dots where something happens (sprite-zero hit, the scroll copies, vblank), instead of stepping one dot at a time.
- The sound chip skips quiet stretches in one step and reuses the mixed output level until a channel changes.
- Background and sprite lines are built with lookup tables, 8 pixels at a time, with a fast path for lines without sprites; the player outline pass only looks at lines with players on them.
- The Mac app reuses its bitmap contexts instead of making new ones every frame.

Headless, one frame went from about 0.47 ms to about 0.33 ms of CPU time (about 30% less); with 8 players in a busy stage it stays well under 1 ms.

## App icon

Put a square `icon.png` (1024 × 1024) in `icon/` and rebuild: the build makes the macOS and Windows icons from it. [`icon/README.md`](../icon/README.md) has the details, including `mac/local/` for an icon only your own builds use. Without one, the builds use the placeholder in `mac/icon/`, drawn by `tools/mkicon.py`.

## Improvements over the original

- **Out until the next checkpoint:** a player who runs out of lives stays down until the next checkpoint and then comes back with their lives. Nobody borrows lives from teammates any more, and Start no longer brings an out player straight back.
- **Any survivor keeps the game going:** in the six- and eight-player modes, the game now carries on while any player is up. Before, only players 2-4 counted, so with players 1-4 down the game went back to the checkpoint even if player 5 (or 6-8) was still alive.
- **Held keys no longer freeze the game:** with players 5-8 mapped to keys, holding a key wrote past the end of a four-player key table and stalled the game until it was released. Fixed (the table now has room for all eight players).

- **No time limit (optional):** Game ▸ No Time Limit (⌘3), or the checkbox in Settings ▸ Sound & Game, stops the stage timer (the port skips the game's once-a-second tick at bank 6 `$A0AF`) and the low-time warning. Off by default.

- **No wraparound:** a sprite piece placed past the left or right edge of the screen is hidden instead of wrapping to the other side (8-bit screen x). This was most visible with Simon's whip wind-up when player 1 stands at the left edge, which showed up on the far right. The port does this where the sprite builders store each piece's x (bank 0 `$811F`, `$BE3B`, `$BE9D`).
- **No sprite flicker:** every sprite is drawn on every line, so the hardware's 8-per-line limit is gone. Toggle it back with Game ▸ Original Sprite Flicker (⌘1).
- **Four players without slowdown:** measured with all four players in busy rooms (zombie hall, water section, Medusa heads): no lagged game frames, the longest busy frame needed under 5,000 extra CPU cycles, and the port takes about 0.7 ms of Mac CPU time per frame.
- **No slowdown:** the original game drops frames when a busy screen (lots of enemies plus extra players) takes longer than one frame to process. The port lets the game's code finish a busy frame before the next one starts, so the game never misses a frame. Watch the FPS counter's GAME number to check it. Toggle it with Game ▸ Original Slowdown (⌘2).
- **Smooth presentation:** on a 60 Hz screen there is exactly one game frame per display refresh. Audio is resampled very slightly to stay in step, so there are no dropped or doubled frames.

## Layout

- `tools/recomp.py`: the recompiler (6502 → C). Rerun it with interpreter profiles to add any code it missed. Its `HOOKS` table is where the port calls into C at specific game addresses.
- `gen/`: the generated C (about 31,000 recompiled instructions).
- `src/runtime.c`: graphics, sound, input, bank switching and interrupts.
- `src/extra_players.c`: players 3 and 4, run through the hack's own player-2 code, plus their drawing and HUD.
- `src/settings_mac.m`, `src/prefs_mac.m`: saved settings and the Settings window.
- `src/main_mac.m`: the macOS front end (AppKit, Core Animation, Core Audio, GameController).
- `src/gamepads_mac.m`: one combined controller list (GameController plus generic HID gamepads through IOKit).
- `src/main_sdl.c`: the Windows/Linux front end (SDL2), with its in-game Settings menu.
- `build_sdl.sh`: builds the SDL2 version for Linux or Windows.
- `src/main_headless.c`: the test harness used during development.
- `tools/check_clean.py`: checks that nothing from the game is about to be committed.
- `tools/mkicon.py`, `tools/mkfont.py`: make the app icon and the SDL menu font.
- `third_party/`: licenses of third-party material.

Any code the analysis didn't find runs through a small interpreter generated from the same instruction templates. In about 66,000 frames of test play, nothing needed it.
