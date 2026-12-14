# <img style="width: 52px; height: 52px;" src="images/logo.png"> Sunset Overdrive Reborn

Sunset Overdrive on PC, fixed up. The PCGamingWiki issues are fixed, and you get Vulkan through DXVK, a field of view
slider up to 120, an ultrawide fix, post-processing switches the game never had, a frame rate cap of your choice,
support for almost every controller, and a modern in-game menu that works with mouse, keyboard or controller.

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

1. Download `Sunset-Overdrive-Reborn-1.1.zip` from the [Releases](../../releases) page.
2. Copy everything in it into the folder that contains `Sunset.exe`.
3. Start the game. Press **F10** (or **Back + Start** on a controller) for the options.

To uninstall, delete `xinput9_1_0.dll`, the `dxvk` folder, `SunsetOverdriveReborn.ini` / `.log` and the
`SunsetOverdriveReborn` folder (it holds the save backups: keep a copy if you want them).


Features
-------

- **A modern menu:** F10 or Back + Start. Every option with a short explanation, changes apply at once, mouse,
  keyboard and controller all work in it, and the game gets no input while it is open.
- **Vulkan by default:** the game runs on Vulkan through [DXVK](https://github.com/doitsujin/dxvk) 3.2.1, with
  DirectX 11 one click away (Display page). If Vulkan ever fails to start, the next start goes back to DirectX 11 by itself.
- **Field of view:** a slider from 60 to 120 degrees (the game's own is 69).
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
  worn sticks.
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
| Fixed 16:9: ultrawide is zoomed in | Ultrawide fix (Hor+) and FOV slider |
| Keyboard/mouse and controller fight (weapon wheel, camera, prompts) | Input: **Last used wins** (default), or controller only / keyboard + mouse only |
| Stutter while moving through the city | Vulkan (DXVK), above-normal priority and no power-saving cores |
| Depth of field green glow on old Nvidia drivers | Turn depth of field off in the game, or update the driver |
| No multiplayer on PC | Back, experimental: co-op in the host's world (see [Playing together](#playing-together)); Chaos Squad matches not yet |
| No vibration on the Steam version | Not yet: the Steam build sends no vibration to XInput |
| Weapon-switch keybinds swap | Not yet: bind them the other way round, as PCGamingWiki says |


Playing together
-------

**Experimental.** Sunset Overdrive on PC still has Insomniac's own LAN network code, unused since Chaos Squad's
Xbox servers shut down. The mod brings it back for co-op in the host's world:

- **The host** plays their own save: the story, every cutscene, their progress.
- **Friends who join** come along in the host's world. You see each other, free roam together and fight the same
  enemies, and you can tag along on the host's story missions.

Everyone needs Sunset Overdrive Reborn 1.1 and the same Steam version of the game.

**To host:** at the main menu, open the mod menu (F10), Multiplayer page, **Host a game**. Then press Continue or Load
Game as usual. The page shows your invite code. Friends can join while you play.

**To join:** at the main menu, Multiplayer page: **Find games on this network** (same network), or type the host's
invite code (`SO-XXXX-XXX`) or address and press **Join**. The game loads the host's world.

**Over the internet:** use a VPN that puts you on one network, such as [Tailscale](https://tailscale.com),
[ZeroTier](https://www.zerotier.com) or [Radmin VPN](https://www.radmin-vpn.com), and join by the host's VPN address
(or the invite code the host's page shows while the VPN is the main network). Without a VPN, internet play is not
there yet.

What to expect:

- It is early: the game's network code was written for 2014's Chaos Squad, not for the story, and things can go out
  of sync or crash, mostly for the player who joins. The mod already fixes the crashes found so far.
- Your own story is safe while you are a guest (see Save safety above).
- Chaos Squad itself (its lobby, missions and voting) is not playable yet.
- On a PC that runs two copies for testing, turn on **Keep running in the background**.

How it works, with the code addresses, is in [`source/CHAOS-SQUAD-NOTES.md`](source/CHAOS-SQUAD-NOTES.md). In short:
the PC build never calls the session's Host function, it encrypts every message with an Xbox Live key it does not
have (so every message was empty), and the main menu never marks itself ready for online play without a loaded save.
The mod hosts the session itself, starts the game with `-cryptography none`, and marks the menu ready.


Tested
-------

On Windows 11 with a Radeon RX 9070 XT at 3840x2160: the menu, Vulkan (DXVK), the field of view up to 120, the
post-processing switches, the 120 fps cap, borderless mode, intro skip and the crash report. Playing together was
tested with two copies on one PC (host in the story, guest joining by LAN search). Controllers, ultrawide screens,
the input modes and playing over a real network or VPN are not tested yet: report what you find.


Supported game versions
-------

The Steam release of 2018 (Sunset.exe link stamp 1544120614). The field of view and ultrawide fix check the game's
code first and stay off on any other build; everything else works through Windows and Direct3D and does not depend
on the build. `SunsetOverdriveReborn.log` says what was found.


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
