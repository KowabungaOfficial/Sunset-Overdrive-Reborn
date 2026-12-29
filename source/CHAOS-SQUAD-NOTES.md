# Chaos Squad on PC: research notes

Status: **co-op in the host's world works (experimental, mod 1.1; a friend who falls behind is brought to the host
since 1.3); Chaos Squad matches are not playable yet.** These notes record what is known, so the work can carry on. The
newest findings are at the end, under "Story co-op (1.3)" and "Chaos Squad content in the PC build (1.3)".

All addresses are RVAs in the decrypted image of the 2018 Steam `Sunset.exe` (link stamp 1544120614, image base
0x140000000). The file on disk is encrypted; `DEV=1 ./build.sh` makes the developer build, which writes the decrypted
image to `SunsetOverdriveReborn_image.bin` (Ctrl+Shift+F11 in game). Never share that file: it is the game's code.


## What the PC release still has

- The whole mode: `GameManagerRiotSquad`, the riot missions and zones (`levels/sunset_city/overlay/riotmission/...`,
  `riot_squad_global.zone`), and every Chaos Squad UI movie (`ui/export/riotsquad/*.gfx`, `ui/export/pause/multiplayer.gfx`,
  `pausegamemode.gfx`).
- The client side of the game search: `PopupRiotSquadMenuUI` (movie `riotSquadMenu`, global object 0x3c19210, getter
  0x4e4fb0). Its search (0x4e5310) calls the Chaos Squad manager (singleton 0x3c66620, getter 0x5a1c00):
  - 0x5a2560 starts a search. It needs `[0x4203580 -> +0x18359]` (set while a world is loaded) and manager state
    `+0x10a0 == 0`. It always marks the request as LAN (`request + 0xb0 = 1`), so it goes to RoomListLan
    (0x18f4190 -> 0x18fb1e0).
  - Results arrive in 0x5a1ee0 (0xf8 bytes per room). The manager update 0x5a20d0 joins the best room (0x5a2720 picks,
    0x552120 joins) or shows `CS_LOBBY_NOMATCHES`. **It never hosts.**
- Insomniac's LAN network layer: `Net::SessionLan` (vtable 0x28f13a8, created by 0x18f39f0), `ConnectionManagerLan`
  (0x18fd180: TCP plus UDP punch-through, encrypted), `RoomListLan` (global 0x4336818):
  - socket 0x18faa6e: UDP multicast 226.0.0.1, port 59003, TTL 5
  - queries are 32-byte `RmRquest` packets, answers 0x118-byte `RmResponse` packets (receive 0x18fa3e0)
  - only sessions whose host flag is set (`+0x5a8c` bit 1, accessor vtable +0x18) answer queries (0x18fad6c)
  - the host flag is set by member election in 0x18f9630, not by a "host" call
- `FindGameUI` (movie `findGame`, global 0x3c1c700): a developer LAN game browser. Its search (0x51ead0) honours
  `-lan_mode`; its join (0x51eb80) calls 0x552120. Its movie is **not** in the PC data, but its code works without it.
- Dedicated server mode: `-riot_server` (sets Chaos Squad mode, dedicated 0x44e2099, and turns rendering off).
  Alone it crashes at start; `-riot_server -render -dedicated_server_display` starts and runs ("Sunset (Final) Server"
  window), but opens no game sockets: on Xbox One these servers were started by Xbox Live Compute ("Thunderhead",
  see `-thunderhead_name`, `ERROR_NO_THUNDERHEAD`, `-session_id`), which told them which session to host.


## What was removed or is dead on PC

- Title screen: `titlePlayChaosSquad` (id 0x3c1bef0) does nothing in the handler 0x5159d0; the prompt
  (`SetShowChaosSquadPrompt`, 0x5166a0) is shown only if title `+0xd1` is set, and nothing sets it.
- Pause menu: `PauseChaosSquadUI` (`pauseMultiplayer`, 0x3c1b810) and `PauseGameModeUI` (0x3c1b500) exist, but no tab
  opens them. `mp_selected` (0x50f140) shows how the popup was opened: `0x4e5da0(popup, 0)` then `popup->vtbl[0x40]`
  (Activate).
- 0x5a1bf0 is a stub (`xor al, al; ret`) used as a Chaos Squad query in several places.
- Launch switches parsed but read by nothing: `-autohost` (0x3c45cf8), `-frontend` (0x3c45ce9), `-lobby`
  (0x3c45cea), `-auto_network_game`, `-start_with_multiple_players`. `-autojoin` is read only by `ModeDebugFrontend`
  (0x2bcdf0), which nothing starts.
- `-lan_mode 1` (0x3190034) is live: it switches `FindGameUI`'s search to LAN.


## What is missing, and the likely way forward

Nothing on PC creates a session that others can find: the client searches, but no machine is elected host of a
room. Options, from most to least promising:

1. Make the `-riot_server` copy create its LAN session itself: find the code the server runs once Thunderhead assigns
   it a session (start from the readers of 0x44e2099 in 0x1257790-0x126b7d0 and from where `-session_id` is stored),
   and call it with a LAN room description. The server then answers `RmRquest`, and the game's own Chaos Squad search
   (opened from the mod's menu with the popup call above, on the game thread) finds and joins it.
2. Or have a normal player copy create the session (0x552120 with a room description it builds itself) and win the
   host election, so a listen server takes the place of the dedicated one.
3. Over the internet, relay `RmRquest` to listed peers (the mod's "Peers" code in `net.cpp`) and open the ports with
   UPnP (also in `net.cpp`, switched off until hosting works).

A safe place to run game calls on the game thread: `ModeGameplay` update, vtable 0x24bf988 slot 5 (0x2bc690).


## Hosting and joining (1.1)

What makes two PCs share one game, in the order it was found. Code: `src/online.cpp`, `src/net.cpp`, `src/fixes.cpp`.

**GameNet** (global 0x3c46358, state int 0x3c46360, timer float 0x3c46364). At the title screen and in the story the
game is in state 9 with a *local* session (`+3c` = 4, `+3d` = 0, no `Net::Session`). `GameNet::Update` is 0x552cf0
(it runs in every mode; the mod runs its game-thread jobs from it). State 10 runs the teardown 0x552170.

**Hosting.** `SessionLan` (vtable 0x28f13a8) still has `Host(desc)` at vtable +0xb0 (0x18f9f60), which nothing in the
PC build calls. The mod does what a Chaos Squad join does to leave the local session (0x5a22ac): a transition request
(type 0x25, 0x50-byte request, via 0x18852b0 on the flow manager 0x42ac0f0), the "leaving" byte 0x42acb30, teardown
0x552170, then waits until the world is idle (0x125f3e0 on [0x4203580]). Then `CreateSession(gs, 1)` (0x12a5d50),
a room description from 0x18f3eb0 with `+0xb0` = 1 (LAN) and `+0xac` = 1 (activity: the Chaos Squad picker 0x5a2720
takes types 1-4 without DLC checks, 5 and 6 check DLC), `Session::Host(desc)`, and GameNet `+0x10` = 0x5526b0,
`+0x3c` = 0x101, timer 45, state 1. GameNet reaches state 9 with `+3d` = 1 and the session's flags 0x23; RoomListLan
answers searches for it.

The transition request sends the game back to the title screen. Hosting while in the world (teardown without the
request) also drops to the title: replacing the local session ends the world. So the host hosts from the main menu and
then presses Continue or Load Game: the online session survives loading the save, and joiners load the host's world.

**Room description.** Properties are 8 dwords at `+0x84` with a set-bits byte at `+0xa4` (setter 0x18f40a0, session
setter vtable +0xc8 = 0x18f9ef0); `+0xa8` dword, `+0xac` activity, `+0xb0` word (1 LAN). A session keeps its room
description at `+0x5a94` (`GetRoomDesc`, vtable +0xd0). The host's address record is at `+0xb4`: 16 bytes, unique id
(+0, byte-swapped), IPv4 (+8, network order), UDP port (+0xc) and TCP port (+0xe), both byte-swapped.

**Search.** `RmRquest` 32 bytes to 226.0.0.1:59003; `RmRespon` 0x118 bytes: the room description at +8 (host
address at +0xbc), title +0x100, version +0x108, request id +0x10c. The Chaos Squad search 0x5a2560 needs the world
flag `[0x4203580]+0x18359` (checked by 0x125f410); the main menu sets it (0x12623a1) only once a save profile is up,
so a copy without a save never may search. The mod sets it at the main menu before searching. The search's results
callback 0x5a1ee0 sets state 2; the Chaos Squad update (0x5a20d0, states 2..10 through the table at 0x5a24dc) picks
the first room (0x5a2720), leaves the local session the same way as above (state 5), joins with 0x552120 (state 6)
and sits in state 7 while GameNet is in a session.

The mod rewrites the host address in an `RmRespon` to the address the answer came from, so a host whose own idea of
its address is wrong (a VPN, a second network card) is still reached. Join by address: the mod's peer list
(`net.cpp`) sends the search straight to that address too. Invite codes are the IPv4 address in 7 base-32 digits
with 3 check bits (`SO-XXXX-XXX`).

**Connections** (`Net::ConnectionManagerLan` at session `+0x58`; 16 connections of 0x568 bytes from `+8`, count at
`+0x5688`, flags word at connection `+0x560`, socket at `+0x548`). `UpdateConnections` (0x18fd180): non-blocking
TCP connect (accepts WSAEWOULDBLOCK 10035/10036), `select`, then "connect info" over TCP (message type 0xcb:
1 unique id, 2 its ack, 4 the UDP punch-through ack; 3 the punch-through itself goes over UDP) and done at flags
0x1f9/0x3f9 (`OnConnected` 0x18f8c60). `SendReliable` is 0x18fc7e0, the UDP receive loop 0x18fc2e0.

Two things stopped the handshake on PC:
1. The mod's own logging in its WinSock hooks reset `WSAGetLastError` after a non-blocking `connect`, so the game saw
   error 0 instead of 10035 and dropped the connection. Every hook now keeps the error (`KeepWsaError`).
2. **Every message was empty.** Messages are encrypted per channel (codec table 0x44e1f20; codec vtable 0x28fe4d8:
   +0x20 encrypt = AES-GCM through BCrypt, 12-byte nonce and 16-byte tag) with a key that came from Xbox Live. On PC
   the key handle is null, `BCryptEncrypt` fails, the encrypted length is 0, and `send(…, 0)` "succeeds". The
   launch option `-cryptography none|partial|simple|tcp_only|udp_only|full` (parsed at 0x197e3fe, mode at 0x37a38fc,
   default 5 = full) turns it off; the mod adds `-cryptography none`.

**Guests in the host's world.** The joiner loads the host's world and mission state; players see each other (name
tags), movement and enemies are shared. Found so far:
- Crash: `AnimControllerComponent` set-up 0x1806800 reads `model->animSet` (+0x80) without a null check when the
  host spawns a character whose animations the guest has not loaded. The mod sends it down the game's own "no model"
  path (0x180684d) when the set is missing (patch at 0x180683a through a stub).
- Crash once, not yet understood: a 16-bit small vector push (0x17eba20, write at 0x17ebac1) with a wrapped count,
  during component creation (0x17efd10 / 0x1817610). The crash log now has registers and an unwound call chain.
- The guest's game saves the host's world into the guest's own save folder (`%LOCALAPPDATA%\Sunset\Saves\<id>\`).
  The mod sends every save write, rename and delete to `SunsetOverdriveReborn\GuestSaves` while the player is a guest
  (`src/saves.cpp`), and backs up the save folder at every start. During testing a guest crashed while saving into
  the save folder both test copies shared, and the story save was lost: never test two copies without this.
- The game pauses when its window loses the focus: it asks `GetFocus()` (0x1e3c630). "Keep running in the background"
  answers for it.

**Still to do:** Chaos Squad matches (the host would have to run the riot level and the mode's game manager);
internet play without a VPN (fixed host ports for forwarding/UPnP, and the UDP punch-through compares the packet's
address with the one announced over TCP, which differs behind NAT); split screen (`SessionLan` takes up to 4 local
users, `+0x5778`).


## Story co-op (1.3)

Tested with two copies on one PC (host continuing a story save in the first mission, guest joining by LAN search): the
guest loads the host's world and mission state, both see each other and the same objective. When the host dies, the
checkpoint restart puts the guest back at the checkpoint too. When the host moves on and the guest stays behind,
nothing brings the guest along: that is what the mod adds (`src/coop.cpp`).

**Hero warp.** Every hero has a `HeroWarpProcessor` component (vtable 0x24ab048, 0x48 bytes; set-up 0x4af860, which
subscribes to the warp request message type at 0x452e268, destructor 0x4af950). Fast travel and story scripts send it a
warp request (message constructor 0x1a45f20: destination matrix at +0xc8, target handle +0x15c, flag bytes
+0x164..0x169, mode +0x160). Its handler 0x4b07c0 checks whether the hero is owned by this PC (component vtable +0x30,
which is 0x17f0d80 on the actor) and either warps it (0x4afb30) or forwards the request to the owner over the network.
`0x4afb30(component, matrix, flags, lookAtActor or null, extra)` does the warp; flag 0x80 adds `HeroWarpFadeout` (type
data 0x3b40b50), the loading screen that waits for the world around the destination.

A component's +8 is its actor; an actor's +0 points to its world matrix (position at +0x30); `0x1ce1c0(actor)` returns
the position. The mod hooks the set-up and destructor to keep a list of these components, tells this PC's hero from the
others with 0x17f0d80, and warps this PC's hero two metres beside the host's (the oldest other hero). Tested: "Go to the
host" from 34 m away, and the automatic follow (with the distance lowered for the test).

Not tested yet: what the guest sees while the host watches a cutscene, and a host who fast travels.


## Chaos Squad content in the PC build (1.3)

The PC data still has all of it, as overlay zones of the one city level (`levels/sunset_city/sunset_city.level`): every
`overlay/RiotMission/RS_A1..A4_*` mission (Defend Gumbo, Destroy Blimp, Night Defense, Signal Jammers, Trolley Ride,
Hold Bridge, Fizzco HQ, Wrecking Balls...), the DLC ones (`CS_DLC1_*`, `CS_DLC2_*`), the riot enemy sets
(`debug/Unreferenced_Zones/RS_AI_*`), `overlay/CustomOverlay/RS_GLOBAL/RS_GLOBAL.zone` and
`RS_A5_GLOBAL.zone`, and `aud_mus_global_chaos_squad.zone`. So no separate Chaos Squad world is needed: the riot mode
is the city plus these overlays, with `GameManagerRiotSquad` (a component, actor
`actors/GameManagerRiotSquad/GameManagerRiotSquad.actor`) probably placed by RS_GLOBAL.

Overlay groups (developer build: `coop zones` lists them, `coop gs` shows the wanted and active ones): the world object
(0x4203580) has 269 groups at +0x182a8 (0x20 bytes each, name hash at +0, count +0x182b0; +8 overlay indices, +0x10 a
flag per overlay, +0x18 count). RS_GLOBAL and the Chaos Squad music are group 209. The active groups are a 1024-bit
set at world +0x182bc (word (0x3ff - group) / 32, bit group % 32); every update 0x1260fc0 copies the wanted set from
the game state object (0x12a3230(), the set at +0x450, same layout) and loads (0x125fa00), refreshes (0x12634a0) or
unloads (0x1261820) groups to match.

**The game state object** (0x12a3230()) holds four bit sets: +0x50 and +0x250 (4096 bits each: game flags; the world
keeps loaded-zone flags with bit 0xfff - zone), +0x450 (1024 bits: wanted overlay groups) and +0x578 (1024 bits). It is
changed only by messages: 0x12a46a0(state, type, uint16 list, count) sends one, and the handler 0x12a3650 applies it
(type 0/1 set/clear +0x50, 2/3 clear/set +0x250, 4/5 set/clear +0x450, 6/7 set/clear +0x578, 8 clear all). Writing a bit
by hand does nothing lasting. The wrappers: 0x12a4000(state, group) switches a group on, 0x12a5140 off; the world does it
by name hash with 0x12609c0 (on) and 0x1260a30 (off). Loading a save sends "clear all", then one "group on" per saved
group, then the saved game flags.

**The game mode** is `[0x12a70f0() + 0x260]` (getter 0x12aa140, read in 140 places; 77 of them check for 1): 0 is the
story, 1 is Chaos Squad.

**The overlay rule manager** (global 0x365b488) decides the groups that depend on the game: a list at +0x10 (count
+0x18) of 0x18-byte rules: +0 a condition object (vtable +0x58 evaluates it), +8 the group's name hash, +0xc an id, +0x10
state (0 off, 1 on, 2 switched off, 3 waiting for its zones), +0x14 the last result (3 = true). 0x12d9a80(manager,
rule) evaluates one rule and switches its group on or off; a condition calls it through 0x12d9410 when its value
changes, and 0x12d9b50 / 0x12d9c10 handle the "zones loaded / unloaded" events. There are 21 rules; rule 8 is group 209
(RS_GLOBAL) with the condition vtable 0x24ca720, and rule 19 is group 236 (RS_A5_GLOBAL, vtable 0x271d9d0).

**Result (tested with a 100% save):** switching group 209 on by itself is undone at once (rule 8's condition is
false in the story, so the manager switches it off again). Setting the game mode to 1 and then evaluating every rule
again (`coop mode 1`, `coop recheck` in the developer build) makes rule 8 true, and the world loads RS_GLOBAL and the
Chaos Squad music zone: group 209 is wanted and active, and stays on. The pause menu does not change. Next steps: check
that `GameManagerRiotSquad` is created (its component type is registered by 0x55b3a0, type data 0x3c46d40), open the
Chaos Squad menu (`PopupRiotSquadMenuUI`, see above), and start a riot mission through its rule. Because the game state
changes are network messages, guests in the host's session should load the same groups.

Other findings:
- `-riotsquad` / `-riot_squad` only set 0x3c45d0c, which only `ModeDebugFrontend` reads, and that mode's code is
  partly compiled out (it writes through a null pointer), so it cannot be used.
- A `-riot_server -render -dedicated_server_display` copy idles on a black screen with an offline local session (GameNet
  state 9, no world): it waits for Thunderhead to give it a session.
- The game's modes: ModeBoot, ModeLobby, ModeLoading, ModeGameplay, ModeFullscreenMovie, ModeControl and the unused
  ModeDebugFrontend.
- GameNet state 9 writes room properties every update (0x552cf0): 0 = 0, 1 = a byte of 0x12a3230() +0x4e0, 2 = the game
  mode (0x12aa140, [0x12a70f0() + 0x260]), 3 = players (minus one on a dedicated server), 4, 7 = dedicated.


## Joining a host far into the story (1.4)

With a 100% save on the host, both games crashed the moment a friend joined: the mission state sync. Network messages
carry arrays as fields cut into 0x20-byte pieces named "0_<name>", "1_<name>", ...; each message type declares how
many pieces it has.
- Host: the writer 0x124ca30(message, name hash, data, bytes, count) looks each piece up (0x1e481b0 in the message
  type at [message]+0xc, count byte +0xec). For a piece the type does not have, the lookup returns -1 and the writer
  copies 0x20 bytes to message+0x10-0x20, over the message header ([message] became null): crash reading 0xAB at
  0x124cb4b, called from 0x12451f0 (+0x12457a5).
- Guest: 0x123d570 (MissionStateCompletedMissionSync) reads the list with 0x124c4a0(message, hash, out, 4, 64) into a
  64-entry stack array; the reader fills every piece the message has (80 entries with the 100% save), over the return
  address: crash at the function's ret (0x123d64b).
Fix (src/mpfix.cpp): a detour at 0x124cafb skips pieces the message type does not have, and the reader hook reads into
a large scratch array and gives the caller at most the count it asked for (logged: "a mission list had 80 entries,
more than the 64 the game keeps"). Tested: join, play, leave with the 100% save.

## The game list (1.4)

The game's own LAN search joins the first game that answers and cannot list games. A hosting copy of the mod sends
"SORGAME1|<computer name>|<players>|<in the world>|<mod version>" every two seconds on UDP port 59011 (to
255.255.255.255 and each network card's /24 broadcast address); every copy listens on that port (SO_REUSEADDR, so two
copies on one PC both hear it) and the Multiplayer page lists what it heard in the last six seconds, with Join
buttons (src/worldlist.cpp).

## Internet play without a VPN, 4 players and split screen (1.5)

The game's network layer is its LAN code (`Net::SessionLan`, `ConnectionManagerLan`, `RoomListLan`). What stops it
working across routers, found in 1.5:

- It finds rooms with a multicast search (226.0.0.1, UDP 59003; `RoomListLan` binds 59003).
- It announces the address it got from `gethostbyname(own computer name)` once at start, and players connect to that
  address with TCP (`send`/`recv`) and UDP (`sendto`/`recvfrom` with `select`, timeout 0). Ports are ephemeral.
- The UDP receive loop (0x18fc2e0) drops every packet whose source address and port are not exactly the ones the
  connection announced.

So the mod keeps the game off the real network (`source/src/link.cpp`):

- Every copy of the game gets an address of its own, 127.x.y.z, picked at random at start and returned by the
  `gethostbyname` hook. Nothing else ever uses that address.
- UDP: a `sendto` to a player's address becomes a link message; the receiving player's mod hands the packet to its
  game through `recvfrom` (and makes `select` report it), with the sender's address and port as source, so the filter
  at 0x18fc2e0 is satisfied. The room search goes to the host's game.
- TCP: a `connect` to a player's address goes to this copy's own "front door" (a listener on 127.0.0.1), keyed by the
  game socket's local port; the stream is carried over the link, and the other player's mod connects to its own game
  from the connecting player's address. (1.5's first try used one proxy listener per player address with
  SO_REUSEADDR: with several copies on one PC, player 3's connection was accepted by player 2's mod, and copies 3 and
  4 hung in GameNet state 1. The front door is per copy, so that cannot happen.)
- The link is one TCP connection per player to the host's mod (port 39750, falling back to 39751 to 39753). Frames are
  `[u32 length][u8 type][body]`: Hello (version, invite code, address), Welcome, Member, Leave, Listen, Udp, Open,
  Data, Close, Refuse, Ping, Pong, State (the host is in the world). The host relays between guests, and refuses a
  fifth player, a wrong invite code or another mod version.
- The link reaches the host directly (your own network, Internet with the port open by UPnP or by hand) or through a
  P2P tunnel: `SunsetOverdriveReborn\p2p\sor_p2p.exe` (32-bit) runs Iron Brigade Reborn's `ibr_net.dll` (iroh for the
  connection, Nostr relays for the world list and invite codes) and talks JSON lines to the mod
  (`source/src/p2p.cpp`). The lists are namespaced by `sunset-overdrive-reborn/games-1` (up to 2.23 by
  version, so a game of another version was "no such game"). A player who gets no way to the host in 4 seconds puts a
  "call" there under `CALL<the host's network id>`; a host looks for calls every 7 seconds and connects to the player
  (`P2pReach`, `OnCall`), and the link runs over that connection. The helper asks internet time servers for the time and
  gives that to the library.

Tested: 4 copies on one PC in the host's world (each sees 4 heroes); P2P between two copies (relay, then direct).

Split screen (`source/src/split.cpp`): player 1's mod hosts, then starts copies with `-sor_player N -sor_tile x,y,w,h
-sor_pad N -sor_link PORT -sor_code CODE` in a kill-on-close job. A copy for player N is a borderless, non-activating
window on its tile, reads only controller N, is muted, keeps its saves under `SunsetOverdriveReborn\SplitScreen\Player
N` (the `SHGetFolderPathW` hook) and never writes the INI; it links to 127.0.0.1 and joins once the host's State says
the host is in the world. Player 1 becomes a borderless window on its own tile for the time.

## Other findings in 1.5

- **Saves.** The save list enumerates `Saves\<id>\*.*` with `FindFirstFileW`/`FindNextFileW`; any file that is not a
  save (Steam Cloud's `steam_autocloud.vdf`) comes out as a corrupted save and shows "Save files have been
  corrupted" (Error.gfx). The mod's hooks hide non-`.save` files from that enumeration.
- **Keybinds.** Profile global 0x39d1ef0, key rows from 0x39d3da0 (Next/Previous Weapon are rows 12/13 at 0x39d3dd0 /
  0x39d3dd4). Apply 0x288190 copies the keys and calls the rebind 0x287f90 (0x287550 / 0x287750 / 0x287890). In
  0x287890, row 12 is bound to profile+0xe08 (the -1 binding) and row 13 to +0xe98 (+1), so the two swap whenever you
  apply. The live lookup 0x379ed0 reads the player's copy of the bindings (or the profile with no player), and
  0x37a110 copies the profile's bindings to the player, which the game only does on leaving the menu or loading.
- **Streaming.** The world (0x125eb90()) keeps a hex database at +0x18088 (220 hexes, count at +0x58) and the loaded
  set at +0x18094. 0x125e950 decides which hexes are wanted (load at 150 m, unload at 170 m: 11 hexes at a time;
  farther ones show `hex_N_art_imposter.zone`). Raising the distances crashes on the game's fixed actor pools (2.1x:
  null actor at 0x181cce0; 1.35x: 0x624ac3 during a fast run), so it stays a developer experiment.
- **Frame time.** The game's frame time (a double at 0x427cea8) equals real time at a 30 fps cap and uncapped.
- **Depth of field.** Compute shaders write the UAVs `g_DofOutput` / `g_DofNghOutput` (about 2 passes a frame). The mod
  replaces texels that are NaN or infinite in them after each pass (`FixDepthOfFieldGreen`).

## Names, 8 players, the split screen join screen and cutscenes (1.6)

- **Title screen.** `title.gfx` shows its list with `itemsToShow` 5. The game's own EXIT TO DESKTOP
  (`LOC_QUIT_TO_DESKTOP`, with an OK/Cancel question, then `:titleQuitGame`) was the sixth item once 1.4 added
  MULTIPLAYER, so it was out of view. `tools/menupatch.py` adds SPLIT SCREEN and sets `itemsToShow` to 7.
- **Names.** All copies of the PC game share one Steam ID and persona (from the Steam emulator's INI), so the game's
  own name lookups cannot tell players apart. The mod hooks `SteamInternal_ContextInit` and patches the friends
  interface (vtable slot 0 `GetPersonaName`, slot 7 `GetFriendPersonaName`) to return the chosen name, and the link
  carries each player's name (Hello and Member; the world list's `SORGAME2` message and the P2P info have it too).
- **The name over a friend's hero** is `POIAlly`'s `ally_name.txt` in `HUD/POIs.gfx`. The marker's placeholder text
  is "BashUrFace"; on PC the game calls `POIAlly.Update(mode, x, y, z, a5, a6, a7, a8, a9)` with `a6` (the name)
  null, so the placeholder stayed. The game updates each marker with 0x12a0760(marker, data, index): `data+0` is the
  marker's kind (2 = a friend's hero), `data+0xc` where it points (1.9 m above the hero), `data+0x40` the name it would
  send (empty on PC). It calls the HUD with 0x1954400(hud, "UpdatePOI", values, 10, ...): values are 0x30 bytes each,
  kind at +0x18 (5 = number, 6 = string), value at +0x20; values 2 and 3 are the marker's place on screen (0 to 1).
  The HUD script runs later, so the mod notes, for each friend's marker, its screen place and the player whose hero
  is there (each player's mod sends its hero's position over the link 4 times a second), and the patched
  `POIAlly.Update` asks `SOR_ALLY|a5|a6|a8|x|y` through `ExternalInterface.call('localize', ...)` and gets the name.
- **8 players.** The game's session takes up to 16 members (`cmp [session+0x5a88], 0x10`). The link's host takes 4
  in a story co-op game and 8 in a free roam and Chaos Squad game. In the 8-player game, 0x1244e00
  (`MissionState::StartMission(state, def, flag)`) is hooked: a mission that the host's own game starts (not one sent
  by the network, and not from the Chaos Squad caller in 0x5a5390 to 0x5a54f4) does not start.
- **Split screen picture.** The game boxes its picture to 16:9 with 0x18912f0(viewport, w, h, centred), called from
  the resize handler 0x17e3260 (and 0x1890f90 at start). Passing centred = false when the window is not 16:9 makes the
  picture fill a wide half; the HUD stays in the middle 16:9.
- **Cutscenes in split screen.** `CinematicPlayerStateAction` Activate 0x453430 and Deactivate 0x453690 take
  (actor, flags); flag 8 hides the HUD (a real cutscene), and 0x17f0d80(actor) says whether the actor is this PC's.
  While one runs on player 1's game, its window covers the whole screen, on top.
- **Join screen.** Like Iron Brigade Reborn's: the mod reads every controller (SDL) while it is open and gives the game
  a still controller; each controller is known by its device path, passed to its player's copy as `-sor_padkey`, and
  the keyboard and mouse go to one player's copy (`-sor_seatkbm`), which takes the focus.

## Split screen controllers, each player's own hero, and the HUD on wide screens (1.7)

- **Controller locks.** The game polls XInput on its own thread (0x195f280, context 0x44e07e0: pad count +0x5e8, a ring
  of 0x58-byte states at +0x5a0) and claims a controller slot with 0x195eac0(slot, 1): `CreateMutexW("Global\{987F1146-
  E960-11E0-81E8-FB744824019B}Pad<n>")`; if the mutex already exists (ERROR_ALREADY_EXISTS) the slot is another copy's
  and its input is ignored. Player 1's copy holds Pad0, so before 1.7 the other players' copies never used their
  controller (the mod delivered it, the game dropped it). Their copies now name their locks `...Pad<n>-SorPlayer<N>`
  (hook of `CreateMutexW`, other players' copies only). Tested: a test controller on player 2 opened the pause menu
  and turned the camera.
- **Each player's own hero.** Joining from the title screen gives a player the game's default hero and loadout: the
  campaign's player data is only loaded with a save. Joining from inside a loaded single-player game is the original
  Chaos Squad path (a photo booth): the Chaos Squad search (0x5a2560 on the manager from 0x5a1c00) leaves the offline world and loads
  the host's, keeping the player's own data. So the other players' copies continue their own newest save first, then
  search: `title.gfx` `TitleMenu.UpdatePlayAsData` is patched to call `ContinueGame()` when it has saves and the mod
  answers `SOR_AUTOCONTINUE` with "1" (once, other players' copies, `GuestsLoadOwnSave`). Tested: player 2 joined a
  new game with its own hero and weapon.
- **HUD on wide screens.** `HUD.gfx` is a 1920x1080 stage shown whole and centred (Scaleform ShowAll), so a wider
  window shows space past the stage on both sides, and content placed there is drawn. Each HUD element is a child of a
  manager (`HUDManager.Init` adds the managers at 0,0; each manager places its element at fixed stage coordinates in
  `OnContentReady`). The patch moves whole managers: health, ammo, radar, overdrive, objectives, progress bar and
  scrap by -d, style by +d, and single elements (`scrapManager.scoreCounter` 1560+2d; `messageManager` connection,
  help and phone queues home+d), where d = (1080 * width / height - 1920) / 2 from `SOR_HUDWIDE`. The cracked-glass
  clips are `Health.crack` and `top_cracks`, `Radar.cracks` and `cracks_shadow`, `StyleMeter.white_cracks` and
  `black_cracks` (`SOR_HUDCRACKS`). The block runs at the end of `HUDManager.Init`, at the start of `ShowHUD`, at the
  start of `UpdateList` when `SOR_HUDDIRTY` says a setting or the window changed, and at the end of the five managers'
  `OnContentReady`. Markers (POIs) are placed by the game itself (0x12a0760 sets each marker's display position).
- **Cutscenes in split screen** were tested with a new game: the bus intro (flag 8, this PC's actor) took player 1's
  window to the whole screen and back.
- **Idle animations** are not synced. The local idle state (`HeroStateIdleLocal`, update 0x38cf30) only sends its
  state; fidgets come from animation data (for example a weapon config's `CustomIdleFidgetAnimDriver`) and each game
  picks them for every hero itself.


## Mod 1.8

- **Collectables** (`src/collect.cpp`). Every collectable is a component on an actor: `MissionCollectablePickup`,
  `...Breakable`, `...InteractDecal`, `...InteractCameraView`, `...InteractAim` (vtables 0x24794e0, 0x2479ae8,
  0x2479698, 0x24797f0, 0x2479998; `MissionCollectableBase` 0x2479590). Virtual function 14 is "collect" (0x30c4b0;
  the camera view's 0x309b20 checks first). It calls the mission system (global 0x39e5bd0) at 0x2c3930 (system,
  collection name, objective name, actor): each kind is a "mission" (`COLL_SHOES`, `COLL_BALLOONS`, `COLL_CAMERAS`,
  `COLL_SIGNS`, `COLL_FLAGS`, `COLL_TAGGING`, `COLL_INTEL`, `COLL_EAVESDROPPING`, `COLL_AINSLEY`, ...; objective
  `<name>_OBJ`). Component: +0x54 actor handle (0x17ee710), +0x5c the name's CRC, +0x60 name (128 bytes), +0xe0
  objective. 0x2c3930 starts the mission if needed (0x1244e00), adds the actor's ID (0x17f0990: a 64-bit ID, the same
  on every PC and in the save) to its list (0x123d010), raises the count (0x1241910 / 0x1244850), gives rewards and
  sends the "x / y" message. Already collected: 0x1240f90 (index by CRC) and 0x2c55d0 (state: 2 all found, 1 active),
  then 0x2c8cb0 (name, ID). Each frame the game updates every active collectable with 0x30cba0 (the mod keeps the list
  from there). The mod shares each collection over the link (message `tShare`, kind 1: the ID and both names) and the
  other games collect it with the component's own function 14 when it is in their world, else through 0x2c3930 with
  a stand-in actor (0x17f0990 hooked to give it the ID). Tested both ways in split screen.
  (Found on the way: `CollectableFoundEvent` is a network event with MissionName, ObjectiveName, NumCollected,
  NumTotal and ActorCollected; the game's currency kinds include kToiletPaper, kSigns, kFizzieBalloons, kCameras and
  kUFOs.)
- **0x5a5390 is not a Chaos Squad mission start.** The table 0x31a6ef0 is the `CraftingSystem` (its vtable's type
  information says so), and its list is the amp recipes (`configs/Amp_Recipes/AmpRecipe_*.config`, 78 of them):
  0x5a4f00 finds a recipe by the CRC of its path, and 0x5a5390 starts that recipe's Night Defense mission (by phase,
  the definitions at recipe +0x58..+0x88). The voting callback 0x54e310 that calls it is the crafting vote. Chaos Squad's
  own mission start is still to be found (start from `GameManagerRiotSquad` and the riot mission zones).
- **TAA.** The game's temporal anti-aliasing is the Anti-Aliasing choice SMAA T2x (`VIDEO_OPT_SMAA_T2X`, shown as
  "SMAA 2x"); its resolve pass is the pixel shader `PS_SmaaResolveReproj` (registered at 0x12d203 into the shader table
  at 0x377e5xx, code 0x28b4a30, 0x630 bytes). The mod knows TAA is on when that shader is used and sharpens by TAA
  Sharpness then. On the test PC the choice went back to SMAA when applied (the user preferences save kept SMAA), so
  the shader was never created; why the game refuses it is not found yet. The option labels are not translated
  through the text lookup the mod hooks, so the Options menu's `OptionsArrowSelectionWidget.SetPropertyData` passes
  each choice's text through the mod (`SOR_LABEL|`).
- **Split screen, new game.** `title.gfx`: the other players' copies wait on the title screen (`SorPoll`, an
  ENTER_FRAME handler added to `TitleMenu`, asks `SOR_TITLE_POLL`); player 1's `ContinueGame` / `ToLoadSaveSlots` /
  `ToNewSaveSlots` / `StartNewGameFirstTime` tell the mod first (`SOR_TITLE_CHOSE|c` or `|n`), which tells the others
  over the link (`tShare` kind 2). The character creator is the Wardrobe's movie (`fortmenu/Vanity_2.swf`,
  `VanityMenu_2`) in its new game steps (`ProcessLobbyFlowStart`, `m_BootStep` 0..8): the last step's `Close()` first
  asks `SOR_CREATOR_DONE`; "0" keeps the player on the last step (`m_BootStep--`, `ProcessLobbyFlowEnd()`), and the
  ready state goes over the link (kind 3).
- **Memory.** Each copy of the game commits about 4 GB at the title screen; on a 32 GB PC, 4 copies left about 6 GB of
  commit, so 8 copies on one PC need more memory (or a larger page file) than the test PC had.

## Mod 1.9: Chaos Squad matches

The PC build still has all of Chaos Squad's game side: `GameManagerRiotSquad`, its areas and riot missions, and the
`riotSquad/` screens. What is missing is the part the Xbox One servers did: setting the game mode and the areas.
`src/chaos.cpp` does that on the host and gets friends into the match.

- **Game mode.** `[0x12a70f0() + 0x260]` (getter 0x12aa140): 0 story, 1 Chaos Squad. Loading a save sets it back to
  0. 0x12a9fd0 makes the game manager actor for the mode: `GameManagerCampaign` (vtable 0x24c0180) or
  `GameManagerRiotSquad` (vtable 0x24c0278). The mod sets the mode to 1 in a hook of 0x12a9fd0 when the host hosts
  with Game Type 2 (Chaos Squad), and on a friend's game when the host's kind of game is Chaos Squad (the link's world
  state message is now 2 bytes: in the world, and the host's game type). A friend's game makes its game manager from its
  own mode, so both sides need it.
- **Areas and the start.** The riot manager's activation is vtable slot 7 (0x5590d0); its start is 0x55f650. It takes
  the first area of the game state's area list (field 13 at +0x4f4, read with 0x12a3240), starts the area's mission
  through the MissionSystem (`[0x41fb948]` vtable +0xd8) and keeps its handle at +0xa8. The list is filled by
  0x32b090(load system), which picks areas by the world's phase (load system +0x19c: 0 `HorrorNight`, 1 `Area1`, 2
  `Area1`..`Area4`; name lists at 0x3140f38, counts at 0x3140f50), but only when the game state's level (+0x48) is the
  city, which it is not yet at world load: the list stays empty and the start does nothing. Once the world is in, the
  mod runs 0x32b090 again (or sets the phase's areas with 0x12a49d0 and sends them with 0x12a4ea0) and then 0x55f650.
- **The host's start place.** The riot manager's spawn point is vtable slot 17 (0x559160; the hero system calls it
  from 0x12902f0 at 0x1290410). The mod calls it for the host's own player (0x12a8f50(0x3539700) gives the first local
  player's ID, 0x12a7100(ID) the player record) and moves the host's hero there with the hero warp 0x4afb30 (flag 0x80:
  the loading screen that waits for the world there).
- **Missions.** On an area's mission start marker the HUD shows "Y <mission>"; Y starts a "Mission Starting In"
  countdown, then the mission, on every player's game. At its end the game opens
  `riotSquad/RiotObjectiveCompleteMenu.gfx`, then `riotSquad/RiotObjectiveVotingMenu.gfx`; when the vote closes, the
  riot manager starts the next mission (0x55fd57 on the host; 0x123db49 on a friend's game) and respawns everyone. The
  free roam mission blocker (`src/players.cpp`) lets missions through while the game mode is 1.
- **A friend's world load.** `GameLoadSystem` (vtable 0x247db38) is a static at 0x3adef80; its state is at +0x1833c
  (0x13 in the game). State 0xb picks the zones to ask for (0x125d930) around a start place from 0x125dd20 (the load
  system's start places: a map at +0x17400, looked up with 0x287440, the call at 0x125ddca); state 0xc waits until the
  wanted zones (+0x218) are in; state 0xf calls the hero system (global 0x316bd50, vtable 0x24a87e0, slot 13 0x48e680,
  which runs 0x12902f0 "spawn all" and 0x1290160 "make a hero"). In a match the start place was nowhere near the host,
  so the zones around the host were never asked for and the load waited in state 0xc forever. The mod answers the
  start place lookup with the host's position (from the link, at most 10 s old).
- **Streaming focus.** 0x1258230 gives the place the city streams around, by the game state's +0x610: 0 the local
  hero, 1 an actor (+0x608), 2 a place (+0x5f8). A friend's game with no hero of its own (loading, or between
  missions) had no focus at all; the mod uses the host's hero then.
- **Where a friend's hero appears.** A friend's game asks the host for a hero with message 0 (sent with 0x12ab180;
  the host's game manager owner handles it in 0x12aac10 and calls slot 17 at 0x12aace7). The riot spawn place is in
  the match's area, which the friend's game has not streamed in: the hero fell through the world and came back at the
  same place again and again until the game crashed. In a match the mod puts a friend's hero on a 2 m circle round
  the host's hero, on the friend's game (0x1290410) and in the host's answer (0x12aace7; not for the host's own player).
  Between missions the host respawns at the next area after the friends do, so friends arrive at the host's old place
  and "Follow the host" brings them along a few seconds later, with a loading screen.
- **Names on the Chaos Squad screens.** The score screen after a mission (`PopupRiotObjectiveCompleteUI`, rows filled
  at 0x4ea0xx: the players from the player list 0x3539700, each player object's +0x10 a handle of its profile object)
  and the other screens that list players read a gamer tag inline at the profile's +0x48 with 0x4dd3f0 (8 callers).
  The Xbox One servers set it; on PC it stays a leftover name ("jaumeUSA" for every player). The mod hooks 0x4dd3f0:
  this PC's profile (0x12a8f50 for the local player's ID, then its player object's +0x10) gets the player's own name,
  and with one other player in the game the other profile gets theirs. The profiles' actors have no world ID (0x17f0990
  gives 0) and no place, so with three players or more the others are not told apart yet.
- **Saves, and a fix for guests too.** During a match the game's saves go to
  `SunsetOverdriveReborn\ChaosSquadSaves\Copy N`. Found while testing: the game deletes its oldest autosave through a
  `\\?\` path (built by 0x1e4f1b0; `DeleteFileW` and `MoveFileExW` are imported at 0x497f8a0 and 0x497fad8). The save
  redirect only knew plain paths, so a delete made while redirected reached the real save folder (on the test PC it
  removed the story save; it was put back from `SaveBackups`). The redirect now strips `\\?\` and `\\.\` and treats `/`
  as `\`, and every delete in the save folder is logged. Guests in earlier versions had the same gap.
- **Testing on AMD's Vulkan driver** (amdvlk64): two copies of the game hung at split screen start and the driver
  crashed, so 1.9 was tested in DirectX 11 (one copy runs on Vulkan as before).

## Mod 1.10

- **Saves are never deleted** (`src/saves.cpp`). Each time the game saves it writes a new file (a new date in its
  name) and then deletes the one before through a `\\?\` path; the Load Game menu deletes too. Every `.save` (not the
  `userprefs` settings save) the game deletes, moves away or writes over in the real save folder is moved or copied to
  `SunsetOverdriveReborn\OldSaves\` (`Split screen copy N\` for a split screen player's copy), the last 500 kept.
  Steam forum reports of saves gone after a crash fit this pattern. The start-up backup now compares a fingerprint
  of the save folder (names, sizes, times) with the newest backup and skips an identical one, and before an old
  backup is removed any save found nowhere else is copied to OldSaves.
- **Vulkan: the driver lost the device.** On the test PC (AMD Radeon RX 9070 XT, DXVK 3.2.1) both copies froze at split
  screen start, and later one copy froze on the title screen. All of DXVK's threads were waiting on its own locks and
  the render thread was in `ID3D11DeviceContext::Map` (vtable +0x70, called at 0x18a8e87: a read-back that waits for
  the GPU); DXVK's log had `DxvkSubmissionQueue: Command submission failed: VK_ERROR_DEVICE_LOST`. In one run with
  vsync off, the host crashed (a call to address 0 from DXVK's d3d11 at +0x10bcb) at the very moment player 2's copy
  failed to find a Vulkan GPU (`EnumAdapters1` 80004005). The same PC ran four copies on Vulkan earlier that day, and
  DirectX 11 never lost its device, so this is the driver's state, not the game. `src/d3d.cpp` watches for it (no
  frame for 6 s and DXVK's log naming the device loss) and restarts the game with `-sor_dx11`; a second loss within a
  day turns Vulkan off. `[SplitScreen] OthersRenderer=1` starts the other players' copies with DirectX 11.
- **Loading** (`src/io.cpp`). The data files are `assets_archive\g00s000` .. `g05s000` (about 28 GB, plus `toc` and
  `dag`, opened buffered with `FILE_FLAG_SEQUENTIAL_SCAN` from 0x1e676ee). A streaming thread keeps a ring of 8
  overlapped reads (slots of 72 bytes at 0x44de470, `ReadFile` at 0x1956827, `GetOverlappedResult(wait)` for the
  oldest at 0x195689b). There is also an unbuffered async reader (`CreateFileW` at 0x119c782 with
  `FILE_FLAG_NO_BUFFERING | OVERLAPPED | SEQUENTIAL_SCAN`, `ReadFileEx` at 0x119c520) that no load used in the tests.
  The world load system's state (0x3adef80 + 0x1833c): a Continue spends about 0.8-1.4 s in state 10 (about 266 MB)
  and 0.45-0.9 s in state 11 (about 363 MB), reads of up to 680 KB, with 0.01 s of waiting for reads in total: on an
  NVMe SSD loading is bound by the work on the data, not the drive.
- **Memory per copy** (for running more copies on one PC). About 4.5 GB committed at the title screen (1.4 GB in RAM)
  and 5.6 GB in the world (2 GB in RAM). The game's own allocator commits its pools in pieces inside reserved space
  (0x1e4da9e, 0x1e4db62, 0x1e4dc4f: 596, 256, 200, 180 MB and smaller, about 1.6 GB in blocks of 16 MB or more); the
  rest is smaller blocks and the graphics driver. On a 32 GB PC with a small page file (34 GB commit limit), eight
  copies in the world (about 45 GB committed, about 16 GB in RAM) need a larger page file.

## Mod 1.11

- **Story missions in a free roam game for 8** (`src/story.cpp`, `src/players.cpp`). `MissionState::StartMission`
  (0x1244e00, `(state, name, flag)`) is hooked as before; its first argument is the mission system itself (the static
  object at 0x39e5bd0, which `[0x41fb948]` points to). It returns at once unless the caller is the host (0x552940) or
  the start came from the network (`+0x4d6a6`), finds the mission by the CRC of its name (0x1e422f0 with 0xedb88320) in
  its list at `+0x20` (0x30 bytes each: the definition, whose name is at `+0x18`, then the CRC at `+8`), and starts it
  only when its state (`[+0x58][index]`, read with 0x2c55d0; the mission's index from 0x1240f90) is 0. State 1 is
  running and 2 done (0x12451f4 lists the done ones for the network); a save can keep a mission at 1 while the player
  roams. `+0x4d6c0` holds the index of the save's current main mission. In the test save almost every story mission
  was 2, a few quests 1, and the repeatable Night Defense, riot squad and DLC missions 0.
- The guard (host of a free roam game for 8, not a Chaos Squad match, not from the network, not the crafting Night
  Defense caller, not a `COLL_` collection) now asks `StoryMayStart`: a mission whose state is not 0 is left to the
  game (it does nothing); with 4 link players or fewer it starts and is tracked; with more, the call is dropped and the
  host's picker opens (`overlay.cpp` draws it; `pad.cpp` sends every controller's presses to it, and the overlay's
  window hook the keys). START: the link (`src/link.cpp`) holds joins at 4 (`s_cap`, a new refusal reason), sends
  `tKick` with a note to each player not picked and drops them 3 s later; the mission is started past the guard on the
  game thread once the link and the game's session (`+0x5a88`) have 4 players or fewer (15 s at most), with the
  name pointer the mission list keeps. Every 2 s the tracked missions are read: done (2) or back to 0 (given up) ends
  the hold, a mission not seen running within 10 s is dropped.
- **A player sent back** gets `tKick`, shows the note and leaves the game (`OnlineLeave`: back to the title screen,
  their own session; the link stops 1.5 s later). A split screen copy reaches the host's game directly on the PC (the
  game's LAN search answers with the PC's address), not through the link, so the first test's copy joined the host's
  world again at once from its stale state. Now a copy that was sent back waits until the link takes it again (asking
  every 15 s while it is turned away) and then joins from the title screen.
- Developer commands: `missiontest list` (every mission with its state), `missiontest <part of a name>` (start it on the
  game thread as the host's game would), `missiontest reset <name>` (state back to 0), `storypad <hex>` (the picker as
  a controller: 1 up, 2 down, 1000 A, 10 START, 2000 B).

## Mod 2.0 (the release after 1.11)

- **Vibration** (`src/pad.cpp`). The game imports only `XInputGetState` from `xinput9_1_0.dll` (the mod). Its rumble
  is a small class of its own (constructor 0x224d560): 0x224d590 takes Windows' `XInput1_4.dll` (`GetModuleHandleW`,
  else `XInput1_3.dll`, else `LoadLibraryW` of each; the module at 0x45a9f88, a count at 0x45a9f90), keeps
  `XInputGetCapabilities` and `XInputSetState` from it at 0x45a9f78 and 0x45a9f80, asks the capabilities of its
  controller (0x224d650: vibration counts if either motor is non-zero) and sends the motors from floats at 0x224d738,
  to the controller number in the object's byte at +8. So the vibration went to Windows' controller 0 whatever the
  mod showed the game: Xbox controllers only, and in split screen every copy shook Windows' first one (the README's
  old note that the Steam build sends no vibration was wrong: it sends it past the mod). A second loader (0x195edbc,
  `LoadLibraryExW` and pin, for Windows 8 or later) only keeps the DLL loaded.
- The loader is hooked; after it runs the two pointers are the mod's own functions (not its exports, which the Steam
  overlay may patch). With More Pads on, the motors go to one SDL controller: this player's own in split screen
  (`-sor_padkey`), else the one last used, and a controller that stops being the one is stopped. SDL's rumble covers
  XInput, the PlayStation drivers (PS4 and PS5 rumble hints on, for Bluetooth), the Nintendo drivers and DirectInput
  force feedback; when a controller's driver says no, SDL's haptic side is tried (`SDL_HapticRumblePlay`). With More
  Pads off, Windows' XInput gets the call for this player's controller number, as the input does.
- Tested with SDL's virtual controllers (whose rumble callback the developer build logs): firing and landing reached
  a virtual DualSense; in split screen the host's game shook only the host's DualSense and player 2's copy only its
  DualShock 4, both plugged into the same PC.

## Mod 2.13: matchmaking over P2P, three players, and the player's controller

- Tested with three copies on one PC set to P2P only (`net mode1` in the developer build), so they met through the
  Nostr relays and iroh tunnels instead of the local network: matchmaking with 3 players, and the group staying
  together after the host left (the two others on the title screen, one hosts, the other joins it over P2P in about
  12 seconds, 15 second countdown, the match starts).
- The game's local players are four slots of 0x190 bytes at 0x427b488 (the user manager at 0x427afe0, slots from
  +0x4a8; 0x1841500 returns one). The word at +0x15c holds flags (bit 0: signed in). +8 is the player's input
  bindings: a pointer at +8+0x28 to an int per kind of device, read by 0x19725d0: 1 keyboard (0x10000 + number),
  2 mouse (0x20000), 3 controller (0x30000 + its XInput number, made by 0x195ed30), 4 unused. The game reads a
  device's input for the player it is bound to only (0x1972420 walks the bindings), and 0x1955a60 picks the button
  pictures from the player's bound controller (`setIsKeyboardActiveInputDevice`). 0x19720a0 binds a device to a
  player (taking it from any other player first; 0x1842f10, a device signing in, gives it to the first free slot).
- A game started with no controller plugged in had player 0 with keyboard and mouse but no controller (players 1 to
  3 had 0x30001 to 0x30003 from the start). A controller connected later, the mod's virtual one included (it is
  announced with `WM_DEVICECHANGE`, and announcing it again changed nothing), was read by the game's controller
  thread (0x195f280, 4 slots of 0x358 bytes at the object in 0x44e07e0, `XInputGetState` through the thunk at
  0x1e7ee7c; 0x195f580 gives a slot's state, 1 = connected) but bound to no one, so its buttons did nothing: not the
  Chaos Squad mission's Y, not even Start, while the keyboard's R (the same action) started the vote at once. The
  mod now binds controller 0 to player 0 from the game thread (every 2 seconds in the world, and before its own
  press) when player 0 is signed in, has no controller, nobody else has it, and it is connected.
- One player's Y at a Chaos Squad mission's star is enough: it starts the squad's countdown (15 seconds) for everyone.
  The three-player match that "needed a majority" was this: only the host's game had its controller.
- The net event handler 0x5527d0 (code 3, the host's game gone) sets state 0xa at 0x3c46360 and shows
  `ERROR_SERVERDC` ("Connection to the server has been lost", lobby/Error.gfx) through the popup manager. That popup
  stayed on the screen of the next match's host, over the match. When the mod handles the loss (a link role, a link lost
  in the last seconds, or the host gone), the hook sets the state and shows nothing.
- More cases over P2P with three copies: a player joining a match already on (no first-mission steps for them), a
  dropped connection (`linkdrop`), Back to Single Player, the host leaving with one guest left, and matchmaking from
  inside a world. A dropped connection went down the "host left" path (the host's match skipped for 2 minutes, the
  player hosting alone); `LinkHostLeft()` and `LinkKickedRecently()` now tell the cases apart, and a lost connection
  looks for the host's match first.

## Mod 2.13: the riot's later worlds

- The riot's own mission start is `StartMission` from +0x55fd57: it puts the mission's star up (the mission's state
  becomes 1). A vote at the star starts the mission without a `StartMission` (its cutscene plays), except Night
  Defense, which starts `RS_DUMMY_NIGHT_MISSION` from +0x124763b.
- After a mission the riot shows `RiotObjectiveCompleteMenu`, then `RiotObjectiveVotingMenu` (13 s), then starts the
  next mission from +0x55fd57. The developer build's `ff complete <name>` (the game's `CompleteMission`) on the riot's
  current mission runs that flow; on a mission that is not up it changes nothing.
- `RS_A1_NIGHT_DEFENSE` moves the squad to its site in the same world. `RS_A1_DEFEND_GUMBO` loads a new world (its
  loading screen: "Traps will take damage from OD") with a fresh `GameManagerRiotSquad`, whose area mission (+0xa8) is
  0 at first.
- The mod started the riot on every Chaos Squad world whose riot had no area mission after 4 s, with the match's
  missions set back to not started (2.13). In Defend Gumbo's world that threw the squad back to the first area's
  mission, and a friend loading into the mission waited at load step 12 for good (39 zones asked for, never loaded).
  The riot is now started only in the match's first world (until the title screen or a world that is no match); in a
  later world with a Chaos Squad mission under way (state 1) the riot is the game's, and with none after 20 s it is
  started as before. Tested: the riot voted Defend Gumbo, the host's world loaded, the mod left it, both friends
  loaded in within 2 s, and the mission's fight went on.
- A friend who joined while the host's riot was in a mission saw their game ask the host for a hero about 12 times a
  second for 6 s (the host answered each, placing it beside its hero); it stopped once their world was in.

## Mod 2.13: heroes at the middle of the map, two saves in one second, and the network tests

- A hero is made by 0x1290160 (the hero system, the player's ID, a handle to a spawn place, a matrix, a flag). The
  spawn it asks for (0x1269990) resolves the handle with 0x12543c0 (the code at 0x1290d75): a spawn place in this game's world gives the hero its place; with none, the hero goes to the
  matrix. Making heroes at a world load (0x12902f0) passes the riot's spawn point (vtable slot 17, 0x559160, called at
  0x1290410) as the handle and the identity matrix (0x2448020..0x244b6b0), so the matrix the spawn point fills
  (rsp+0xa0) is never used. A respawn (the riot's respawn countdown 0x4b4800 -> 0x1293dc0 -> "spawn me" 0x12ab180; the
  answer reaches 0x1293ce8 -> 0x1290160) works the same way.
- A friend's game loads the city around the host's hero. A match some minutes in has its spawn places in another
  area: the handle led to nothing there, the hero was made at the identity matrix (0 0 -1, under the city), fell, died
  after about 4 s, asked to spawn again, got the same place, and so on (heroes at 0 -100 -2, -3, ...), about 12 a
  second, until the game crashed at Sunset.exe+0x17f09c8 (reading 8) some seconds later. Seen joining with an invite
  code 6 minutes in, joining again after a 25 s outage, and after hosting a match of one's own first. The mod hooks
  0x1290160: in a match, on a friend's game, a hero whose spawn place is not in this world (or is at the middle of the
  map) and whose matrix is at the middle of the map is made beside the host's hero (LinkHostPos) with no spawn place.
  The guest-side edit of the spawn point's matrix (2.13 before this) had no effect and is gone; the host's answer to a
  friend's request still puts its place beside the host. Tested: a clean leave and join again 6 minutes in (the hook
  placed the hero, no second request), matchmaking into a match already on, and a 25 s outage.
- In a session (a friend's game, a Chaos Squad match) the mod saves the character as the connection ends and the game
  saves too. Two saves in one second have the same name; the game then deletes "the save before", which was the one it
  had just written, and the session had no save left ("the session wrote no save"): the guests' earnings were lost
  every time the host left (seen 5 times). The session's delete hook now keeps a save written in the last 10 s, as the
  player's own folder already did (JustWritten / WrittenJustNow).
- The developer build's link can simulate the network for testing: `netsim <delay ms> <jitter ms> <loss %> <dup %>`
  (on frames received; game packets, the link's `tUdp` frames, can be lost, duplicated and reordered; its other frames
  only wait), `outage <ms>` (nothing read or sent; the link drops after 20 s), `stats [s]` (memory, handles, threads,
  CPU, link traffic, round trip from the link's pings, frames per second, longest frame), `savefail [mod] <n>` (the next
  n save writes fail as on a full disk: the game's, or the mod's own), `savenow [n]`, `hitch <ms> [times] [every ms]`
  (frames that take that long), `heroes` (every hero and where), `ff complete riot` (the Chaos Squad mission under way),
  `chaos start <name>` and `ifhost` / `ifguest <command>`.
- Network results with three copies (both ends of a link simulate, so a delay of d gives a round trip of about 2d):
  round trips of 31, 62, 125, 219-250 and 531-578 ms; game packet loss of 1, 5, 10 and 25% (round trip 125 ms); jitter
  of 60 ms with 10% duplicates. Nothing dropped, no stuck load; at 550 ms the host finished the riot's mission and both
  friends got the objective screen, the vote and the next mission in step. A 5 s outage: no effect. A 25 s outage: the
  friend's game gave up after about 15 s, the host's link after 20 s; the friend was back in the match 7 s after the
  outage (matchmade) or joined again from the title screen (invite code). The host's game closed outright: the friends
  saved their characters, tried 4 times and stayed in their own games.
- Frame rates (one copy at 30, 60 or uncapped, the others at 30 to 240): a hero running from a standstill covered
  6.6 to 6.8 m in the first 1.32 s at 30, 60 and 120 fps and ran 6.0 m/s; the other copies saw it about 0.3 s behind,
  always moving forward, and where it stopped to the centimetre. A host stalling 400 ms at a time (six times) and a
  player stalling 1 s while running: no jumps back, same end positions. At a 60 fps cap the frame times were 16.67 ms
  to the 99.9th percentile.
- Save files: a save the game cannot read (no "1TAD", or the CRC-64 at its end wrong; empty) stays out of the game's
  save list (the FindFirstFile/FindNextFile hooks); when the newest save cannot be read, the save the game goes to
  delete next stays; NewestUnder (a session's start and end) passes over such saves; the character's save after a
  session is written to "<name>.writing" and renamed.
- A round's end: after the round's last mission (Night Defense here) the riot shows `RiotObjectiveCompleteMenu`,
  `RiotPersonalRewardMenu` (about a minute), then `RiotVoteToContinue`, and the host's game loads a new world for the
  next round (a fresh `GameManagerRiotSquad`; the mod leaves the riot to the game there). While the host's world loads,
  its new hero is at the middle of the map (0 -98 1, then put at the start place some seconds later), and that is what
  the host's link tells the friends: their worlds loaded around it (`Hook_MapFind`, `Hook_Focus`) and waited 23 s at
  load step 12. A host position within 4 m of the middle (x and z) now counts as none: the game's own start place is
  used (-632 0 321 here, where the host's hero then appeared), and the friends were in within 1.5 s. The follow-the-
  host warp (coop.cpp) also skips a host there, and `Hook_MakeHero` only places a hero beside a host that has a place.
- The second round stalled: after `RiotVoteToContinue` the old riot manager's host start (+0x55f650) starts the next
  round's first mission (`StartMission` from +0x55fd57, state 1) and the save is written; then the new world loads, its
  new manager's host start finds that mission started and starts nothing (+0xa8 stays 0), and the mod's later-world
  rule saw "a Chaos Squad mission under way" and left the riot to the game. `RiotVoteToContinue.gfx` opening (menu.cpp's
  file hook) now clears `s_riotStarted`, so the next world is handled as the match's first (its missions set back, the
  riot started). Tested: round 2 got its area mission and the missions after it went on as in round 1.
- coop.cpp's `FindPair` took the first other hero as the host's; with three players that was often the other friend's
  (a friend 200 m behind the host was never brought along in round 2). It now takes the other hero nearest to where the
  host's link says the host is.
- Not tested here: real routers (strict NAT, CGNAT, firewalls) and two PCs over the internet; the copies talk through
  the loopback and the P2P relays.


## Mod 2.13: host migration, Defend Gumbo again, and the save backups

- The game has no host migration: the world is the host's, and a friend's game only streams the city around the host's
  hero. The mod's host migration makes a new game instead, the same kind (story co-op 0, free roam 1, Chaos Squad 2),
  with the same invite code and public or private setting. The host's `tWelcome` now also carries its group (20
  bytes), public (1) and code (12); a guest keeps them, and while it is in the game (`s_role == 3`) the link keeps a
  list of the players in it (`s_seen`), which outlives the link. Both stay through the tries to reconnect (`LinkJoin`
  no longer clears them; the next `tWelcome` does).
- Who hosts next: the player with the lowest link address of those in the game at the end, the old host left out
  (`LinkNextHost`): every player's game gets the same answer with no messages. guest.cpp: state 1 hosts now (with
  `OnlineHostNext` the next hosting uses the code, group and setting), 2 joins (the world list by group, the old
  host's entry left out, else `OnlineJoin(code)`, every 6 s, 12 tries), 4 the next host waiting 20 s for the old host,
  5 alone waiting for the old host. Matchmade Chaos Squad keeps its own regroup (mm.cpp).
- The host's `tLeave` has a fifth byte: 1 when it is about to host again (`MpHostPending`: another kind of game from
  the Multiplayer screen). Only then does online.cpp keep the code for hosting again within a minute (`HostingStops`),
  and only then do the players wait for the old host (states 4 and 5). A host who quits or goes back to single player
  gives the code up, and the next host hosts at once.
- A code join on the local network passes over a game last heard more than 6 s ago (the old host's entry stays on the
  list for some seconds after it stops).
- Tested with three copies (TestSaves): story co-op private: the host went back to single player; NewGuest7 (lowest
  address) waited 20 s (before the fifth byte), hosted with the same code, and Kowabunga joined: 24 s from the host
  leaving. The new host switched to Chaos Squad: the others were in its Chaos game 5 s later. The Chaos host went back
  to single player: the next host (after the same 20 s) hosted the Chaos game, the match started again, the other
  joined. Free roam public
  (joined through P2P): the host switched to Chaos (fifth byte 1): both followed in 6 s. The Chaos host went back to
  single player (fifth byte 0): the next host hosted at once, the other in 7 s. The host's game killed: 4 reconnect
  tries, then the next host hosted and the other joined in under a second, 46 s after the kill (the first build lost the
  game's details on the first reconnect try: "the game's invite code is not known"). Earnings: every leave saved the
  character first (Your character: saved), the session's save was written back.
- Save backups (instance 1 at the game's start; a developer build with TestSaves on backs up the test saves to
  `TestSaves\SaveBackups <n>`; `backup` runs it again): "45 file(s) backed up"; with 10 older backups made up for the
  test the oldest went and the one save found only in it went to OldSaves (same SHA-1); unchanged saves make no new
  backup; after a save, a new one. The newest backup's files (names, sizes, times) were the save folder's, and its
  save was byte for byte the same and read. The real `SaveBackups` has 10 backups, the newest the same as the save
  folder. There is no automatic restore from a backup (a save the game cannot read is hidden and the save before it
  used).
- Defend Gumbo again (three copies, a private Chaos Squad match; the host's script finished each riot mission with `ff
  complete riot` except Defend Gumbo; the developer build's `mm start` now also takes a Chaos Squad host that is not
  matchmade onto the newest mission star and presses Y). Started from its star (rounds 1 and 2 of one match): the
  vote's countdown and the cutscene played on all three games, and the mission ran in the city where its star is (-546
  0 426), with every hero there, and ended about 40 s after its cutscene with a closing cutscene. Its own world loads
  when nobody starts it: 45 to 51 s after the riot put it up (twice), the host's game loaded a world (a fresh
  `GameManagerRiotSquad`, "a Chaos Squad mission is under way: the riot is the game's"). The first time both friends
  waited at load step 12 for 39 zones that never came (the zones the game state wanted changed during the load, bits
  21 then 14; the same count as in the notes above), until the 45 s rule joined them again (12 s more, then in). The
  second time both were in within 2 s; one friend's HUD asked about a player marker with no hero as the old world went
  (`Hook_HeroOff` kept it from crashing), and the mission's fight went on with every hero there. Other world loads in
  the same matches (the round's next world after the vote to continue, and the game's own reloads of the match's world
  about 16 s after the riot put a mission up): both friends in within 2 s, once within 6 s.
- `StuckWatch` (fixes.cpp) now also counts the zones a friend's load at step 12 still wants (`LoadZoneWatch`, on the
  game's thread, once a second): when that number has not changed for 10 s (12 s into the load), it joins the host's
  game again then, instead of after 45 s. A normal load at step 12 takes under a second; a load whose zones changed
  and then came (37 missing for 4 to 6 s, seen once) is left alone.
- New developer-build commands for these tests: `nextcode <code>` (the next game hosted has that invite code, so the
  other copies' scripts can join it), `ifnone <command>` (only in no online game), `ifup` / `ifnotup <mission>
  <command>` (only while that mission is up, state 1, or not), `backup` (the start's backup again), and `mm start` as
  above.
- Mission Fast-Forward is for single player only. It asked in a test copy's own world, the copy then joined a Chaos
  Squad match, and the SKIP IT / PLAY IT screen stayed up over the match. ff.cpp's `Online()` (the link in any role,
  a friend's game, a Chaos Squad match or matchmaking, a join under way, migrating or reconnecting, a session's saves)
  now keeps it from asking, and `FastForwardTick` puts an open question away when the player goes online (it is asked
  again in their own game). Tested: asked 11 s into the copy's own story, put away the moment it hosted.

## Mod 2.14: teleport requests, the minimap, SMAA under TAA and the SSD stutter fix

- **Teleport requests** (tp.cpp) go over the link as a new frame, `tTp` (17): op, request id, from, to (13 bytes), then
  per op an answer byte, an end reason and seconds, or where the player landed. A player sends REQ, CANCEL, ANSWER and
  DONE to the host; the host sends ASK (to the player asked), GO (to the one who asked), END (declined, expired,
  cancelled, left, rule, cooldown, busy, failed, gone, not now, self), MOVED (to everyone) and SENT (the cooldown). The
  host's own requests take the same path inside its PC. Request ids are each player's own: everything matches on
  (id, from). A player moves only for a GO matching its own open request (`s_out`, state 1).
- The host is the referee: one open request a player, `TeleportCooldown` (its own setting) after the last accepted
  one, 15 s to answer, 20 s for the DONE after a GO. During a story mission in the host's world (players.cpp's
  `Hook_StartMission` tells `TpMissionStarted`; story.cpp's `StoryMissionState` tells when it is over), teleports go
  to the host only (not in Chaos Squad). Requests are cleared when a player leaves (the host's `DropConn`, a client's
  `tLeave`), and on `LinkStop`, `LinkJoin` and `LinkHost` (a new game or host migration).
- The lock rule: tp.cpp's lock is never held while calling the link (which takes `s_cs`): names and players are looked
  up first, messages are sent after the lock is let go. Whether this player can teleport (in the world, no cutscene,
  a hero) is worked out on the game thread every tick (`TpTick`), with the hero's place (radar.cpp reads it).
- Found in testing: the clock read before taking the lock. Another thread could note a request a moment later, and
  `now - at` went "negative" (an unsigned wrap): a request just made looked 584 million years old and ended at once
  ("no answer in 15 seconds"), and a player could drop its own open request so its GO was ignored and the host waited
  20 s for a DONE ("one request at a time" for the next round). Every time difference is now taken after the lock,
  through `Since(now, at)` (0 when `at` is newer).
- Where a player lands (coop.cpp `SafeSpot`): each player's position comes 4 times a second; the link now keeps the
  last 48 (12 s, `Member::trail`) and the places a hero stood still for a moment, 2 m or more apart (`Member::spots`,
  16). A sample counts as ground when its height stays within 0.35 m for the second around it at walking pace (under
  12 m/s); the newest such sample 1.5 to 15 m from the player, above y = -30 and 1.2 m from every hero, is the place.
  None: 0.4 m above the player. Farther than 120 m the game's warp shows its loading screen (flag 0x80).
- Controller chords: Back + A / B / Y while a request is shown. The game opens its map with Back, so Back is held back
  from the game while a request is shown and replayed for 4 reads when let go on its own. The game reads a controller
  only when the XInput packet number changes: the replay changes it (without that Back on its own did nothing).
- Test players for 8: `tpbots <n> [first number]` on the host connects n link players (Bot5...) that ping, report the
  host's own position from 3 s before (offset with `tpbot <i> at dx,dy,dz`, or under the city with `bad`), answer
  requests (`mode accept|decline|ignore [ms]`), ask (`req <name>`), cancel and leave. A GO to one is answered DONE in
  place. Tested with 4 copies (TestSaves) and 4 test players, free roam: all 56 directions (7 rounds of 8 requests,
  player i asks player i + r), 7 requests to one player (3 accepted, 2 declined with a command and Back + B, 2 expired),
  F6 + arrows + ENTER, a click on ACCEPT, cancels (a command, a test player, Back + B), a player leaving with a request
  open (either side), the cooldown (refused 4 s after, accepted 11 s after), a story mission (only to the host, the host
  refused too), no safe place (a test player under the city: "could not teleport"), a made-up GO (ignored), a moving
  player (landed where they ran past a second before), 300 ms lag both ways, and the host's game killed with requests
  open (every request ended; after host migration teleports work again).
- **The minimap** (Radar.gfx, the HUD's `Radar` class): the game moves and turns `map_terrain` (the city's picture in
  `map_proxy_holder` at -235, -241) under the player's arrow at 0, 0; the mask (`mask_map`) is 224.9 wide. The patch
  (menupatch.py `build_radar`) adds an `enterFrame` listener, `SorRadar`, that sends both matrices and the mask's
  width (`SOR_RADAR|...`) and draws the records it gets (radar.cpp `RadarQuery`) in a MovieClip layer at the player
  arrow's index. The picture's units: u = 1.60284 x + 1725.1, v = 1.51825 z + 1726.9 (the pause map's own scale, 5 and
  4 units over), measured against where the radar put the picture under the arrow at 21 places (within 0.05). Marks
  are placed relative to this hero (only the scale matters). Other players are shown 0.3 s behind, between the two
  positions that bracket that time, plus a little time-based smoothing; a jump over 30 m (teleport, respawn) is shown
  at once.
- **SMAA under TAA** (d3d.cpp): the mod's own SMAA pass (reference SMAA, Ultra, after the tone map) already ran for
  Anti-aliasing: SMAA. With TAA and `TaaSmaaFallback` it runs too, on the jittered frame before the TAA resolve (the
  log says so once: "SMAA ran on this frame before the TAA resolve"); the game's own SMAA compute passes stay off.
- **SSD stutter fix** (stutter.cpp, after SunsetIOFix): paces the reads at the game's three call sites (ReadFile
  0x1956827, its GetOverlappedResult 0x195689b, ReadFileEx 0x119c520: return addresses +6), on the streaming threads
  only; times texture, buffer and shader creation off the main and present threads against a 2 ms budget a frame;
  hooks the context's Map, Unmap, CopyResource, CopySubresourceRegion and CopyStructureCount for small staging buffers
  read back by the CPU; and keeps every shader's bytecode in `SunsetOverdriveReborn_shadercache.bin`, made again at
  start-up through the device (so d3d.cpp's own look at each shader happens) and handed back for the same bytecode.
  Measured (DirectX 11, NVMe SSD, the developer speed run: 2 km at 45 m/s, uncapped): without it 99.9% of frames under
  21.5 ms, worst 34.2 ms, 41 hitches; with it 12.7 ms, worst 33.3 ms, 16 hitches (the run that filled the cache), and
  13.8 ms, worst 32.5 ms, 13 hitches with the cache (2673 shaders made ahead in 0.9 s, 2966 given back to the game).
  A world load is paced too (about 1 GB at 600 MB/s), as SunsetIOFix does.

## Mod 2.15: the MULTIPLAYER tab, player numbers on guests and name tags

- **The MULTIPLAYER tab** (mp.cpp, the pause menu's pause/Multiplayer.gfx): its Back to Single Player (and Play Chaos
  Squad, Host This World, Find a Match from a world) answered "x", for which the page calls
  `options:option_pressed(17, 1)`, EXIT TO MAIN MENU. The game's handler for that (two of them, for the pause and the
  lobby Options: `cmp edx, [event id]` at 0x4f4778 / 0x518878, case 17 sets the exit byte) belongs to the Options
  screen, so from the tab, a movie of its own since 2.07, nothing happened: the menu stayed open and the player stayed
  in the world (seen twice on a guest). The page now answers "p" (the pause menu closes) and LeaveThen's own leave
  runs 1.5 seconds later, as for the Multiplayer screen. The page shows 6 rows from its line down: the mod sends 6 at
  a time (`kPgShown`), moving with the choice one row ahead of it (not for a row the mouse chose), and the
  PICK/HOVER row numbers are counted from the first row sent.
- **Player numbers** (link.cpp): a guest's member list began with itself (LinkJoin), then the host's list as it came,
  so the host was Player 2 on a guest. The host's list includes the guest itself, in the host's order: the first time
  a guest finds itself in it, its own entry moves to that place (`s_placed`).
- Tested (four copies, TestSaves, 8 players with 4 bots): the tab's accept / decline / cancel rows (they appear and go
  while the tab is open), a player's rows (Request to Teleport, Track, Back), scrolling to Back to Single Player and
  leaving from it as a guest (free roam and Chaos Squad) and as the host; Back + Y with the D-pad (right, A declines;
  B closes it and the request stays; right then left, A accepts) and F6 with Tab, the arrows, Enter and Esc; numbers
  and colours the same on all four copies, again after the players joined the Chaos Squad match in another order;
  players spread 80 to 250 m apart (edge marks), and teleports of 249 m (free roam) and 165 m (Chaos Squad) with the
  loading screen.
- **The mouse on the MULTIPLAYER tab** (tested after, one copy hosting with 7 test players: 12 rows): the page's rows
  follow the real pointer (dev `hover`, which moves it with SetCursorPos from inside the game; a posted WM_MOUSEMOVE
  does not reach them, and the remote desktop's own pointer moves were put back at once). The row under the pointer
  is chosen and the rows stay put, at the bottom row too; Down from there scrolls one row ahead; a click on the
  chosen row does it (a player's page, then Back).
- **Name tags** (players.cpp): the HUD's POIAlly.Update asks the mod for a marker's name (localize "SOR_ALLY|...")
  only when the HUD is told something new about that marker, while the game looks at every friend's marker each
  frame (0x12a0760, about 50 times a second). Each name used to be the nearest player to the marker by the link's
  last place (`LinkNameNear`), so heroes together (players join beside the host) all got the nearest one's name: on
  a guest, three markers in a row were "Tester3". Now the markers the game looked at in the last 1.5 s, at their
  heroes' places now, and the players the link has places for (`LinkPlaces`; dev test players left out) are paired
  nearest first, a pair given before counting 2 m nearer; a marker the game has stopped looking at keeps its name
  out of the pairing for a minute. Tested with four copies: distinct names on every copy at the join, after two
  heroes moved 4 m off, and after two teleported onto the host.

## Mod 2.16: the update pointer, menu text, the MULTIPLAYER tab's place, map icons and TAA

- **The pointer on the update question** (overlay.cpp): the mod's screens fed ImGui the pointer after `NewFrame`, and
  the frame's own input (-FLT_MAX while the game owned the mouse) then hid it, so the drawn pointer never showed on
  the update question. The pointer is now given before `NewFrame` whenever the mod draws its own pointer, and it is
  drawn at the screen's scale (`MouseCursorScale`, 2 at 4K). Tested: shown over the box, hover moves the choice, a
  click on NO closes it.
- **Menu text** (uiq.cpp): Scaleform's glyph cache is set up at 0x1948098 from the UI config (1024 x 1024, one
  texture, slots up to 48 pixels, `GlyphCacheParams` at 0x1948028), so text bigger than 48 pixels (most menu text at
  4K) was drawn from small pictures blown up: the outlines and shadows had stair steps. A patch at that spot raises
  the size to 4096 x 4096 and the slots to 192 pixels (the game's own values go to the log). It is put in when the
  game's code is decrypted (InstallFixes, when the Direct3D device is made), before Scaleform starts; at DLL load the
  code is still packed. Tested: the Options heading's shadow and glow are smooth at 4K.
- **Online Character** (was Multiplayer: Your Character): the row's title and choices only, everywhere it shows
  (menupatch.py ROWS `mpchar` and `guestchar`; mp.cpp: the MULTIPLAYER tab row and the Host a Game / Find a Chaos Squad
  Match rows and text; overlay.cpp F10; guest.cpp's notice): **Story** / **Separate**, and Separate Character: Starts
  As. `cfg.mpCharacter` and the INI key `Character` are unchanged. Tested: the MULTIPLAYER tab shows "Online Character:
  Story".
- **The title screen's menu** (menupatch.py build_title, `TITLE_DX`/`TITLE_DY`, `move_placed`): the rows shown are
  `playAsList`'s (UpdatePlayAsData fills it; `list_i`, at the same place, is the console's and moves with it). Both
  PlaceObject3 matrices in TitleMenu (sprite 115) move 78 right and 139 up in its own pixels (TitleMenu is at the
  stage's scale: a test move of 100 moved the rows 200 pixels at 4K), written with the same field sizes so the tag keeps
  its length. Tested at 4K against the layout asked for: every row within 2 pixels; logo and copyright unmoved.
- **The MULTIPLAYER tab** (menupatch.py build_mppage, mp.cpp): the list sits 203 pixels (at 1080p) higher, so 8 rows
  (`kPgShown`) end above the bottom of the screen. The masks of the page's wipe-in go up with it from the first frame;
  a display object moved by script is no longer moved by its timeline, so the wipe-in is played by the page script
  from `currentFrame` (stroke and text masks: x from -689.05 to 30.95 over frames 11 to 15; button mask: scale 0.045
  to 1.37 over frames 15 to 20, below the page before). Moved without that, the masks stayed at their first frame
  and hid the chosen row. Tested with 7 test players: 8 rows from y 344, the chosen one with its stroke and A.
- **Map icons** (menupatch.py build_map): `MapMenu.CollectibleIconsFactoryBitmap` draws each kind of collectible icon
  once into a BitmapData at its own size and shows Bitmaps of it, and the map zoom scales them up (blurry and blocky).
  The method now draws the icon 4 times bigger and shows it at 1/4 with smoothing. The game sized the BitmapData by the
  icon's width and height and put its registration point in the middle, so icons not centred on it were cut (toilet
  paper: right side and bottom tip; Fizzie balloons: hat top and the left drink). The picture is now sized from
  `getBounds` (plus 2 pixels all round) and shown inside a Sprite holder (mouse off) that puts the registration point
  where the game had it, so every icon stays in place; the map sets the holder's x and y. The BitmapData starts clear
  black instead of the game's clear 0x0FFFFF, which smoothing showed as a blue-green rim. Tested at 4K zoomed in:
  the icons whole and in the same places, no tinted edge pixels (170 round one toilet roll before).
- **TAA** (taa3.inc, a new resolve; d3d.cpp, gfx.cpp). Every change was measured in the game before it was kept:
  the dev `crop` and `pngseq` commands take a 1920 x 900 piece of a still 4K view (wires, rails, far buildings) four
  frames in a row in each mode, and a reference at RenderScale 150 (WindowMode=1; 200 lost the Vulkan device and
  crashed DX11) is shrunk to the same piece. The scores: windowed normalised correlation of the high-passed picture
  with the reference (gain-invariant, so the clouds' changing light does not count), detail gain (its high-pass
  energy against the reference's) and frame-to-frame change on edges. In motion: the right stick held at 0.6, 0.8 and
  1, six frames, each pair lined up by optical flow (OpenCV DIS) and the leftover high-pass change counted against
  the frame's own detail. Findings, in order:
  - **The game's motion vectors include this frame's jitter.** A still pixel reads exactly `jc`, the jitter read
    back from the projection in b0 (`c_V2C[2].xy`, times half the view size), not the jitter step from the frame
    before. 2.12 to 2.15 used them as they were, so the past was moved by up to half a pixel every frame (the
    softness: a Gaussian fit against TAA off gave sigma 0.7 for 2.15, 0.4 for SMAA T2x). With `jc` taken off they
    match the camera reprojection to 0.001 px when still and in fast turns.
  - **The jitter spread was half of what the code said.** The game's jitter is in clip space per half view size, so
    a pixel is 2: 2.15's eight places "over 0.7" covered 35% of a pixel. 16 places over 2 (the whole pixel) now;
    8 and 32 scored a little lower than 16, and 8 shimmered more.
  - **The depth buffer read as one value everywhere.** The resolve bound the depth SRV while the depth buffer was
    still bound as the DSV, and D3D11 forces such an SRV to null. Binding the render targets (no DSV) first fixed it
    (depth now 1.6 m at the ground under the camera to the far plane). With depth: nearest-depth 3x3 dilation, and
    disocclusion when none of the 2x2 the pixel came from held its depth (relative 0.25; a test on the change of the
    motion vectors was tried first and threw the whole frame away on every frame-time hitch).
  - **Kept, each measured:** current frame filtered around its unjittered centre, exp(-4 d^2) still and exp(-2 d^2)
    from 4 px a frame at 1080p; history weight 98% still, 92% fast; Catmull-Rom clamped to the 2x2 (no rings); the
    still extension of the clip box by each pixel's own past luma variation (flicker); mip bias -0.5 on world
    samplers (-0.6 and -1 scored lower); RCAS (FSR 1) before the HUD at TaaSharpening 40.
  - **Results at 4K** (correlation with the 1.5x picture, detail gain, change on edges): TAA 0.845, 1.00, 0.09;
    SMAA T2x 0.834, 1.00, 0.57; 2.15 TAA 0.787, 0.92, 0.96; off 0.778, 1.17. Turning slowly, TAA's leftover change
    is as low as 2.15's with about 10% more detail; at 30 FPS lower than 2.15's; SMAA T2x and off have about twice it.
    At 1080p (RenderScale 50) the same order (change 0.045 against SMAA T2x's 0.26). HUD pixels identical with TAA
    on and off. GPU time on the test PC (DX11): resolve 0.55 ms at 4K, 0.13 ms at 1080p; RCAS 0.1 / 0.02 ms; SMAA
    Fallback adds 0.24 ms at 4K.
  - **Limits of the engine:** no reactive or transparency mask (particles, glass and smoke have no motion of their own
    in the vectors; colour clipping keeps their trails short); specular shimmer comes from the game's own shaders (no
    normal-map or roughness filtering) and is only averaged; the game blurs the picture itself in fast camera moves
    (its motion blur, there with anti-aliasing off too); text drawn into the 3D scene (billboards) gets TAA like any texture.
  - Dev only (SOR_DEV): `taanew 0` (2.15's resolve), `taadef` (shader macros, `DEBUGVIEW` 1 rejection/history/clip,
    2 motion, 8 corrected motion, 9 game vs camera motion, 10 which one lines the past up, 11 depth), `taajit`,
    `mipbias`, `gputime`, `crop`, `pngseq`.