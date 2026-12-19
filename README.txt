Sunset Overdrive Reborn 2.0
===========================

A mod for the Steam release of Sunset Overdrive (2018).

Install
  Copy everything in the zip (xinput9_1_0.dll, the dxvk folder and the SunsetOverdriveReborn folder) into the
  folder that contains Sunset.exe, then start the game.
  The mod's settings are in the game's own Options menu (title screen and pause menu).
  Press F10 (or Back + Start on a controller) for the mod's own menu with every option.

Uninstall
  Delete xinput9_1_0.dll, the dxvk folder, SunsetOverdriveReborn.ini, SunsetOverdriveReborn.log and the
  SunsetOverdriveReborn folder (it holds the P2P helper, your save backups and the split-screen players' saves:
  keep a copy of the saves if you want them).

What it does
  - The mod's settings in the game's own Options menu, with a resolution picker (any resolution
    your monitor offers), render scale and window mode on the Video page
  - PlayStation and Nintendo button pictures that change when you plug a controller in and follow
    the one you use (Options > Gameplay)
  - Draw Distance and Level of Detail settings the engine really uses (Options > Video > Advanced)
  - Controllers work with the Steam overlay on
  - Fixes the weapon-switch keybinds: Next and Previous Weapon no longer swap when you apply, and a
    change takes at once (before, only after leaving the menu)
  - Fixes the false "Save files have been corrupted" warning (Steam Cloud's steam_autocloud.vdf in the
    save folder was read as a save)
  - Guards the depth of field passes against the green glow (pixels that are not numbers are replaced)
  - Vulkan through DXVK by default (DirectX 11 one click away on the Display page)
  - Field of view slider up to 120 and an ultrawide fix (Hor+)
  - Vignette, color grading, lens dirt, lens flare and enemy outlines on or off
  - Anti-aliasing: TAA by default (the game's SMAA T2x with the mod's resolve: no ghost trails,
    smooth while you move), FXAA (the mod's own) or SMAA, with a TAA Sharpness slider
  - Motion blur off everywhere, and screen shake on or off
  - Gyro aiming with DualSense, DualShock 4, Switch Pro, Joy-Cons and other controllers with a gyro
    (Options > Controller)
  - In the Options menu, left and right on the D-pad change a row straight away (no A first)
  - Asks on the main menu when a newer version is out (Yes / No / Never Show Again; Options > Gameplay >
    Update Notices)
  - Every setting of the F10 menu is also in the game's Options (Monitor, Your Name, multiplayer, split screen)
  - MULTIPLAYER on the title screen: a full-screen menu for the controller (mouse and keyboard too) to host,
    join (a list that refreshes by itself), join with a code and set your name
  - Pause menu > Options > MULTIPLAYER: Teleport to a Friend, Start Chaos Squad, Back to Single Player
  - The pause menu's map shows the other players live, with their names
  - Borderless fullscreen or a window that fits the resolution, on the monitor you pick
  - A frame rate cap of your choice and a frame rate counter
  - PlayStation, Switch and most other controllers, shown to the game as an Xbox pad
  - Vibration on every controller with motors (before, only Xbox controllers shook), and in split
    screen on each player's own controller
  - Keyboard/mouse and controller stop fighting each other ("Last used wins")
  - Sharp on screens with Windows scaling above 100%
  - Skip the intro video, mute or keep running in the background, PNG screenshots with F12
  - No save is ever deleted: every save the game deletes (each autosave deletes the one before; the
    Load Game menu deletes) or writes over is kept in SunsetOverdriveReborn\OldSaves (the last 500)
  - Your saves are backed up when the game starts and they changed (SunsetOverdriveReborn\SaveBackups,
    the last 10)
  - Vulkan: if the graphics driver resets the GPU (DXVK's log says VK_ERROR_DEVICE_LOST) and the game
    freezes, it restarts with DirectX 11 by itself; the second time in a day Vulkan is turned off

Playing together (experimental)
  Game (chosen by the host on the Host a Game screen):
    Story co-op (default)   up to 4 players (you and 3 friends): free roam and the host's story
    Free roam               up to 8 players: free roam; a story mission takes 4 (see below)
    Chaos Squad             up to 8 players: a Chaos Squad match (see below)
  Story missions in a free roam game: with 4 players or fewer one starts as in story co-op. With
  more, the host picks the 3 who come along on the Story Mission screen (D-pad or arrows, A or SPACE
  ticks, START or ENTER starts, B or ESC keeps everyone roaming). The others go back to the title
  screen with a note (their own saves are untouched) and the mission starts once they have left.
  While it runs the game takes 4 players at most; when it is done it is open to 8 again.
  The host keeps every cutscene and their own progress; friends tag along. While you are a guest,
  the game's saves go to SunsetOverdriveReborn\GuestSaves, so a friend's world never overwrites your
  story (1.9 also stops the game deleting an old save from your real save folder while you are a
  guest). A friend who falls more than 75 m behind the host is brought next to them ("Follow the host"
  in F10 > Multiplayer). Pause menu > Options > MULTIPLAYER > Teleport to a Friend takes you to any
  player at once, and the pause menu's map shows every player live, with their names.
  Everyone needs this mod (2.0) and the same Steam version of the game. No VPN needed.
  Your name: asked the first time you choose MULTIPLAYER (type one or keep your Steam name; with a
  controller there is an on-screen keyboard: D-pad, A types, X deletes, Y done; with the keyboard and
  mouse you just type). Change it on the Multiplayer screen (Your Name), in Options > Gameplay >
  Your Name or in F10. It shows in the world list, to the other players and over your hero in their
  game. It is kept in SunsetOverdriveReborn.ini only, never in a save. Two players with the same
  name are shown as "Tommy (1)" and "Tommy (2)".
  Collectables are shared: whatever one player collects (Fizzie balloons, security cameras, smelly
  shoes, toilet paper, Overcharge hologram signs and the rest) every player in the game gets too,
  with the count and the rewards.

  How players connect (Players Connect on the Host a Game screen, or F10 > Multiplayer):
    Internet          the host's game is the server (a listen server); the router is asked to open
                      TCP port 39750 (UPnP), and if it won't, friends get in through P2P anyway
    P2P               through both routers, or through a relay behind strict firewalls
    Your own network  players on the same network only (a VPN such as Tailscale still works)

  Host:  MULTIPLAYER > Host a Game: pick the game, how players connect and the world list (left and
         right), then Host and Continue Game, Host and Load Game or Host and Start a New Game; the
         title screen goes on by itself. The invite code is in the pause menu > Options > MULTIPLAYER.
  Join:  MULTIPLAYER > Join a Game, then A (or ENTER, or a click) on a game in the list (it refreshes
         by itself), or Join with an Invite Code: the host's code or address (192.168.1.20 or
         203.0.113.7:39750).
  Leave: pause menu > Options > MULTIPLAYER > Back to Single Player: you leave the game and your own
         save continues.

  It is early: the network code was made for Chaos Squad, not the story, and things can go out of
  sync or crash.

Chaos Squad (new in 1.9)
  Host with Game "Chaos Squad", then Host and Continue Game or Host and Load Game with a save out in the city
  (the match's areas follow how far the save is in the story). Your world becomes a Chaos Squad
  match: you are taken to the match's area and the HUD shows the mission to start. Stand on its
  marker and press Y: after a countdown the mission starts for every player. At the end the game
  shows the score and the vote for the next mission, then starts it. Friends join the usual way
  (or with SPLIT SCREEN while the Game Type is Chaos Squad) and appear next to the host.
  While a match is on, the game's saves go to SunsetOverdriveReborn\ChaosSquadSaves: your story
  save never changes. Back on the title screen the match is over.
  From single player: pause menu > Options > MULTIPLAYER > Start Chaos Squad hosts a match in your
  world by itself; Back to Single Player ends it.
  The score screen shows your own name, and with one friend theirs too (with 3 players or more
  the others still show the game's leftover name).

Split screen (2 to 4 players on one PC)
  Each extra player gets a copy of the game in their part of the screen and their own saves
  (SunsetOverdriveReborn\SplitScreen\Player N, a copy of yours the first time).
  On the title screen choose SPLIT SCREEN. On the join screen each player presses A on their
  controller, or ENTER for the keyboard and mouse (one player, any number); B or ESC leaves.
  Each player names themselves there (on-screen keyboard: D-pad, A types, X deletes, Y done).
  Player 1 picks CONTINUE or NEW GAME on the join screen (left and right); START or SPACE begins, and
  once every player's game is ready, player 1's game goes on by itself. The other players follow:
    Continue or Load Game: they load their own game (their own hero, weapons and ammo) and join
      you by themselves once you are playing.
    New Game: every player picks an empty slot in their own game and makes their own character;
      the ready board at the top ("PLAYER 1 READY  PLAYER 2 NOT READY") keeps everyone on the last
      step until all are done, then A starts, and the other players join you.
  2 players: one above the other; 3: two on top and one across the bottom; 4: quarters.
  Cutscenes play on player 1's whole screen. Names: Y (TAB on the keyboard) on the join screen, or
  F10 > Multiplayer.
  To change a player's look later (body type, gender too), use the Wardrobe in their own game.
  Each copy uses its own memory and graphics power (about 4 GB of memory each).

HUD
  On screens wider than 16:9 (and wide split screen parts) the health bar, weapon gauge and
  minimap sit at the screen's sides: Options > Advanced Video > Ultrawide: HUD at the Sides.
  HUD Screen Cracks (same page) Off hides only the cracked-glass art.

Files
  SunsetOverdriveReborn.ini   your settings (the menu writes it)
  SunsetOverdriveReborn.log   what the mod found and did; send it with any bug report
  SunsetOverdriveReborn\      save backups, old saves, guest saves, Chaos Squad saves, split-screen saves
  SunsetOverdriveReborn\p2p\  sor_p2p.exe and ibr_net.dll (from Iron Brigade Reborn): P2P and the world list
  dxvk\                       DXVK 3.2.1 (zlib licence)

Licence: MIT. Third-party licences are in THIRD-PARTY-NOTICES.txt.
Sunset Overdrive belongs to Insomniac Games and Microsoft; this project is not affiliated with them.
