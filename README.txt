Sunset Overdrive Reborn 2.24
============================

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
  - Vignette, color grading, lens dirt, lens flare (the sun's too) and enemy outlines on or off
  - Anti-aliasing: TAA by default (the mod's own: sixteen samples a pixel, no ghost trails, on while the
    camera moves), SMAA T2x (the game's own, with the mod's resolve), FXAA or SMAA (both the mod's own, at
    their highest quality), with a TAA Sharpness slider and SMAA Fallback (the mod's SMAA under TAA)
  - Motion blur off everywhere, radial blur (the streaks when you boost on rails) on or off, and screen
    shake on or off
  - Gyro aiming with DualSense, DualShock 4, Switch Pro, Joy-Cons and other controllers with a gyro
    (Options > Controller)
  - In the Options menu, left and right on the D-pad change a row straight away (no A first)
  - Asks on the main menu when a newer version is out (Yes / No / Never Show Again; Options > Gameplay >
    Update Notices)
  - Every setting of the F10 menu is also in the game's Options (Monitor, Your Name, multiplayer, split screen)
  - MULTIPLAYER on the title screen: a full-screen menu for the controller (mouse and keyboard too) to host,
    join (a list that refreshes by itself), join with a code and set your name
  - The pause menu's MULTIPLAYER tab: the players (Request to Teleport, Track Player), Play Chaos Squad,
    Play Online: Host This World, Copy Invite Code (while you host), Back to Single Player
  - Teleport requests: ask to teleport to any player; they accept or decline (F6, Back + A / Back + B)
  - The minimap shows every other player with a number and colour of their own, on the edge when far
  - SSD stutter fix for DirectX 11 (after Vevo999's SunsetIOFix): paced reads, a loader budget,
    read-backs that never stall a frame, a shader cache (Video Advanced > SSD Stutter Fix)
  - Chaos Squad on the pause menu's map: the city's photo booths with the game's yellow smiley mark
  - The pause menu's map shows the other players live, with their names
  - Borderless fullscreen or a window that fits the resolution, on the monitor you pick
  - A frame rate cap of your choice and a frame rate counter
  - PlayStation, Switch and most other controllers, shown to the game as an Xbox pad
  - Vibration on every controller with motors (before, only Xbox controllers shook), and in split
    screen on each player's own controller
  - Keyboard/mouse and controller stop fighting each other ("Last used wins")
  - Sharp on screens with Windows scaling above 100%
  - Skip the intro video (straight to the main menu), mute or keep running in the background, PNG screenshots with F12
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
  The host keeps every cutscene and their own progress; friends tag along as their own character
  (see below), and a friend's world never overwrites your own saves. A friend who falls more than 75 m behind the host is brought next to them ("Follow the host"
  in F10 > Multiplayer). The pause menu's map shows every player live, with their names.
  Everyone needs this mod (2.24) and the same Steam version of the game. No VPN needed.
  Teleport requests: choose a player in the pause menu's MULTIPLAYER tab (or the Multiplayer
  screen's PLAYERS) > Request to Teleport. They get a panel ("Joe wants to teleport to your location.
  Allow?") while the game goes on: F6 opens it (arrows or a click, ENTER, Y / N, ESC), Back + A
  accepts and Back + B declines on a controller (Back + Y opens it). Every teleport needs a yes, the
  host's too. A request ends after 15 seconds or when cancelled; several wait in turn; a new one
  can go 10 seconds after the last (TeleportCooldown under [Multiplayer] in the INI; the host's
  counts). Only the player who asked moves, near the other player where they stood a moment ago.
  While a story mission runs in the host's world, teleports go to the host only.
  The minimap shows every other player: a disc in their colour with their number (the host is 1),
  on the edge with a pointer when they are far, a white triangle when they are 4 m higher or lower.
  Track Player (the same player choices) adds a ring and the distance in metres until Stop Tracking.
  Your character online: your character comes with you into every online game, whoever hosts
  (story co-op, free roam, Chaos Squad), and keeps everything it earns there (weapons, amps,
  traits, outfits, money, levels, your look), saved on your own PC. "Online Character"
  (Options, Gameplay; F10; the Host a Game and Find a Chaos Squad Match screens; the pause menu's
  MULTIPLAYER tab): Story (the default: what it earns online carries over to single player and
  back) or Separate (one character for every online game, kept apart from your story in
  SunsetOverdriveReborn\MultiplayerCharacter; it starts as a new character made in the
  character creator, the game restarting once, or as a copy of your story save: "Separate
  Character: Starts As"). Changing it asks first (Switch or Keep, Keep picked to start); in
  Options and F10 the question comes when you close the menu.
  Your story stays your own: in a friend's game or a Chaos Squad match the game's saves go to
  SunsetOverdriveReborn\Sessions; when it ends, your character's save is written with everything
  it has now and the missions of your own story. If the game closes during a session, the save is
  written the next time it starts. The mod also saves every 5 minutes online, when the connection
  to the host ends, when the host sends you back to the title screen and when you leave with Back
  to Single Player.
  Mission Fast-Forward: a story mission or side quest finished in a friend's game is noted for your
  character (SunsetOverdriveReborn\MissionRecords). When it starts in your own story (one you had
  started already: soon after your world loads), choose Skip It (the game completes it: your story
  goes on, its unlocks and items are yours; its cash and Overcharge are not paid again) or Play It
  (as usual; asked again next time). Not for Chaos Squad missions, riots, collectables or
  repeatable missions. Single player only: never while you host (even alone), play online or play
  split screen; a question still open when you go online is put away and asked again later.
  Reconnecting: a lost connection to the host's game (not the host quitting, not you leaving) is
  joined again from the title screen by itself, up to 4 tries; if the host's game is gone, it goes on
  with a new host (below).
  When the host leaves (host migration): no one is sent back to their own game. The world is on the
  host's PC, so it cannot be carried on; the game goes on as a new one: one of the players still in
  it hosts the same kind of game (story co-op, free roam, Chaos Squad) with their own character, the
  same invite code and public or private setting, and the others join it by themselves (5 to 10
  seconds on the title screen; everyone keeps what their character earned; the world is then the new
  host's). A host who switched to another kind of game keeps the invite code, and everyone joins
  them. A lost connection is tried 4 times first (about 45 seconds in all). A matchmade Chaos Squad
  match: one of them hosts a new lobby and the rest join it. If the game is not found again within a
  minute, your own game goes on.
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
         title screen goes on by itself. The invite code is on the pause menu's MULTIPLAYER tab.
  Join:  MULTIPLAYER > Join a Game, then A (or ENTER, or a click) on a game in the list (it refreshes
         by itself), or Join with an Invite Code: the host's code or address (192.168.1.20 or
         203.0.113.7:39750).
  Leave: the pause menu's MULTIPLAYER tab > Back to Single Player: you leave the game and your own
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
  What you earn in the match stays with your character; the match's missions stay out of your
  story. Back on the title screen the match is over.
  Find a Chaos Squad Match (the Multiplayer screen, or the pause menu's MULTIPLAYER tab): pick the
  character you bring (remembered), then you join whoever else is playing a matchmade match (a
  lobby first, the fullest first; a match already on takes players too), or you host a lobby the
  others join. 2 players or more: a 60 second countdown (8: at once). Alone: the match starts after
  2 minutes and others can still join. Players waiting alone end up in one lobby. When the
  countdown ends every player is taken to the first mission and the mod presses Y there to start
  it for everyone, also with the game in the background (if that does not take after 3 tries,
  the host is asked to stand on its star and press Y). The lobby shows at the bottom of the
  screen. A matchmade game is on the world list for everyone.
  The game's idle check (5 minutes without moving a stick: "No player activity detected", then out
  of the game) is off. To have it back, put -enable_afk_disconnect in LaunchOptions= under
  [Advanced] in SunsetOverdriveReborn.ini.
  From single player: the pause menu's MULTIPLAYER tab > Play Chaos Squad hosts a match in your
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

New in 2.24
  - Fixed (issue #59): a player could find a friend's game but not get into it ("timed out"), while the
    friend could join them. The host's PC now connects to a player who can't get through.
  - Fixed: a PC clock that is a few minutes off no longer makes a game impossible to find.
  - New: when a join does not work out, the screen says why and what to do; the host sees who tried to
    join and why it failed, and is told when friends can't find their game.
  - New: a note says what is going on while you join. B / Esc or Stop Joining ends it.
  - Fixed: "Could not join" showed for a moment on joins that worked; a player was sent to the title
    screen when the host stopped while they were still joining; a player who came back after a broken
    connection was turned away for 20 seconds; a second game in the same run used port 39751.
  - Changed: the game list and invite codes use servers that answer.
  - Everyone needs 2.24 to play together.

New in 2.23
  - Fixed (issue #59), in a friend's game: effects missing in cutscenes (Fizzco's wall and the explosions
    when the glider goes down); both heroes' voices in cutscenes; moves the host's story unlocks (water
    dash and the others) not reaching friends.
  - Fixed (issue #59): the picture could stay sharper (no TAA) after two cutscenes that overlap.
  - Fixed: a friend's game could crash when a cutscene of the host's started before that part of the city
    was loaded there.
  - Fixed: a crash when the game had no room for another thing in the city.
  - Everyone needs 2.23 to play together.

New in 2.22
  - Fixed (issue #59): cutscenes and the clothing menu stood still until the F10 menu was opened and
    closed (with TAA, the default anti-aliasing).
  - Fixed (issue #59), in a friend's game: people without a body or missing; things the host's missions
    change in the city (the train mission's fence) staying as they were; a black screen after the host
    accepted a quest; collectables missing when the friend's own story had not unlocked them yet.
  - Fixed, in a friend's game: loading that never ended near parts of the city a mission swaps; the wrong
    people in a cutscene, and its first shot missing; street things (cars, bins, signs) that the host
    did not have.
  - Everyone needs 2.22 to play together.

New in 2.21
  - Fixed: on 21:9 and 32:9 screens, and for the mouse in split screen with two players, menu buttons
    away from the middle only reacted with the pointer beside them (further in than the button).
  - Everyone needs 2.21 to play together.

New in 2.20
  - Fixed: multiplayer still lost frame rate to the slow memory checks of issue #51 in 2.19 (with 8
    players, up to 6 ms a frame); they are now remembered by whole memory region (about 0.1 ms).
  - Everyone needs 2.20 to play together.

New in 2.19
  - Fixed: the frame rate was far lower than in 2.13 since 2.14, on DirectX 11 and Vulkan (issue #51:
    the teleport requests looked for the hero with a slow Windows call twice a frame, in single player too).
  - Fixed: a guest on a bad connection could crash when their hero was taken away while the world loaded.
  - Fixed: joining a private game by address now says to use its invite code.
  - SharperMenuText=0 under [Advanced] in SunsetOverdriveReborn.ini turns the sharper menu text off.
  - Everyone needs 2.19 to play together.

New in 2.18
  - Fixed: a new shader or sampler the game made where an old one had been in memory could be taken
    for the old one (depth of field clean-up, TAA's skipped SMAA passes, TAA's sharper samplers).
  - The mod's work on every draw is a little lighter; DirectX 11 sends GPU results it will read sooner.
  - Everyone needs 2.18 to play together.

New in 2.17
  - DirectX 11 no longer stays at 40 to 50 fps on some graphics cards (issue #51: the SSD stutter
    fix's read-backs); Vulkan was not affected.
  - "Multiplayer: Your Character" is now "Online Character": Story or Separate.
  - Changing Online Character asks first (Switch or Keep, Keep picked to start), so a press by
    mistake changes nothing.
  - The mod's multiplayer screens no longer choose the row under a resting mouse pointer.
  - Everyone needs 2.17 to play together.

New in 2.16
  - The mouse pointer shows on the update question.
  - Sharper menu text: outlines, shadows and glow without stair steps on big screens.
  - The title screen's menu sits higher and a little to the right.
  - The MULTIPLAYER tab sits higher: 8 players fit on the screen.
  - Sharp collectible icons on the map, zoomed in too, and no longer cut off at the top and sides
    (toilet paper, Fizzie balloons).
  - Sharper, steadier TAA: as sharp as a picture at 1.5 times the resolution when still, about a sixth
    of SMAA T2x's shimmer on edges, and TAA Sharpness no longer sharpens the HUD.
  - Everyone needs 2.16 to play together.

New in 2.15
  - Fixed: Back to Single Player (and the other ways out of a world) in the pause menu's MULTIPLAYER
    tab did nothing. The tab's rows scroll now (8 players), and Up on the first row stays there.
  - Fixed: a guest saw the host as Player 2; every player now numbers the players as the host does.
  - Fixed: the names over heroes standing together could show the same name twice.
  - Everyone needs 2.15 to play together.

New in 2.14
  - Teleport requests between any two players (host or guest), with Accept / Decline on the other
    player's screen: F6 on the keyboard, Back + A / Back + B on a controller, or the pause menu's
    MULTIPLAYER tab. 15 seconds to answer, a 10 second cooldown, cancel your own, several wait in turn.
  - The other players on the minimap, each with a number and colour of their own, on the edge with a
    pointer when far, a triangle when higher or lower; Track Player shows the distance in metres.
  - SMAA Fallback for TAA: the mod's SMAA on every frame before TAA blends them (Options > Video, F10).
  - SSD stutter fix for DirectX 11, after Vevo999's SunsetIOFix (on with DirectX 11 by default).
  - The mod's screens (Multiplayer, Story Mission, update question, split screen join screen, teleport
    panel, notices) look like the F10 menu.
  - The INI setting for Improved SMAA T2x is ImprovedSmaaT2x (it was ImprovedTaa; read once and replaced).
  - Everyone needs 2.14 to play together.

New in 2.13
  - Your character comes with you online (story co-op, free roam, Chaos Squad; guest or host) and
    keeps everything it earns. New option "Multiplayer: Your Character": your story character (what
    it earns carries over to single player and back) or a multiplayer character for every online
    game (a new one from the character creator, or a copy of your story save).
  - Your story stays your own: a friend's world or a Chaos Squad match never comes into your story
    save; your character's save is written back when the session ends.
  - Find a Chaos Squad Match: join whoever else is playing, or host a lobby the others join, with a
    countdown; then everyone is taken to the first mission to start it (game in front or not).
  - The game's idle check is off: players waiting in a Chaos Squad lobby were warned "No player
    activity detected", and the warning stayed after leaving the match.
  - Chaos Squad matches always start with a mission up (missions left started in a save from an
    earlier version or match are set back first).
  - Mission Fast-Forward: skip a mission you already finished in a friend's game (no second payment of
    its cash and Overcharge), or play it again. Single player only.
  - Reconnecting: a lost connection to the host is joined again by itself.
  - Host migration: when the host leaves, another player hosts the game on (same kind of game and
    invite code) and the rest join it by themselves. No one is sent back to their own game.
  - A matchmade Chaos Squad group stays together when the host leaves (a new lobby, the rest join it).
  - Your character is saved every 5 minutes online and whenever a game with a host ends.
  - Fixed: joining a friend in a story game could wait at the loading screen until the host's hero
    died and came back. It now loads around the host's hero.
  - Fixed: leaving a friend's game (sent back by the host, or Back to Single Player) could stay on the
    loading screen for good.
  - CONTINUE goes on from your newest save when the save the game remembers is not in your save
    folder, instead of starting a new story.
  - Fixed: after leaving an online game, CONTINUE could start a new story from Horror Night instead of
    loading your save.
  - Fixed: after hosting from the pause menu and leaving, joining a friend in the same run saved
    straight into your story.
  - Fixed: a Chaos Squad match started over when the game loaded a world for one of its own missions
    (Defend Gumbo): the squad was thrown out of the mission it voted for, and a friend loading into it
    stayed on the loading screen. The mod now starts the riot only in the match's first world.
  - Fixed: in a matchmade match, a player whose own connection dropped hosted a lobby alone instead of
    going back into the host's match (now back in about 8 seconds).
  - Fixed: a game started with no controller plugged in gave its player none: one plugged in later
    (or the mod's own, which presses Y at a match's first mission) did nothing in the world, not even
    Start. A connected controller no player has is now given to yours within a second.
  - Fixed: when a matchmade match's host left, the game's "Connection to the server has been lost"
    message stayed on the new host's screen, in the way of the next match. The mod handles a lost
    host itself, so the message is not shown then.
  - Fixed: matchmaking over the internet: P2P only picked games on your local network it cannot join;
    a game it failed to join was passed over for the rest of the search (now 90 seconds); the P2P
    list counts what the last search found.
  - Fixed: when the host left, a guest's earnings in that game were lost (two saves in one second have
    one name, and the game deleted the one it had just written). A save written in the last seconds
    now stays.
  - Fixed: joining a Chaos Squad match some minutes in (matchmaking, invite code, or joining again
    after a lost connection) could crash within seconds: the hero was made under the city, fell, and
    asked to spawn again, over and over. It now appears beside the host's hero.
  - Fixed: a friend's game crashed when the host's game loaded Defend Gumbo's world.
  - Fixed: a Chaos Squad match's second round never had a mission up.
  - Fixed: at a Chaos Squad round's end (a new world), friends waited about 25 seconds on the loading
    screen; now about a second.
  - Fixed: with three players or more, a friend left behind was brought to another friend instead of
    to the host.
  - Fixed: a friend whose load waits for the host's new world for good (Defend Gumbo's own world)
    joins the host's game again after 10 seconds with no part of the city coming.
  - Fixed: hosting from the title screen just after leaving a game could close the new game.
  - A save that cannot be read (empty, cut short or damaged: a full disk, or the game or PC stopped
    while saving) stays out of the save list, so CONTINUE takes your newest whole save; when the
    game's newest save could not be written, the save before it stays in the folder.
  - Your character's save after an online game is written whole or not at all, and tried again
    before the next online game if it could not be written (a full disk).
  - Split screen players keep what they earn in Chaos Squad matches.
  - Everyone needs 2.13 to play together.

New in 2.12
  - Lens Flare off now hides the sun's lens flare too (its starburst, ghosts and rings), not only the flare
    from bright lights.
  - Radial Blur on or off: the streaks when you boost on rails. Motion blur off never covered them.
  - Anti-Aliasing offers SMAA T2x (the game's own, which the mod called TAA) and TAA (the mod's own: eight
    samples a pixel, the default) separately. If you had TAA, you have the mod's TAA now. TAA Sharpness
    sharpens only the mod's TAA. The mod's TAA runs none of SMAA's passes (no edge detection, blend
    weights or edge blend).

New in 2.11
  - The Multiplayer tab icon in the pause menu looks like the other tab icons: as bright (white, where it was
    grey), with outlines as thick as theirs and a slight drop shadow.

New in 2.10
  - Skip Intro Videos goes straight to the main menu: the logo video is not played at all (the game's own
    skip is used the moment it is queued; Esc pressed for you could be missed, and the whole video played),
    and the auto-save notice after it is not shown.
  - The field of view slider no longer stops working after it is moved around a lot.
  - SMAA is the mod's own, at its highest quality (Ultra): the game's own barely smoothed anything.

New in 2.09
  - Gyro sensitivity is a number instead of a percentage (1.00 instead of 100%, 2.50 instead of 250%), the
    way games with their own gyro aiming show it. 1.00 still turns the camera as far as the controller
    turned. Vertical sensitivity is a number too. Your setting stays as it was.

New in 2.08
  - TAA stays on while the camera moves. The game switched its TAA off whenever the camera moved and back on
    when it stopped, so edges went jagged and smooth again; the mod now works out the camera's motion for
    every pixel (Improved TAA).
  - Improved TAA keeps the game's motion vectors 256 times finer (no wobbling edges on moving things), and
    smooths characters too (the hero's outline stayed jagged).

New in 2.07
  - The pause menu has a MULTIPLAYER tab after OPTIONS (the game's own multiplayer page from the console
    version): Teleport to a Friend, Play Chaos Squad, Play Online: Host This World, Switch to Chaos Squad
    and Copy Invite Code (while you host), Back to Single Player. It shows the button for what you play
    with, and the mouse can point at its rows. It is no longer inside the pause menu's Options.
  - Chaos Squad on the map, as on Xbox One: the city's photo booths with the game's yellow smiley mark,
    and a Chaos Squad entry in the map's key that shows or hides them.
  - TAA: eight samples in each pixel instead of two (smoother edges, steadier wires, railings and leaves).
  - Level of Detail goes further: at Maximum, textures stay at full detail across the city, and the shadow
    maps are bigger (High 2048, Very High 3072, Maximum 4096; applies at the next start).
  - Draw Distance goes further: Very Far keeps small things and lights 2.5 times farther, Maximum 4 times.
  - Options > Video: Window Mode is right under Display Mode.
  - Fixed: the game could close by itself in the middle of play, with no message (seen in a Chaos Squad
    match). The mod now keeps a library loaded while one of its threads still runs; the log names it.
  - Fixed: in a Chaos Squad match, a friend could stay on the loading screen when the match moved on.
  - Fixed: when the host's game ends, the other players go back to the title screen.
  - Fixed: the game's own settings changed during a Chaos Squad match or as a guest were lost after it.
  - Fixed: the title screen's Host a choice is kept after a Chaos Squad match from the pause menu.
  - The update question's key hints sit inside its box, and a download GitHub does not have says so.

New in 2.06
  - The F10 menu has a new look in the style of the game's title menu: black, white and the gold of
    the title menu's highlight. Pages and buttons are condensed capitals, plain until highlighted,
    with a gold brush stroke behind the one that is chosen or pointed at.

New in 2.05
  - MULTIPLAYER on the title screen opens a full-screen Multiplayer screen made for the controller (mouse
    and keyboard work too): Host a Game, Join a Game (a list that refreshes by itself), Join with an
    Invite Code and Your Name. Hosting goes on by itself: Host and Continue / Load / Start a New Game.
  - Your name is asked only the first time you choose MULTIPLAYER, with an on-screen keyboard when you
    use a controller (with the keyboard and mouse you just type).
  - Pause menu > Options > MULTIPLAYER: Teleport to a Friend, Start Chaos Squad, Play Online: Host This
    World, Back to Single Player.
  - The pause menu's map shows the other players live, with their names.
  - Split screen: player 1 picks CONTINUE or NEW GAME on the join screen; START begins and everyone's
    game goes on by itself.
  - The update question waits for the main menu (it no longer shows over the intro videos).

New in 2.04
  - Gyro aiming (Options > Controller, F10 > Controls): DualSense, DualShock 4, Switch Pro, Joy-Cons,
    Steam Deck and other controllers with a gyro. Always on, or only while aiming (left trigger).
  - Controllers are read by SDL 3 (was SDL 2).
  - Anti-Aliasing: TAA by default (the game's SMAA T2x with the mod's resolve), FXAA (new) or SMAA.
    TAA Sharpness is a slider under it; the separate Sharpening option is gone.
  - Resolution is at the top of the Video page, where Display Resolution was. Frame Rate Limit takes the
    place of Frame Rate Throttle on the Advanced Video page.
  - Left and right on the D-pad change an Options row straight away, without pressing A.
  - Screen Shake on or off (Options > Gameplay).
  - Update notices: when a newer version is out, the game asks at start (Yes / No / Never Show Again).

New in 2.03
  - Fixed: on 21:9 and 32:9 screens the picture now fills the screen's width and shows more at the sides
    (it stayed a 16:9 box with black bars). Options > Advanced Video > Ultrawide: Full Picture.
  - Fixed: in Window mode, changing the render scale could shrink the window to a tiny size.

New in 2.02
  - Fixed: an endless loading screen after New Game, Continue or loading a save when the game is on another drive
    than its saves (a second drive on Windows; on Linux and the Steam Deck, the game on another drive than its
    Proton prefix).
  - Fixed: a checkpoint reload that saves twice in the same second no longer deletes the new save.

New in 2.01
  - Linux and Steam Deck (Proton): the depth of field fix works there too (its shader did not compile).
  - If a load never finishes (90 seconds) or the picture stops for 20 seconds, SunsetOverdriveReborn.log gets a
    "Stuck report" saying where the game is waiting. Please send that log with the report.
