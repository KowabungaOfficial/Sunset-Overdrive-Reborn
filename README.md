# <img style="width: 52px; height: 52px;" src="images/logo.png"> Sunset Overdrive Reborn

Sunset Overdrive on PC, fixed up. The PCGamingWiki issues are fixed, and you get Vulkan through DXVK, a field of view
slider up to 120, an ultrawide fix, post-processing switches the game never had, a frame rate cap of your choice,
support for almost every controller, and a modern in-game menu that works with mouse, keyboard or controller.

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

1. Download `Sunset-Overdrive-Reborn-1.4.zip` from the [Releases](../../releases) page.
2. Copy everything in it into the folder that contains `Sunset.exe`.
3. Start the game. The mod's settings are in the game's Options menu; **F10** (or **Back + Start** on a controller)
   opens the mod's own menu with every option and its explanation.

To uninstall, delete `xinput9_1_0.dll`, the `dxvk` folder, `SunsetOverdriveReborn.ini` / `.log` and the
`SunsetOverdriveReborn` folder (it holds the save backups: keep a copy if you want them).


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
- **Play together (experimental):** host or join from the Multiplayer page, by LAN search, address or invite code.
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
  `SunsetOverdriveReborn\GuestSaves`, so their world can never overwrite your story.


PCGamingWiki issues
-------

| Issue | What the mod does |
| --- | --- |
| Blurry or wrong-sized with Windows display scaling above 100% | The game is made DPI aware: no compatibility settings needed |
| The window does not change size with the resolution | Window mode fits the window to the resolution |
| Only 16:9 resolutions, from a short list | Any resolution the monitor offers, plus render scale (Options > Video) |
| Fixed 16:9: ultrawide is zoomed in | Ultrawide fix (Hor+) and FOV slider |
| Keyboard/mouse and controller fight (weapon wheel, camera, prompts) | Input: **Last used wins** (default), or controller only / keyboard + mouse only. **Controller only** takes over only once you press something on a connected controller, so the keyboard and mouse never stop working with no controller plugged in |
| Stutter while moving through the city | Vulkan (DXVK), above-normal priority and no power-saving cores |
| Depth of field green glow on old Nvidia drivers | Turn depth of field off in the game, or update the driver |
| No multiplayer on PC | Back, experimental: co-op in the host's world, with friends brought along when they fall behind (see [Playing together](#playing-together)); Chaos Squad matches not yet |
| Button prompts are always Xbox | PlayStation and Nintendo pictures, chosen by the controller in use (Options > Gameplay > Button Prompts) |
| No vibration on the Steam version | Not yet: the Steam build sends no vibration to XInput |
| Weapon-switch keybinds swap | Fixed. The binding was right all along (Next Weapon = wheel down): the game's two mouse wheel pictures were the wrong way round, so the Keybinds screen showed Next Weapon as "wheel up" |


Playing together
-------

**Experimental.** Sunset Overdrive on PC still has Insomniac's own LAN network code, unused since Chaos Squad's
Xbox servers shut down. The mod brings it back for co-op in the host's world:

- **The host** plays their own save: the story, every cutscene, their progress.
- **Friends who join** come along in the host's world. You see each other, free roam together and fight the same
  enemies, and you can tag along on the host's story missions.
- **Following the host:** if a friend is more than 75 m from the host for a few seconds (a cutscene, a mission start
  or fast travel moved the host on), the game's own hero warp brings them next to the host, with a loading screen when
  it is far. **Go to the host** on the Multiplayer page does it at once, and **Follow the host** turns the automatic
  part off for free roaming on your own. When the host dies, the checkpoint restart brings everyone back anyway.

Everyone needs the same version of Sunset Overdrive Reborn (1.4) and the same Steam version of the game.

The title screen keeps single player and multiplayer apart, the way co-op games such as Saints Row do: **Continue
Game**, **New Game** and **Load Game** are single player, and **MULTIPLAYER** opens the Multiplayer page (host, the
list of games, invite codes). The same page is in the mod menu (F10).

**To host:** title screen, **MULTIPLAYER**, **Host a game**. Then press Continue Game or Load Game as usual. The page
shows your invite code, and your game appears in friends' game lists. Friends can join while you play.

**To join:** title screen, **MULTIPLAYER**. Games hosted on your network are listed with their player count: press
**Join** next to one. Or type the host's invite code (`SO-XXXX-XXX`) or address and press **Join**. The game loads the
host's world. The list also works over VPNs that pass broadcasts (ZeroTier, Radmin VPN); with Tailscale use the code.

**Over the internet:** use a VPN that puts you on one network, such as [Tailscale](https://tailscale.com),
[ZeroTier](https://www.zerotier.com) or [Radmin VPN](https://www.radmin-vpn.com), and join by the host's VPN address
(or the invite code the host's page shows while the VPN is the main network). Without a VPN, internet play is not
there yet.

What to expect:

- It is early: the game's network code was written for 2014's Chaos Squad, not for the story, and things can go out
  of sync or crash, mostly for the player who joins. The mod already fixes the crashes found so far.
- Your own story is safe while you are a guest (see Save safety above).
- Chaos Squad itself (its lobby, missions and voting) is not playable yet. Work has started: every Chaos Squad mission
  is still in the PC game's data, as extra zones of the city, and in a developer build the mod can now switch the game
  into Chaos Squad mode and make it load the Chaos Squad base zone (RS_GLOBAL). The notes below have the details.
- On a PC that runs two copies for testing, turn on **Keep running in the background**.

How it works, with the code addresses, is in [`source/CHAOS-SQUAD-NOTES.md`](source/CHAOS-SQUAD-NOTES.md). In short:
the PC build never calls the session's Host function, it encrypts every message with an Xbox Live key it does not
have (so every message was empty), and the main menu never marks itself ready for online play without a loaded save.
The mod hosts the session itself, starts the game with `-cryptography none`, and marks the menu ready.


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
screenshot at night did not show a clear difference: tell me what you see in daylight. Controllers, ultrawide screens,
the input modes and playing over a real network or VPN are not tested yet: report what you find.


Supported game versions
-------

The Steam release of 2018 (Sunset.exe link stamp 1544120614). The field of view and ultrawide fix check the game's
code first and stay off on any other build; everything else works through Windows and Direct3D and does not depend
on the build. `SunsetOverdriveReborn.log` says what was found.


Not there yet
-------

- **Model level of detail:** buildings and props still switch to their simpler models at the game's own distances.
- **A few button pictures** in some pause and crafting menus (the big A/B/X/Y on splatters) are still Xbox; the
  pictures from the game's main button set (the one the Options menu and most prompts use) follow the setting.
- **Chaos Squad matches.** The missions are in the game's files and a developer build can switch the game into Chaos
  Squad mode (its base zone loads), but its menus, voting and matches do not start yet.
- **Split screen.** The game draws one player's view; up to four players on one PC needs a second camera, HUD and
  controller-to-player mapping that the engine does not have.
- **Internet play without a VPN.** The game's network code needs the host's address to be reachable; there is no
  relay or NAT punch-through yet.


Building from source
-------

Everything is in `source/`. It builds the 64-bit DLL from Linux, macOS or Windows with [Zig](https://ziglang.org/)
as the compiler.

```sh
pip install ziglang       # Zig 0.17
cd source
./get-deps.sh             # Dear ImGui, MinHook, SDL 2, DXVK
./build.sh                # -> out/xinput9_1_0.dll
```

`DEV=1 ./build.sh` makes the developer build: it can write the game's decrypted code to a file for study
(Ctrl+Shift+F11) and takes test commands from `SunsetOverdriveReborn_cmd.txt`. Never share the dump: it is the game's code.


Credits
-------

[Dear ImGui](https://github.com/ocornut/imgui), [MinHook](https://github.com/TsudaKageyu/minhook),
[SDL 2](https://www.libsdl.org/), [SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB) and
[DXVK](https://github.com/doitsujin/dxvk); the
sharpening follows AMD FidelityFX CAS. Licences in `THIRD-PARTY-NOTICES.txt`. Sunset Overdrive belongs to Insomniac
Games and Microsoft; this project is not affiliated with them.
