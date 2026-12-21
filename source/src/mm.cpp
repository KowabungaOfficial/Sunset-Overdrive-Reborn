// Matchmade Chaos Squad (2.13): FIND A CHAOS SQUAD MATCH puts the player in a match with whoever else is playing one,
// the way the big multiplayer modes of other games do.
//
// The player's character is the one chosen in Multiplayer: Your Character (story or multiplayer, remembered; guest.cpp
// loads it). The mod looks at the games on the world list and on this network for a matchmade Chaos Squad game of the
// same version with room (mm 1 in its announcement: worldlist.cpp, p2p.cpp), a lobby before a match already on, the
// fullest first, and joins it (a match already on takes players too). With none, this player hosts one: a public game
// whose world is a Chaos Squad match (chaos.cpp sets it up as usual: the area, its first mission waiting at its marker),
// with the first mission held until:
//   - with 2 players or more, a 60 second countdown; with 8 the match starts at once;
//   - alone, the match starts after 2 minutes (others can still join it then);
//   - alone, it looks for another lobby with a lone player every 20 seconds, and the two become one (the player whose
//     id sorts later leaves for the other's).
// Everyone sees the lobby at the bottom of the screen (the host tells its guests through the link: LinkSetLobby).
// When the match starts, the host is taken onto the first mission's marker and the game is pressed Y, which starts that
// mission for everyone (the mission's own 15 second countdown, then its cutscene). The marker is the one the game put
// up in this world (players.cpp notes where, as it is put up: the HUD hears of a marker only when it changes on screen,
// so a host whose game is in the background never heard of it). When nothing has started 40 seconds later and the
// marker is still up (the hero landed beside the mission's star, or was knocked down), the host is taken onto it and Y
// is pressed again; after three tries, or with Keyboard and Mouse Only, the host is asked to start it.
// (Holding the riot itself back until then did not work: a riot started a minute or more into the world never put its
// first mission up.)
//
// The group stays together: every matchmade game names its group (the id of the player who first hosted it), and the
// players who join keep it. When the host leaves (or their game is lost), the others go back to the title screen, look
// for a game of their group for a few seconds (the one whose id comes first hosts sooner; two who both host end up in
// one lobby as above), and the new host's lobby starts after 15 seconds. The world was the old host's and is gone with
// them, so the match starts again in the new host's world: true host migration, the same world going on without a
// reload, is not possible here (the world lives on the host's PC). Each player keeps what they earned (saves.cpp).
#include "common.h"

int LinkRole(); int LinkPlayers(); bool InWorld(); void OverlayNotify(const char*);
int OnlineList(WorldListItem*, int); void OnlineRefreshList(); bool OnlineJoinListed(const WorldListItem&);
void LinkSetLobby(int, int, int); int LinkLobby(int*, int*); void WorldListSetMm(int, int);
int GuestPhase(); bool CoopWarpMe(const float*); bool ObjectiveMarker(float*, ULONGLONG); bool PadPressForGame(int, int);
void MpLeaveForMm(); void MpHostForMm();

enum { kOff, kSearch, kJoin, kLeaving, kHost, kGuest, kRegroup };
static volatile LONG s_st = kOff;
static ULONGLONG s_at = 0, s_lastLook = 0, s_alone = 0, s_count = 0, s_startAt = 0, s_stepAt = 0;
static int s_started = 0, s_step = 0, s_joins = 0, s_presses = 0; static float s_markAt[3];
static ULONGLONG s_worldAt = 0, s_pressAt = 0, s_hostAt = 0;      // when the match's world was there (hosting); the last Y press
static ULONGLONG s_markSince = 0;     // mission markers put up since (the host: hosting began; a guest: the join)
static bool s_guestLobby = false;     // a guest was in the lobby: its match starting is this player's first mission too
ULONGLONG ChaosMissionStartedAt(), CutsceneStartedAt(), MissionMarkerPutUpElsewhere(const float*); bool MissionMarkerPutUp(float*, ULONGLONG, int);
static char s_tried[16][20]; static ULONGLONG s_triedAt[16]; static int s_triedN = 0;     // games a join was tried with (not again for 90 s)
static char s_group[20]; static bool s_regroup = false; static ULONGLONG s_groupUntil = 0;
static char s_hostNow[20], s_leftHost[20]; static ULONGLONG s_leftAt = 0, s_lookDue = 0;     // the host joined; the host who left (its old entry stays on the lists a while)
// The group this game belongs to, for the lists ("" when it is not matchmade).
const char* MmGroup() { extern const char* OnlineGroup(); return s_st == kHost ? s_group : OnlineGroup(); }   // (any hosted game has one)
static WorldListItem s_target;
static const int kCountdown = 60, kAloneWait = 120, kMergeLook = 20;

static void Set(int st) { InterlockedExchange(&s_st, st); s_at = GetTickCount64(); }
bool MmOn() { return s_st != kOff; }
bool MmHosting() { return s_st == kHost; }
// What this game says about itself on the lists: a matchmade game (1), and 0 its lobby, 1 its match is on.
int MmAnnounce(int* state) { if (state) *state = s_started; return s_st == kHost ? 1 : 0; }
static bool Tried(const char* id) { for (int i = 0; i < s_triedN; i++) if (!strcmp(s_tried[i], id) && GetTickCount64() - s_triedAt[i] < 90000) return true; return false; }
static void Mark(const char* id) {
    int k = -1; for (int i = 0; i < s_triedN; i++) if (!strcmp(s_tried[i], id)) k = i;
    if (k < 0) { if (s_triedN < 16) k = s_triedN++; else { k = 0; for (int i = 1; i < 16; i++) if (s_triedAt[i] < s_triedAt[k]) k = i; } }
    snprintf(s_tried[k], 20, "%s", id); s_triedAt[k] = GetTickCount64();
}
// The best matchmade game to join (false: none). lobbyOnly: only a lobby with one player (to become one with it).
static bool Best(WorldListItem& out, bool loneLobby, bool groupOnly = false) {
    static WorldListItem g[48]; int n = OnlineList(g, 48), best = -1;
    for (int i = 0; i < n; i++) {
        const WorldListItem& x = g[i]; int max = x.maxPlayers ? x.maxPlayers : 8;
        if (x.mm != 1 || strcmp(x.version, SOR_VERSION) || x.players >= max || !*x.hostId || !strcmp(x.hostId, cfg.playerId) || Tried(x.hostId)) continue;
        if (groupOnly && (!*s_group || strcmp(x.group, s_group))) continue;
        if (x.lan && x.age > 12000) continue;      // not heard of on this network lately: that game has ended (online games: p2p.cpp keeps only the last search's)
        if (*s_leftHost && !strcmp(x.hostId, s_leftHost) && GetTickCount64() - s_leftAt < 120000) continue;     // (the online list can show it for a minute or more)
        if (loneLobby && (x.mmState != 0 || x.players != 1 || strcmp(x.hostId, cfg.playerId) > 0)) continue;   // the later id leaves for the earlier
        if (best < 0) { best = i; continue; }
        const WorldListItem& b = g[best];
        if (x.mmState != b.mmState ? x.mmState < b.mmState : x.players > b.players) best = i;
    }
    if (best < 0) return false;
    out = g[best]; return true;
}
static void Join(const WorldListItem& g) {
    Mark(g.hostId); s_joins++; snprintf(s_group, sizeof s_group, "%s", *g.group ? g.group : g.hostId); snprintf(s_hostNow, sizeof s_hostNow, "%s", g.hostId);
    Log("Chaos Squad matchmaking: joining %s's %s (%d/%d players)", g.name, g.mmState ? "match" : "lobby", g.players, g.maxPlayers ? g.maxPlayers : 8);
    char note[120]; snprintf(note, sizeof note, "Joining %s's Chaos Squad match", g.name); OverlayNotify(note);
    if (OnlineJoinListed(g)) { Set(kJoin); s_markSince = GetTickCount64(); }
    else { Log("Chaos Squad matchmaking: that game could not be joined"); Set(kSearch); s_at -= 8000; }
}
static void Host() {
    Log("Chaos Squad matchmaking: no match to join: hosting one (others join it as they look)");
    OverlayNotify("No Chaos Squad match yet: starting a lobby for other players");
    s_started = 0; s_alone = 0; s_count = 0; s_step = 0; s_worldAt = 0; s_lookDue = 0; s_lastLook = s_hostAt = s_markSince = GetTickCount64(); Set(kHost);
    if (!s_regroup || !*s_group) snprintf(s_group, sizeof s_group, "%s", cfg.playerId);
    MpHostForMm();          // mp.cpp: host a Chaos Squad game from the title screen, then continue
}
static void Begin() {
    s_triedN = 0; s_joins = 0; s_lastLook = 0; s_started = 0; s_regroup = false; *s_group = 0; Set(kSearch);
    OnlineRefreshList();
    Log("Chaos Squad matchmaking: looking for a match (%s character)", cfg.mpCharacter ? "multiplayer" : "story");
    OverlayNotify("Finding a Chaos Squad match...");
}
// FIND A CHAOS SQUAD MATCH. In a world, the game goes back to the title screen first (mp.cpp), then MmAtTitle.
void MmFind() {
    if (s_st != kOff) { Log("Chaos Squad matchmaking: already on"); return; }
    if (InWorld() || LinkRole()) { Set(kLeaving); *s_target.hostId = 0; MpLeaveForMm(); return; }
    Begin();
}
void MmAtTitle() {
    if (s_st == kLeaving && *s_target.hostId) { Join(s_target); return; }    // becoming one lobby with another player's
    if (s_st == kRegroup) return;                                             // MmTick looks for the group from the title screen
    Begin();
}
// The id's place among ids, for who of a group hosts first (0..5 seconds later than the first).
static unsigned IdDelay() { unsigned h = 0; for (const char* c = cfg.playerId; *c; c++) h = h * 31 + (unsigned char)*c; return (h % 6) * 1000; }
void MmCancel(const char* why) {
    if (s_st == kOff) return;
    Log("Chaos Squad matchmaking: off (%s)", why); Set(kOff); s_started = 0; WorldListSetMm(0, 0); LinkSetLobby(0, 0, 0);
}

// The first mission, when the match starts: onto its marker, then Y. A Chaos Squad mission starts by the squad's vote
// (one player's Y at the star starts its countdown for everyone). Every player's game does this, the host's and the
// guests' (who were in the lobby when it started), so the start does not hang on one game. The marker: the Chaos Squad mission marker the game put up in
// this world (a story mission's can be up too); the host, after 15 seconds without one, takes any mission marker put
// up, or the last one the HUD was told of.
#ifdef SOR_DEV
static bool s_devFirst = false; static ULONGLONG s_devFirstAt = 0;      // the dev "mm start" on a Chaos Squad host's own game
#endif
static void FirstMission(ULONGLONG now) {
#ifdef SOR_DEV
    bool host = s_st == kHost || s_devFirst;
#else
    bool host = s_st == kHost;
#endif
    const char* who = host ? "the host" : "this player";
    if (s_step == 1 && now - s_startAt > 1500) {
        float at[3];
        if (MissionMarkerPutUp(at, s_markSince, 4) || (host && now - s_startAt > 15000 && (MissionMarkerPutUp(at, s_markSince, -1) || ObjectiveMarker(at, now - s_worldAt + 1000)))) {
            if (CoopWarpMe(at)) { s_step = 2; s_stepAt = now; s_presses = 0; memcpy(s_markAt, at, sizeof at); Log("Chaos Squad matchmaking: %s is at the first mission (%.0f %.0f %.0f)", who, at[0], at[1], at[2]); } }
        else if (now - s_startAt > 40000) { s_step = 0; Log("Chaos Squad matchmaking: no mission marker came: %s starts a mission themselves", who);
            if (host) OverlayNotify("Go to a Chaos Squad mission's marker and press Y to start the match"); }
    } else if (s_step == 2 && now - s_stepAt > 3000) {      // after the warp's fade
        s_step = 3; s_stepAt = now; s_pressAt = now; if (!s_presses) s_presses = 1;
        if (PadPressForGame(0x8000, 400)) Log("Chaos Squad matchmaking: Y pressed at the first mission (%d)", s_presses);
        else { s_step = 0; OverlayNotify("The Chaos Squad match is on: stand on the mission's star and press the interact button to start it"); }
    } else if (s_step == 3 && now - s_stepAt > 2000) {
        // Started: the mission's cutscene played, the game started a mission, or put up a new marker (the mission's own)
        // after the press. Not yet: the vote's countdown (15 seconds), then the cutscene; up to 40 seconds.
        bool started = CutsceneStartedAt() > s_pressAt || ChaosMissionStartedAt() > s_pressAt || MissionMarkerPutUpElsewhere(s_markAt) > s_pressAt;
        if (started) { s_step = 0; Log("Chaos Squad matchmaking: the first mission has started"); return; }
        if (now - s_pressAt < 40000) return;
        float at[3]; bool up = MissionMarkerPutUp(at, s_markSince, 4) || (host && ObjectiveMarker(at, 2000));
        if (up && s_presses < 3) {         // still up (the hero landed beside it, or was knocked down): onto it again
            s_presses++; memcpy(s_markAt, at, sizeof at); CoopWarpMe(at); s_step = 2; s_stepAt = now;
            Log("Chaos Squad matchmaking: the first mission's marker is still up (%.0f %.0f %.0f): %s goes onto it again (%d)", at[0], at[1], at[2], who, s_presses); }
        else { s_step = 0; Log("Chaos Squad matchmaking: the first mission did not start (%s): %s is asked to start it", up ? "3 tries" : "its marker is gone", who);
            if (up) OverlayNotify("The Chaos Squad match is on: stand on the mission's star and press Y (the interact button) to start it"); }
    }
}
// Each game tick (online.cpp).
void MmTick() {
    LONG st = s_st;
#ifdef SOR_DEV
    if (st == kOff && s_devFirst) { FirstMission(GetTickCount64()); if (!s_step) s_devFirst = false; return; }
#endif
    if (st == kOff) return;
    ULONGLONG now = GetTickCount64();
    if (st == kSearch) {
        if (now - s_at < 2500 || now - s_lastLook < 2500) return;
        s_lastLook = now; WorldListItem g;
        if (s_joins < 4 && Best(g, false)) { Join(g); return; }
        if (now - s_at > 8000) Host();
        return;
    }
    if (st == kJoin) {
        if (LinkRole() >= 2 && GuestPhase() == 3) { Set(kGuest); s_step = 0; s_guestLobby = false; Log("Chaos Squad matchmaking: in the match"); return; }
        if ((LinkRole() == 0 && now - s_at > 15000) || now - s_at > 150000) { Log("Chaos Squad matchmaking: the join did not go through"); Set(kSearch); s_at -= 8000; }
        return;
    }
    if (st == kGuest) {
        if (LinkRole() >= 2 && InWorld()) {     // in the lobby when the match starts: this player votes for the first mission too
            int ls = LinkLobby(nullptr, nullptr);
            if (ls == 1 || ls == 2) s_guestLobby = true;
            else if (ls == 3 && s_guestLobby) { s_guestLobby = false; s_step = 1; s_startAt = now; Log("Chaos Squad matchmaking: the match starts"); }
            if (s_step) FirstMission(now);
        }
        if (LinkRole() == 0) {        // the host left or their game was lost: the group finds each other again
            s_step = 0; s_guestLobby = false;
            // Only this player's connection was lost (the host did not end their game or send the player back): the
            // host's match most likely goes on, so it is the first place to look (a host whose game crashed is not
            // there: that join fails, then the usual search finds the group's new lobby). Before, the host's match
            // was passed over for 2 minutes as if the host had left, and the player hosted a lobby alone.
            extern bool LinkHostLeft(); extern bool LinkKickedRecently(); bool lost = !LinkHostLeft() && !LinkKickedRecently();
            if (lost) { Log("Chaos Squad matchmaking: the connection to the host was lost: back to their match, or the group's (group %s)", s_group);
                OverlayNotify("Connection lost: getting you back into the match..."); *s_leftHost = 0; }
            else { Log("Chaos Squad matchmaking: the host's game is gone: the group looks for each other (group %s)", s_group);
                OverlayNotify("The host left: finding your group a new host...");
                snprintf(s_leftHost, sizeof s_leftHost, "%s", s_hostNow); s_leftAt = now; }
            s_regroup = true; s_triedN = 0; s_joins = 0; Set(kRegroup);
        }
        return;
    }
    if (st == kRegroup) {             // back at the title screen (link.cpp takes the game there), then the group's lobby or ours
        extern bool TitleScreenShown(); extern bool SavesSessionOn();
        if (InWorld() || !TitleScreenShown() || SavesSessionOn()) { if (now - s_at > 60000) MmCancel("the game did not get back to the title screen"); return; }
        static ULONGLONG searched = 0;      // (online, a group member's new lobby is only seen in a search made after it was put up)
        if (!s_groupUntil) { s_groupUntil = now + 6000 + IdDelay(); OnlineRefreshList(); searched = s_lastLook = now; }
        if (now - searched > 4000) { searched = now; OnlineRefreshList(); }
        if (now - s_lastLook > 2000) { s_lastLook = now; WorldListItem g; if (Best(g, false, true)) { s_groupUntil = 0; Join(g); return; } }
        if (now >= s_groupUntil) { s_groupUntil = 0; Log("Chaos Squad matchmaking: no game of the group yet: this player hosts it"); Host(); }
        return;
    }
    if (st != kHost) return;
    int role = LinkRole();
    if (role != 1) { if (now - s_at > 60000) MmCancel("hosting did not start"); return; }    // (hosting starts from the title screen)
    int n = LinkPlayers(); if (n < 1) n = 1;
    WorldListSetMm(1, s_started);
    if (!InWorld()) return;
    if (!s_worldAt) s_worldAt = now;
    if (!s_started) {
        int left;
        if (n >= 8) left = 0;
        else if (n >= 2) { s_alone = 0; if (!s_count) s_count = now; left = (s_regroup ? 15 : kCountdown) - (int)((now - s_count) / 1000); }
        else {
            s_count = 0; if (!s_alone) s_alone = now; left = kAloneWait - (int)((now - s_alone) / 1000);
            if (!s_lookDue && now - s_lastLook > (s_regroup ? 4000ull : kMergeLook * 1000ull)) { s_lastLook = now; OnlineRefreshList(); s_lookDue = now + 3000; }
            if (s_lookDue && now >= s_lookDue) {         // another lone player's lobby (heard of in the search just made): one lobby for both
                s_lookDue = 0; WorldListItem g;
                if (now - s_alone > 3000 && Best(g, true)) {
                    Log("Chaos Squad matchmaking: %s is waiting alone too: joining their lobby", g.name);
                    s_target = g; Set(kLeaving); MpLeaveForMm(); return;
                }
            }
        }
        if (left <= 0) {
            s_started = 1; s_startAt = now; s_step = 1; WorldListSetMm(1, 1);
            Log("Chaos Squad matchmaking: the match starts (%d player(s))", n);
            OverlayNotify(n > 1 ? "The Chaos Squad match is starting" : "The Chaos Squad match is starting (others can still join)");
        }
        LinkSetLobby(s_started ? 3 : n >= 2 ? 2 : 1, left > 0 ? left : 0, n);
        return;
    }
    LinkSetLobby(3, 0, n);
    FirstMission(now);
}
#ifdef SOR_DEV
// "mm start": the first-mission steps again (a matchmade host), or for any Chaos Squad host: onto the newest mission
// star of the last minute and Y (once in 2 minutes)
void MmDevStart() {
    ULONGLONG now = GetTickCount64();
    if (s_st == kHost) { s_step = 1; s_startAt = now - 2000; Log("dev: the first-mission steps again"); return; }
    if (LinkRole() != 1 || !InWorld()) { Log("dev: not hosting"); return; }
    if (s_devFirst || now - s_devFirstAt < 120000) { Log("dev: mission steps already done a moment ago"); return; }
    s_devFirst = true; s_devFirstAt = now; s_step = 1; s_startAt = now - 2000; s_markSince = now - 60000; s_worldAt = now - 60000; Log("dev: onto the newest mission star and Y");
}
#endif
// The lobby at the bottom of the screen (overlay.cpp); null when there is none.
const char* MmStatus() {
    static char t[160]; LONG st = s_st; int secs = 0, players = 0, state = 0;
    if (st == kSearch) return "Chaos Squad: finding a match...";
    if (st == kRegroup) return "Chaos Squad: the host left - finding your group a new host...";
    if (st == kJoin) { snprintf(t, sizeof t, "Chaos Squad: joining %s's match...", s_target.name); return t; }
    if (st == kLeaving) return "Chaos Squad: going to the match...";
    if (st == kHost || st == kGuest) state = LinkLobby(&secs, &players);
    if (state == 1) { snprintf(t, sizeof t, "Chaos Squad lobby: waiting for players (%d/8)  -  starts in %d:%02d", players, secs / 60, secs % 60); return t; }
    if (state == 2) { snprintf(t, sizeof t, "Chaos Squad lobby: %d/8 players  -  starts in %d:%02d", players, secs / 60, secs % 60); return t; }
    return nullptr;
}
