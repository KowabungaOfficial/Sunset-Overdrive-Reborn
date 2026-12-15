# <img style="width: 52px; height: 52px;" src="images/logo.png"> Sunset Overdrive Reborn

Sunset Overdrive on PC, fixed up. The PCGamingWiki issues are fixed, and you get Vulkan through DXVK, a field of view
slider up to 120, an ultrawide fix, post-processing switches the game never had, a frame rate cap of your choice,
support for almost every controller, and a modern in-game menu that works with mouse, keyboard or controller.

**New in 2.0: vibration on every controller.** (2.0 is the release after 1.11.) The game never sent its vibration through the controller code the mod
replaces: a small piece of it loaded Windows' own XInput itself and shook Windows' controller number 1 directly. So only
Xbox controllers ever vibrated, PlayStation, Switch and other controllers never did, and in split screen every
player's copy shook the first Xbox controller. Now the game's vibration goes through the mod: it reaches whichever
controller you play with (Xbox, DualSense, DualShock 4, Switch Pro and Joy-Cons, and any other controller with motors
that Windows can reach, through DirectInput force feedback if its driver has no other way), and in split screen each
player's controller shakes for that player's game only. The log says, for each controller, whether it vibrates.

**New in 1.11: story missions in a free roam game for 8.** In a **Free Roam** game the host can now start story
missions and quests. With 4 players or fewer nothing changes: the mission starts as in story co-op. With 5 to 8, the
host gets a **Story Mission** screen with everyone's names: tick the 3 who come along (the first 3 to join are ticked)
and press START or ENTER, or B or ESC to keep roaming. The others go back to the title screen with a note saying why
(their own games are untouched), and the mission starts by itself a few seconds later, once they have left. While a
story mission runs the game takes no more than 4 players, and when it is done (or given up) it is open to 8 again; a
split screen player who was sent back joins again on their own then. Collections and Night Defense still start as
before.

**New in 1.10: no save is ever deleted, Vulkan recovers from a driver reset, and every reported issue checked.** The
game deletes a save every time it saves (it writes a new file and deletes the one before), and the Load Game menu
deletes too: each of those saves is now moved to `SunsetOverdriveReborn\OldSaves` instead (the last 500 kept), and
one the game would write over is copied there first, so a crash in the middle of a save, a bug or a slip in a menu can
never lose your game. The backup at each start is only made when your saves changed, so starting the game again and
again no longer pushes older backups out, and a save that exists only in a backup about to go is kept in OldSaves
first. **Vulkan:** the freeze seen with split screen on an AMD Radeon RX 9070 XT turned out to be the graphics driver
resetting the GPU (DXVK's log: `VK_ERROR_DEVICE_LOST`), even with one copy sitting on the title screen; after that the
game waits forever. The mod now notices it within seconds and restarts the game with DirectX 11 (Vulkan stays on for
the next start; the second time in a day it is turned off), and split screen can run the other players' copies on
DirectX 11 (`OthersRenderer=1`). **Loading:** measured on an NVMe SSD, the game loads a save in about 2 seconds and
never waits for the drive (it keeps 8 reads in flight), and crossing the city at 45 m/s gave no frame over 23 ms, so
fast drives are used in full and there is no reason to move the game to a hard drive (PCGamingWiki's dubious tip);
the log now says which kind of drive the game is on. The issues players report on Steam and elsewhere are in the new
[Reported online](#reported-online) table.

**New in 1.9: Chaos Squad matches are playable.** Choose **Chaos Squad (up to 8)** as the Game Type on the
Multiplayer page, host, then Continue Game or Load Game: your world becomes a Chaos Squad match, the riot squad mode
from the Xbox One that the PC release still had inside but never started. The host is sent to the match's area, the
HUD shows the next mission ("Start the 'Supply Drop!' mission"), and standing on its marker and pressing **Y** starts a
countdown and then the mission for every player. When a mission ends the game shows its own results screen and the
**vote** for the next mission, then starts it. Friends who join (online or in split screen) load straight into the
match and appear next to the host, and the score screen shows the players' own names. A match never touches your story save: its saves go to
`SunsetOverdriveReborn\ChaosSquadSaves`. Also fixed: the game deletes old saves through a kind of path the mod's save
redirect did not know, so while you were a guest the game could delete an old save from your real save folder. It
cannot now, and every save the game deletes is written in the log.

**New in 1.8: shared collectables, a new game with everyone's own character, names, TAA and every setting in the
game's menus.** In any game together (online co-op, free roam, split screen), **whatever one player collects every
player gets**: Fizzie balloons, Fizzco security cameras, smelly shoes, toilet paper, Overcharge hologram signs and the
rest, with the count and the rewards. In split screen, when player 1 chooses **New Game**, every player starts a new
game in their own save and **makes their own character**; a **ready board** at the top shows "PLAYER 1 READY  PLAYER 2
NOT READY", and nobody leaves the character creator until everyone is done. The first time the game starts it asks for
**your name** (or keep the default), with an on-screen keyboard for controllers, and **two players with the same name**
are shown as "Tommy (1)" and "Tommy (2)". **TAA Sharpness** sharpens the picture when the game's temporal anti-aliasing
(now called **TAA (SMAA 2x)** in its Anti-Aliasing option) is on. Every setting of the F10 menu is now also in the
game's own Options (Monitor, Your Name, how players connect, the world list, what to host, players' own saves), and
the banner at the start shows only the name and version.

**New in 1.7: split screen players' controllers work, and every player keeps their own hero.** The game claims each
controller with a lock that only one copy of the game can hold, so until now only player 1's copy could read a
controller: each copy now has locks of its own. The other players' copies **load their own game first** (their own
saves, so their own look, weapons and ammo) and then **join player 1 by themselves** as soon as player 1 is playing,
with a message on their screen while they wait. **Three players** now get two parts on top and one wide part across
the bottom. On screens wider than 16:9, and in wide split screen parts, the **health bar, weapon gauge, minimap and
the other side parts of the HUD sit at the screen's sides**, and a new **HUD Screen Cracks** setting hides only the
cracked-glass art. Story cutscenes were tested in split screen with a new game: they play on player 1's whole screen.

**New in 1.6: your own name, your own controller, and 8 players in free roam.** Set **Your name** on the
Multiplayer page: it shows in the world list, to the other players and over your hero in their game (where the game
used to show its leftover "BashUrFace"). **Split screen** starts with a join screen like Iron Brigade Reborn's: each
player presses A on the controller they want, or ENTER to play with the keyboard and mouse. Two players are now always
one above the other, each picture fills its half, and **cutscenes play on player 1's whole screen**, not in every
part. A **free roam and Chaos Squad** game takes **up to 8 players** (story missions are off in it); story co-op still
takes 4. And **EXIT TO DESKTOP** is back at the bottom of the title screen, under the new **SPLIT SCREEN** item.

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

1. Download `Sunset-Overdrive-Reborn-1.7.zip` from the [Releases](../../releases) page.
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
- **Play together (experimental):** up to 4 players in the host's story, or up to 8 in free roam, over the internet
  with no VPN (listen server or P2P), or on your own network, each with the name they choose. Host or join from MULTIPLAYER on the title screen: a world list, invite codes or an
  address. See [Playing together](#playing-together).
- **Shared collectables:** in a game together, a collectable one player picks up, breaks, tags or scans is collected
  in every player's game too (with its count, rewards and message), and it disappears from their world. See
  [Playing together](#playing-together).
- **Your name** is asked the first time the game starts (type one, or keep the default Steam name), with an on-screen
  keyboard for controllers. It lives in the mod's settings only, never in a save. Two players with the same name get
  numbers: "Tommy (1)", "Tommy (2)".
- **Split screen:** 2 to 4 players on one PC. Each extra player gets a copy of the game in their part of the screen
  (halves one above the other, or quarters), the controller or keyboard and mouse they pick on the join screen, and
  their own saves, and joins player 1's game by itself. Cutscenes play on player 1's whole screen. See
  [Split screen](#split-screen).
- **HUD on wide screens:** the health bar, weapon gauge, minimap, objectives and style meter move out to the screen's
  sides instead of the middle 16:9 (Options, Advanced Video, **Ultrawide: HUD at the Sides**), and **HUD Screen
  Cracks** off hides the cracked-glass art at the corners while keeping the health bar, gauge and minimap.
- **Ultrawide:** on 21:9 and 32:9 screens the game cropped the top and bottom of the picture; now it shows more at
  the sides instead (Hor+).
- **Post-processing the game never offered:** vignette, color grading, lens dirt, lens flare and enemy outlines on
  or off, contrast-adaptive sharpening, **TAA Sharpness** (its own amount while the game's TAA is on), and motion blur
  off everywhere (cutscenes included). Presets: Clean Image and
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
- **Save safety:** the game never deletes a save: every save it deletes (each autosave deletes the one before, and
  the Load Game menu deletes) or writes over is moved or copied to `SunsetOverdriveReborn\OldSaves` (the last 500).
  Your saves are backed up when the game starts and they changed since the last backup (the last 10, in
  `SunsetOverdriveReborn\SaveBackups`; a save found only in a backup about to go is kept in OldSaves). While you are a guest in a friend's game the game's saves go to
  `SunsetOverdriveReborn\GuestSaves` (in a Chaos Squad match, to `SunsetOverdriveReborn\ChaosSquadSaves`), so their
  world can never overwrite your story. Files in the save folder that are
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
| Stutter while moving through the city | Vulkan (DXVK), above-normal priority and no power-saving cores. Measured in 1.5 at a 120 fps cap: no frame over 20 ms standing still or crossing the city at 30 and 45 m/s. In 1.10 (DirectX 11, NVMe SSD): 2 km at 45 m/s, 99.9% of frames under 18.6 ms, worst 22.4 ms |
| "Install on a hard drive, not an SSD" (stutter said to be worse on NVMe; marked dubious) | Not needed: measured in 1.10 on an NVMe SSD, a save loads in about 2 s and the game's streaming thread almost never waits for the drive (it keeps 8 reads of up to 680 KB in flight; 0.01 s of waiting in a whole load), and moving through the city does not stutter (row above). The log says which drive the game is on (NVMe SSD, SSD or hard drive) |
| Green glow and flickering corruption with depth of field | The depth of field passes are checked as they run: any pixel that is not a number (what drew the green blocks on some drivers) is replaced by its neighbours. Depth of field can stay on |
| "Save files have been corrupted" when they are not | Fixed: the game read every file in its save folder as a save, so Steam Cloud's `steam_autocloud.vdf` came out as a corrupted one. Only real saves reach the game now (no Steam Cloud changes or read-only files needed). The same file was behind crashes in the save menus |
| Weapon-switch keybinds swap, and do not stick | Fixed. The game bound the Next Weapon row's key to "previous" and the other way round, so the two swapped whenever you applied; and a change only took once you left the menu. Both are fixed: what you set is what you get, right away |
| Textures and shadows flicker on Windows 7 below 1080p | Not reproduced (Windows 11). Keep the game at 1080p or more and use **Render Scale** for a lighter load |
| The game does not start, or crashes on New Game | Not reproduced in 1.5 (a dozen cold starts and a new game). An antivirus that blocks `Sunset.exe` can cause it |
| No multiplayer on PC | Back, experimental: up to 4 players in the host's story (8 in free roam) over the internet (no VPN), P2P or your own network, and split screen (see [Playing together](#playing-together)), and Chaos Squad matches (1.9) |
| Button prompts are always Xbox | PlayStation and Nintendo pictures, chosen by the controller in use (Options > Gameplay > Button Prompts) |
| No vibration on the Steam version | Fixed in 2.0: the game sends its vibration to Windows' own XInput, past the mod, so only Xbox controllers shook. It now goes through the mod to every controller (PlayStation, Nintendo, DirectInput force feedback), and to each player's own in split screen |


Reported online
-------

What players report on the game's Steam forum and elsewhere (checked in December 2026), and what the mod does about
each. Mission bugs in the game's own scripts are listed with the players' workarounds: the mod does not change how
missions run.

| Report | What the mod does |
| --- | --- |
| "Save files have been corrupted" at every start; crash when that save is deleted in the menu; instant crash with Steam Cloud on | Fixed since 1.5: Steam Cloud's `steam_autocloud.vdf` is kept out of the game's save list, so there is no false corrupted save to delete. Steam Cloud can stay on |
| "Game crashed and my save is gone" (after hours of play, sometimes at a menu) | Fixed in 1.10: the game deletes the previous save each time it saves; now every save it deletes or writes over is kept in `SunsetOverdriveReborn\OldSaves`, and the backups at each start keep older states. Copy one back into `%LOCALAPPDATA%\Sunset\Saves\<id>` to restore it |
| Random crashes "every 30 minutes" for some players | Not reproduced in hours of play on the test PC. The mod fixes the crashes it found (save list, Steam Cloud, multiplayer) and writes any crash with its call stack to `SunsetOverdriveReborn.log`, so one can be tracked down |
| Won't launch, or crashes at New Game | Usually an antivirus blocking `Sunset.exe` (the developers' pinned post); add an exception. Not reproduced otherwise |
| Weapon-switch keys swap; Mouse feels wrong | Keybinds fixed (see the table above). The mouse acceleration of the 2018 release was patched by the developers; the mod's input modes stop the mouse and a controller from fighting |
| Only 16:9 / can't pick 1080p or 4K; no FOV option | Any resolution the monitor offers, ultrawide fix and an FOV slider up to 120 |
| Stutter, "how bad is the SSD stuttering?" | Measured: none on an NVMe SSD (see the table above) |
| Freeze or black screen with Vulkan on an AMD card | The driver resetting the GPU (`VK_ERROR_DEVICE_LOST`); the game restarts with DirectX 11 on its own (1.10) |
| "Monster's Ball" (Dawn of the Rise of the Fallen Machines): Fiona never answers after the giant ball charge | A mission script that can stall at unlimited frame rates; the player who reported it got past by setting 60 FPS before restarting the mission. With the mod, set the frame rate cap to 60 (Options or F10, Display) for that mission |
| Hepcat's VAT upgrade mission will not finish | The game's own mission bug; players finished it after the other side missions shown at the time (or after the story) |
| Third base's tower defence ended early | The game's own mission script; not reproduced |
| Polish text bug, a bugged achievement | Not reproduced (English, no achievement tracking on the test copy) |

Playing together
-------

**Experimental.** Sunset Overdrive on PC still has Insomniac's own LAN network code, unused since Chaos Squad's
Xbox servers shut down. The mod brings it back for co-op in the host's world. The host chooses the kind of game
(**Game type** on the Multiplayer page, before hosting):

| Game type | Players | What you can do |
| --- | --- | --- |
| **Story co-op** (default) | Up to **4** (the host and 3 friends) | The host's story, missions and cutscenes, with friends tagging along |
| **Free roam** | Up to **8** | Free roam in the host's world. A story mission takes 4: with more players, the host picks the 3 who come along (see below) |
| **Chaos Squad** | Up to **8** | A Chaos Squad match in the host's world: its riot missions, one after another, with the vote for the next one (see below) |

In a story co-op game:

- **The host** plays their own save: the story, every cutscene, their progress.
- **Friends who join** tag along in the host's world. You see each other, free roam together and fight the same
  enemies, and you can come along on the host's story missions.
- **Following the host:** if a friend is more than 75 m from the host for a few seconds (a cutscene, a mission start
  or fast travel moved the host on), the game's own hero warp brings them next to the host, with a loading screen when
  it is far. **Go to the host** on the Multiplayer page does it at once, and **Follow the host** turns the automatic
  part off for free roaming on your own. When the host dies, the checkpoint restart brings everyone back anyway.

In a free roam game:

- **Up to 8 players** roam the host's world together.
- **Story missions and quests:** with 4 players or fewer, one starts just as in story co-op. With more, the host gets
  the **Story Mission** screen: up and down (D-pad or arrows), A or SPACE ticks a player, START or ENTER starts, B or
  ESC keeps everyone roaming. Up to 3 players come along; the others are sent back to the title screen with a note
  (their own saves are never touched), and the mission starts by itself once they have left.
- **While the mission runs** the game takes no more than 4 players: anyone else who tries to join is told the host is
  on a story mission. When it is done, or given up, the game is open to 8 again, and a split screen player who was sent
  back joins again on their own.

In a Chaos Squad match:

- **The host** chooses Game Type **Chaos Squad**, hosts, then picks Continue Game or Load Game. Use a save that is out
  in the city: the match's areas follow how far the save is in the story (Horror Night only at the very start, all
  four areas later on). The world becomes the match: the host is taken to the match's area with a loading screen, and
  the HUD shows the mission to start.
- **Missions:** go to the mission's marker and press **Y**. After a "Mission Starting In" countdown the mission
  starts for every player. When it ends the game shows its results, then the **vote** for the next mission (it closes
  by itself when its timer runs out), then starts that mission and brings everyone back in.
- **Friends** join the usual way (world list, invite code, or split screen with the Game Type set to Chaos Squad) and
  appear next to the host. When the next mission starts they first come back where the host was and are brought along
  to the host a few seconds later, with a loading screen.
- **Saves:** while the match is on, the game's saves go to `SunsetOverdriveReborn\ChaosSquadSaves`, so your story
  save never changes. Going back to the title screen ends the match.

Everyone needs the same version of Sunset Overdrive Reborn (2.0) and the same Steam version of the game.

**Your name:** the first time the game starts, the mod asks for it (type one, or **Use the default**: your Steam name);
a controller types on the on-screen keyboard (D-pad and A, then **Use this name**), a keyboard just types (ENTER when
done). Change it later in Options, Gameplay, **Your Name** (choose CHANGE NAME), on the Multiplayer page, or in F10. It
is what the world list, the join screen and the other players see, and the name over your hero in their game. It is
saved as `Name=` under `[Multiplayer]` in `SunsetOverdriveReborn.ini` (and `NameChosen=1`), never in a save, so
changing it never touches your game. When two players have the same name, the host numbers them in the order they
joined: "Tommy (1)" and "Tommy (2)".

**Collectables are shared.** In a game together (online co-op, free roam, split screen), anything one player collects
counts for every player: Fizzie balloons, Fizzco security cameras, smelly shoes, toilet paper, Overcharge hologram
signs, flags, tags, intel and the rest. Each game collects it the game's own way (the count goes up, the "12 / 50"
message shows, rewards for every so many are given, and its save remembers it). A collectable near the other player
disappears from their world at once; one elsewhere is already collected when they get there. One they already had is
left alone, so nothing is counted twice.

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
with their player count and kind of game: press **Join** next to one (**Refresh the world list** looks again). Or type the host's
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
- Your own story is safe while you are a guest or in a Chaos Squad match (see Save safety above).
- Chaos Squad has no matchmaking or Chaos Squad lobby (on Xbox One the servers did that): the host's world is the
  match, and friends join it like any other game. The notes below have the details.

How it works, with the code addresses, is in [`source/CHAOS-SQUAD-NOTES.md`](source/CHAOS-SQUAD-NOTES.md). In short:
the PC build never calls the session's Host function, it encrypts every message with an Xbox Live key it does not
have (so every message was empty), and the main menu never marks itself ready for online play without a loaded save.
The mod hosts the session itself, starts the game with `-cryptography none`, and marks the menu ready.


Split screen
-------

2 to 4 players on one PC, the way Iron Brigade Reborn does it: the game draws one player's view, so each extra player
gets **a copy of the game of their own**, in their part of the screen, and it joins player 1's game by itself.

1. Plug in a controller for each player who wants one.
2. On the title screen, choose **SPLIT SCREEN** (or F10, **Multiplayer**, **Choose players**). The join screen opens.
3. Each player presses **A** on the controller they will play with, or **ENTER** on the keyboard to play with the
   keyboard and mouse. Players are numbered in the order they join. **B** or **ESC** leaves.
   Each player can name themselves there: a player who has no name yet starts on the name editor (a controller types
   on its on-screen keyboard: D-pad, A to type, X to delete, Y when done; the keyboard types, ENTER when done). **Y**
   (or **TAB**) changes a name later. Each card shows **READY** once its name is done.
4. When everyone is in, press **START** or **SPACE**. The other players' games start in their parts of the screen and
   wait on their title screen for player 1's choice.
5. Player 1 presses **Continue Game** or **Load Game**: the other players **load their own game** (their own hero,
   weapons, ammo and progress) and **join player 1 by themselves** as soon as player 1 is playing (a few seconds; even
   during player 1's opening cutscene).
   Or player 1 presses **New Game**: every player's game goes to its New Game save slots, each player picks an empty
   slot and **makes their own character** (body type, face, skin, hair and the rest). A **ready board** at the top of
   every part shows who is done ("PLAYER 1  READY    PLAYER 2  NOT READY"); a player who finishes first stays on the
   last step until everyone is ready ("Everyone is ready: press A to start"). Then each game starts, and the other
   players join player 1.
   Until they are in, each of the other games shows what it is doing at the bottom of its part.

- **Screen layout:** 2 players one above the other; 3 players with players 1 and 2 side by side on top and player 3
  across the whole bottom; 4 players in quarters. Each picture fills its part.
- **HUD:** in a wide part the health bar, weapon gauge, minimap, objectives and style meter sit at the part's sides
  (Options, Advanced Video, **Ultrawide: HUD at the Sides**).
- **Controls:** each player plays with what they chose on the join screen, and a game only reads its own player's
  controller. One player can have the keyboard and mouse: any player, not only player 1.
- **Each player's own hero:** players 2 to 4 keep their saves in `SunsetOverdriveReborn\SplitScreen\Player N` (a copy
  of player 1's the first time), and their copy continues the newest of them before joining, so they keep their own
  look, weapons and ammo. To change a player's look, body type or gender, use the game's Wardrobe in that player's own
  game: start split screen and let them play while player 1 is still on the title screen (they join when player 1
  starts). A player with no save of their own joins from the title screen with the game's default hero. This is
  `GuestsLoadOwnSave=1` under `[SplitScreen]` in `SunsetOverdriveReborn.ini` (0: everyone joins from the title screen).
- **Cutscenes** play on player 1's whole screen, on top of the other parts, and the parts come back when it ends.
- **Names:** each player names themselves on the join screen (player 1's is **Your name**); players 2 to 4 can also
  be named on the Multiplayer page (F10), under Split screen. Each name shows over that player's hero.
- **Collectables** one player gets are everyone's (see Playing together).
- **Sound** comes from player 1's game only.
- Split screen hosts a story co-op game (up to 4), so friends on the internet can join too.
- **End split screen** (F10, Multiplayer) closes the other games and gives player 1 the whole screen back; closing
  player 1's game closes them too.
- Every copy of the game uses memory and graphics power of its own: 4 players need a strong PC (tested on a Radeon
  RX 9070 XT at 3840x2160).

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
In 1.6: the title screen with all seven items (EXIT TO DESKTOP shows again and asks before quitting); the split screen
join screen (player 1 on the keyboard and a test controller for player 2, and the other way round) and two players one
above the other, both pictures filling their halves, in the host's world; the names over the heroes ("Player 2" in the
host's game and the host's name in player 2's, matched to each hero by where it is on screen); a cutscene in split
screen (the game's cutscene signal set by hand) taking player 1's game to the whole screen and back; the player limits
with test connections (a story co-op host let in 4 and turned the 5th away, a free roam host let in 8 and turned the
9th away); and a story mission asked for in a free roam game for 8 (it did not start, and the notice showed). Not
tested in 1.6: eight real copies of the game in one world, 3 or 4 players in split screen, and a real story cutscene
during split screen.
In 1.7: a new game in split screen (an empty save slot): its opening story cutscene took player 1's game to the whole
screen and gave player 1 the top half back when it ended, and player 2 joined by itself during it; player 2's
controller (a test controller) opening its pause menu and turning its camera, which did nothing before 1.7; player 2
loading its own save and joining player 1 from it with its own hero and weapon (player 1 had just started a new game
with no weapon); three players (two quarters on top, player 3 across the bottom, all in player 1's world); the HUD at
the sides of 32:9 parts (health bar, weapon gauge and minimap at the left edge) and back to 16:9 for the full-screen
cutscene; HUD Screen Cracks off and on while playing; and the waiting message on player 2's screen. Not done in 1.7:
idle animations are not kept the same between players (each game still picks a hero's idle fidgets itself). Not
tested: a 21:9 monitor (the HUD was tested in 32:9 split screen parts), the Wardrobe in a split screen player's game,
and real controllers.
In 1.8 (with the developer build's test hooks: the commands, controller and keys below go through the mod, not real
hands): the first-start name prompt (the controller moving over the on-screen keys and typing, the keyboard typing,
Backspace and ENTER; the name saved only to the mod's settings); Options, Gameplay, **Your Name** (the default name, and
CHANGE NAME opening the editor); every new row in the game's Options set to a choice and back (TAA Sharpness, how
players connect, the world list, what to host, players' own saves, HUD Screen Cracks; Monitor shows the monitors);
the Anti-Aliasing option showing **TAA (SMAA 2x)**; the start banner showing only "Sunset Overdrive Reborn 1.8"; split
screen with **New Game**: player 2's game went to its own save slots by itself, both players made a character (player
2 a woman, player 1 a man), the ready board showed NOT READY / READY, player 1 waited on the last step until player 2
was done, then both games started and player 2 joined player 1 in the train station with her own character; both
players moving and turning their cameras; split screen with **Continue** for 2, 3 and 4 players (each continuing their
own game, then all in player 1's world in the city, each with their own hero, all four moving and looking around);
**shared collectables** both ways (player 1 collected smelly shoes and player 2's game counted them; player 2 collected
one and player 1's game collected it too, in sight). Not done or not working in 1.8, said plainly: **Chaos Squad is
still not playable** (the call the mod's notes took for "start a Chaos Squad mission" turned out to start the crafting
system's Night Defense missions, so no Chaos Squad mission was started); **eight real copies of the game in one world
were not run**: on this test PC (32 GB of memory) each copy reserves about 4 GB, and with 4 copies only 6 GB of the
memory Windows can hand out was left, so 8 copies would have run the PC out of memory (the 8-player limit itself was
tested with test connections in 1.6, and the mod's developer split screen can now start up to 8 copies for a PC that
has the memory); the game's **TAA** did not stay on when chosen and applied in its Options on this PC (it went back to
SMAA), so TAA Sharpness could not be seen working; the **Wardrobe** in a split screen player's game (the character
creator, which is the Wardrobe's own screen, was used by both players); idle animations are still not kept the same
between players; real controllers.
In 1.9 (developer build test hooks again; host and split screen player 2 on one PC, DirectX 11): a **Chaos Squad
match** from Continue Game with Game Type Chaos Squad: the riot game manager made instead of the story's, the match's 4
areas set, the host taken to the match's area, and the HUD showing "Start the 'Supply Drop!' mission"; alone, the
Supply Drop! mission started with Y ("Deliver supplies to the boat 0/9"). With **two players**: player 2's game loaded
into the match around the host and its hero appeared beside the host's (both games saw 2 heroes, no falling or
respawning in a loop), and each game showed the other's name over their hero. Both players went to the "Trolley Ride"
marker, the host pressed Y, and both screens showed the countdown, "Mission Started" and its objective ("Clear
barricades from the tracks"). When it ended, both games opened the game's Chaos Squad score screen and then the
vote, and the vote started the next mission ("Clean the Sewage Plant") on both; player 2 was brought to the host
after the respawn. Three missions ended that way (Trolley Ride, Clean the Sewage Plant and a timed "Collect the
points!" mission; all three as "Mission failed", since nobody played them), and the score screen named the players
"Kowabunga" (YOU) and "Player 2". Every save the match made went to `ChaosSquadSaves`, and every delete the game made there was kept
out of the real save folder (the log says so for each one). Not done in 1.9: a mission played to success, a match played to its very end, friends
joining a match over the network from another PC (the same code path as split screen player 2, which joins through
the network code too), 8 players in a match, Vulkan with two copies (see Not there yet).

In 1.10 (developer build): the game's autosave on loading a save "deleted" the save before it twice, and both times
the file was moved to `OldSaves` (the log says so); a start with unchanged saves made no new backup, and one after a
save did. Vulkan, on the test PC's AMD Radeon RX 9070 XT: two copies froze at split screen start (both waiting in a
`Map` that read a result back from the GPU, no thread in the driver), and so did one copy left on the title screen;
DXVK's log showed `VK_ERROR_DEVICE_LOST` each time. With vsync off in split screen the host crashed instead, at the
moment player 2's copy found no usable Vulkan GPU. The watch was tested with a pretend device loss: 7 seconds later
the game restarted with DirectX 11 on its own, and Vulkan stayed on in the settings. Loading (DirectX 11, NVMe SSD,
the new developer trace): Continue loaded in about 1.7 to 2.3 s, reading about 630 MB (the streaming thread waited
0.01 s for its reads), and a 45 m/s run over 2 km had 2 frames over 20 ms (worst 22.4 ms). Memory: one copy commits
about 4.5 GB at the title screen and 5.6 GB in the world (2 GB of it in RAM).
**Chaos Squad with 8 players** (DirectX 11): copies were added one at a time while watching Windows' memory. Five
copies at the title screen left 2.9 GB of the PC's 34 GB commit limit (32 GB of RAM and a page file that does not
grow), so a sixth copy, or five in a match, would have run Windows out of memory; four copies in a match left 1.5 GB.
So the match had 4 real copies and 4 test players (connections that join the host's game and stay in it, now
answering its pings): the host counted 8 players for the whole match, the 3 other copies loaded into it beside the
host (4 heroes in the world), and when the host started "Urban Jungle Gym I" all 4 copies started it at the same
moment (the same save and cutscene in each copy's log). Eight real copies on one PC need about 45 GB of commit: a
page file of about 16 GB or more on a 32 GB PC.

In 1.11 (developer build, DirectX 11): a free roam game with the host, 3 split screen copies and 3 test players (7
players). Starting a quest on the host opened the Story Mission screen with the 6 other names, the first 3 ticked;
ticking a fourth and pressing ENTER was refused ("Pick up to 3 players"). With the keyboard, and again with controller
presses, Player 2 (a split screen copy) was swapped for Tester 1: Player 2 and Testers 2 and 3 were sent back (Player
2's copy showed the note and went to its title screen), Player 2 was turned away while it tried to join again, and
the quest started on its own 3 seconds later with 4 players (its state in the game went from "can start" to
"running"). When the quest was set back to "can start" by hand (its end was not played), the game opened to 8 again
within 2 seconds, Player 2's copy joined again on its own, and the host's world had 4 heroes again. With 4 players, a quest
started with no screen, a 5th player was turned away until it was over and let in after. B and ESC kept everyone
roaming. The first test found that a split screen copy that was sent back went straight back into the host's world
(split screen copies reach the host's game directly): fixed. Not tested in 1.11: a quest started by talking to its
giver in the world (the test called the game's own mission start, the call the quest giver makes), a story mission
played to its end, and players on another PC.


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
- **Chaos Squad:** no matchmaking and no Chaos Squad lobby (the host's world is the match). A whole match played to
  its end (past the last mission of the last area) has not been tested, nor its end screens, nor a match with a save
  at the very start of the story (Horror Night). Between missions, friends get a short loading screen as they are
  brought to the host. On the Chaos Squad screens (the score after a mission) your own name is always right, and with
  one friend theirs too; with three players or more the others still show the game's leftover name.
- **Vulkan on the test PC's AMD Radeon RX 9070 XT:** the graphics driver resets the GPU now and then under Vulkan
  (`VK_ERROR_DEVICE_LOST` in `dxvk\Sunset_d3d11.log`), alone or in split screen, at times within minutes, while
  DirectX 11 ran for hours without it. Four copies on Vulkan had worked on the same PC earlier the same day, so it
  looks like the driver's state rather than the game (a restart of the PC or a driver update may clear it). The mod
  cannot stop a driver reset; it restarts the game with DirectX 11 when one happens (see New in 1.10). If it keeps
  happening, use DirectX 11 (Display page), or `OthersRenderer=1` under `[SplitScreen]` for split screen.
- **Vibration** was tested with SDL's virtual DualSense and DualShock 4 (the game's vibration reached them, one
  player's each in split screen), not with real controllers in hand: report one that does not shake.
- **Names over heroes in split screen:** when several split screen heroes stand within a metre or two of each other
  (as they do just after joining), a name can show over the wrong one, and a name stays on a marker the HUD already
  named.
- **TAA:** the game's own temporal anti-aliasing (SMAA 2x) went back to SMAA when applied on the test PC; TAA Sharpness
  is ready for when it is on.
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
