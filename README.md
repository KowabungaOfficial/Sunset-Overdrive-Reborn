# <img style="width: 52px; height: 52px;" src="images/logo.png"> Sunset Overdrive Reborn

Sunset Overdrive is back on PC, fixed up and playable together again. Now with Vulkan through DXVK, any resolution your monitor offers, a FOV slider up to 120, an ultrawide fix, a borderless window, a frame rate cap of your choice, post-processing switches the game never had, draw distance and detail settings the engine really uses, support for almost every controller with matching button pictures and vibration, split screen for up to four players on one PC, online co-op that players host themselves (listen server or P2P, with a world list and invite codes), Chaos Squad matches, and saves that are never lost. All of it in the game's own menus.


<h2 align="center">Screenshots (Split Screen and Co-Op)</h2>
<p align="center">
  <img src="images/Splitscreen.jpg" width="49%">
  <img src="images/Co-op.jpg" width="49%">
</p>

> [!WARNING]
> Claude Opus 5.5 was used to do a lot of this work.
>
> I just provide files and give it the vision.

Sunset Overdrive Reborn is `xinput9_1_0.dll`, which sits next to the game (plus the `dxvk` folder for Vulkan, and
the `SunsetOverdriveReborn` folder with the P2P helper for online play). It adds its options to the game's own
Options menu, reads Xbox, PlayStation, Switch and most other controllers, and brings back the game's unused network
code for co-op. No game file is changed, and it works offline.


Installation
-------

1. Download the zip from the latest release on the [Releases](../../releases).
2. Copy everything in it into the folder that contains `Sunset.exe`.
3. Start the game. The mod's settings are in the game's Options menu; **F10** (or **Back + Start** on a controller)
   opens the mod's own menu with every option and its explanation.

To uninstall, delete `xinput9_1_0.dll`, the `dxvk` folder, `SunsetOverdriveReborn.ini` / `.log` and the
`SunsetOverdriveReborn` folder (it holds the P2P helper, the save backups and the split-screen players' saves: keep a
copy of the saves if you want them).


Linux and Steam Deck
-------

Sunset Overdrive Reborn runs on Linux and the Steam Deck through Proton (Steam's Windows compatibility layer), with the
same files as on Windows.

> [!NOTE]
> These steps haven't been tested on Linux or a Steam Deck yet. If something doesn't work, open an
> [issue](../../issues) and attach `SunsetOverdriveReborn.log`.

1. Install Sunset Overdrive in Steam. On a Steam Deck, do steps 2 and 3 in Desktop Mode (Steam button > Power >
   Switch to Desktop).
2. Open the game folder: in Steam, right-click Sunset Overdrive > Manage > Browse local files. It is the folder with
   `Sunset.exe` in it.
3. Download the zip from the latest release on the [Releases](../../releases) and copy everything in it into that
   folder.
4. Proton uses its own `xinput9_1_0.dll` unless it is told to load the one next to the game. In Steam, open Sunset
   Overdrive's Properties > General > Launch Options and put in:
   ```
   WINEDLLOVERRIDES="xinput9_1_0=n,b" %command%
   ```
5. Start the game. On a Linux PC, if Steam doesn't offer Play:
   Properties > Compatibility > Force the use of a specific Steam Play compatibility tool, then pick Proton
   Experimental or the newest Proton.

To uninstall, delete the same files as on Windows and clear the launch options.

**On a Steam Deck**

- **The mod menu:** View + Menu (Back + Start) opens it, so no keyboard is needed.
- **Options > Video:** Resolution 1280x800. **Video (Advanced):** a frame rate limit of 60, or 30 for longer battery
  life. A Render Scale below 100% gives more frame rate.
- **Typing:** the name screen has its own on-screen keyboard for controllers; anywhere else, STEAM + X opens Steam's.
- **Steam Cloud** can stay on. The false "Save files have been corrupted" message, which made Deck players turn it
  off, is fixed by the mod.
- The Deck's controls reach the game as an Xbox pad, so the button pictures are Xbox, which match the Deck's A, B, X
  and Y.
- **Split screen** opens a window for each player's copy of the game, and Game Mode shows one window at a time, so play
  split screen in Desktop Mode (not tested yet).

**Notes for Linux**

- **Vulkan (DXVK):** Proton already runs DirectX 11 on Vulkan with its own DXVK, so the game is on Vulkan either way:
  Graphics API Vulkan uses the mod's DXVK 3.2.1 from the `dxvk` folder, DirectX 11 uses Proton's.
- **Button Prompts:** Steam Input shows most controllers to the game as an Xbox pad, so Automatic picks Xbox pictures.
  With a PlayStation or Nintendo pad, set Button Prompts to PlayStation or Nintendo.
- **Saves** are in the game's Proton prefix:
  `steamapps/compatdata/847370/pfx/drive_c/users/steamuser/AppData/Local/Sunset/Saves` in your Steam library (the
  folder Windows calls `%LOCALAPPDATA%\Sunset\Saves`). The mod's `OldSaves` and `SaveBackups` stay in the
  `SunsetOverdriveReborn` folder next to `Sunset.exe`.
- **Online co-op** works as on Windows, and Linux and Windows players can play together (the same mod version and the
  same Steam version of the game for everyone). The P2P helper, `sor_p2p.exe`, runs through Proton too.


Features
-------

- **Settings in the game's own menus:** the Options menu (title screen and pause menu) gets the mod's rows in the
  game's own style:
  - Video: **Resolution** at the top, where the game's Display Resolution was (every resolution your monitor offers,
    any shape, not only the game's 16:9 list), **Window Mode** under Display Mode (the game's own, borderless or a
    window), **Anti-Aliasing** (Off, FXAA, SMAA, SMAA T2x or TAA, TAA by default) with the **TAA Sharpness** slider under it, and
    **Render Scale** (50% to 200%).
  - Video (Advanced): **Frame Rate Limit** at the top, where the game's Frame Rate Throttle was, **Draw Distance** and
    **Level of Detail** (see below), field of view, vignette, lens dirt, lens flare, color grading, enemy outlines,
    ultrawide full picture, frame rate counter, Vulkan or DirectX 11, motion blur off everywhere and radial blur.
  - Controller: **Gyro Aiming** (off, always on, or while aiming), its sensitivity, vertical sensitivity, how it turns,
    invert and calibration.
  - Gameplay: **Button Prompts** (Automatic, Xbox, PlayStation or Nintendo), input device, extra stick deadzone,
    **Screen Shake**, keep running and mute in the background, skip intro videos, **Update Notices**.

  On a controller, the D-pad's left and right change the row you are on straight away (no need to press A first).

  Resolution, render scale and window mode are applied when you close the Options menu, as the game does with its
  own video settings. The game's files are not changed: the menus are extended in memory while the game loads them.
- **A modern menu:** F10 or Back + Start. Every option with a short explanation, changes apply at once, mouse,
  keyboard and controller all work in it, and the game gets no input while it is open.
- **Vulkan by default:** the game runs on Vulkan through [DXVK](https://github.com/doitsujin/dxvk) 3.2.1, with
  DirectX 11 one click away (Display page). If Vulkan ever fails to start, the next start goes back to DirectX 11 by itself.
- **Field of view:** a slider from 60 to 120 degrees (the game's own is 69).
- **Draw distance and level of detail:** the game's own sliders for these were never read by the engine. The mod's
  **Draw Distance** (Far, Very Far, Maximum) keeps the small things on streets and roofs and the lights visible up to
  four times farther before they fade out; **Level of Detail** (High, Very High, Maximum) makes the texture streamer
  load sharper textures for distant surfaces sooner (at Maximum, full detail across the city) and makes the shadow maps
  bigger (2048, 3072 or 4096 instead of 1536: sharper shadows, from the next start). Where buildings switch to their
  low-detail stand-ins stays the game's own: loading more of the city at full detail brings its characters and props
  too, and the game's pools for them overflow (it crashed in testing). Ambient occlusion: the game's SSAO already runs
  all of its levels (Options > Video > Advanced > SSAO).
- **Play together (experimental):** up to 4 players in the host's story, or up to 8 in free roam, over the internet
  with no VPN (listen server or P2P), or on your own network, each with the name they choose. Host or join from
  **MULTIPLAYER** on the title screen, a full-screen menu made for the controller (the mouse and keyboard work too):
  a world list that fills in by itself, invite codes or an address. In a game, the pause menu's **MULTIPLAYER** tab
  lists the players (ask to teleport to one, with their yes; track one on the minimap), starts Chaos Squad or takes
  you back to single player; the minimap shows every other player with a number and colour of their own, and the
  pause menu's map shows where they are right now, with their names. See [Online co-op](#online-co-op).
- **Shared collectables:** in a game together, a collectable one player picks up, breaks, tags or scans is collected
  in every player's game too (with its count, rewards and message), and it disappears from their world. See
  [Online co-op](#online-co-op).
- **Your name** is asked the first time you choose MULTIPLAYER (type one, or keep the default Steam name), with an
  on-screen keyboard when you use a controller (with the keyboard and mouse you just type). It lives in the mod's
  settings only, never in a save. Two players with the same name get numbers: "Tommy (1)", "Tommy (2)".
- **Split screen:** 2 to 4 players on one PC. Each extra player gets a copy of the game in their part of the screen
  (halves one above the other, or quarters), the controller or keyboard and mouse they pick on the join screen, and
  their own saves, and joins player 1's game by itself. Cutscenes play on player 1's whole screen. See
  [Split screen](#split-screen).
- **HUD on wide screens:** the health bar, weapon gauge, minimap, objectives and style meter move out to the screen's
  sides instead of the middle 16:9 (Options, Advanced Video, **Ultrawide: HUD at the Sides**), and **HUD Screen
  Cracks** off hides the cracked-glass art at the corners while keeping the health bar, gauge and minimap.
- **Ultrawide:** on 21:9 and 32:9 screens the game drew a 16:9 picture with black bars at the sides; now the
  picture fills the screen's width and shows more at the sides, with the same height as at 16:9 (Hor+).
- **Anti-aliasing:** **TAA** by default: the mod's own temporal anti-aliasing. The camera visits sixteen places spread
  over each pixel and the mod keeps its own picture of the past frames, so a still picture builds up sixteen samples a
  pixel, close to a picture rendered at 1.5 times the resolution. The past follows the game's motion vectors and the
  depth buffer, is checked against the current frame (no ghost trails) and starts fresh where something comes out from
  behind something else. None of the game's SMAA passes run with it. **TAA Sharpness** sharpens the 3D picture before
  the HUD is drawn, and **SMAA Fallback** runs the mod's SMAA (below) on every frame before TAA blends them: still pictures get
  SMAA's edges too, and where TAA has no past frames to blend (fast motion, things coming into view, the frame after a
  cut) the edges stay smooth. **SMAA T2x** is the game's
  own temporal anti-aliasing (SMAA on every frame plus the frame before, two samples a pixel), with the mod's resolve
  by default (Improved SMAA T2x: no ghost trails, on while the camera moves). **FXAA** (the mod's own, at FXAA
  3.11's highest quality, before the HUD is drawn) and **SMAA** (the mod's own too: the reference SMAA at its highest
  preset, Ultra, also before the HUD) are the other choices. The game's own SMAA barely smoothed anything.
- **Post-processing the game never offered:** vignette, color grading, lens dirt, lens flare (the sun's too) and
  enemy outlines on or off, motion blur off everywhere (cutscenes included), and radial blur (the streaks when you
  boost on rails) on or off. Presets: Clean Image and Original Look. Motion blur,
  depth of field, film grain, bloom and SSAO stay in the game's own Video > Advanced page.
- **Screen shake** on or off (explosions, landings, hits and heavy weapons).
- **Gyro aiming:** turn a DualSense, DualShock 4, Switch Pro, Joy-Con or any other controller with a gyro to aim, as
  precise as a mouse, always or only while aiming. Calibration is automatic.
- **Updates:** when a newer Sunset Overdrive Reborn is on GitHub, the game asks once on the main menu (2.23 --> 2.24): Yes
  downloads it, puts it in place and restarts the game; No asks again next time; Never Show Again turns the notices off
  (Options > Gameplay > Update Notices turns them back on).
- **Display:** borderless fullscreen (instant Alt+Tab), or a framed window that matches the resolution, on the
  monitor of your choice. Alt+Enter switches between them.
- **Frame rate:** a steady cap at 30, 60, 90, 120, 144, 165 or 240, and a frame rate counter.
- **SSD stutter fix** (DirectX 11): the hitches the game has while you travel with a fast drive on DirectX 11 are
  smoothed out, after Vevo999's [SunsetIOFix](https://github.com/Vevo999/SunsetIOFix). See [Vulkan (DXVK)](#vulkan-dxvk).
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
- **Quality of life:** skip the intro video (straight to the main menu), mute in the background, keep running in the background (no pause when
  you switch windows), PNG screenshots with F12, and full CPU speed (no efficiency cores on Windows 11).
- **Save safety:** the game never deletes a save: every save it deletes (each autosave deletes the one before, and
  the Load Game menu deletes) or writes over is moved or copied to `SunsetOverdriveReborn\OldSaves` (the last 500).
  Your saves are backed up when the game starts and they changed since the last backup (the last 10, in
  `SunsetOverdriveReborn\SaveBackups`; a save found only in a backup about to go is kept in OldSaves). In a friend's game
  or a Chaos Squad match the game's saves go to `SunsetOverdriveReborn\Sessions` while it lasts, and your character's
  save is written back when it ends, with your own story (see Your character online), so a friend's world or a match
  can never overwrite your story. Files in the save folder that are
  not saves (Steam Cloud's `steam_autocloud.vdf`) no longer make the game say your saves are corrupted.


Where the options are
-------

Options (title screen and pause menu). Every row is also in the F10 menu, with its explanation.

| Page | Options |
| --- | --- |
| Video | Resolution (every resolution your monitor offers, any shape; in the place of the game's Display Resolution), anti-aliasing (Off, FXAA, SMAA, SMAA T2x, TAA), TAA sharpness, monitor, render scale (50% to 200%), SMAA fallback (TAA), window mode |
| Video (Advanced) | Frame rate limit (in the place of the game's Frame Rate Throttle), field of view, draw distance, level of detail, vignette, lens dirt, lens flare, color grading, enemy outlines, ultrawide full picture, HUD at the sides, HUD screen cracks, frame rate counter, graphics API (Vulkan or DirectX 11), SSD stutter fix, motion blur off everywhere, radial blur |
| Controller | Gyro aiming (off, always on, while aiming), gyro sensitivity, gyro vertical sensitivity, gyro: turn with, gyro: invert left / right and up / down, gyro calibration |
| Gameplay | Button prompts, input device, extra stick deadzone, screen shake, keep running and mute in the background, skip intro videos, keep the mouse in the window, all controllers, high priority, update notices, co-op: follow the host, your name, how players connect, show my game on the world list, the kind of game to host, your online character (story or separate) and how a separate one starts, split screen players' own saves |

On a controller, left and right on the D-pad change the row you are on straight away.

The title screen has **MULTIPLAYER** (host or join: the world list, invite codes, an address) and **SPLIT SCREEN**
(the join screen). Motion blur, depth of field, film grain, bloom and SSAO stay in the game's own Video (Advanced)
rows. Rows marked RESTART take effect the next time the game starts; resolution, render
scale and window mode are applied when you close the Options menu, as the game does with its own video settings.


Vulkan (DXVK)
-------

Video (Advanced) > Graphics API, and F10 > Display. On by default.

- **On:** the game draws through DXVK 3.2.1 (the `dxvk` folder), which runs the game's DirectX 11 on Vulkan.
- **Off:** the game draws with Windows' own DirectX 11, as it always did.
- A change takes effect the next time the game starts. Nothing in the game folder is swapped: the mod loads DXVK from
  the `dxvk` folder itself.
- If Vulkan can't start, the next start goes back to DirectX 11 by itself.
- **Driver resets:** if the graphics driver resets the GPU (DXVK's log says `VK_ERROR_DEVICE_LOST`; seen on an AMD
  Radeon RX 9070 XT), the game would wait forever. The mod notices within seconds (no frame for 6 seconds and DXVK's
  log naming the device loss) and restarts the game with DirectX 11. Vulkan stays on for the next start; the second
  time in a day it is turned off.
- **Split screen:** `OthersRenderer=1` under `[SplitScreen]` in `SunsetOverdriveReborn.ini` runs the other players'
  copies on DirectX 11.
- DXVK writes `dxvk\Sunset_d3d11.log`.

**SSD stutter fix** (Video (Advanced) and F10 > Display: Off, **With DirectX 11** (the default) or Always; from the
next start). On DirectX 11 with a fast drive the game streams a whole batch of the city's textures in one go and then
makes hundreds of them on the GPU in one frame, and it reads small results back from the GPU every frame, which waits
for the GPU: hitches of 20 to 150 ms while you travel. Vulkan does not have them. The fix, after Vevo999's
[SunsetIOFix](https://github.com/Vevo999/SunsetIOFix) (a proxy `xinput9_1_0.dll` too, so the two could not be used
together; MIT licence):

- **Reading pace:** the game's reads of its data files (the streaming thread and the async reader) are given out at up
  to 600 MB/s after a 2 MB burst, the way a quick hard drive delivers them; never on the game's main thread.
- **Loader budget:** the threads that make textures and buffers in the background get 2 ms of each frame for it; past
  that they wait for the next frame (at most 4 ms), so a burst is spread over a few frames. Never during a loading
  screen.
- **Read-backs:** a small read-back from the GPU sends the GPU the work waiting for it, then waits at most 12 ms for the
  new result, else it gets the last finished one (a frame older) instead of stopping the frame. The game paces itself
  by these results, so if they keep coming late (more than a quarter of them over 2 seconds), the fix leaves the
  read-backs to the game for the rest of the session, as without it, and says so in the log.
- **Shader cache:** the game's shaders are noted in `SunsetOverdriveReborn_shadercache.bin` and all made at start-up on a
  thread of their own; when the game asks for one it already has, it gets that one (DirectX 11 drivers make the same
  shader again at full cost).

`[Advanced]` in `SunsetOverdriveReborn.ini`: `StutterFix` (0 off, 1 with DirectX 11, 2 always), `StutterMaxMBps`,
`StutterBurstMB`, `StutterLoaderBudgetMs`, `StutterReadbackWaitMs` and `StutterShaderCache`. The log says what it did
every 30 seconds.


Controllers and button pictures
-------

- Every pad is read by SDL 3 (built into the DLL) and shown to the game as an Xbox pad: Xbox, PlayStation (DualSense,
  DualSense Edge, DualShock 4 and 3), Switch Pro and Joy-Cons, 8BitDo, Stadia, Steam Deck and hundreds of others, by
  cable or Bluetooth.
- **Gyro aiming** (Options > Controller, or F10 > Controls) with any controller SDL reads a gyro from: DualSense,
  DualShock 4, Switch Pro, Joy-Cons, Steam Deck and others. The gyro turns the camera directly, like a mouse
  (sensitivity 1.00 turns the camera as far as the controller turned: real world sensitivity), on foot and on rails, and not in menus,
  cutscenes or the weapon wheel. Modes: always on, or only while aiming (left trigger). Player space (the default)
  works however the controller is held; world space, local yaw and local roll are there too. Calibration is
  automatic while the controller rests (GamepadMotionHelpers); Gyro Calibration > Calibrate Now if the camera drifts.
  Aiming in (a narrower view) lowers the sensitivity in proportion.
- **Vibration** on every controller with motors. The game sends its vibration to Windows' own XInput, past the mod,
  so before only Xbox controllers shook; it now goes through the mod to the controller you play with (Xbox,
  PlayStation, Nintendo, and DirectInput force feedback for others), and in split screen to each player's own.
  `SunsetOverdriveReborn.log` says for each controller whether it vibrates.
- **Button Prompts** (Gameplay): Automatic, Xbox, PlayStation or Nintendo. The PlayStation and Nintendo pictures are
  drawn for the mod in the game's brush style. On Automatic they change the moment you plug a controller in, follow
  the controller you are using, and go to the one still connected when you unplug one (Xbox when none is left).
  Steam's virtual pad does not override a real controller's pictures.
- **Input Device** (Gameplay): **Last used wins** (default), controller only, or keyboard and mouse only, so the two
  stop fighting over the weapon wheel, the camera and the prompts. Controller only takes over only once you press
  something on a connected controller.
- **Extra Stick Deadzone** for worn sticks.
- With the Steam overlay on, the game's controller reads went to the overlay instead of the mod; they now go straight
  to the mod.
- A pad whose buttons come out wrong: put a line for it in `gamecontrollerdb.txt` next to `Sunset.exe`
  ([SDL format](https://github.com/mdqinc/SDL_GameControllerDB)).
- **All Controllers** off leaves only Windows' own XInput (Xbox controllers).
- Still Xbox: a few button pictures in some pause and crafting menus.


Supported game versions
-------

The Steam release of 2018 (Sunset.exe link stamp 1544120614). The field of view and ultrawide fix check the game's
code first and stay off on any other build; everything else works through Windows and Direct3D and does not depend
on the build. `SunsetOverdriveReborn.log` says what was found.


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
- **Starting:** on the join screen player 1 picks **CONTINUE** or **NEW GAME** (left and right on player 1's
  controller, or the arrow keys); **START** or SPACE begins, and once every player's game is ready, player 1's game
  continues (or starts the new game) by itself, the others with it. With no saves yet it is a new game.
- **Names:** each player names themselves on the join screen (player 1's is **Your name**; Y on a controller or TAB
  on the keyboard changes it); players 2 to 4 can also be named on the Multiplayer page (F10), under Split screen.
  Each name shows over that player's hero.
- **Collectables** one player gets are everyone's (see [Online co-op](#online-co-op)).
- **Sound** comes from player 1's game only.
- Split screen hosts a story co-op game (up to 4), so friends on the internet can join too.
- **End split screen** (F10, Multiplayer) closes the other games and gives player 1 the whole screen back; closing
  player 1's game closes them too.
- Every copy of the game uses memory and graphics power of its own: 4 players need a strong PC (tested on a Radeon
  RX 9070 XT at 3840x2160).


Online co-op
-------

**Experimental.** Sunset Overdrive on PC still has Insomniac's own LAN network code, unused since Chaos Squad's
Xbox servers shut down. The mod brings it back for co-op in the host's world. The host chooses the kind of game
(**Game** on the **Host a Game** screen, before hosting):

| Game type | Players | What you can do |
| --- | --- | --- |
| **Story co-op** (default) | Up to **4** (the host and 3 friends) | The host's story, missions and cutscenes, with friends tagging along |
| **Free roam** | Up to **8** | Free roam in the host's world. A story mission takes 4: with more players, the host picks the 3 who come along (see below) |
| **Chaos Squad** | Up to **8** | A Chaos Squad match in the host's world: its riot missions, one after another, with the vote for the next one (see below) |

In a story co-op game:

- **The host** plays their own save: the story, every cutscene, their progress.
- **Friends who join** tag along in the host's world, as their own character (see below). You see each other, free
  roam together and fight the same enemies, and you can come along on the host's story missions.
- **Following the host:** if a friend is more than 75 m from the host for a few seconds (a cutscene, a mission start
  or fast travel moved the host on), the game's own hero warp brings them next to the host, with a loading screen when
  it is far. A **teleport request** (see below) takes you to any player who says yes, and
  **Follow the host** (F10, Multiplayer) turns the automatic part off for free roaming on your own. When the host dies, the checkpoint restart brings everyone back anyway.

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

- **The host** chooses **Chaos Squad** on the Host a Game screen, then **Host and Continue Game** or **Host and Load
  Game**; or, while playing single player, the pause menu's MULTIPLAYER tab > **Play Chaos Squad** (the game goes
  back to the title screen, hosts the match and continues by itself). Use a save that is out
  in the city: the match's areas follow how far the save is in the story (Horror Night only at the very start, all
  four areas later on). The world becomes the match: the host is taken to the match's area with a loading screen, and
  the HUD shows the mission to start.
- **Missions:** go to the mission's marker and press **Y**. After a "Mission Starting In" countdown the mission
  starts for every player. When it ends the game shows its results, then the **vote** for the next mission (it closes
  by itself when its timer runs out), then starts that mission and brings everyone back in.
- **Friends** join the usual way (world list, invite code, or split screen with the Game Type set to Chaos Squad) and
  appear next to the host. When the next mission starts they first come back where the host was and are brought along
  to the host a few seconds later, with a loading screen.
- **What you earn stays with your character,** host and friends alike (see Your character online): weapons, amps,
  outfits, money, levels. The match's missions stay out of your story. Split screen players keep what they earn in
  their own saves. Going back to the title screen ends the match; **Back to Single Player** (pause menu, Options >
  MULTIPLAYER) ends it and continues your own game.
- **Find a Chaos Squad Match** (the Multiplayer screen on the title screen, or the pause menu's MULTIPLAYER tab) puts
  you in a match with whoever else is looking, like the big multiplayer modes of other games. First pick the character
  you bring (Online Character: Story or Separate; the choice is remembered), then the mod looks at the
  world list and your network for a matchmade Chaos Squad game of the same version with room, and joins it (one that
  is still in its lobby first, the fullest first; a match already on takes players too). With none, you host one, and
  the others who look join you:
  - **The lobby:** you are in the city with whoever has joined, and the bottom of the screen shows the players and
    the time left. With 2 players or more a 60 second countdown starts (with 8 the match starts at once). Alone, the
    match starts after 2 minutes, and others can still join it then. Two players waiting alone in two lobbies end up
    in one.
  - **When the countdown ends** every player in the lobby is taken to the first mission's marker and the mod presses Y
    there, which starts the mission for everyone (the mission's own countdown, then its cutscene). This works with the
    game in the background too. If it does not start (the hero can land beside the mission's star, or be knocked
    down), the mod tries again, up to 3 times; after that, or with Keyboard and Mouse Only, the host is asked to stand
    on the star and press Y. Until then the first mission waits at its marker, and anyone may start it early the same
    way.
  - **No idle kick:** the game's own idle check (5 minutes without moving a stick: "No player activity detected", then
    out of the game) is off, so waiting in a lobby, or with the game in the background, does not throw you out. To
    have it back, put `-enable_afk_disconnect` (or `-afk_disconnect_time <seconds>`) in `LaunchOptions=` under
    `[Advanced]` in `SunsetOverdriveReborn.ini`.
  - A matchmade game is on the world list for everyone, whatever your World List setting.

**Your character online:** your character comes with you into every online game, whoever hosts: story co-op, free roam
and Chaos Squad, as a guest or as the host. It keeps everything it earns there (weapons and their levels, amps, traits,
outfits, money, levels and the rest, and your look), and it is saved on your own PC. **Online Character**
(Options, Gameplay; F10, Multiplayer; the Host a Game and Find a Chaos Squad Match screens; the pause menu's
MULTIPLAYER tab) chooses which one. Changing it asks first (**Switch** or **Keep**, with Keep picked to start), so a
press by mistake changes nothing; in Options and F10 the question comes when you close the menu.

- **Story** (the default): the hero from your own saves. Joining a friend, your game loads your newest save
  first, then joins (a few seconds longer than before). What it earns online carries over to single player, and what
  it earns in single player comes along online.
- **Separate:** one character for every online game, kept apart from your story in
  `SunsetOverdriveReborn\MultiplayerCharacter`; single player still plays your story saves. Hosting with it, your world
  is its world. **Separate Character: Starts As** decides how it begins: **New Character** (the game restarts once,
  about half a minute, you make your hero in the game's character creator, and the game then joins or hosts by itself)
  or **Copy of Your Story Save** (your look, weapons, amps and the rest). With no story save yet, you play it anyway.
- **Your story stays your own.** The game saves the world it is in, and in a friend's game that is your friend's
  world, with their missions on; in a Chaos Squad match, the match's. So while you are in one, the game's saves go to
  `SunsetOverdriveReborn\Sessions`, and your saves stay as they were. When it ends (Back to Single Player, the host
  quits or sends you back, a match ends) the mod writes your character's save: everything your character has now,
  with the missions of the save you came with. You continue right where your story was, with the earnings. A mission
  of your friend's that was done with you does not change your story (see Mission Fast-Forward). If the game closes
  during a session, the save is written the next time it starts.
- **Mission Fast-Forward** (like Borderlands): a story mission or side quest finished in a friend's game is noted for
  the character that was there (in `SunsetOverdriveReborn\MissionRecords`), unless your own story has done it already.
  When that mission starts in your own story later (or, for one you had already started, such as a side quest you had
  picked up, a few seconds after your world loads), a screen asks: **Skip It** (the game completes it for you the way
  it completes any mission: your story goes on, its unlocks and items are yours; its cash and Overcharge are not paid
  again, you got them in your friend's game) or **Play It** (you play it as usual, rewards and all, and you are asked
  again next time). Missions you finish in your own story are crossed off. Your friend's story is never changed, and
  neither is yours until you choose. Not for Chaos Squad missions, riots, collectables or repeatable missions. It is
  for single player only: never while you host (even alone), play in a friend's game or a Chaos Squad match, or
  play split screen; a question still open when you go online is put away and asked again in your own game.
- **Reconnecting:** if the connection to the host is lost while you play in their game (not when the host quits or
  sends you back, not when you leave), your character is saved and the game joins the same game again from the title
  screen by itself: up to 4 tries, 10 seconds apart. If the host's game is gone for good, the game goes on with a new
  host (below); if no one else was in it, your own game goes on (CONTINUE), with everything your character earned.
- **When the host leaves (host migration):** no one is sent back to their own game. The host's world is on the
  host's PC, so that world cannot be carried on; instead the game goes on as a new one: one of the players still in
  it (every player's game picks the same one) hosts the same kind of game (story co-op, free roam or Chaos Squad)
  with their own character, the same invite code and the same public or private setting, and the others join it by
  themselves: about 5 to 10 seconds on the title screen, and everyone keeps what their character earned. The world
  is then the new host's (in story co-op, their story). When the host only switched to another kind of game (the
  Multiplayer screen), everyone joins the host's new game instead: it keeps the invite code. When the connection to
  the host was lost (their game crashed, their internet went), the 4 tries to reconnect come first (about 45
  seconds in all). A matchmade Chaos Squad match has its own way: back on the title screen, one of
  them hosts a new lobby and the rest join it (15 second countdown). If the game is not found again within a
  minute, your own game goes on.
- **Saving:** the game saves as it always does (missions, checkpoints), and the mod saves too: every 5 minutes, when
  the connection to the host ends (the host quit, or switched to another kind of game), when the host sends you back
  to the title screen, and when you leave with Back to Single Player.

Everyone needs the same version of Sunset Overdrive Reborn (2.0 or later, the same for everyone) and the same Steam version of the game.

**Your name:** the first time you choose MULTIPLAYER, the mod asks for it (your Steam name is filled in: keep it or
type another); a controller types on the on-screen keyboard (D-pad, A types, X deletes, Y done), a keyboard just types
(ENTER when done). Change it later on the Multiplayer screen (**Your Name**), in Options, Gameplay, **Your Name**, or in F10. It
is what the world list, the join screen and the other players see, and the name over your hero in their game. It is
saved as `Name=` under `[Multiplayer]` in `SunsetOverdriveReborn.ini` (and `NameChosen=1`), never in a save, so
changing it never touches your game. When two players have the same name, the host numbers them in the order they
joined: "Tommy (1)" and "Tommy (2)".

**Collectables are shared.** In a game together (online co-op, free roam, split screen), anything one player collects
counts for every player: Fizzie balloons, Fizzco security cameras, smelly shoes, toilet paper, Overcharge hologram
signs, flags, tags, intel and the rest. Each game collects it the game's own way (the count goes up, the "12 / 50"
message shows, rewards for every so many are given, and its save remembers it). A collectable near the other player
disappears from their world at once; one elsewhere is already collected when they get there. One they already had is
left alone, so nothing is counted twice. In a friend's game a kind of collectable shows as soon as your story or the
host's has unlocked it.

The title screen keeps single player and multiplayer apart, the way co-op games such as Saints Row do: **Continue
Game**, **New Game** and **Load Game** are single player, and **MULTIPLAYER** opens the Multiplayer screen:

| Choice | What it does |
| --- | --- |
| **Host a Game** | The kind of game, how players connect and whether it is on the world list (left and right change them), then **Host and Continue Game**, **Host and Load Game** or **Host and Start a New Game**: the mod hosts and the title screen goes on by itself |
| **Join a Game** | The games on your network and on the world list, refreshed by themselves (X or F5 looks again): A or ENTER joins |
| **Join with an Invite Code** | The host's invite code or address |
| **Your Name** | The name the other players see |

In a game, the pause menu has a **MULTIPLAYER** tab after OPTIONS, with the game's own multiplayer icon and the game's
own multiplayer page from the console version (the one that offered Chaos Squad). The mod fills its list: the
other players (**Player 1: Name** and so on, the host being 1: **Request to Teleport** and **Track Player**), **Accept** / **Decline** a
teleport request and **Cancel** your own while there is one, **Find a Chaos Squad Match**, **Online Character** (Story or
Separate), **Play Chaos Squad** and **Play Online: Host This World** (from single player), **Switch
to Chaos Squad** and **Copy Invite Code** (while you host), and **Back to Single Player** (the pause menu closes, the
mod takes you to the title screen and your own save goes on). Up and down choose, A (or a click) does it; six rows
show at a time and they scroll with the choice. The pause menu's **map**
shows the other players where they are now, with their names, and moves them as they move.

The mod menu (F10) keeps its Multiplayer page too, with every setting.

**Teleport requests:** any player can ask to teleport to any other, host or guest alike (up to 8 players in free roam
and Chaos Squad, 4 in story co-op): choose them in the pause menu's MULTIPLAYER tab (or the Multiplayer screen's
**PLAYERS**) and **Request to Teleport**. The other player gets a small panel at the side of the screen (*"Joe wants
to teleport to your location. Allow?"* **ACCEPT** / **DECLINE**) while the game goes on:

- **Keyboard and mouse:** **F6** (`TeleportKey`) opens it: left / right or a click choose, ENTER does it, Y accepts,
  N declines, ESC closes it again (the request stays).
- **Controller:** **Back + A** accepts and **Back + B** declines at once; **Back + Y** opens it for the D-pad and A.
  Back on its own still opens the game's map (when you let go).
- **Every teleport needs a yes,** the host's too. A request ends by itself after 15 seconds; you can cancel your own
  (Back + B, F6 or the menu). Several requests wait in turn ("2 more requests waiting") and never replace each other.
- **One request at a time, then a pause:** a new one can be sent `TeleportCooldown` seconds after the last (10 by
  default; `[Multiplayer]` in `SunsetOverdriveReborn.ini`, 0 to 120; the host's setting counts).
- **The host checks every request** and tells everyone what happens: only the player who asked moves, and only for
  their own request (no forced, repeated or made-up teleports).
- **Where you land:** near the other player, where their hero stood on the ground a moment ago (not inside walls,
  under the city, in the air or on top of anyone), 1.5 to 15 m from them; if no such place is known, right next to
  them. Far away, with the game's own loading screen.
- **Missions stay intact:** while a story mission or quest runs in the host's world, teleports go to the host only
  (nobody skips ahead of it, and the host can't teleport away from it). Nobody teleports, or takes a teleport, in a
  cutscene, on a loading screen or while respawning. Your progress, inventory, health and missions are untouched.
- Requests end when either player leaves, when the game ends, and when it goes on with a new host.

**The minimap** shows every other player: a disc in their own colour with their number (their place in the game, the
host is 1; the same on every player's minimap). A player past the edge of the circle stays on the edge with a pointer
towards them, sliding round it as they move; a white triangle above or below the disc means they are more than 4 m
higher or lower. Discs never cover each other, follow the players smoothly at any frame rate, and jump at once after a
teleport or a respawn. The game's own marks, the map and its turning are as they were.

**Track Player** (the same player choices): their disc gets a white ring and the distance to them in metres, live,
until **Stop Tracking**, or they leave.

**How players connect** (**Players Connect** on the Host a Game screen, or F10's Multiplayer page). No VPN is needed for any of them:

| Choice | How it works |
| --- | --- |
| **Internet** (default) | A listen server: the host's game is the server, and friends connect straight to it. The mod asks the host's router to open TCP port 39750 (UPnP); if the router will not, friends still get in through P2P, with nothing to set up |
| **P2P** | Players connect through both routers (hole punching), or through a relay when a firewall is strict. No port to open. When a player can't reach the host's PC, the host's PC connects to the player instead |
| **Your own network** | Only players on the same network (LAN), found by themselves in the list |

A VPN (Tailscale, ZeroTier, Radmin VPN) still works with any of them, but is never required.

**To host:** title screen, **MULTIPLAYER**, choose how players connect, **Host a game**, then Continue Game or Load
Game as usual. The page shows your **invite code** (8 letters and digits, with a Copy button). Tick **Show my game on
the world list** to let anyone find it; otherwise friends join with the code. Friends can join while you play.

**To join:** title screen, **MULTIPLAYER**. The list shows games on your network and public games on the internet,
with their player count and kind of game: press **Join** next to one (**Refresh the world list** looks again). Or type the host's
invite code, or an address (`192.168.1.20`, `203.0.113.7:39750`), and press **Join**. The game loads the host's world.
When it does not work, the screen says why and what to do; the host sees who tried and why it failed.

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
- Your own story is safe while you are a guest or in a Chaos Squad match (see Save safety under Features).
- Chaos Squad's matchmaking and lobby are the mod's own (on Xbox One the servers did that): **Find a Chaos Squad
  Match**, or host one and have friends join it like any other game. The host's world is the match. The notes below
  have the details.
- Tested with copies of the game on one PC (split screen copies, and test connections for players 5 to 8): joining from
  the network list, story co-op, Chaos Squad missions with 4 players, a free roam game with 7, and
  the story mission picker. Matchmaking was tested with three copies set to P2P only, so they found and joined each
  other through the internet's relays and P2P tunnels: a match of three, joining a match already on, a dropped
  connection (back in the host's match in 8 seconds), a player leaving with Back to Single Player, the host leaving
  (the others carried on in a new lobby), and looking for a match from your own world. A three-player match went on
  past its first mission through the riot's votes, Night Defense and Defend Gumbo. For 2.13 the developer build's link
  also simulated bad networks between the copies: round trips of 30 to 550 ms, 1 to 25% of the game's packets lost,
  jitter, duplicated and out of order packets, and cut connections. At 550 ms the squad still finished a mission and
  voted on the next one in step; a 5 second outage changed nothing, and after a 25 second one the player was back in
  the match 7 seconds later; when the host's game was closed outright, everyone's character was saved. Copies ran at
  30, 60 and 120 fps at once (and capped at 144 to 240): heroes ran at the same speed at every frame rate, the others
  saw them about 0.3 s behind, always moving forward and stopping where they stopped, also while one copy froze for a
  second at a time. Hosts left during a fight and on a mission's reward screen (the group was in a new match within
  half a minute, and the old host joined it), and ten minutes of joining, leaving, dropping and saving at random ended
  with all three in one match, no crash, and steady memory. Real routers (strict NAT, CGNAT, firewalls) and two PCs
  over the internet are still untested.

How it works, with the code addresses, is in [`source/CHAOS-SQUAD-NOTES.md`](source/CHAOS-SQUAD-NOTES.md). In short:
the PC build never calls the session's Host function, it encrypts every message with an Xbox Live key it does not
have (so every message was empty), and the main menu never marks itself ready for online play without a loaded save.
The mod hosts the session itself, starts the game with `-cryptography none`, and marks the menu ready.


PCGamingWiki issues
-------

| Issue | What the mod does |
| --- | --- |
| Blurry or wrong-sized with Windows display scaling above 100% | The game is made DPI aware: no compatibility settings needed |
| The window does not change size with the resolution | Window mode fits the window to the resolution |
| Only 16:9 resolutions, from a short list | Any resolution the monitor offers, plus render scale (Options > Video) |
| Fixed 16:9: black bars or a zoomed-in picture on ultrawide | The picture fills 21:9 and 32:9 screens and shows more at the sides (Hor+), plus the FOV slider |
| Keyboard/mouse and controller fight (weapon wheel, camera, prompts) | Input: **Last used wins** (default), or controller only / keyboard + mouse only. **Controller only** takes over only once you press something on a connected controller, so the keyboard and mouse never stop working with no controller plugged in |
| Stutter while moving through the city | Vulkan (DXVK), above-normal priority and no power-saving cores; on DirectX 11, the SSD stutter fix (after SunsetIOFix: paced reads, a loader budget, read-backs that never stall, a shader cache). Measured at a 120 fps cap: no frame over 20 ms standing still or crossing the city at 30 and 45 m/s. On an NVMe SSD (DirectX 11): 2 km at 45 m/s, 99.9% of frames under 18.6 ms, worst 22.4 ms |
| "Install on a hard drive, not an SSD" (stutter said to be worse on NVMe; marked dubious) | Not needed: measured on an NVMe SSD, a save loads in about 2 s and the game's streaming thread almost never waits for the drive (it keeps 8 reads of up to 680 KB in flight; 0.01 s of waiting in a whole load), and moving through the city does not stutter (row above). The log says which drive the game is on (NVMe SSD, SSD or hard drive) |
| Green glow and flickering corruption with depth of field | The depth of field passes are checked as they run: any pixel that is not a number (what drew the green blocks on some drivers) is replaced by its neighbours. Depth of field can stay on |
| "Save files have been corrupted" when they are not | Fixed: the game read every file in its save folder as a save, so Steam Cloud's `steam_autocloud.vdf` came out as a corrupted one. Only real saves reach the game now (no Steam Cloud changes or read-only files needed). The same file was behind crashes in the save menus |
| Weapon-switch keybinds swap, and do not stick | Fixed. The game bound the Next Weapon row's key to "previous" and the other way round, so the two swapped whenever you applied; and a change only took once you left the menu. Both are fixed: what you set is what you get, right away |
| Textures and shadows flicker on Windows 7 below 1080p | Not reproduced (Windows 11). Keep the game at 1080p or more and use **Render Scale** for a lighter load |
| The game does not start, or crashes on New Game | Not reproduced (a dozen cold starts and a new game). An antivirus that blocks `Sunset.exe` can cause it |
| No multiplayer on PC | Back, experimental: up to 4 players in the host's story (8 in free roam) over the internet (no VPN), P2P or your own network, and split screen and Chaos Squad matches (see [Online co-op](#online-co-op)) |
| Button prompts are always Xbox | PlayStation and Nintendo pictures, chosen by the controller in use (Options > Gameplay > Button Prompts) |
| No vibration on the Steam version | Fixed: the game sends its vibration to Windows' own XInput, past the mod, so only Xbox controllers shook. It now goes through the mod to every controller (PlayStation, Nintendo, DirectInput force feedback), and to each player's own in split screen |


Reported online
-------

What players report on the game's Steam forum and elsewhere (checked in December 2026), and what the mod does about
each. Mission bugs in the game's own scripts are listed with the players' workarounds: the mod does not change how
missions run.

| Report | What the mod does |
| --- | --- |
| "Save files have been corrupted" at every start; crash when that save is deleted in the menu; instant crash with Steam Cloud on | Fixed: Steam Cloud's `steam_autocloud.vdf` is kept out of the game's save list, so there is no false corrupted save to delete. Steam Cloud can stay on |
| Endless loading screen after New Game, Continue or a load (mod 2.0 and 2.01) | Fixed in 2.02. It happened when the game is on another drive than the saves (a second drive on Windows; on Linux and the Steam Deck, the game on another drive than its Proton prefix). If a loading screen still never ends, attach `SunsetOverdriveReborn.log` to the report: after 90 seconds it gets a "Stuck report" with where the game waits |
| "Game crashed and my save is gone" (after hours of play, sometimes at a menu) | Fixed: the game deletes the previous save each time it saves; now every save it deletes or writes over is kept in `SunsetOverdriveReborn\OldSaves`, and the backups at each start keep older states. Copy one back into `%LOCALAPPDATA%\Sunset\Saves\<id>` to restore it |
| Random crashes "every 30 minutes" for some players | Not reproduced in hours of play on the test PC. The mod fixes the crashes it found (save list, Steam Cloud, multiplayer) and writes any crash with its call stack to `SunsetOverdriveReborn.log`, so one can be tracked down |
| Won't launch, or crashes at New Game | Usually an antivirus blocking `Sunset.exe` (the developers' pinned post); add an exception. Not reproduced otherwise |
| Weapon-switch keys swap; Mouse feels wrong | Keybinds fixed (see the table above). The mouse acceleration of the 2018 release was patched by the developers; the mod's input modes stop the mouse and a controller from fighting |
| Only 16:9 / can't pick 1080p or 4K; no FOV option | Any resolution the monitor offers, ultrawide fix and an FOV slider up to 120 |
| Stutter, "how bad is the SSD stuttering?" | Measured: none on an NVMe SSD (see the table above) |
| Freeze or black screen with Vulkan on an AMD card | The driver resetting the GPU (`VK_ERROR_DEVICE_LOST`); the game restarts with DirectX 11 on its own (see [Vulkan (DXVK)](#vulkan-dxvk)) |
| "Monster's Ball" (Dawn of the Rise of the Fallen Machines): Fiona never answers after the giant ball charge | A mission script that can stall at unlimited frame rates; the player who reported it got past by setting 60 FPS before restarting the mission. With the mod, set the frame rate cap to 60 (Options or F10, Display) for that mission |
| Hepcat's VAT upgrade mission will not finish | The game's own mission bug; players finished it after the other side missions shown at the time (or after the story) |
| Third base's tower defence ended early | The game's own mission script; not reproduced |
| Polish text bug, a bugged achievement | Not reproduced (English, no achievement tracking on the test copy) |


Not there yet
-------

- **Building detail in the distance:** the city streams in as 220 hexagonal tiles, loading the 11 within about 150 m
  in full and showing the rest as simplified "imposter" models. Loading more tiles in full was tried and works
  for a moment, but the game's pools of objects are a fixed size and it crashes (at 1.35x and 2.1x the distance), so
  buildings keep switching at the game's own distance. The code stays in the developer build, off.
- **A few button pictures** in some pause and crafting menus (the big A/B/X/Y on splatters) are still Xbox; the
  pictures from the game's main button set (the one the Options menu and most prompts use) follow the setting.
- **Chaos Squad:** the matchmaking and the lobby are the mod's own (the host's world is the match). A round's end (the
  personal rewards, the vote to continue, the next round's world) was tested with three players; a whole match played to
  its end (past the last mission of the last area) has not been, nor its final screens, nor a match with a save
  at the very start of the story (Horror Night). Between missions, friends get a short loading screen as they are
  brought to the host. On the Chaos Squad screens (the score after a mission) your own name is always right, and with
  one friend theirs too; with three players or more the others still show the game's leftover name.
- **Vulkan on the test PC's AMD Radeon RX 9070 XT:** the graphics driver resets the GPU now and then under Vulkan
  (`VK_ERROR_DEVICE_LOST` in `dxvk\Sunset_d3d11.log`), alone or in split screen, at times within minutes, while
  DirectX 11 ran for hours without it. Four copies on Vulkan had worked on the same PC earlier the same day, so it
  looks like the driver's state rather than the game (a restart of the PC or a driver update may clear it). The mod
  cannot stop a driver reset; it restarts the game with DirectX 11 when one happens (see [Vulkan (DXVK)](#vulkan-dxvk)). If it keeps
  happening, use DirectX 11 (Display page), or `OthersRenderer=1` under `[SplitScreen]` for split screen.
- **Vibration** was tested with SDL's virtual DualSense and DualShock 4 (the game's vibration reached them, one
  player's each in split screen), not with real controllers in hand: report one that does not shake.
- **Names over heroes in split screen:** when several split screen heroes stand within a metre or two of each other
  (as they do just after joining), a name can show over the wrong one, and a name stays on a marker the HUD already
  named.
- **A controller plugged in after the game started** (see 2.13): the fix was tested with the mod's own virtual
  controller, which the game handles like a real one; report a controller that still does nothing in the world.
- **Gyro aiming** was tested with SDL's virtual DualSense (turning and tilting moved the camera the right way), not
  with a real controller in hand: report a controller whose gyro turns the wrong way or drifts.
- **Flicker on Windows 7 below 1080p** is not reproduced on Windows 11 (see the table above).
- **Online play** was tested with copies of the game on one PC, with the network's trouble simulated; real routers
  (strict NAT, CGNAT, firewalls) and players on two PCs over the internet have not been tried yet (see Online co-op).
- **Mission Fast-Forward** keeps one set of notes for your story character, not one per save file: an older save
  loaded on purpose, or a new story, is offered the same skips (you can still choose to play the mission).


Building from source
-------

Everything is in `source/`. It builds the 64-bit DLL from Linux, macOS or Windows with [Zig](https://ziglang.org/)
as the compiler.

```sh
pip install ziglang       # Zig 0.17 (get-deps.sh also needs cmake and ninja to build SDL 3)
cd source
./get-deps.sh             # Dear ImGui, MinHook, SDL 3, GamepadMotionHelpers, DXVK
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
[SDL 3](https://www.libsdl.org/), [SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB),
[GamepadMotionHelpers](https://github.com/JibbSmart/GamepadMotionHelpers) and
[DXVK](https://github.com/doitsujin/dxvk); P2P and the world list through Iron Brigade Reborn's `ibr_net.dll`
([iroh](https://github.com/n0-computer/iroh) and [Nostr](https://github.com/nostr-protocol/nostr) crates); the
TAA Sharpness is AMD FidelityFX Super Resolution 1's RCAS and the FXAA pass follows Timothy Lottes' FXAA 3.11. Gyro aiming found where
the game keeps its camera's angles thanks to [Gyro4All](https://github.com/gfgerard/Gyro4All)'s research (no code from
it is in the mod). Licences in `THIRD-PARTY-NOTICES.txt`. Sunset Overdrive belongs to Insomniac
Games and Microsoft; this project is not affiliated with them.

Sunset Overdrive Reborn is released under the MIT License. See `LICENSE` and `THIRD-PARTY-NOTICES.txt`.


Changelog
-------

**2.24**
- Fixed: a player could find a friend's game but not get into it ("timed out"), while that friend could join them (issue
  #59). That happens when only one of the two routers lets the other PC in and the relay that helps out otherwise does
  not work. A player who does not get through now leaves a call, and the host's PC connects to them.
- Fixed: a PC clock that is a few minutes off no longer matters. A slow clock on the host's PC made their game impossible
  to find for everyone, while they could join others (the mod said "on the list" all the same). Online play now goes by
  the time of internet time servers; the PC's clock is left alone.
- New: when a join does not work out, the screen says why and what to do: another version of the mod (and which one each
  of you has), a private game, a wrong code, a full game, a story mission, no such code, list servers or the host's PC
  out of reach, a missing file of the mod. The host sees who tried to join and why it did not work.
- New: while you join, a note says what is going on: finding the game, connecting, loading your character, waiting for
  the host. **B** / **Esc** or **Stop Joining** ends it.
- New: the host is told when friends can't find their game on the internet, and why.
- Fixed: "Could not join" showed for a moment on joins that took longer than 2.5 seconds, also when they worked.
- Fixed: a player whose host stopped while they were still joining was sent to the title screen from their own city.
- Fixed: a player whose connection broke could be turned away for 20 seconds when they came back ("the player's address
  is already taken").
- Fixed: a game hosted after an earlier one in the same run went to port 39751 instead of 39750.
- Changed: the game list and invite codes use seven servers that answer (of the six before, one is gone and three did
  not answer on some PCs). Games of other versions of the mod (2.24 and later) are listed with their version.
- Changed: everyone needs 2.24 to play together.

**2.23**
- Fixed: some effects in cutscenes were missing for friends (issue #59: Fizzco's wall and the explosions when the glider
  goes down). A scene hangs such effects on empty markers, and only the host's game put those where they belong: for
  everyone else the wall, the explosions and the fires were at the middle of the map.
- Fixed: both heroes' voices were heard over each other in cutscenes (issue #59). Every player sees their own hero in the
  hero's part, and now also hears only that one.
- Fixed: moves the story unlocks (the water dash, the air dash, the super bounce and so on) only came to the host
  (issue #59). In a friend's game you now have every move that either story, yours or the host's, has unlocked. One the
  host's story unlocks while you play is yours for good, with a note on the screen, and so are the amp slots.
- Fixed: after two cutscenes that overlap, the picture could stay on the game's plain SMAA, without TAA, and so look
  sharper (issue #59). The anti-aliasing you picked now comes back by itself.
- Fixed: a friend's game could crash when the host's cutscene started before that part of the city was loaded there. The
  cutscene now waits for it.
- Fixed: a crash when the game had no room for another thing in the city.
- Changed: everyone needs 2.23 to play together.

**2.22**
- Fixed: cutscenes and the clothing menu stood still, on every player's screen, until the F10 menu was opened and closed
  (issue #59; since 2.12, with the mod's TAA, the default anti-aliasing). The game uses plain SMAA there, and the mod
  left out a copy of the picture that plain SMAA needs. It is made again.
- Fixed: people without a body, or missing altogether, in a friend's game (issue #59: the Oxfords). When a group of people
  is dressed at the same moment, what the host's game tells the friends about it did not fit in the game's 32 KB queue, and
  the rest was thrown away: a floating head. The game's queues for this now hold 8 MB.
- Fixed: things the host's missions change in the city stayed as they were for friends (issue #59: the train mission's
  fence, open for the host and closed for everyone else). The city's mission scripts only exist on the host's PC. The mod
  now tells friends what they switch on or off, show, hide, move, animate or remove, also when a friend joins or gets to
  that part of the city later.
- Fixed: a friend's screen stayed black after the host accepted a quest (issue #59). The black cover over the picture went
  away with the quest screen, which only the host has.
- Fixed: friends did not see the collectables (balloons, cameras, shoes and so on) when their own story had not unlocked
  that kind yet (issue #59). In a friend's game a kind now shows when either story, theirs or the host's, has unlocked it.
- Fixed: a friend's loading screen could go on for good near parts of the city that a mission swaps for another version
  (it waited for the version the host's game had already dropped).
- Fixed: the right people play the roles in a cutscene on a friend's PC, and friends see a cutscene from its first shot
  (before, up to 6 seconds of their own hero).
- Fixed: cars, bins, signs and other street things could stand in a street for a friend but not for the host when both
  came there at the same moment (100 to 130 things at a time).
- Changed: everyone needs 2.22 to play together.

**2.21**
- Fixed: on 21:9 and 32:9 screens the game's menus answered to the wrong place: a button right of the middle only reacted
  with the pointer to the left of it (and one on the left with the pointer to the right). The game worked out the pointer
  for a 16:9 picture with black bars, which **Ultrawide: keep the full picture** takes away: at 3440x1440 a pointer 1032
  pixels right of the middle counted as 1387. The menus now have the pointer where it is. The same went for the keyboard
  and mouse player in split screen with two players (each half is 32:9). 16:9 screens are as before.
- Changed: everyone needs 2.21 to play together.

**2.20**
- Fixed: 2.19's fix for issue #51 did not go far enough in multiplayer. Each hero's memory checks were remembered by
  address in a small table that kept missing, so with 8 players the mod still spent up to 6 ms a frame on them (8 to 10 ms
  in 2.14 to 2.18). What the checks find is now remembered by whole memory region, and this player's name tag, which the
  game asks for once a frame for every other player's tag, uses the same memory. Hosting 8 players on the test PC (3
  guest copies on the same PC and 4 bots), standing still: the mod's work in the game's tick went from 7.6 ms a frame in
  2.18 and 2.1 ms in 2.19 to 0.06 ms (98, 128 and 133 FPS); on each guest, from about 9 ms to 0.15 ms.
- Changed: everyone needs 2.20 to play together.

**2.19**
- Fixed: since 2.14 the frame rate could be far lower than in 2.13, with DirectX 11 and Vulkan alike and whatever the
  SSD stutter fix and SMAA fallback were set to (issue #51: about half on an i7-3770 with a GTX 1060). The teleport
  requests added in 2.14 looked for this player's hero twice a frame, in single player too, checking the game's memory
  with a slow Windows call each time: about 1.5 ms a frame on the game's busiest thread on a fast PC, much more on an
  older one. The hero is now only looked for in an online game, and the check is remembered for half a second. On the
  test PC at 1080p standing still: 344 FPS before, 382 after (2.13: 403).
- Fixed: a guest on a bad connection (150 ms, 2% of packets lost, in testing) could crash when the game took their hero
  away while the world streamed in around the host. The game's callback that crashed now leaves out a hero that is gone.
- Fixed: joining a private game by its address said "the invite code is wrong"; it now says the game is private and to
  join with its invite code.
- New: `SharperMenuText=0` under `[Advanced]` in `SunsetOverdriveReborn.ini` turns 2.16's sharper menu text off (the
  game's own glyph cache).
- Changed: everyone needs 2.19 to play together.

**2.18**
- Fixed: the mod knew some of the game's shaders and samplers by where they sit in memory and never forgot them, so a
  new one the game made where an old one had been could be taken for the old one: the depth of field clean-up could run
  after a different pass, a different pass could be skipped as TAA's SMAA, or a sampler could get the sharper TAA twin
  made for other settings (wrong filtering or wrapping). What the mod knew about an address now goes when something new
  comes there.
- Changed: the mod's work on every draw is a little lighter (the shader and sampler it looks up are kept in a small
  cache per thread, without a lock), and on DirectX 11 the copy of a GPU result the game will read is sent to the GPU
  at once. About 0.6% more fps at 4K on the test PC, the same pictures.
- Changed: everyone needs 2.18 to play together.

**2.17**
- Fixed: DirectX 11 could stay at 40 to 50 fps with the graphics card half idle (issue #51). The SSD stutter fix waited
  for the GPU's small read-backs without sending it the work they were waiting on; on some drivers that work did not go
  until the wait ran out, every frame, and the late results made the game hold back as well. It now sends the work
  first, and if results still keep coming late it leaves the read-backs to the game (as without the fix). Vulkan was
  not affected.
- Changed: the setting **Multiplayer: Your Character** (Your Character Online in the MULTIPLAYER tab) is now
  **Online Character**, with **Story** and **Separate** in place of Story Character and Multiplayer Character, which
  read as if it were naming your character; Multiplayer Character: Starts As is **Separate Character: Starts As**. The
  setting itself is the same (`Character` under `[Multiplayer]` in the INI).
- Changed: changing **Online Character** asks first: Switch to Separate or Keep Story (and back the other way), with
  Keep picked to start, so a press by mistake does not swap the character you bring online. In Options and F10 the
  question comes when you close the menu.
- Fixed: the mod's multiplayer screens could open with the row under the resting mouse pointer chosen (the game keeps
  the pointer in the middle of the screen); only moving the mouse chooses a row now.
- Changed: everyone needs 2.17 to play together.

**2.16**
- Fixed: the update question on the main menu hid the mouse pointer. The pointer now shows on it (as big at 4K as at
  1080p), and pointing at Yes, No or Never Show Again chooses it.
- Fixed: the outlines, shadows and glow of the menu text (main menu, pause menu, Options) had stair steps on big
  screens: the game drew text bigger than 48 pixels from small pictures blown up. Menu text up to 4K is now drawn at
  its own size (sharper edges, smooth outlines).
- Changed: the title screen's menu (Continue Game to Exit to Desktop) sits higher and a little to the right, clear
  of the bottom of the screen.
- Changed: the pause menu's MULTIPLAYER tab sits higher, so 8 rows (8 players) end above the bottom of the screen.
- Changed: the map's collectible icons (balloons, cameras, phones, shoes, signs and the rest) were blurry and blocky,
  most of all zoomed in; they are now drawn at 4 times their size and stay sharp like the map's other icons.
- Fixed: some of the map's collectible icons were cut off at the top and sides (the toilet paper, the Fizzie balloon
  head with its drinks): the game cut each picture to a box round the icon's middle. They are now whole, as in the
  legend, and lost the thin blue-green rim round their edges.
- Changed: **TAA** rebuilt, and each part measured against a picture rendered at 1.5 times the resolution:
  - Fixed: TAA was soft even standing still (since 2.12). The game's motion vectors include the camera's jitter, so the
    past frames were moved by up to half a pixel every frame. A still picture is now as sharp as the 1.5 times picture
    (TAA Sharpness at its default), where 2.15 kept about 70% of its fine detail.
  - Fixed: the camera's jitter covered only part of each pixel (35% in 2.15). The sixteen places now cover the whole
    pixel, so thin wires, railings and roof edges come out smooth.
  - Fixed: TAA read an empty depth buffer, so where something came out from behind something else (the hero's outline
    while the camera turns), it took the past of what had covered it. It starts fresh there now, and edges move with
    what is in front of them.
  - Changed: still edges shimmer about a sixth as much as with SMAA T2x and a tenth as much as with 2.15's TAA. While
    the camera turns, TAA is as steady as 2.15's and sharper, and steadier at 30 FPS.
  - Changed: TAA Sharpness sharpens the 3D picture before the HUD, menus and subtitles are drawn (it sharpened those
    too), with AMD's RCAS from FSR 1, which never overshoots (no halos).
  - Changed: textures are a little sharper with TAA (the world's textures come from a finer mip level, as they would
    when supersampling).
  - About 0.55 ms of GPU time at 4K on the test PC (0.13 ms at 1080p), plus 0.1 ms for TAA Sharpness.
- Changed: everyone needs 2.16 to play together.

**2.15**
- Fixed: **Back to Single Player** in the pause menu's MULTIPLAYER tab did nothing (the menu stayed open and the
  player stayed in the game), and so did Play Chaos Squad, Play Online: Host This World and Find a Chaos Squad Match
  from a world. The tab asked for the game's own EXIT TO MAIN MENU, which only works from the pause menu's Options;
  the pause menu now closes and the mod takes you to the title screen, as the Multiplayer screen does.
- Fixed: the MULTIPLAYER tab shows 6 rows; with 8 players (or the host's own rows) the rest were under the bottom of
  the screen, the chosen one too. The rows now scroll with the choice, one row ahead of it; with the mouse they stay
  put under the pointer.
- Fixed: a guest's player numbers (minimap and MULTIPLAYER tab) put the guest first, so the host was Player 2 for them
  and the minimap colours differed between players. Every player now uses the host's order (the host is 1).
- Fixed: the names over other players' heroes could show one name twice or three times when the heroes stood
  together (as they do when players join next to the host): each name tag took the nearest player, by the place
  their game last told. Every name tag now gets a different player, the nearest first, and keeps its name while the
  heroes cross or stand together.
- Changed: the MULTIPLAYER tab and the Multiplayer screen no longer go round from the first row to the last (Up on
  the first row went to Back to Single Player), and after Accept, Decline or Cancel the choice goes back to the
  first row. On the teleport panel, left is Accept and right is Decline (Tab still goes round the two).
- Changed: everyone needs 2.15 to play together.

**2.14**
- New: **teleport requests.** Any player can ask to teleport to any other, host or guest alike (up to 8 players in
  free roam and Chaos Squad, 4 in story co-op): choose them in the pause menu's MULTIPLAYER tab or the Multiplayer
  screen's PLAYERS page, then **Request to Teleport**. The other player gets a small panel at the side of the screen
  (*"Joe wants to teleport to your location. Allow?"*) with **Accept** and **Decline** while the game goes on: **F6**
  opens it for the keyboard and mouse, **Back + A** accepts and **Back + B** declines on a controller (**Back + Y**
  opens it for the D-pad), and the MULTIPLAYER tab has the same choices. Every teleport needs a yes, the host's too.
  Requests end by themselves after 15 seconds, can be cancelled, and wait in turn without replacing each other; a new
  one can be sent 10 seconds after the last (`TeleportCooldown`). The host checks every request and tells everyone
  what happens; only the player who asked moves, and only for their own request. You land near the other player
  where their hero stood on the ground a moment ago (not in walls, under the city or on top of anyone). While a story
  mission runs in the host's world, teleports go to the host only. Requests end when a player leaves, the game ends
  or it goes on with a new host. It replaces Teleport To, which took you to a player without asking. See Teleport
  requests under Online co-op.
- New: **the other players on the minimap,** each with a number and a colour of their own (the host is 1), the same on
  every player's minimap. Past the edge of the circle a player stays on the edge with a pointer, sliding round it as
  they move; a white triangle shows a player more than 4 m higher or lower. Marks never cover each other, move
  smoothly at any frame rate, and jump at once after a teleport or a respawn. Drawn by the game's own minimap (the
  mod's patch of its HUD movie), so they tilt and scale with it.
- New: **Track Player** (the player's page in the pause menu's MULTIPLAYER tab or the Multiplayer screen): their mark
  gets a white ring and the distance to them in metres, live, until Stop Tracking or they leave.
- New: **SMAA Fallback** for TAA (F10 > Graphics, Options > Video; issue #41): the mod's own SMAA (plain SMAA, the
  reference at Ultra: no FXAA, no SMAA T2x) runs on every frame before TAA blends the frames, so still pictures get
  SMAA's edges too and the edges stay smooth where TAA has no past frames to blend. Off by default
  (`TaaSmaaFallback`).
- New: **SSD stutter fix** (issue #46), after Vevo999's [SunsetIOFix](https://github.com/Vevo999/SunsetIOFix): on
  DirectX 11 the game's reads of its data are paced like a quick hard drive's, new textures and buffers are spread
  over a few frames, the GPU's small read-backs never stall a frame, and the game's shaders are made ahead at start-up
  (`SunsetOverdriveReborn_shadercache.bin`). Video (Advanced) and F10 > Display: Off, **With DirectX 11** (the default)
  or Always. Measured on an NVMe SSD on DirectX 11, crossing the city at 45 m/s for 2 km: 99.9% of frames under
  12.7 to 13.8 ms with it (21.5 ms without), 13 to 16 hitches instead of 41; the 2673 shaders are made in under a
  second at start-up. SunsetIOFix is a proxy `xinput9_1_0.dll` too, so the
  two could not be used together. See Vulkan (DXVK).
- Changed: **the mod's own screens look like the F10 menu**: the Multiplayer screen (with Mission Fast-Forward), the
  Story Mission screen, the update question, split screen's join screen and ready board, the lobby and notices at the
  bottom, and the teleport panel. Its dark panel, black header with a gold stripe, and the gold brush on the chosen
  row in place of the pink and purple.
- Changed: the setting for Improved SMAA T2x is `ImprovedSmaaT2x` in `SunsetOverdriveReborn.ini` (it was
  `ImprovedTaa`); the old one is read once and replaced.
- Fixed (during 2.14 testing): a teleport request that came in while the game was working out the time could end at
  once ("no answer in 15 seconds") or leave its player waiting for a move that never came. Every clock reading is now
  taken after the requests are locked.
- Fixed (during 2.14 testing): Back on its own, while a teleport request was shown, did not open the game's map after
  it was let go: the controller's packet number now changes with it.
- Fixed: on the Multiplayer screen in a game, the row under the mouse pointer was chosen again each time Windows
  reported the pointer, even when it had not moved, so the arrow keys could not move off it. Only a pointer that moves
  chooses a row now.

**2.13**
- New: **your character comes with you online.** Story co-op, free roam and Chaos Squad, as a guest or as the host:
  your own hero, with everything it has, and everything it earns there stays with it (weapons, amps, traits, outfits,
  money, levels, its look), saved on your own PC. Before, a guest joined as the game's default hero and what they
  earned was thrown away.
- New: **Multiplayer: Your Character** (Options, Gameplay; F10; the Host a Game and Find a Chaos Squad Match screens;
  the pause menu's MULTIPLAYER tab): your **Story Character** (the default: what it earns online carries over to single
  player and back) or a **Multiplayer Character** (one for every online game, kept apart from your story in
  `SunsetOverdriveReborn\MultiplayerCharacter`). **Multiplayer Character: Starts As**: a new character (made in the
  game's character creator; the game restarts once for it) or a copy of your story save.
- New: **your story stays your own.** In a friend's game or a Chaos Squad match the game's saves go to
  `SunsetOverdriveReborn\Sessions`; when it ends, your character's save is written with everything it has and the
  missions of your own story (the save format and its checksum are the game's own). A friend's world, their missions,
  or a match's missions never come into your story.
- New: **Mission Fast-Forward.** A story mission or side quest finished in a friend's game can be skipped when it
  starts in your own story (the game completes it: unlocks and items, no second payment of its cash and Overcharge),
  or played again. Single player only: never shown while you host or play online. See Your character online.
- New: **reconnecting.** A lost connection to the host's game is joined again by itself (up to 4 tries); if the host's
  game is gone, it goes on with a new host.
- New: **host migration.** When the host quits, goes back to single player or loses their game, one of the other
  players hosts the game on (the same kind of game, invite code and public or private setting) and the rest join it
  by themselves; no one is sent back to their own game. A host who switches to another kind of game keeps the invite
  code, and their players follow them. See When the host leaves.
- New: **the group stays together** in a matchmade Chaos Squad match when the host leaves: one of them hosts a new
  lobby and the others join it.
- New: **Find a Chaos Squad Match** (Multiplayer screen, pause menu): joins whoever else is playing one, or hosts a
  lobby the others join. 2 players or more: a 60 second countdown (8: at once); alone: the match starts after 2
  minutes and others can still join; players waiting alone end up in one lobby. When the countdown ends every player
  is taken to the first mission and the mod presses Y there to start it for everyone (if that does not take, the host
  is asked to), also when the game is in the background. The lobby shows at the bottom of the screen.
- Changed: the game's idle check is off (5 minutes without moving a stick: "No player activity detected", then out of
  the game). Players waiting in a Chaos Squad lobby were warned, and the warning stayed on screen after leaving the
  match until Cancel. `-enable_afk_disconnect` in `LaunchOptions=` (`[Advanced]` in `SunsetOverdriveReborn.ini`) brings
  it back.
- New: your character is saved every 5 minutes online, when the connection to the host ends, when the host sends you
  back to the title screen, and when you leave with Back to Single Player.
- Fixed: joining a friend in a story game could wait at the loading screen until the host's hero died and came back
  (a friend's world loaded around the place the host's own load began; a host who had moved away from it, even only
  by being knocked about while waiting, was never reached). It now loads around the host's hero, where the host is.
- Fixed: leaving a friend's game (sent back by the host, or Back to Single Player) could stay on the loading screen
  for good; it now reaches the title screen in a few seconds.
- Changed: when the save the game remembers playing last is not in your save folder (it was removed, or it was your
  multiplayer character's), CONTINUE goes on from your newest save instead of starting a new story from Horror Night.
- Fixed: after leaving an online game, CONTINUE could start a new story from Horror Night instead of loading your
  save, and the new story's save then came first in your save folder (your other saves were still there). The game
  checks that the save it continues exists before it reads it; that check now looks where the save is (your
  multiplayer character's folder, or your newest save when the one it remembers was replaced by your character's
  save).
- Fixed: after hosting from the pause menu and leaving, joining a friend in the same run went into your story saves
  directly (the game's saves did not go to a session).
- Fixed: a request for the title screen (Back to Single Player, hosting from the title screen) could be dropped, or
  carried out while the world was still being left.
- Fixed: a Chaos Squad match could start with no mission up (now and then: the riot picks its missions at random, and
  it starts one only if the world has it not started; Chaos Squad missions left started or done in a save, from an
  earlier version or an earlier match, never came up). They are set back to not started when a match begins (the
  match's mission states stay out of your saves).
- Fixed (during 2.13 testing): back from a friend's game, a character early in the story kept the host's mission as
  the one to do in its save (the game put the right one back once your world loaded).
- Fixed (during 2.13 testing): a guest who joined from their own world (the pause menu) was not saved every 5 minutes
  or when the connection ended (only the game's own saves counted then).
- Fixed (during 2.13 testing): matchmaking could try to join a Chaos Squad game that had already ended (the online
  list keeps a game for a few minutes after its host is gone); it now only joins games heard of in the last search.
- Fixed: a Chaos Squad match was started over when the game loaded a new world for one of its own missions (Defend
  Gumbo has its own; its loading screen says "Traps will take damage from OD"). The mod took it for a new match: it set
  the match's missions back to not started and started the riot again, which threw the squad out of the mission it had
  voted for, back to the first area, and a friend loading into the mission stayed on the loading screen. The riot is
  now started only in the match's first world; in its later worlds the match is the game's.
- Fixed (during 2.13 testing): in a matchmade Chaos Squad match, a player whose own connection to the host dropped
  (the host still playing) was treated as if the host had left: the host's match was passed over for 2 minutes and
  the player hosted a lobby alone. The player now goes back into the host's match (8 seconds in testing); if the
  host's game is gone, the usual search finds the group.
- Fixed (during 2.13 testing): when only the connection to the host was lost, the notice said "The host's game
  ended"; it now says the connection was lost.
- Fixed (during 2.13 testing): a game started with no controller plugged in gave its player no controller at all: one
  plugged in later (or the mod's own, which presses Y at a Chaos Squad match's first mission) did nothing in the world,
  not even Start, while the keyboard worked. The game takes a device's buttons only for the player it is bound to.
  Now a connected controller that no player has is given to yours, in the world, within a second. A match where no
  one's game had its controller did not start its first mission.
- Fixed (during 2.13 testing): when the host of a matchmade Chaos Squad match left, the game's "Connection to the
  server has been lost" message came up for the others and stayed on the new host's screen, in the way of the next
  match's first mission. The mod already takes care of a lost host (reconnecting, your own game, or the group's new
  lobby), so the message is not shown then.
- Fixed (during 2.13 testing): matchmaking over the internet. With **How Players Connect** set to P2P only it picked
  games seen on your local network, which that setting cannot join. A game it once failed to join was passed over for
  the rest of the search, so two players waiting alone could miss each other for good; now for 90 seconds. Games on
  the P2P list count when the last search found them (not by the local network's 12 seconds), and a group looking
  for its new host searches the online list every 4 seconds.
- Fixed (during 2.13 testing): when the host left (quit, or went back to single player), a guest's earnings in that
  game were lost: the mod saves the character as the connection ends, the game saved at the same moment, two saves in
  one second have one name, and the game then deleted "the save before", which was the one it had just written. The
  session had no save left, and the character's save stayed as it was before the game. A save written in the last
  seconds now stays (as it already did outside online games).
- Fixed (during 2.13 testing): joining a Chaos Squad match that had been going for some minutes (through matchmaking,
  an invite code, or joining again after a lost connection) could crash the game within seconds. The game makes a
  hero at the riot's spawn place, and a friend's game, which loads the city around the host, did not have that part
  of the city: the hero was made at the middle of the map, under the city, fell, died, asked to spawn again, and so
  on, about ten heroes a second, until the game crashed. Such a hero now appears beside the host's hero.
- Fixed (during 2.13 testing): a friend's game crashed when the host's game loaded a new world for a Chaos Squad
  mission (Defend Gumbo): a player marker asked about a hero that was being removed.
- Fixed (during 2.13 testing): a Chaos Squad match's second round never had a mission up. At a round's end the game
  starts the next round's first mission and then loads the next round's world, whose riot then found that mission
  already started and started nothing; the mod took it for a mission with a world of its own (as Defend Gumbo has)
  and left it. The world after the vote to continue now has its riot started as the match's first world has.
- Fixed (during 2.13 testing): with three players or more, a friend left behind could be "brought along" to another
  friend instead of to the host (the first other hero the game listed); it is now the host's hero.
- Fixed (during 2.13 testing): when a Chaos Squad match went on to its next round (after Night Defense: the personal
  rewards, the vote to continue, then a new world), friends waited about 25 seconds on the loading screen: their world
  loaded around the host's hero before the host's game had put it in its place (it is at the middle of the map for
  a moment). Their world now loads at the match's start place then: about a second in testing.
- Fixed (during 2.13 testing): a friend whose game waited for the host's new world for good (load step 12, parts of
  the city that never came: seen when Defend Gumbo's own world loads in a Chaos Squad match) joins the host's game
  again: after 10 seconds with no part of the city coming (before: 45 seconds), and in about 12 seconds more.
- Fixed (during 2.13 testing): hosting from the title screen just after leaving a game could close the new game a
  moment later (the leave was still being carried out).
- New: **a save that cannot be read** (empty, cut short or damaged: a full disk, or the game or the PC stopped while it
  was being written) stays out of the game's save list, so CONTINUE takes the newest whole save instead of "corrupted
  save"; the file stays where it is. When the game's newest save could not be written whole, the save before it,
  which the game deletes after saving, stays in the save folder. Back from an online game, your character's save is
  made from the newest whole save of that game.
- Changed: your character's save after an online game is written whole or not at all (into a temporary file, then
  renamed), and if it cannot be written (a full disk) it is tried again before the next online game, or at the next
  start.
- Changed: split screen players keep what they earn in a Chaos Squad match (in their own saves, as in story co-op).
- Changed: everyone needs 2.13 to play together (the host now tells the others who they are, for matchmaking).

**2.12**
- Fixed: **Lens Flare** off left the sun's lens flare on: its starburst, ghosts and rings, which the game draws as sprites over the picture while the sun is on screen. Only the flare from bright lights went. Now both go. Reported in #38.
- New: **Radial Blur** on or off (Options > Video > Advanced, and F10 > Graphics). The streaks that rush out from the middle of the screen when you boost on rails (and the game's other radial blurs) are their own effect, so Motion Blur Off Everywhere never covered them. Suggested in #38.
- Changed: Anti-Aliasing now offers **SMAA T2x** and **TAA** separately. What the mod called TAA was the game's own SMAA T2x (SMAA on every frame plus the frame before), a different kind of anti-aliasing (#38). **SMAA T2x** is the game's, with the mod's resolve by default (Improved SMAA T2x: no ghost trails, stays on while the camera moves). **TAA** is the mod's own temporal anti-aliasing: the camera visits eight places inside each pixel and the mod keeps its own past frames, so every pixel holds eight samples. It is TAA from start to finish: none of SMAA's passes run with it (no edge detection, no blend weights, no edge blend, no SMAA T2x frame copy), which also saves a little GPU time. Smoother than SMAA T2x, a little softer. TAA is the default, and if you had TAA, you have the mod's TAA now.
- Changed: **TAA Sharpness** sharpens only the mod's TAA (SMAA T2x stays as the game draws it); F10 shows its slider only with TAA.

**2.11**
- Changed: the **Multiplayer** tab icon in the pause menu looks like the other tab icons: as bright as them (white with light grey shading, where it was grey), with outlines as thick as theirs (about twice what it had) and a slight drop shadow like theirs. Same picture otherwise.

**2.10**
- Fixed: **Skip Intro Videos** goes straight to the main menu, without the logo video at all. The mod pressed Esc for you once, 1.5 seconds into the video, and the game could miss it (it only takes Esc at some moments, and the video is also its loading screen, which it starts again while it is still loading), so the whole video played. Now the mod uses the game's own skip the moment the video is queued, so it never opens: a black screen while the game finishes loading (about a second here), then the main menu. The auto-save notice that followed the video for 5 seconds is gone too. Reported in #35.
- Fixed: the **field of view** slider stopped changing the field of view after it was moved around a lot, until a restart. Once the slider passed the game's own 69 (or was set to Game Default), the mod took the game's own angle for one it had already widened, and left every camera as it was. (#35)
- Changed: **SMAA** is the mod's own now: the reference SMAA at its highest quality (Ultra), on the picture before the HUD is drawn, like FXAA. The game's own SMAA barely smoothed anything: compared with anti-aliasing off it changed a few percent of the edge pixels, by a few levels. The mod's smooths stair-stepped edges, power lines and railings without blurring textures. SMAA is by Jorge Jimenez and others (MIT licence, in THIRD-PARTY-NOTICES.txt). Reported in #35.

**2.09**
- Changed: gyro sensitivity is a number instead of a percentage: 1.00 instead of 100%, 2.50 instead of 250%, the way games with their own gyro aiming show it, so a sensitivity from one of them is easier to carry over. 1.00 still turns the camera as far as the controller turned. Options > Controller has it from 0.50 to 8.00, 0.10 at a time up to 3.00; F10 > Controls goes from 0.10 to 10.00, and a controller moves it 0.10 a press (0.01 holding LB / L1, 1.00 holding RB / R1). Vertical sensitivity is a number too (1.00 turns up and down as much as left and right). Your setting stays as it was. Suggested by AL2009man (#33).

**2.08**
- Fixed: with TAA, edges went jagged whenever the camera moved and smooth again when it stopped (they "blurred and unblurred"). The game switches its TAA off as soon as the camera moves at all and fades it back in over six frames when it stops, because its motion vectors only hold what moves by itself (people, cars), not the camera. With Improved TAA the mod now works out the camera's motion for every pixel, from the depth buffer and the camera's place in this frame and the last, so TAA stays on while you turn, run and fight.
- Changed: Improved TAA keeps the game's motion vectors 256 times finer. The game stored them in half-pixel steps, which made edges wobble while things moved.
- Changed: Improved TAA smooths characters too. The game kept no past frames on them, so the hero's outline stayed jagged; now they get most of the smoothing, without trails.

**2.07**
- New: the pause menu has a **MULTIPLAYER** tab after OPTIONS, with the game's own multiplayer page from the console version. Its icon is two people joined by a chain link, both with the game's Chaos Squad face and shaded like it. Its list is the mod's multiplayer actions: Teleport to a friend, Play Chaos Squad, Play Online: Host This World, Switch to Chaos Squad and Copy Invite Code (while you host), Back to Single Player.
- New: the Multiplayer tab shows the button for what you play with: the A button (the cross or B with PlayStation or Nintendo button pictures) with a controller, the left click with the keyboard and mouse. Its hints at the bottom are just Close, also after the map's (Center on Player, Open Legend).
- Changed: MULTIPLAYER is no longer inside the pause menu's Options (it has its own tab).
- Changed: the pause menu's tab bar is longer for the new tab, and the dark spray marks on it stay under their icons.
- New: **Chaos Squad on the map**, as on Xbox One: the pause menu's map shows the city's photo booths (the doors to Chaos Squad) with the game's own yellow smiley mark, and the map's key has a **Chaos Squad** entry that shows or hides them.
- Changed: **TAA** (Improved TAA, on by default): the camera now visits eight places inside each pixel instead of the game's two, and the mod keeps its own picture of the past frames, so every pixel holds eight samples: smoother edges, steadier wires, railings and leaves, as sharp as before (TAA Sharpness adds a little more while it is on).
- Changed: **Level of Detail** goes further: at Maximum, textures stay at full detail across the city (four steps sharper in the distance). It now also sets the size of the shadow maps (the sun's and the lights'): High 2048, Very High 3072, Maximum 4096, against the game's 1536 (sharper shadows; a change applies at the next start).
- Changed: **Draw Distance** goes further: Very Far keeps the small things and the lights 2.5 times farther, Maximum 4 times.
- Fixed: in a Chaos Squad match, a friend could stay on the loading screen for good when the match moved on to its next part of the city (their game waited for the city around the middle of the map instead of around the host).
- Fixed: when the host's game ends (the host quits or loses the connection), the other players now go back to the title screen. Before, after "Connection to the server has been lost" their game stayed on a loading screen.
- Fixed: quitting the game during a Chaos Squad match started from the pause menu's Multiplayer tab left the title screen's **Host a** choice on Chaos Squad. Your own choice is kept now, also one you make in Options during that match.
- Changed: the update question shows its key hints inside its box (they ran into the title menu under it), and a download GitHub does not have says so instead of asking you to check your internet connection.
- Changed: Options > Video: **Window Mode** is right under Display Mode.
- Changed: the pause menu's **Multiplayer** tab follows the mouse: pointing at a row makes it the chosen one (the brush stroke and the button picture move to it, as in the game's own menus), and the rows stay where they are. The words sit a little further from the button picture.
- Fixed: the game's own settings (brightness, display mode, controls, sound) changed during a Chaos Squad match or as a guest went to the match's copy of the settings, and the game was back to the old ones after it. They are kept now.
- Fixed: the game could close by itself in the middle of play, with no message (reported in a Chaos Squad match, issue #30). A library inside the game (a part of Windows, a driver or an overlay) was unloaded while one of its threads was still waiting, and when that thread woke up its code was gone. The mod now keeps such a library loaded, and if one goes anyway, only its leftover thread stops, not the game. The log names the library (the `Libraries:` lines).

**2.06**
- Changed: the F10 menu has a new look in the style of the game's title menu: black, white and the gold of the title menu's highlight, with a gold stripe under the header.
- Changed: the F10 menu's pages and buttons look like the title menu's: condensed capitals, plain until highlighted, with a gold brush stroke behind the one that is chosen or pointed at (the lettering uses Windows' own Impact font).

**2.05**
- New: the **Multiplayer screen**. MULTIPLAYER on the title screen opens a full-screen menu made for the controller (mouse and keyboard work too): Host a Game (kind of game, how players connect, world list, then Host and Continue / Load / Start a New Game, and the title screen goes on by itself), Join a Game (a list that refreshes by itself), Join with an Invite Code, Your Name.
- New: your name is asked only the first time you choose MULTIPLAYER (no more question at the first start), with an on-screen keyboard when you use a controller; with the keyboard and mouse you just type.
- New: the pause menu's Options has a **MULTIPLAYER** page: Teleport to a Friend, Start Chaos Squad (from single player: the game hosts a Chaos Squad match and continues by itself), Play Online: Host This World, Back to Single Player (leaves the game the game's own way and continues your own save).
- New: the pause menu's **map** shows the other players live, with their names and the way they face.
- New: split screen's join screen works like other games' lobbies: player 1 picks CONTINUE or NEW GAME, START begins, and once every player's game is ready everyone goes on by themselves.
- Changed: a Chaos Squad match started from the pause menu leaves your host setting as it was afterwards.
- Changed: the update question waits for the main menu. It no longer shows over the intro videos (where skipping the intro answered it with No).

**2.04**
- New: gyro aiming (Options > Controller, F10 > Controls). Turn a DualSense, DualShock 4, Switch Pro, Joy-Con, Steam Deck or any controller with a gyro to aim: always, or only while aiming with the left trigger. Sensitivity, vertical sensitivity, player / world / local space, invert, and automatic calibration.
- New: controllers are read by SDL 3 (was SDL 2): more controllers, their gyro, and the same button pictures and vibration as before.
- New: Anti-Aliasing in the mod's hands, TAA by default. TAA is the game's own SMAA T2x with the mod's resolve: the last frame is checked against this one (no ghost trails) and the smoothing stays while you move. FXAA (the mod's own, highest quality, drawn before the HUD) and SMAA are the other choices. (The game's TAA looked refused on PC; it only needed "keep changes" answered in time.)
- Changed: sharpening is TAA Sharpness only, a slider under Anti-Aliasing on the Video page. The separate Sharpening option is gone.
- Changed: Resolution is at the top of the Video page, where Display Resolution was (that row is gone; Automatic uses the screen's own resolution). Frame Rate Limit takes the place of Frame Rate Throttle on the Advanced Video page, and the game's throttle is kept off.
- New: on a controller, left and right on the D-pad change the row you are on straight away in the Options menu, without pressing A first.
- New: Screen Shake on or off (Options > Gameplay, F10 > General).
- New: update notices. When a newer version is on GitHub, the game asks once at start ("2.04 --> 2.05"): Yes downloads it, puts it in place and restarts; No asks again next time; Never Show Again turns the notices off (Options > Gameplay > Update Notices turns them back on).

**2.03**
- Fixed: on 21:9 and 32:9 screens the picture stayed a 16:9 box with black bars at the sides, so "Ultrawide: keep the full picture" did nothing. The picture now fills the screen's width and the view shows more at the sides (Options, Advanced Video). Turning it off brings back the game's own 16:9 box.
- Fixed: in Window mode, changing the render scale could shrink the window to a tiny size. The window's inside is the chosen resolution now, whatever the render scale.
- The log no longer fills with hundreds of "CreateSwapChainForHwnd failed" lines when something outside the game keeps asking for a swap chain: a few, with who asked, then a count.

**2.02**
- Fixed: an endless loading screen after New Game, Continue or loading a save, when the game is on another drive than its saves (a second drive on Windows; on Linux and the Steam Deck, a game on another drive than its Proton prefix). The loading screen waits for the game's autosave, and the autosave deletes the save before it, which the mod moves into `OldSaves`. Across two drives Windows copies the file and then deletes it, and that delete came back to the mod, which waited for itself forever. Reproduced on the test PC with `OldSaves` on a second drive; the same load now finishes.
- Fixed: a save the game deleted right after writing it. A checkpoint reload saves twice, half a second apart; in the same second both saves get the same file name, so "deleting the save before" deleted the new one, and the world had no save in the folder until the next autosave (the mod kept it in `OldSaves`). The new save stays now.

**2.01**
- Fixed: on Linux and the Steam Deck (Proton), the depth of field fix's small shader did not compile ("Unable to unroll loop" in the log), so the green glow fix was off there. It is written without loops now.
- New: when a load has not finished 90 seconds after it began, or the picture has stood still for 20 seconds with the game in front, the log gets one "Stuck report" saying where the game is waiting, so an endless loading screen can be traced. It changes nothing in the game.

**2.0**
- New: play together (experimental). The game's unused network code is back: one player hosts, friends join their world. Connect over the internet with no VPN (Internet, a listen server; P2P, through both routers or a relay) or on your own network, with a world list and invite codes. MULTIPLAYER is on the title screen (Continue, New Game and Load Game are single player).
- New: three kinds of game. Story co-op (up to 4: the host keeps every cutscene and their progress, friends tag along), Free Roam (up to 8) and Chaos Squad (up to 8).
- New: Chaos Squad matches, the riot squad mode the PC release had inside but never started. The host is sent to the match's area, standing on a mission's marker and pressing Y starts it for everyone, and after each mission come the results screen and the vote for the next one. Match saves are kept apart from your story.
- New: story missions in Free Roam. With 4 players or fewer, a story mission or quest starts as in story co-op. With more, the host picks the 3 who come along; the others go back to the title screen with a note (their saves untouched), and the mission starts by itself once they have left. While it runs the game takes 4 at most, then opens to 8 again.
- New: shared collectables. In any game together, whatever one player collects every player gets, with the count and the rewards.
- New: your own name, asked the first time the game starts (with an on-screen keyboard for controllers), shown on the world list, to other players and over your hero. Two players with the same name show as "Tommy (1)" and "Tommy (2)".
- New: split screen for 2 to 4 players on one PC. Every player loads their own game first and then joins player 1; New Game lets everyone make their own character, with a ready board. Cutscenes play on player 1's whole screen.
- New: vibration on every controller, and in split screen on each player's own.
- New: PlayStation, Switch, 8BitDo, Stadia and hundreds of other controllers, with PlayStation and Nintendo button pictures that follow the controller you use.
- New: Vulkan through DXVK 3.2.1 by default, with DirectX 11 one click away and a restart on DirectX 11 when the graphics driver resets the GPU.
- New: every setting in the game's own Options menu, with a real resolution picker, render scale and window mode, and in the F10 menu.
- New: field of view up to 120, an ultrawide fix (Hor+), the HUD at the sides of wide screens, draw distance and level of detail settings the engine really uses, post-processing switches, a borderless window, a frame rate cap and counter, intro skip, background options and PNG screenshots with F12.
- New: no save is ever lost. Every save the game deletes or writes over is kept in `SunsetOverdriveReborn\OldSaves` (the last 500), and saves are backed up when the game starts and they changed.
- Fixed: blurry picture with Windows display scaling above 100%, the false "Save files have been corrupted" warning, weapon-switch keybinds that swapped, and the green depth of field artifacts.
