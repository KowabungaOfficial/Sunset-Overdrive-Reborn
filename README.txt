Sunset Overdrive Reborn 1.4
===========================

A mod for the Steam release of Sunset Overdrive (2018).

Install
  Copy xinput9_1_0.dll and the dxvk folder into the folder that contains Sunset.exe, then start the game.
  The mod's settings are in the game's own Options menu (title screen and pause menu).
  Press F10 (or Back + Start on a controller) for the mod's own menu with every option.

Uninstall
  Delete xinput9_1_0.dll, the dxvk folder, SunsetOverdriveReborn.ini, SunsetOverdriveReborn.log and the
  SunsetOverdriveReborn folder (it holds your save backups: keep a copy if you want them).

What it does
  - The mod's settings in the game's own Options menu, with a resolution picker (any resolution
    your monitor offers), render scale and window mode on the Video page
  - PlayStation and Nintendo button pictures that change when you plug a controller in and follow
    the one you use (Options > Gameplay)
  - Draw Distance and Level of Detail settings the engine really uses (Options > Video > Advanced)
  - Controllers work with the Steam overlay on
  - Fixes the weapon-switch keybind mix-up (the Keybinds screen showed the mouse wheel the wrong way)
  - Vulkan through DXVK by default (DirectX 11 one click away on the Display page)
  - Field of view slider up to 120 and an ultrawide fix (Hor+)
  - Vignette, color grading, lens dirt, lens flare and enemy outlines on or off
  - Sharpening, and motion blur off everywhere
  - Borderless fullscreen or a window that fits the resolution, on the monitor you pick
  - A frame rate cap of your choice and a frame rate counter
  - PlayStation, Switch and most other controllers, shown to the game as an Xbox pad
  - Keyboard/mouse and controller stop fighting each other ("Last used wins")
  - Sharp on screens with Windows scaling above 100%
  - Skip the intro video, mute or keep running in the background, PNG screenshots with F12
  - Your saves are backed up every time the game starts (SunsetOverdriveReborn\SaveBackups, the last 10)

Playing together (experimental)
  One player hosts, friends join their world: free roam and the host's story together. The host
  keeps every cutscene and their own progress; while you are a guest, the game's saves go to
  SunsetOverdriveReborn\GuestSaves, so a friend's world never overwrites your story.
  A friend who falls more than 75 m behind the host is brought next to them ("Follow the host",
  and "Go to the host" on the Multiplayer page).
  Title screen: MULTIPLAYER (host, the list of games on your network, invite codes).
  Everyone needs this mod (1.4) and the same Steam version of the game.

  Host:  main menu, F10, Multiplayer page, "Host a game", then Continue or Load Game as usual.
         The page shows an invite code.
  Join:  main menu, F10, Multiplayer page, "Find games on this network", or type the host's
         invite code (SO-XXXX-XXX) or address and press Join.
  Internet: use a VPN such as Tailscale, ZeroTier or Radmin VPN and join by the host's VPN address.

  It is early: the network code was made for Chaos Squad, not the story, and things can go out of
  sync or crash. Chaos Squad matches themselves are not playable yet.

Files
  SunsetOverdriveReborn.ini   your settings (the menu writes it)
  SunsetOverdriveReborn.log   what the mod found and did; send it with any bug report
  SunsetOverdriveReborn\      save backups and guest saves
  dxvk\                       DXVK 3.2.1 (zlib licence)

Licence: MIT. Third-party licences are in THIRD-PARTY-NOTICES.txt.
Sunset Overdrive belongs to Insomniac Games and Microsoft; this project is not affiliated with them.
