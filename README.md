# <img style="width: 52px; height: 52px;" src="images/logo.png"> Sunset Overdrive Reborn

Sunset Overdrive on PC, fixed up. The PCGamingWiki issues are fixed, and you get Vulkan through DXVK, a field of view
slider up to 120, an ultrawide fix, post-processing switches the game never had, a frame rate cap of your choice,
support for almost every controller, and a modern in-game menu that works with mouse, keyboard or controller.

**New in 1.5: play over the internet with no VPN, up to 4 players, and split screen.** Choose how players connect
the way Iron Brigade Reborn does it: **Internet** (a listen server: the host's game is the server), **P2P** (through
both routers, or a relay) or **your own network**, with a world list and invite codes; a VPN still works but is never
needed. Story co-op takes **4 players** (the host and 3 friends tagging along), and **split screen** puts 2 to 4 players
on one PC, each with a copy of the game in their part of the screen. Also fixed: the false **"Save files have been
corrupted"** warning, **weapon keybinds** that swapped and did not take until you left the menu, and a guard against
the **green depth of field** artifacts.

**New in 1.4: MULTIPLAYER on the title screen** (next to Continue, New Game and Load Game, which are single player),
with a **list of games** hosted on your network; a fix for both games crashing when a friend joins a host whose save is
far into the story; **Controller only** can no longer lock you out; more of the mod's settings in the game's Options
menu; and the window is full size again after trying Window mode.

**New in 1.3: PlayStation and Nintendo button pictures**, switching by themselves with the controller you use;
**Draw Distance and Level of Detail** settings that the engine really uses; controllers that work even with the Steam
overlay on; and in co-op, **a friend who falls behind is brought back to the host**.

**New in 1.2: the settings are in the game's own Options menu**, on the title screen and in the pause menu, next to
the game's own settings, with a real resolution picker, render scale and window mode on the Video page. The
weapon-switch keybind mix-up is fixed.

**New in 1.1: play together (experimental).** The game's unused network code is back: one player hosts, friends join
their world, and you free roam and play the story together. See [Playing together](#playing-together).

<!-- Screenshots: put your pictures in the images folder as screenshot(1).png to screenshot(4).png, then delete this line and the two arrows below.
<h2 align="center">Screenshots</h2>
<p align="center">
  <img src="images/screenshot(1).png" width="49%">
  <img src="images/screenshot(2).png" width="49%">
  <img src="images/screenshot(3).png" width="49%">
  <img src="images/screenshot(4).png" width="49%">
</p>
-->

> [!WARNING]
> Claude Opus 5.5 was used to do a lot of this work.
>
> I just provide files and give it the vision.

Sunset Overdrive Reborn is `xinput9_1_0.dll` and a `dxvk` folder next to the game. No game file is changed, and it
works offline.


Installation
-------

1. Download `Sunset-Overdrive-Reborn-1.5.zip` from the [Releases](../../releases) page.
2. Copy everything in it into the folder that contains `Sunset.exe`.
3. Start the game. The mod's settings are in the game's Options menu; **F10** (or **Back + Start** on a controller)
   opens the mod's own menu with every option and its explanation.

To uninstall, delete `xinput9_1_0.dll`, the `dxvk` folder, `SunsetOverdriveReborn.ini` / `.log` and the
`SunsetOverdriveReborn` folder (it holds the P2P helper, the save backups and the split-screen players' saves: keep a
copy of the saves if you want them).


Features
-------

- **Settings in the game's own menus:** the Options menu (title screen and pause menu) gets the mod's rows in the
  game's own style:
  - Video: **Resolution** (every resolution your monitor offers, any shape, not only the game's 16:9 list),
    **Render Scale** (50% to 200%) and **Window Mode** (the game's own, borderless or a window).
  - Video (Advanced): **Draw Distance** and **Level of Detail** (see below), field of view, frame rate limit, sharpening, vignette, lens dirt, lens flare, color grading,
    enemy outlines, ultrawide full picture, frame rate counter and Vulkan or DirectX 11.
  - Gameplay: **Button Prompts** (Automatic, Xbox, PlayStation or Nintendo), input device, extra stick deadzone, keep running and mute in the background, skip intro videos.

  Resolution, render scale and window mode are applied when you close the Options menu, as the game does with its
  own video settings. The game's files are not changed: the menus are extended in memory while the game loads them.
- **A modern menu:** F10 or Back + Start. Every option with a short explanation, changes apply at once, mouse,
  keyboard and controller all work in it, and the game gets no input while it is open.
- **Vulkan by default:** the game runs on Vulkan through [DXVK](https://github.com/doitsujin/dxvk) 3.2.1, with
  DirectX 11 one click away (Display page). If Vulkan ever fails to start, the next start goes back to DirectX 11 by itself.
- **Field of view:** a slider from 60 to 120 degrees (the game's own is 69).
- **Draw distance and level of detail:** the game's own sliders for these were never read by the engine. The mod's
  **Draw Distance** (Far, Very Far, Maximum) keeps the small things on streets and roofs and the lights visible up to
  three times farther before they fade out; **Level of Detail** (High, Very High, Maximum) makes the texture streamer
  load sharper textures for distant surfaces sooner. How buildings switch to simpler models in the distance is not
  changed yet.
- **Play together (experimental):** up to 4 players in the host's world, over the internet with no VPN (listen server
  or P2P), or on your own network. Host or join from MULTIPLAYER on the title screen: a world list, invite codes or an
  address. See [Playing together](#playing-together).
- **Split screen:** 2 to 4 players on one PC. Each extra player gets a copy of the game in their part of the screen
  (halves or quarters), their own controller and their own saves, and joins player 1's game by itself. See
  [Split screen](#split-screen).
- **Ultrawide:** on 21:9 and 32:9 screens the game cropped the top and bottom of the picture; now it shows more at
  the sides instead (Hor+).
- **Post-processing the game never offered:** vignette, color grading, lens dirt, lens flare and enemy outlines on
  or off, contrast-adaptive sharpening, and motion blur off everywhere (cutscenes included). Presets: Clean Image and
  Original Look. Motion blur, depth of field, film grain, bloom, SSAO, anti-aliasing and texture filtering stay in the
  game's own Video > Advanced page.
- **Display:** borderless fullscreen (instant Alt+Tab), or a framed window that matches the resolution, on the
  monitor of your choice. Alt+Enter switches between them.
- **Frame rate:** a steady cap at 30, 60, 90, 120, 144, 165 or 240, and a frame rate counter.
- **Controllers:** PlayStation (DualSense, DualSense Edge, DualShock 4 and 3), Switch Pro and Joy-Cons, 8BitDo,
  Stadia and hundreds of others, by cable or Bluetooth, shown to the game as an Xbox pad. Extra stick deadzone for
  worn sticks. With the Steam overlay on, the game's controller reads went to the overlay instead of the mod; they now
  go straight to the mod.
- **Button pictures for your controller:** PlayStation (cross, circle, square, triangle, L1/R1, L2/R2, Options,
  Create) and Nintendo (A, B, X, Y, L/R, ZL/ZR, +, -) pictures, drawn for the mod in the game's brush style. With
  **Automatic** they change the moment you plug a controller in (no button press needed), follow the controller you
  are using, and when you unplug one they go to the one still connected (Xbox when none is left). Steam's virtual
  pad (Steam Input showing a PlayStation controller as an Xbox pad) is set not to override the real controller's
  pictures (not tested with Steam Input yet). The game's files are
  not changed: the pictures are swapped in memory when the game loads its own.
- **Quality of life:** skip the intro video, mute in the background, keep running in the background (no pause when
  you switch windows), PNG screenshots with F12, and full CPU speed (no efficiency cores on Windows 11).
- **Save safety:** your saves are backed up every time the game starts (the last 10, in
  `SunsetOverdriveReborn\SaveBackups`), and while you are a guest in a friend's game the game's saves go to
  `SunsetOverdriveReborn\GuestSaves`, so their world can never overwrite your story. Files in the save folder that are
  not saves (Steam Cloud's `steam_autocloud.vdf`) no longer make the game say your saves are corrupted.


PCGamingWiki issues
-------

| Issue | What the mod does |
| --- | --- |
| Blurry or wrong-sized with Windows display scaling above 100% | The game is made DPI aware: no compatibility settings needed |
| The window does not change size with the resolution | Window mode fits the window to the resolution |
| Only 16:9 resolutions, from a short list | Any resolution the monitor offers, plus render scale (Options > Video) |
| Fixed 16:9: ultrawide is zoomed in | Ultrawide fix (Hor+) and FOV slider |
| Keyboard/mouse and controller fight (weapon wheel, camera, prompts) | Input: **Last used wins** (default), or controller only / keyboard + mouse only. **Controller only** takes over only once you press something on a connected controller, so the keyboard and mouse never stop working with no controller plugged in |
| Stutter while moving through the city | Vulkan (DXVK), above-normal priority and no power-saving cores. Measured in 1.5 at a 120 fps cap: no frame over 20 ms standing still or crossing the city at 30 and 45 m/s |
| Green glow and flickering corruption with depth of field | The depth of field passes are checked as they run: any pixel that is not a number (what drew the green blocks on some drivers) is replaced by its neighbours. Depth of field can stay on |
| "Save files have been corrupted" when they are not | Fixed: the game read every file in its save folder as a save, so Steam Cloud's `steam_autocloud.vdf` came out as a corrupted one. Only real saves reach the game now (no Steam Cloud changes or read-only files needed). The same file was behind crashes in the save menus |
| Weapon-switch keybinds swap, and do not stick | Fixed. The game bound the Next Weapon row's key to "previous" and the other way round, so the two swapped whenever you applied; and a change only took once you left the menu. Both are fixed: what you set is what you get, right away |
| Textures and shadows flicker on Windows 7 below 1080p | Not reproduced (Windows 11). Keep the game at 1080p or more and use **Render Scale** for a lighter load |
| The game does not start, or crashes on New Game | Not reproduced in 1.5 (a dozen cold starts and a new game). An antivirus that blocks `Sunset.exe` can cause it |
| No multiplayer on PC | Back, experimental: up to 4 players in the host's world over the internet (no VPN), P2P or your own network, and split screen (see [Playing together](#playing-together)); Chaos Squad matches not yet |
| Button prompts are always Xbox | PlayStation and Nintendo pictures, chosen by the controller in use (Options > Gameplay > Button Prompts) |
| No vibration on the Steam version | Not yet: the Steam build sends no vibration to XInput |


Playing together
-------

**Experimental.** Sunset Overdrive on PC still has Insomniac's own LAN network code, unused since Chaos Squad's
Xbox servers shut down. The mod brings it back for co-op in the host's world, for up to **4 players** (the host and 3
friends):

- **The host** plays their own save: the story, every cutscene, their progress.
- **Friends who join** tag along in the host's world. You see each other, free roam together and fight the same
  enemies, and you can come along on the host's story missions.
- **Following the host:** if a friend is more than 75 m from the host for a few seconds (a cutscene, a mission start
  or fast travel moved the host on), the game's own hero warp brings them next to the host, with a loading screen when
  it is far. **Go to the host** on the Multiplayer page does it at once, and **Follow the host** turns the automatic
  part off for free roaming on your own. When the host dies, the checkpoint restart brings everyone back anyway.

Everyone needs the same version of Sunset Overdrive Reborn (1.5) and the same Steam version of the game.

The title screen keeps single player and multiplayer apart, the way co-op games such as Saints Row do: **Continue
Game**, **New Game** and **Load Game** are single player, and **MULTIPLAYER** opens the Multiplayer page. The same page
is in the mod menu (F10).

**How players connect** (Multiplayer page, before you host or join). No VPN is needed for any of them:

| Choice | How it works |
| --- | --- |
| **Internet** (default) | A listen server: the host's game is the server, and friends connect straight to it. The mod asks the host's router to open TCP port 39750 (UPnP); if the router will not, friends still get in through P2P, with nothing to set up |
| **P2P** | Players connect through both routers (hole punching), or through a relay when a firewall is strict. No port to open |
| **Your own network** | Only players on the same network (LAN), found by themselves in the list |

A VPN (Tailscale, ZeroTier, Radmin VPN) still works with any of them, but is never required.

**To host:** title screen, **MULTIPLAYER**, choose how players connect, **Host a game**, then Continue Game or Load
Game as usual. The page shows your **invite code** (8 letters and digits, with a Copy button). Tick **Show my game on
the world list** to let anyone find it; otherwise friends join with the code. Friends can join while you play.

**To join:** title screen, **MULTIPLAYER**. The list shows games on your network and public games on the internet,
with their player count: press **Join** next to one (**Refresh the world list** looks again). Or type the host's
invite code, or an address (`192.168.1.20`, `203.0.113.7:39750`), and press **Join**. The game loads the host's world.

Under the hood: the game's network code only ever spoke to addresses on one network, and it drops any packet that
does not come from the exact address and port a player announced. So the game never talks to the real network: every
copy of the game gets an address of its own that only the mod knows, and the mod carries everything between players
over one connection per player to the host (the host's mod is the hub). That connection goes straight to the host's
PC, or through a P2P tunnel. P2P and the world list use `ibr_net.dll` from
[Iron Brigade Reborn](https://github.com/KowabungaOfficial/Iron-Brigade-Reborn) (iroh connections, Nostr relays for
the list and the invite codes), run by the small `sor_p2p.exe` helper because that library is 32-bit.

What to expect:

- It is early: the game's network code was written for 2014's Chaos Squad, not for the story, and things can go out
  of sync or crash, mostly for the players who join. The mod already fixes the crashes found so far.
- Your own story is safe while you are a guest (see Save safety above).
- Chaos Squad itself (its lobby, missions and voting) is not playable yet. Every Chaos Squad mission is still in the PC
  game's data, as extra zones of the city, and in a developer build the mod can switch the game into Chaos Squad mode
  and load the Chaos Squad base zone (RS_GLOBAL). The notes below have the details.

How it works, with the code addresses, is in [`source/CHAOS-SQUAD-NOTES.md`](source/CHAOS-SQUAD-NOTES.md). In short:
the PC build never calls the session's Host function, it encrypts every message with an Xbox Live key it does not
have (so every message was empty), and the main menu never marks itself ready for online play without a loaded save.
The mod hosts the session itself, starts the game with `-cryptography none`, and marks the menu ready.


Split screen
-------

2 to 4 players on one PC, the way Iron Brigade Reborn does it: the game draws one player's view, so each extra player
gets **a copy of the game of their own**, in their part of the screen, and it joins player 1's game by itself.

1. Plug in a controller for each extra player (player 1 can use the keyboard and mouse, or a controller too).
2. On the title screen, F10, **Multiplayer**, **Split screen (one PC)**: choose the number of players and, for two,
   **One above the other** or **Side by side**. Press **Start split screen**.
3. Press Continue Game or Load Game. The other players' games join as soon as you are in the world.

- **Screen layout:** 2 players one above the other or side by side, 3 or 4 players in quarters. The game draws a 16:9
  picture at most this tall, so side by side shows bars above and below; one above the other fills the screen
  (the ultrawide fix widens each half).
- **Controllers:** player 2 gets the first controller (the second if player 1 uses one), and so on, in the order they
  were plugged in. A player's game only reads their own controller, and never takes the keyboard from player 1.
- **Saves:** each extra player's game keeps its saves in `SunsetOverdriveReborn\SplitScreen\Player N` (a copy of
  player 1's the first time), and never writes to player 1's.
- **Sound** comes from player 1's game only.
- **End split screen** (same page) closes the other games and gives player 1 the whole screen back; closing player 1's
  game closes them too.
- Every copy of the game uses memory and graphics power of its own: 4 players need a strong PC (tested on a Radeon
  RX 9070 XT at 3840x2160).
- Hosting starts from the title screen: from inside a single-player game, quit to the title screen first.


Tested
-------

On Windows 11 with a Radeon RX 9070 XT at 3840x2160: the menu, Vulkan (DXVK), the field of view up to 120, the
post-processing switches, the 120 fps cap, borderless mode, intro skip and the crash report. In 1.2: the rows in the
game's Options menu (title screen and pause menu), resolutions 3840x2160 and 3840x1600, render scale 50% to 100%,
a new game from the start to the train station, and the weapon keybinds (the wheel in game and the Keybinds screen). Playing together was
tested with two copies on one PC (host in the story, guest joining by LAN search). In 1.3: the PlayStation and
Nintendo pictures in the Options menu with a virtual controller, controller input with the Steam overlay on, the two
copies again (join, "Go to the host" from 34 m, and the automatic follow with its distance lowered for the test).
In 1.4: every row of the mod in the game's Options menu was set to each of its choices, on the title screen and in
a game, with no crash (and Window mode back to the game's own mode now gives the full-size window again); the title
screen's MULTIPLAYER item; two copies with a 100% save on the host (this crashed both before 1.4: now the guest joins,
leaves and finds the game in the list again); and Chaos Squad mode switching its base zone on and off.
Plugging in and unplugging controllers was tested with virtual DualSense, DualShock 4, Switch Pro and Xbox
controllers created through SDL (the same path a real controller takes): the pictures changed on plug-in each time.
Draw Distance and Level of Detail are hooked into the game's code and confirmed active in the log, but a side-by-side
screenshot at night did not show a clear difference: tell me what you see in daylight.
In 1.5: four copies of the game in one world (the host and three players, on one PC: each saw all four heroes); a
P2P between two copies (the guest found the invite code on the Nostr relays, connected through the iroh relay and
then straight, and joined); your-own-network joining by invite code; split screen with 2 players (side by side) and with 4
(quarters), all in the host's world; the save warning with `steam_autocloud.vdf` in the save folder (shown before,
gone now, and the Load Game list right); Next and Previous Weapon set to new keys and checked through the game's own
input lookup right after Apply; frame times standing still and crossing the city at 30 and 45 m/s (120 fps cap, worst
frame 19 ms, no hitches); game time against real time at a 30 fps cap and uncapped (the same: nothing in the physics
was found to depend on the frame rate); a new game from the title screen; and over a dozen game starts with no crash. The
depth of field guard ran on over 100,000 passes with no cost, but the green glow itself never appeared on this AMD
card, so whether it is gone on the drivers that showed it is for you to tell me. A router that opens the port by UPnP
was not available (the test router refused), so the Internet choice was tested through its P2P fallback. Real
controllers, ultrawide screens and players on two different PCs over the internet are not tested yet: report what you
find.


Supported game versions
-------

The Steam release of 2018 (Sunset.exe link stamp 1544120614). The field of view and ultrawide fix check the game's
code first and stay off on any other build; everything else works through Windows and Direct3D and does not depend
on the build. `SunsetOverdriveReborn.log` says what was found.


Not there yet
-------

- **Building detail in the distance:** the city streams in as 220 hexagonal tiles, loading the 11 within about 150 m
  in full and showing the rest as simplified "imposter" models. Loading more tiles in full was tried in 1.5 and works
  for a moment, but the game's pools of objects are a fixed size and it crashes (at 1.35x and 2.1x the distance), so
  buildings keep switching at the game's own distance. The code stays in the developer build, off.
- **A few button pictures** in some pause and crafting menus (the big A/B/X/Y on splatters) are still Xbox; the
  pictures from the game's main button set (the one the Options menu and most prompts use) follow the setting.
- **Chaos Squad matches.** The missions are in the game's files and a developer build can switch the game into Chaos
  Squad mode (its base zone loads), but its menus, voting and matches do not start yet.
- **Flicker on Windows 7 below 1080p** is not reproduced on Windows 11 (see the table above).


Building from source
-------

Everything is in `source/`. It builds the 64-bit DLL from Linux, macOS or Windows with [Zig](https://ziglang.org/)
as the compiler.

```sh
pip install ziglang       # Zig 0.17
cd source
./get-deps.sh             # Dear ImGui, MinHook, SDL 2, DXVK
./build.sh                # -> out/xinput9_1_0.dll and out/sor_p2p.exe
```

The release puts `sor_p2p.exe` and `ibr_net.dll` (from the
[Iron Brigade Reborn](https://github.com/KowabungaOfficial/Iron-Brigade-Reborn) release, same author, MIT) in
`SunsetOverdriveReborn\p2p\`.

`DEV=1 ./build.sh` makes the developer build: it can write the game's decrypted code to a file for study
(Ctrl+Shift+F11) and takes test commands from `SunsetOverdriveReborn_cmd.txt`. Never share the dump: it is the game's code.


Credits
-------

[Dear ImGui](https://github.com/ocornut/imgui), [MinHook](https://github.com/TsudaKageyu/minhook),
[SDL 2](https://www.libsdl.org/), [SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB) and
[DXVK](https://github.com/doitsujin/dxvk); P2P and the world list through Iron Brigade Reborn's `ibr_net.dll`
([iroh](https://github.com/n0-computer/iroh) and [Nostr](https://github.com/nostr-protocol/nostr) crates); the
sharpening follows AMD FidelityFX CAS. Licences in `THIRD-PARTY-NOTICES.txt`. Sunset Overdrive belongs to Insomniac
Games and Microsoft; this project is not affiliated with them.
