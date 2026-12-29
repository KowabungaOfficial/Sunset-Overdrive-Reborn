// The Multiplayer screen: a full screen in the game's colours, made for the controller first (mouse and keyboard work
// too). MULTIPLAYER on the title screen opens it instead of the F10 menu's page, and MULTIPLAYER in the pause menu's
// Options opens its in-game version.
//
//   Title screen   Your name first, only if it was never chosen (the on-screen keyboard only for a controller; with
//                  the keyboard and mouse you just type). Then: HOST A GAME (the kind of game, how players connect,
//                  the world list; then Continue, Load Game or New Game: the mod hosts and the title screen goes on by
//                  itself), JOIN A GAME (the world list, refreshed by itself; A joins), JOIN WITH AN INVITE CODE,
//                  YOUR NAME, BACK.
//   In a game      TELEPORT TO A FRIEND (the list of the other players), START CHAOS SQUAD and PLAY ONLINE (from single
//                  player: the mod goes back to the title screen, hosts and continues your game), BACK TO SINGLE PLAYER
//                  (leaves the online game and continues your own), the invite code while hosting, CLOSE.
//
// The title screen does what the mod asks through its SorPoll (menupatch.py): "C" Continue Game, "L" Load Game,
// "N" New Game, each only when it applies (no saves: no Continue). A request stays until the title screen says it
// was done (SOR_TITLE_CHOSE), for at most 20 seconds.
#include "common.h"
#include <stdarg.h>

enum Scr { kClosed, kName, kMain, kHost, kJoin, kCode, kBusy, kGame, kTeleport, kMessage, kFind, kFF, kPlayer, kCharAsk };
static volatile LONG s_scr = kClosed;
static SRWLOCK s_lock = SRWLOCK_INIT;
static int s_sel = 0, s_top = 0;                 // the row under the cursor; the first row shown (long lists)
static bool s_pad = true;                        // the last input came from a controller (the on-screen keyboard shows)
static char s_text[40]; static int s_kr = 0, s_kc = 0, s_caps = 1;     // a name or an invite code being typed
static int s_afterName = kMain;
static char s_msg[420];                          // kBusy / kMessage
static bool s_msgFail = false;                   // kMessage: a join that did not work out (its title says so)
static char s_later[420]; static volatile LONG s_laterOn = 0; static ULONGLONG s_laterAt = 0;   // ... and there was no place for it yet
static int s_busyFor = 0; static ULONGLONG s_busySince = 0;    // 1 joining
static ULONGLONG s_joinOpenAt = 0; static WorldListItem s_list[40]; static int s_listN = 0; static ULONGLONG s_listAt = 0;
static char s_others[8][40]; static int s_otherN = 0; static uint32_t s_otherV[8];
static uint32_t s_player = 0; static char s_playerName[40];   // kPlayer: the player picked in the list
int LinkPlayersV(uint32_t*, char (*)[40], int, bool); bool TpRequest(uint32_t); void TpCancel(); void TpAnswer(bool); bool TpOutgoing(uint32_t*);
bool RadarTracking(uint32_t*); void RadarTrack(uint32_t);
static float s_rect[16][4]; static int s_rectN = 0;            // the rows on screen, for the mouse
static int s_saves = -1;                         // saves the title screen has (HOST A GAME)
bool InWorld(); bool SplitGuest(); bool OnlineJoinBusy(); const char* GuestStatus(); bool GuestJoining(); int LinkRole(); int LinkPlayers(); int LinkNames(char (*out)[40], int max);
static void Change(int d);
// Online Character is asked about before it changes, so a press by mistake does not swap the character a player brings
// online: the pause menu's MULTIPLAYER tab and the Host a Game / Find a Chaos Squad Match rows ask at once; Options and
// F10 keep the new choice until they close, then ask (g_mpCharPending: the choice waiting, or -1).
volatile LONG g_mpCharPending = -1;
static int s_askTo = 0, s_askBack = 0;           // the choice asked about; the screen after the answer (kClosed: none)
static bool s_pgForce = true;                    // the pause menu's MULTIPLAYER tab: its list to send again
static void AskCharacter(int to, int back);
extern const char* const kOskRows[4];
void NameChanged(); const char* PlayerDisplayNameDefault();

// ---- what the title screen should do next (SOR_TITLE_POLL), and what to do once back at the title screen
static volatile LONG s_titleCmd = 0; static ULONGLONG s_titleCmdAt = 0;
static volatile LONG s_pending = 0;     // at the title screen: 'h' host, then the command; 'w' wait until hosting, then the command; 'c' the command
static volatile LONG s_pendingCmd = 0; static int s_pendingType = 0; static ULONGLONG s_hostedAt = 0;
static ULONGLONG s_lastPoll = 0, s_titleSince = 0;
static int s_restoreType = -1;          // the "kind of game" setting before START CHAOS SQUAD changed it
static int s_tempType = -1;             // the kind of game that match hosts (the setting changed for it alone)
// The kind of game the player chose, for the settings file: while that match is on, the one from before it (unless the
// player has changed the setting since).
int MpChosenGameType() { return s_restoreType >= 0 && cfg.gameType == s_tempType ? s_restoreType : cfg.gameType; }
// The player chose the kind of game (Options, the F10 menu or the title screen's host screen), also Chaos Squad during
// that match: their choice is kept, nothing goes back after the match.
void MpGameTypeChosen() { s_restoreType = -1; s_tempType = -1; }
int SavesCount();
static void Close();
static ULONGLONG s_titleNotBefore = 0;
void TitleCommand(char c) {
    Close();
    // back from a friend's game: the player's own saves come back first (the game reads its save list again)
    { extern bool SavesProfileOn(); extern bool GuestKeepsCharacter(); extern void GuestPutAway();
      if (SavesProfileOn() && !GuestKeepsCharacter()) { GuestPutAway(); s_titleNotBefore = GetTickCount64() + 500; } }
    if (c == 'C' || c == 'L' || c == 'N') { int n = SavesCount(); if (n == 0) { if (c == 'N') c = 'F'; else { Log("Title screen: no saves to continue"); return; } } }
    s_titleCmdAt = GetTickCount64(); InterlockedExchange(&s_titleCmd, c);
    Log("Title screen: asked to %s", c == 'C' ? "continue the game" : c == 'L' ? "open Load Game" : c == 'N' ? "start a new game (its save slots)" : "start the first new game");
}
void TitleCommandDone() { if (s_titleCmd) Log("Title screen: done"); InterlockedExchange(&s_titleCmd, 0); }
// Hosting is about to start from the title screen (or has started and the title screen's choice comes next).
bool MpHostPending() { LONG p = s_pending; return p == 'h' || p == 'w'; }
static void Pending(char what, char cmd, int type) { s_pendingType = type; s_hostedAt = 0; InterlockedExchange(&s_pendingCmd, cmd); InterlockedExchange(&s_pending, what); }
// Split screen started from the lobby: once every player's copy is connected (or after 90 seconds), player 1's
// title screen continues or starts the new game chosen there.
static volatile LONG s_splitCmd = 0; static int s_splitN = 0; static ULONGLONG s_splitAt = 0;
void MpAfterSplit(char cmd, int players) { s_splitN = players; s_splitAt = GetTickCount64(); InterlockedExchange(&s_splitCmd, cmd); Log("Split screen: %s once every player is in", cmd == 'N' ? "a new game" : "continuing"); }
// The main menu itself is on screen: the title screen said so in the last half second (not while its legal and
// autosave notice is up, nor on its save slot lists).
static volatile ULONGLONG s_menuAt = 0;
void MpTitleMenuShown() { if (!InWorld()) s_menuAt = GetTickCount64(); }   // (the title screen's movie can keep running behind a world)
bool TitleScreenShown() { ULONGLONG t = s_menuAt; return t && GetTickCount64() - t < 500; }
// Each frame the title screen is shown (from menu.cpp: player 1's copy and any single game).
const char* MpTitlePoll() {
    ULONGLONG now = GetTickCount64();
    // the title screen's movie can keep running behind a world (after a leave, the game's own exit): what waits for
    // the title screen waits until it is really there (2.13: a CONTINUE made in the world started a new story)
    if (InWorld()) { s_lastPoll = 0; return ""; }
    if (LONG sc = s_splitCmd) {
        int in = LinkPlayers();
        if (in >= s_splitN || now - s_splitAt > 90000) { InterlockedExchange(&s_splitCmd, 0); Log("Split screen: %d of %d players connected: going on", in, s_splitN); TitleCommand((char)sc); }
    }
    if (now - s_lastPoll > 1000) s_titleSince = now;          // the title screen is (back) up: let it settle first
    s_lastPoll = now;
    if (s_scr == kGame || s_scr == kTeleport || s_scr == kPlayer) { Log("Multiplayer screen: closed (back at the title screen)"); Close(); }
    LONG p = s_pending;
    if (!p && s_restoreType >= 0 && OnlineGetInfo().phase == 0) { cfg.gameType = MpChosenGameType(); s_restoreType = -1; SaveSettings(); Log("Multiplayer: the kind of game to host is back to %s", cfg.gameType == 1 ? "free roam" : cfg.gameType == 2 ? "Chaos Squad" : "story co-op"); }
    static ULONGLONG offlineAsked = 0;
    if (p && p != 'w' && now - s_titleSince > 1500) {
        // the game's own exit can leave its online session up at the title screen (still "hosting"): it is closed
        // first (the title screen comes back with the offline session), then the game goes on
        int ph = OnlineGetInfo().phase;
        if ((ph == 1 || ph == 4) && (!offlineAsked || now - offlineAsked < 10000)) {
            if (!offlineAsked) { offlineAsked = now; Log("Multiplayer: the game's session is still online at the title screen: closing it"); OnlineLeave(); }
            return "";
        }
        offlineAsked = 0;
        extern void OnlineDisconnect(); OnlineDisconnect();          // the mod's side of the game that was left
    }
    if (p && now - s_titleSince > 1500) {
        if (p == 'h') {
            if (s_pendingType != cfg.gameType && s_restoreType < 0) { s_restoreType = cfg.gameType; s_tempType = s_pendingType; }   // a Chaos Squad match from the pause menu: the host setting comes back afterwards
            cfg.gameType = s_pendingType; OnlineHost(); s_hostedAt = now; InterlockedExchange(&s_pending, 'w');
            Log("Multiplayer: hosting (%s), then %s", s_pendingType == 2 ? "Chaos Squad" : s_pendingType == 1 ? "free roam" : "story co-op", s_pendingCmd == 'C' ? "continuing" : "the title screen's choice");
        } else if (p == 'w') {
            if (OnlineGetInfo().phase == 1) { InterlockedExchange(&s_pending, 0); TitleCommand((char)s_pendingCmd); }
            else if (!strncmp(OnlineStatus(), "Could not host", 14) || (s_hostedAt && now - s_hostedAt > 30000)) {
                InterlockedExchange(&s_pending, 0); Log("Multiplayer: hosting did not start (%s)", OnlineStatus()); OverlayNotify(OnlineStatus());
            } else if (!s_hostedAt) s_hostedAt = now;
        } else if (p == 'm') { InterlockedExchange(&s_pending, 0); extern void MmAtTitle(); MmAtTitle(); }
        else { InterlockedExchange(&s_pending, 0); TitleCommand((char)s_pendingCmd); }
    }
    LONG c = s_titleCmd; now = GetTickCount64();     // (a request made just above is newer than the "now" this began with)
    if (c && now - s_titleCmdAt > 20000) { Log("Title screen: the request was not taken"); InterlockedExchange(&s_titleCmd, 0); return ""; }
    if (c && (now - s_titleSince < 1500 || now < s_titleNotBefore)) return "";
    { extern bool SavesSessionOn(); extern bool OnlineInFriendsGame();      // a session still ending: its character's save comes first
      if (c && SavesSessionOn() && !OnlineInFriendsGame() && now - s_titleCmdAt < 8000) return ""; }
    static char b[2]; b[0] = (char)c; b[1] = 0; return c ? b : "";
}

// ---- opening and closing
bool MpOpen() { return s_scr != kClosed; }
bool MpUsingPad() { return s_pad; }
static volatile bool s_mouseArmed = false;       // false: a new screen; the pointer's place is noted before it may pick a row
static void Go(int scr) { if (scr != kMessage) s_msgFail = false; s_scr = scr; s_sel = 0; s_top = 0; s_mouseArmed = false; }
static void StartEntry(const char* initial, int after) { snprintf(s_text, sizeof s_text, "%s", initial); s_kr = s_kc = 0; s_caps = 1; s_afterName = after; }
void MpShow(bool fromPad) {
    if (SplitGuest()) { OverlayNotify("Split screen: player 1's game runs multiplayer"); return; }
    AcquireSRWLockExclusive(&s_lock);
    s_pad = fromPad;
    OnlineInfo o = OnlineGetInfo();
    if (!o.ready) { snprintf(s_msg, sizeof s_msg, "Multiplayer is not available: this copy of the game is not the 2018 Steam release the mod knows."); Go(kMessage); }
    else if (InWorld()) Go(kGame);
    else if (o.phase == 1 || o.phase >= 3) Go(kGame);
    else if (!cfg.nameChosen) { StartEntry(PlayerDisplayName(), kMain); Go(kName); }
    else Go(kMain);
    WorldListStart();
    ReleaseSRWLockExclusive(&s_lock);
    Log("Multiplayer screen: open (%s)", s_scr == kGame ? "in a game" : "title screen");
}
static void Close() { Go(kClosed); }
// A join did not work out (online.cpp, guest.cpp): why, and what to do about it. On the join screen at once; else on a
// screen of its own as soon as the title screen or the player's own city is up (MpTick), not over a loading screen.
void MpJoinFailed(const char* text) {
    AcquireSRWLockExclusive(&s_lock);
    if (s_scr == kBusy) { snprintf(s_msg, sizeof s_msg, "%s", text); Go(kMessage); s_msgFail = true; Log("Multiplayer screen: could not join (shown)"); }
    else { snprintf(s_later, sizeof s_later, "%s", text); s_laterAt = GetTickCount64(); InterlockedExchange(&s_laterOn, 1); }
    ReleaseSRWLockExclusive(&s_lock);
}
void MpTick() {       // every game tick
    if (!s_laterOn) return; extern int LoadStep(); extern bool InCutscene(); extern bool OverlayOpen(); extern bool InputLastWasPad(); static ULONGLONG since = 0; ULONGLONG now = GetTickCount64();
    if (now - s_laterAt < 3000 && LinkRole() == 3) return;      // (the link of the join that failed is still closing)
    if (now - s_laterAt > 300000 || LinkRole() == 3 || OnlineJoinBusy()) { InterlockedExchange(&s_laterOn, 0); since = 0; return; }        // old news, or a join is on its way again
    if (!((InWorld() && LoadStep() == 19 && !InCutscene()) || (!InWorld() && TitleScreenShown() && !s_titleCmd && !s_pending)) || MpOpen() || OverlayOpen()) { since = 0; return; }
    if (!since) since = now; if (now - since < 1500) return; since = 0;
    AcquireSRWLockExclusive(&s_lock);
    if (InterlockedExchange(&s_laterOn, 0) && s_scr == kClosed) { s_pad = InputLastWasPad(); memcpy(s_msg, s_later, sizeof s_msg); Go(kMessage); s_msgFail = true; Log("Multiplayer screen: could not join (shown)"); }
    ReleaseSRWLockExclusive(&s_lock);
}
void MpClose() { if (MpOpen()) Close(); }

// ---- the rows of each screen
struct Row { char label[64]; char value[72]; bool arrows, on; };
static int Rows(Row* r, int max) {
    int n = 0; auto add = [&](const char* l, const char* v, bool arrows, bool on) { if (n < max) { snprintf(r[n].label, 64, "%s", l); snprintf(r[n].value, 72, "%s", v ? v : ""); r[n].arrows = arrows; r[n].on = on; n++; } };
    OnlineInfo o = OnlineGetInfo();
    switch (s_scr) {
    case kMain: {
        char nm[64]; snprintf(nm, sizeof nm, "%s", PlayerDisplayName());
        add("FIND A CHAOS SQUAD MATCH", "", false, true);
        add("HOST A GAME", "", false, true); add("JOIN A GAME", "", false, true); add("JOIN WITH AN INVITE CODE", "", false, true);
        add("YOUR NAME", nm, false, true); add("BACK", "", false, true); break; }
    case kHost: {
        static const char* types[] = { "STORY CO-OP (UP TO 4)", "FREE ROAM (UP TO 8)", "CHAOS SQUAD (UP TO 8)" };
        static const char* nets[] = { "INTERNET", "P2P", "YOUR OWN NETWORK" };
        add("GAME", types[cfg.gameType % 3], true, true);
        add("PLAYERS CONNECT", nets[cfg.netMode % 3], true, true);
        add("WORLD LIST", cfg.netMode == 2 ? "YOUR NETWORK SEES IT" : cfg.mpPublic ? "SHOWN TO EVERYONE" : "INVITE CODE ONLY", cfg.netMode != 2, cfg.netMode != 2);
        add("ONLINE CHARACTER", cfg.mpCharacter ? "SEPARATE" : "STORY", true, true);
        if (s_saves > 0) { add("HOST AND CONTINUE GAME", "", false, true); add("HOST AND LOAD GAME", "", false, true); }
        add("HOST AND START A NEW GAME", "", false, true);
        add("BACK", "", false, true); break; }
    case kFF: add("SKIP IT", "", false, true); add("PLAY IT", "", false, true); break;
    case kCharAsk: add(s_askTo ? "SWITCH TO SEPARATE" : "SWITCH TO STORY", "", false, true); add(s_askTo ? "KEEP STORY" : "KEEP SEPARATE", "", false, true); break;
    case kFind:
        add("ONLINE CHARACTER", cfg.mpCharacter ? "SEPARATE" : "STORY", true, true);
        add("FIND A MATCH", "", false, true);
        add("BACK", "", false, true); break;
    case kJoin: {
        for (int i = 0; i < s_listN && n < max - 1; i++) {
            const WorldListItem& g = s_list[i]; char v[72];
            snprintf(v, sizeof v, "%d/%d  %s%s", g.players, g.maxPlayers == 8 ? 8 : 4, g.inWorld ? (g.maxPlayers == 8 ? "FREE ROAM" : "STORY") : "TITLE SCREEN", "");
            if (*g.version && strcmp(g.version, SOR_VERSION)) snprintf(v, sizeof v, "HAS VERSION %.8s, YOU HAVE %s", g.version, SOR_VERSION);
            add(g.name, v, false, true);
        }
        add("BACK", "", false, true); break; }
    case kGame: {
        bool guest = o.phase >= 3, host = o.phase == 1;
        if (GuestJoining()) { add("STOP JOINING", "", false, true); add("CLOSE", "", false, true); break; }
        { TpView t; TpGetView(&t);
          if (t.ask) { char l[64]; snprintf(l, 64, "ACCEPT %.30s'S TELEPORT", t.name); for (char* c = l; *c; c++) *c = (char)toupper((unsigned char)*c); add(l, "", false, true);
                       snprintf(l, 64, "DECLINE %.30s'S TELEPORT", t.name); for (char* c = l; *c; c++) *c = (char)toupper((unsigned char)*c); add(l, "", false, true); }
          if (t.out && t.outState == 1) add("CANCEL YOUR TELEPORT REQUEST", t.outName, false, true); }
        add("PLAYERS", s_otherN ? "" : "NOBODY ELSE HERE", false, s_otherN > 0);
        extern int LinkHostGameType(); bool chaosOn = host && LinkHostGameType() == 2;
        extern bool MmOn(); if (!guest && !MmOn()) add("FIND A CHAOS SQUAD MATCH", "", false, true);
        if (!guest && !chaosOn) add(host ? "SWITCH TO CHAOS SQUAD" : "START CHAOS SQUAD", "", false, InWorld() || host);
        if (!host && !guest) add("PLAY ONLINE: HOST THIS WORLD", "", false, InWorld());
        if (host || guest) add("BACK TO SINGLE PLAYER", "", false, true);
        if (host && *OnlineCode()) add("INVITE CODE", OnlineCode(), false, true);
        add("CLOSE", "", false, true); break; }
    case kTeleport: {
        uint32_t tr = 0; bool tracking = RadarTracking(&tr);
        for (int i = 0; i < s_otherN && n < max - 1; i++) { char num[24]; extern int RadarPlayerNumber(uint32_t); int k = RadarPlayerNumber(s_otherV[i]);
            snprintf(num, sizeof num, "%s%s%d", tracking && tr == s_otherV[i] ? "TRACKED  " : "", k ? "PLAYER " : "", k); if (!k) *num = 0; add(s_others[i], num, false, true); }
        add("BACK", "", false, true); break; }
    case kPlayer: {
        uint32_t out = 0; bool has = TpOutgoing(&out); uint32_t tr = 0; bool tracking = RadarTracking(&tr) && tr == s_player;
        if (has && out == s_player) add("CANCEL TELEPORT REQUEST", "", false, true);
        else add("REQUEST TO TELEPORT", has ? "YOU ASKED SOMEONE ELSE" : "", false, !has);
        add(tracking ? "STOP TRACKING" : "TRACK PLAYER", "", false, true);
        add("BACK", "", false, true); break; }
    case kMessage: add("OK", "", false, true); break;
    default: break;
    }
    return n;
}
static void Refresh() {
    ULONGLONG now = GetTickCount64();
    if (s_scr == kJoin && now - s_listAt > 1500) { s_listN = OnlineList(s_list, 40); s_listAt = now; }
    if (s_scr == kGame || s_scr == kTeleport || s_scr == kPlayer) {
        char names[8][40]; uint32_t v[8]; int n = LinkPlayersV(v, names, 8, false); s_otherN = 0;
        for (int i = 0; i < n; i++) { snprintf(s_others[s_otherN], 40, "%s", names[i]); s_otherV[s_otherN++] = v[i]; }
        if (s_scr == kPlayer) { bool still = false; for (int i = 0; i < s_otherN; i++) if (s_otherV[i] == s_player) still = true; if (!still) Go(kTeleport); }
    }
    if (s_scr == kBusy && s_busyFor == 1) {            // joining: the game's own loading screen takes over once the join is under way
        OnlineInfo o = OnlineGetInfo();
        if (o.phase == 4 || InWorld()) Close();
        // (a join that fails says so itself: MpJoinFailed. 2.24: up to then every join that took longer than 2.5 seconds
        // showed "Could not join" for a moment, just when the host had let the player in)
#ifdef SOR_DEV
        else if (GuestJoining() && !OnlineJoinBusy() && now - s_busySince > 2500 && !InWorld()) { static ULONGLONG t = 0; if (now - t > 3000) { t = now; Log("dev: 2.23 showed \"Could not join. %s\" here (%llu ms into the join)", OnlineStatus(), now - s_busySince); } }
#endif
        else if (o.phase == 0 && now - s_busySince > 4000) { static ULONGLONG quiet = 0, last = 0; if (now - last > 1000) quiet = now; last = now;
            if (now - quiet > 3000) { snprintf(s_msg, sizeof s_msg, "Joining stopped. %s", OnlineStatus()); Go(kMessage); s_msgFail = true; } }
        else if (now - s_busySince > 150000) { snprintf(s_msg, sizeof s_msg, "Joining is taking very long. %s", OnlineStatus()); Go(kMessage); s_msgFail = true; }
    }
}
static int CountRows() { Row r[44]; return Rows(r, 44); }
static void Move(int d) {       // (no wrap-around: up on the first row does not land on the last one, BACK TO SINGLE PLAYER)
    Row r[44]; int n = Rows(r, 44); if (!n) return;
    for (int i = s_sel + d; i >= 0 && i < n; i += d) if (r[i].on) { s_sel = i; break; }
}

// ---- actions
static void NameDone() {
    char* a = s_text; while (*a == ' ') a++; size_t l = strlen(a); while (l && a[l - 1] == ' ') a[--l] = 0;
    if (!*a || !strcmp(a, PlayerDisplayNameDefault())) *cfg.playerName = 0; else snprintf(cfg.playerName, sizeof cfg.playerName, "%s", a);
    cfg.nameChosen = 1; SaveSettings(); NameChanged();
    Log("Names: chosen \"%s\"%s", PlayerDisplayName(), *cfg.playerName ? "" : " (the default)");
    Go(s_afterName);
}
static void CodeDone() {
    if (!*s_text) { Go(kMain); return; }
    if (OnlineJoin(s_text)) { s_busyFor = 1; s_busySince = GetTickCount64(); snprintf(s_msg, sizeof s_msg, "Joining %s...", s_text); Go(kBusy); }
    else { snprintf(s_msg, sizeof s_msg, "%s", OnlineJoinBusy() ? "The game is still trying the last join. Wait a moment, then try again." : "That is not an invite code (8 letters and numbers) or an address."); Go(kMessage); s_msgFail = true; }
}
// Back to the title screen (leaving any online game), then host and/or continue there (MpTitlePoll).
// From the pause menu the game leaves its own way (EXIT TO MAIN MENU, through SorPausePoll in the pause menu's Options);
// if nothing takes the request within 1.5 seconds (the screen was opened another way), the mod leaves (OnlineLeave).
static volatile LONG s_pauseExit = 0;
const char* MpPausePoll() { return InterlockedExchange(&s_pauseExit, 0) == 1 ? "x" : ""; }
static void LeaveThen(char what, int type) {
    if (what != 'm') { extern void MmCancel(const char*); MmCancel("the player chose something else"); }
    Pending(what, 'C', type);
    Log("Multiplayer screen: back to the title screen, then %s", what == 'h' ? (type == 2 ? "host Chaos Squad and continue" : "host and continue") : what == 'm' ? "find a Chaos Squad match" : "continue the game");
    // Asked at the title screen (no world to leave), the host-and-continue starts at once (MpTitlePoll); leaving 1.5 s
    // later closed the game it had just started.
    Close();
    extern bool InWorld(); if (!InWorld()) { Log("Multiplayer screen: at the title screen already"); return; }
    InterlockedExchange(&s_pauseExit, 1);
    extern bool GuestCharacterInPlay(); extern void GuestSaveNow(const char*);
    if (GuestCharacterInPlay()) GuestSaveNow("leaving the game");     // the player's character keeps what was earned
    CloseHandle(CreateThread(nullptr, 0, [](void*) -> DWORD { extern bool GuestCharacterInPlay(); extern void GuestLeaving(); Sleep(GuestCharacterInPlay() ? 2000 : 1500);
        GuestLeaving();
        if (InterlockedExchange(&s_pauseExit, 0) == 1) { Log("Multiplayer screen: leaving the game"); OnlineLeave(); }
        else Log("Multiplayer screen: the game leaves its own way (exit to the title screen)");
        return 0; }, nullptr, 0, nullptr));
}
// Mission Fast-Forward (ff.cpp): a mission the player finished in a friend's game has just started in their own story.
static char s_ffTitle[96];
// A mission's name as the game shows it: its text key is TEXT_<area>_<id>_M_TITLE (missions) or _Q_TITLE (quests),
// without TEXT_ in the DLC areas; failing that, the mission's own name made readable.
bool MissionTitle(const char* mission, char* out, size_t size) {
    extern const char* GameText(const char*); char base[64], key[96]; const char* t = nullptr; snprintf(base, sizeof base, "%s", mission);
    char kind = 0; size_t l = strlen(base);
    if (l > 8 && !strcmp(base + l - 8, "_MISSION")) { base[l - 8] = 0; kind = 'M'; } else if (l > 6 && !strcmp(base + l - 6, "_QUEST")) { base[l - 6] = 0; kind = 'Q'; }
    if (kind) { snprintf(key, sizeof key, "TEXT_%s_%c_TITLE", base, kind); t = GameText(key); if (!t) { snprintf(key, sizeof key, "%s_%c_TITLE", base, kind); t = GameText(key); } }
    if (t) { snprintf(out, size, "%s", t); return true; }
    snprintf(out, size, "%s", base); for (char* c = out; *c; c++) if (*c == '_') *c = ' ';
    return false;
}
void MpCloseFastForward() { AcquireSRWLockExclusive(&s_lock); if (s_scr == kFF) Close(); ReleaseSRWLockExclusive(&s_lock); }   // ff.cpp: the player went online
void MpFastForward(const char* mission) {
    MissionTitle(mission, s_ffTitle, sizeof s_ffTitle);
    AcquireSRWLockExclusive(&s_lock); extern bool InputLastWasPad(); s_pad = InputLastWasPad(); Go(kFF); ReleaseSRWLockExclusive(&s_lock);
}
// Matchmade Chaos Squad (mm.cpp): back to the title screen first, then MmAtTitle; or host its lobby from there.
void MpLeaveForMm() { LeaveThen('m', 2); }
void MpHostForMm() { Pending('h', 'C', 2); }
void MpHostForMigration(int type) { Pending('h', 'C', type < 0 || type > 2 ? 0 : type); }   // guest.cpp: the game a host left
extern void CoopGotoPlayer(const char* name);
static void Activate(int i) {
    Row r[44]; int n = Rows(r, 44); if (i < 0 || i >= n || !r[i].on) return;
    const char* lab = r[i].label;
    switch (s_scr) {
    case kMain:
        if (!strcmp(lab, "FIND A CHAOS SQUAD MATCH")) Go(kFind);
        else if (!strcmp(lab, "HOST A GAME")) { s_saves = SavesCount(); Go(kHost); }
        else if (!strcmp(lab, "JOIN A GAME")) { s_listAt = 0; s_joinOpenAt = GetTickCount64(); OnlineRefreshList(); Go(kJoin); }
        else if (!strcmp(lab, "JOIN WITH AN INVITE CODE")) { StartEntry("", kMain); Go(kCode); }
        else if (!strcmp(lab, "YOUR NAME")) { StartEntry(PlayerDisplayName(), kMain); Go(kName); }
        else Close();
        break;
    case kFF: { extern void FastForwardChoose(bool); Close(); FastForwardChoose(i == 0); break; }
    case kFind:
        if (i == 0) { Change(1); break; }
        if (!strcmp(lab, "BACK")) { Go(InWorld() || LinkRole() ? kGame : kMain); break; }
        SaveSettings(); Close(); { extern void MmFind(); MmFind(); }
        break;
    case kHost:
        if (i <= 3) { Change(1); break; }        // the settings: A changes them too (and left / right)
        if (!strcmp(lab, "BACK")) { Go(kMain); break; }
        SaveSettings(); Close();
        Pending('h', !strcmp(lab, "HOST AND CONTINUE GAME") ? 'C' : !strcmp(lab, "HOST AND LOAD GAME") ? 'L' : 'N', cfg.gameType);
        break;
    case kJoin:
        if (i == n - 1) { Go(kMain); break; }
        if (i < s_listN) { snprintf(s_msg, sizeof s_msg, "Joining %s...", s_list[i].name); if (OnlineJoinListed(s_list[i])) { s_busyFor = 1; s_busySince = GetTickCount64(); Go(kBusy); } else { snprintf(s_msg, sizeof s_msg, "%s", OnlineJoinBusy() ? "The game is still trying the last join. Wait a moment, then try again." : OnlineStatus()); Go(kMessage); s_msgFail = true; } }
        break;
    case kGame:
        if (!strcmp(lab, "STOP JOINING")) { extern void GuestCancelJoin(); GuestCancelJoin(); Close(); }
        else if (!strcmp(lab, "PLAYERS")) Go(kTeleport);
        else if (!strncmp(lab, "ACCEPT ", 7)) { TpAnswer(true); Close(); }
        else if (!strncmp(lab, "DECLINE ", 8)) TpAnswer(false);
        else if (!strcmp(lab, "CANCEL YOUR TELEPORT REQUEST")) TpCancel();
        else if (!strcmp(lab, "FIND A CHAOS SQUAD MATCH")) Go(kFind);
        else if (!strcmp(lab, "SWITCH TO CHAOS SQUAD") || !strcmp(lab, "START CHAOS SQUAD")) LeaveThen('h', 2);
        else if (!strncmp(lab, "PLAY ONLINE", 11)) LeaveThen('h', cfg.gameType == 2 ? 0 : cfg.gameType);
        else if (!strcmp(lab, "BACK TO SINGLE PLAYER")) LeaveThen('c', 0);
        else if (!strcmp(lab, "INVITE CODE")) { extern void CopyTextToClipboard(const char*); CopyTextToClipboard(OnlineCode()); OverlayNotify("Invite code copied"); }
        else Close();
        break;
    case kTeleport:
        if (i == n - 1) { Go(kGame); break; }
        if (i < s_otherN) { s_player = s_otherV[i]; snprintf(s_playerName, 40, "%s", s_others[i]); Go(kPlayer); }
        break;
    case kPlayer:
        if (!strcmp(lab, "BACK")) { Go(kTeleport); break; }
        if (!strcmp(lab, "CANCEL TELEPORT REQUEST")) { TpCancel(); break; }
        if (!strcmp(lab, "REQUEST TO TELEPORT")) { if (TpRequest(s_player)) Close(); break; }
        if (!strcmp(lab, "TRACK PLAYER")) { RadarTrack(s_player); Close(); break; }
        if (!strcmp(lab, "STOP TRACKING")) { RadarTrack(0); break; }
        break;
    case kMessage: Go(InWorld() ? kGame : kMain); break;
    case kCharAsk: {
        if (i == 0) { cfg.mpCharacter = s_askTo; SaveSettings(); s_pgForce = true; Log("Online Character: %s (asked)", s_askTo ? "Separate" : "Story");
                      OverlayNotify(s_askTo ? "Online character: Separate" : "Online character: Story"); }
        else Log("Online Character: kept %s", cfg.mpCharacter ? "Separate" : "Story");
        InterlockedExchange(&g_mpCharPending, -1);
        int back = s_askBack; if (back == kClosed) Close(); else { Go(back); s_sel = back == kHost ? 3 : 0; }
        break; }
    default: break;
    }
}
// ---- the pause menu's MULTIPLAYER tab: the game's own multiplayer page (pause/Multiplayer.gfx) draws the list the mod
// keeps here, one row under the game's black brush stroke and A (the chosen one), the others above and below it. The page
// asks for the list every frame ("=" when nothing changed), moves the choice and presses A through the mod's text lookup.
enum PageAct { kPgTeleport, kPgChaos, kPgHost, kPgSingle, kPgCode, kPgFind, kPgChar, kPgPlayer, kPgTpReq, kPgTpCancel, kPgTpAccept, kPgTpDecline, kPgTrack, kPgBack };
struct PageRow { char label[72]; int act; char arg[40]; uint32_t v; };
static PageRow s_pg[20]; static int s_pgN, s_pgSel, s_pgTop; static char s_pgLast[2048]; static ULONGLONG s_pgAt;
// The page shows 8 rows (its list starts higher than the game's own line, menupatch.py PG_UP): with more (a host's own
// rows with 8 players), the rows shown move with the choice, one row ahead of it while there are more.
static const int kPgShown = 8; static bool s_pgMouse = false;     // (a row the mouse chose: the rows stay put under it)
static uint32_t s_pgPlayer = 0; static char s_pgPlayerName[40];     // a player picked in the list: their own rows
static void PageBuild() {
    PageRow r[20]; int n = 0; uint32_t rv = 0;
    auto add = [&](int act, const char* arg, const char* fmt, ...) {
        if (n >= 20) return; PageRow& x = r[n++]; x.act = act; x.v = rv; snprintf(x.arg, sizeof x.arg, "%s", arg ? arg : "");
        va_list v; va_start(v, fmt); vsnprintf(x.label, sizeof x.label, fmt, v); va_end(v); };
    OnlineInfo o = OnlineGetInfo(); bool guest = o.phase >= 3, host = o.phase == 1;
    char names[8][40]; uint32_t vs[8]; int k = LinkPlayersV(vs, names, 8, false);
    bool one = false;
    if (s_pgPlayer) {           // one player's rows
        bool still = false; for (int i = 0; i < k; i++) if (vs[i] == s_pgPlayer) still = true;
        if (still) {
            one = true; rv = s_pgPlayer; uint32_t out = 0; bool has = TpOutgoing(&out); uint32_t tr = 0; bool tracking = RadarTracking(&tr) && tr == s_pgPlayer;
            if (has && out == s_pgPlayer) add(kPgTpCancel, nullptr, "Cancel Teleport Request to %s", s_pgPlayerName);
            else if (!has) add(kPgTpReq, nullptr, "Request to Teleport to %s", s_pgPlayerName);
            add(kPgTrack, nullptr, tracking ? "Stop Tracking %s" : "Track %s", s_pgPlayerName);
            add(kPgBack, nullptr, "Back");
        } else s_pgPlayer = 0;
    }
    if (!one) {
        { TpView t; TpGetView(&t);
          if (t.ask) { add(kPgTpAccept, nullptr, "Accept %s's Teleport Request", t.name); add(kPgTpDecline, nullptr, "Decline %s's Teleport Request", t.name); }
          if (t.out && t.outState == 1) add(kPgTpCancel, nullptr, "Cancel Teleport Request to %s", t.outName); }
        for (int i = 0; i < k; i++) { rv = vs[i]; extern int RadarPlayerNumber(uint32_t); int num = RadarPlayerNumber(vs[i]);
            if (num) add(kPgPlayer, names[i], "Player %d: %s", num, names[i]); else add(kPgPlayer, names[i], "%s", names[i]); }
        rv = 0;
        extern int LinkHostGameType(); bool chaosOn = host && LinkHostGameType() == 2;
        extern bool MmOn(); if (!guest && !MmOn()) add(kPgFind, nullptr, "Find a Chaos Squad Match");
        if (!guest) add(kPgChar, nullptr, "Online Character: %s", cfg.mpCharacter ? "Separate" : "Story");
        if (!guest && !chaosOn) add(kPgChaos, nullptr, host ? "Switch to Chaos Squad" : "Play Chaos Squad");
        if (!host && !guest) add(kPgHost, nullptr, "Play Online: Host This World");
        if (host && *OnlineCode()) add(kPgCode, OnlineCode(), "Copy Invite Code (%s)", OnlineCode());
        if (host || guest) add(kPgSingle, nullptr, "Back to Single Player");
    }
    // keep the choice on the same row when the list changes (a friend joins or leaves)
    char was[72] = ""; if (s_pgSel >= 0 && s_pgSel < s_pgN) snprintf(was, sizeof was, "%s", s_pg[s_pgSel].label);
    memcpy(s_pg, r, sizeof r); s_pgN = n;
    int keep = -1; for (int i = 0; i < n && *was; i++) if (!strcmp(r[i].label, was)) keep = i;
    s_pgSel = keep >= 0 ? keep : (s_pgSel >= n ? n - 1 : s_pgSel < 0 ? 0 : s_pgSel);
}
void MpPageOpen() { s_pgSel = 0; s_pgTop = 0; s_pgMouse = false; s_pgN = 0; s_pgForce = true; s_pgAt = 0; s_pgPlayer = 0; Log("Multiplayer page: open (pause menu)"); }
// "sel\x1erow0\x1erow1...", or "=" when it is the same as last time (the list is looked at again 4 times a second)
const char* MpPageView() {
    ULONGLONG now = GetTickCount64();
    if (!s_pgForce && now - s_pgAt < 250) return "=";
    s_pgAt = now; PageBuild();
    if (s_pgN <= kPgShown) s_pgTop = 0;
    else {
        int ahead = s_pgMouse ? 0 : 1;
        int lo = s_pgSel - (s_pgSel + 1 < s_pgN ? kPgShown - 1 - ahead : kPgShown - 1), hi = s_pgSel > 0 ? s_pgSel - ahead : 0;
        if (s_pgTop < lo) s_pgTop = lo; if (s_pgTop > hi) s_pgTop = hi;
        if (s_pgTop > s_pgN - kPgShown) s_pgTop = s_pgN - kPgShown; if (s_pgTop < 0) s_pgTop = 0;
    }
    static char v[2048]; int o = snprintf(v, sizeof v, "%d", s_pgSel - s_pgTop);
    for (int i = s_pgTop; i < s_pgN && i < s_pgTop + kPgShown && o < (int)sizeof v - 80; i++) o += snprintf(v + o, sizeof v - o, "\x1e%s", s_pg[i].label);
    if (!s_pgForce && !strcmp(v, s_pgLast)) return "=";
    s_pgForce = false; snprintf(s_pgLast, sizeof s_pgLast, "%s", v); return v;
}
void MpPageMove(int d) { s_pgMouse = false; int t = s_pgSel + d; if (t >= 0 && t < s_pgN) { s_pgSel = t; s_pgForce = true; } }   // (no wrap-around, as MpScreen)
// A on the chosen row. "p": the pause menu closes; "": nothing more to do. (The page still knows "x": the game's own
// EXIT TO MAIN MENU, which does nothing from this page; see below.)
const char* MpPageDo() {
    if (s_pgSel < 0 || s_pgSel >= s_pgN) return "";
    PageRow r = s_pg[s_pgSel]; Log("Multiplayer page: %s", r.label);
    switch (r.act) {
    case kPgTeleport: CoopGotoPlayer(r.arg); return "p";
    case kPgPlayer: s_pgPlayer = r.v; snprintf(s_pgPlayerName, 40, "%s", r.arg); s_pgSel = 0; s_pgForce = true; return "";
    case kPgBack: s_pgPlayer = 0; s_pgSel = 0; s_pgForce = true; return "";
    case kPgTpReq: s_pgPlayer = 0; s_pgForce = true; return TpRequest(r.v) ? "p" : "";
    case kPgTpCancel: TpCancel(); s_pgSel = 0; s_pgForce = true; return "";       // (the row goes: the choice goes to the first row)
    case kPgTpAccept: TpAnswer(true); s_pgSel = 0; s_pgForce = true; return "p";
    case kPgTpDecline: TpAnswer(false); s_pgSel = 0; s_pgForce = true; return "";
    case kPgTrack: { uint32_t tr = 0; bool on = RadarTracking(&tr) && tr == r.v; RadarTrack(on ? 0 : r.v); s_pgForce = true; return on ? "" : "p"; }
    // Leaving: the pause menu closes and the mod leaves (LeaveThen, 1.5 seconds later). The tab is a page of its own, and
    // the game's EXIT TO MAIN MENU (options:option_pressed) only does something from the pause menu's Options: from this
    // page nothing came of it and the player stayed in the game.
    case kPgChaos: LeaveThen('h', 2); return "p";
    case kPgHost: LeaveThen('h', cfg.gameType == 2 ? 0 : cfg.gameType); return "p";
    case kPgSingle: LeaveThen('c', 0); return "p";
    case kPgFind: { extern void MmFind(); MmFind(); } return "p";
    case kPgChar: { extern bool InputLastWasPad(); extern void MpAskCharacter(int, bool); MpAskCharacter(!cfg.mpCharacter, InputLastWasPad()); s_pgForce = true; return ""; }
    case kPgCode: { extern void CopyTextToClipboard(const char*); CopyTextToClipboard(r.arg); OverlayNotify("Invite code copied"); return ""; }
    }
    return "";
}
// the mouse on a row: it becomes the chosen one ("s": the page plays the move sound)
const char* MpPageHover(int i) {
    i += s_pgTop; if (i < 0 || i >= s_pgN || i == s_pgSel) return "";
    s_pgSel = i; s_pgMouse = true; s_pgForce = true;
#ifdef SOR_DEV
    Log("dev: the mouse chose row %d", i);
#endif
    return "s";
}
// a click on a row: the first one chooses it, a click on the chosen one presses A
const char* MpPagePick(int i) {
    i += s_pgTop; if (i < 0 || i >= s_pgN) return "";
    if (i == s_pgSel) return MpPageDo();
    s_pgSel = i; s_pgMouse = true; s_pgForce = true; return "";
}

static void Change(int d) {
    if (s_scr == kFind) { if (s_sel == 0) AskCharacter(!cfg.mpCharacter, kFind); return; }
    if (s_scr != kHost) return;
    if (s_sel == 0) { cfg.gameType = (cfg.gameType + d + 3) % 3; MpGameTypeChosen(); }
    else if (s_sel == 1) cfg.netMode = (cfg.netMode + d + 3) % 3;
    else if (s_sel == 2 && cfg.netMode != 2) cfg.mpPublic = !cfg.mpPublic;
    else if (s_sel == 3) AskCharacter(!cfg.mpCharacter, kHost);
}
static void AskCharacter(int to, int back) { s_askTo = to ? 1 : 0; s_askBack = back; Go(kCharAsk); s_sel = 1; }   // (on KEEP: two presses to switch)
// Options or F10 closed with a new Online Character, or A on the MULTIPLAYER tab's row: the question, over whatever is open
void MpAskCharacter(int to, bool fromPad) {
    AcquireSRWLockExclusive(&s_lock);
    if (s_scr == kClosed) { s_pad = fromPad; AskCharacter(to, kClosed); Log("Online Character: asking about %s", to ? "Separate" : "Story"); }
    ReleaseSRWLockExclusive(&s_lock);
}
static void Back() {
    switch (s_scr) {
    case kName: if (cfg.nameChosen) Go(kMain); else Close(); break;
    case kCode: case kHost: case kJoin: Go(kMain); break;
    case kFind: Go(InWorld() || LinkRole() ? kGame : kMain); break;
    case kFF: { extern void FastForwardChoose(bool); Close(); FastForwardChoose(false); break; }
    case kCharAsk: Activate(1); break;           // B / ESC: keep it
    case kTeleport: Go(kGame); break;
    case kPlayer: Go(kTeleport); break;
    case kBusy: { extern void OnlineCancelJoin(); OnlineCancelJoin(); Go(InWorld() ? kGame : kMain); break; }
    default: Close(); break;
    }
}
static bool Entry() { return s_scr == kName || s_scr == kCode; }
static void EntryDone() { if (s_scr == kName) NameDone(); else CodeDone(); }
static void Type(char c) { size_t l = strlen(s_text); if (l < (s_scr == kCode ? 30u : 23u)) { s_text[l] = c; s_text[l + 1] = 0; } }
static void Del() { size_t l = strlen(s_text); if (l) s_text[l - 1] = 0; }

// ---- input: controllers (pad.cpp), keys and characters (overlay.cpp's window hook), the mouse
void MpPad(WORD b) {
    if (!b || !MpOpen()) return;
    AcquireSRWLockExclusive(&s_lock); s_pad = true;
    if (Entry()) {                                        // the on-screen keyboard: 4 rows of 10, then ABC / SPACE / DELETE / DONE
        if (b & 1) s_kr = (s_kr + 4) % 5; if (b & 2) s_kr = (s_kr + 1) % 5;
        if (b & 4) s_kc = (s_kc + 9) % 10; if (b & 8) s_kc = (s_kc + 1) % 10;
        if (b & 0x4000) Del();                                                    // X
        if (b & 0x2000) Back();                                                   // B
        else if (b & 0x8000 || b & 0x10) EntryDone();                             // Y or START
        else if (b & 0x1000) {
            if (s_kr < 4) { char c = kOskRows[s_kr][s_kc]; if (!s_caps && c >= 'A' && c <= 'Z') c += 32; Type(c); }
            else if (s_kc < 2) s_caps = !s_caps; else if (s_kc < 5) { if (*s_text) Type(' '); } else if (s_kc < 7) Del(); else EntryDone();
        }
    } else if (s_scr == kBusy) { if (b & 0x2000) Back(); }
    else {
        if (b & 1) Move(-1); if (b & 2) Move(1);
        if (b & 4) Change(-1); if (b & 8) Change(1);
        if (b & 0x1000) Activate(s_sel);
        else if (b & 0x2000) Back();
        else if (b & 0x4000 && s_scr == kJoin) { OnlineRefreshList(); s_listAt = 0; }
    }
    ReleaseSRWLockExclusive(&s_lock);
}
void MpKey(UINT vk) {
    if (!MpOpen()) return;
    AcquireSRWLockExclusive(&s_lock); s_pad = false;
    if (Entry()) { if (vk == VK_RETURN) EntryDone(); else if (vk == VK_BACK) Del(); else if (vk == VK_ESCAPE) Back(); }
    else if (s_scr == kBusy) { if (vk == VK_ESCAPE) Back(); }
    else {
        if (vk == VK_UP) Move(-1); else if (vk == VK_DOWN || vk == VK_TAB) Move(1);
        else if (vk == VK_LEFT) Change(-1); else if (vk == VK_RIGHT) Change(1);
        else if (vk == VK_RETURN || vk == VK_SPACE) Activate(s_sel);
        else if (vk == VK_ESCAPE || vk == VK_BACK) Back();
        else if (vk == VK_F5 && s_scr == kJoin) { OnlineRefreshList(); s_listAt = 0; }
    }
    ReleaseSRWLockExclusive(&s_lock);
}
void MpChar(wchar_t c) {
    if (!MpOpen() || !Entry() || c < 32 || c > 126) return;
    AcquireSRWLockExclusive(&s_lock); s_pad = false; Type((char)c); ReleaseSRWLockExclusive(&s_lock);
}
void MpMouse(float x, float y, bool click) {
    if (!MpOpen()) return;
    static float lx = -1, ly = -1;                  // a pointer that did not move (the game puts it back in the middle) does not pick
    if (!click && x == lx && y == ly) return; lx = x; ly = y;
    if (!click && !s_mouseArmed) { s_mouseArmed = true; return; }   // where the pointer rests when a screen opens (often the middle, over a row) picks nothing
    AcquireSRWLockExclusive(&s_lock);
    for (int i = 0; i < s_rectN; i++) if (x >= s_rect[i][0] && x <= s_rect[i][2] && y >= s_rect[i][1] && y <= s_rect[i][3]) {
        s_sel = i + s_top;
        if (click) { s_pad = false; Row r[44]; Rows(r, 44); if (r[s_sel].arrows) Change(x > (s_rect[i][0] + s_rect[i][2]) / 2 ? 1 : -1); else Activate(s_sel); }
        break;
    }
    ReleaseSRWLockExclusive(&s_lock);
}

// ---- what to draw (overlay.cpp draws it)
void MpView(MpViewData* v) {
    AcquireSRWLockExclusive(&s_lock);
    Refresh();
    memset(v, 0, sizeof *v); v->pad = s_pad; v->popup = s_scr == kCharAsk || s_scr == kMessage || s_scr == kBusy;
    OnlineInfo o = OnlineGetInfo();
    switch (s_scr) {
    case kName: v->title = cfg.nameChosen ? "YOUR NAME" : "MULTIPLAYER"; snprintf(v->sub, sizeof v->sub, cfg.nameChosen ? "Other players see it over your character and in the list of games." : "First, your name: other players see it over your character and in the list of games."); break;
    case kCode: v->title = "JOIN WITH AN INVITE CODE"; snprintf(v->sub, sizeof v->sub, "The host's invite code (like SO-4F8K-2QZ), or their address."); break;
    case kHost: v->title = "HOST A GAME"; snprintf(v->sub, sizeof v->sub, "%s", cfg.gameType == 0 ? "You play your story with every cutscene; up to 3 friends come along." : cfg.gameType == 1 ? "Up to 7 friends in your world. A story mission takes you and 3 of them." : "Your world becomes a Chaos Squad match for up to 8. What you earn stays with your character."); break;
    case kJoin: { v->title = "JOIN A GAME"; extern int P2pState(); extern bool P2pOnList(); extern const char* P2pError(); ULONGLONG open = GetTickCount64() - s_joinOpenAt;
        snprintf(v->sub, sizeof v->sub, "%s", s_listN ? "Games on your network and on the world list. A game that is not here is private: join it with its invite code."
            : cfg.netMode == 2 ? "Looking on your own network only (Host a Game > PLAYERS CONNECT). No game there yet."
            : P2pState() == -1 ? P2pError()
            : open > 12000 && !P2pOnList() ? "Your PC could not reach any of the game list servers. Check your internet connection, and that no firewall or VPN blocks the game. Games on your own network still show up here."
            : open > 8000 ? "No public games right now. A friend's private game is not on the list: join it with its invite code."
            : "Looking for games..."); break; }
    case kGame: { v->title = "MULTIPLAYER";
        { extern int LinkHostGameType(); int gt = LinkHostGameType();
          snprintf(v->sub, sizeof v->sub, "%s", o.phase == 1 ? (gt == 2 ? "You are hosting a Chaos Squad match." : gt == 1 ? "You are hosting free roam." : "You are hosting story co-op.")
                                              : o.phase >= 3 ? (gt == 2 ? "You are in a friend's Chaos Squad match." : "You are in a friend's game.") : "You are playing single player."); }
        if (GuestJoining()) { const char* gs = GuestStatus(); snprintf(v->sub, sizeof v->sub, "%s", gs ? gs : "Joining your friend's game..."); }
        extern const char* OnlineNotListed(); const char* nl = o.phase == 1 ? OnlineNotListed() : nullptr;
        if (nl) snprintf(v->status, sizeof v->status, "Friends can't find your game on the internet right now. %s", nl);
        else if (o.phase == 1 || o.phase >= 3) { int p = LinkPlayers(); snprintf(v->status, sizeof v->status, "%d player%s in the game", p, p == 1 ? "" : "s"); }
        break; }
    case kCharAsk: v->title = "ONLINE CHARACTER"; snprintf(v->sub, sizeof v->sub, "%s", s_askTo
            ? "Play online with a separate character? It is kept apart from your story: what it earns online stays with it, and single player still plays your story saves."
            : "Play online with your story character again? What it earns online goes to your story saves. Your separate character is kept for later."); break;
    case kFF: v->title = "MISSION FAST-FORWARD"; snprintf(v->sub, sizeof v->sub, "You finished \"%s\" in a friend's game. Skip it (the game completes it; its money and Overcharge came in that game), or play it yourself?", s_ffTitle); break;
    case kFind: v->title = "FIND A CHAOS SQUAD MATCH"; snprintf(v->sub, sizeof v->sub, "%s", cfg.mpCharacter ? "Your separate online character comes along and keeps all it earns. You join whoever is playing, or start a lobby others join."
                                                                                                           : "Your story character comes along and keeps all it earns (your story stays your own). You join whoever is playing, or start a lobby others join."); break;
    case kTeleport: v->title = "PLAYERS"; snprintf(v->sub, sizeof v->sub, "Pick a player: ask to teleport to them (they have to say yes), or track them on your minimap."); break;
    case kPlayer: v->title = s_playerName; snprintf(v->sub, sizeof v->sub, "Request to Teleport asks %s first; you appear next to them only if they accept (15 seconds to answer). Track Player shows them on your minimap with how far away they are.", s_playerName); break;
    case kBusy: v->title = "JOINING"; snprintf(v->sub, sizeof v->sub, "%s", OnlineJoinBusy() || GuestJoining() ? OnlineStatus() : s_msg); break;
    case kMessage: v->title = s_msgFail ? "COULD NOT JOIN" : "MULTIPLAYER"; snprintf(v->sub, sizeof v->sub, "%s", s_msg); break;
    default: v->title = "MULTIPLAYER"; snprintf(v->sub, sizeof v->sub, "Play together: host your world, or join a friend's.");
        if (*OnlineStatus()) snprintf(v->status, sizeof v->status, "%s", OnlineStatus()); break;
    }
    if (Entry()) {
        v->entry = true; v->osk = s_pad; snprintf(v->text, sizeof v->text, "%s", s_text); v->kr = s_kr; v->kc = s_kc; v->caps = s_caps;
        snprintf(v->entryLabel, sizeof v->entryLabel, "%s", s_scr == kName ? "YOUR NAME" : "INVITE CODE OR ADDRESS");
        v->hint = s_pad ? "D-pad: move    A: type    X: delete    Y: done    B: back" : "Type, then ENTER.    ESC: back";
    } else if (s_scr != kBusy) {
        Row r[44]; int n = Rows(r, 44); if (s_sel >= n) s_sel = n ? n - 1 : 0;
        if (n && !r[s_sel].on) for (int k = 1; k < n; k++) if (r[(s_sel + k) % n].on) { s_sel = (s_sel + k) % n; break; }   // never on a greyed-out row
        const int show = 9; if (s_sel < s_top) s_top = s_sel; if (s_sel >= s_top + show) s_top = s_sel - show + 1; if (s_top > n - show) s_top = n > show ? n - show : 0;
        for (int i = s_top; i < n && v->n < show; i++) { MpRowView& w = v->rows[v->n++]; memcpy(w.label, r[i].label, 64); memcpy(w.value, r[i].value, 72); w.arrows = r[i].arrows; w.on = r[i].on; w.sel = i == s_sel; }
        v->more = n > s_top + show;
        v->hint = s_scr == kJoin ? "A: join    X: refresh    B: back" : s_scr == kHost || s_scr == kFind ? "D-pad left / right: change    A: choose    B: back" : "A: choose    B: back";
        if (!s_pad) v->hint = s_scr == kJoin ? "ENTER or click: join    F5: refresh    ESC: back" : s_scr == kHost || s_scr == kFind ? "Arrows or click: change    ENTER: choose    ESC: back" : "ENTER or click: choose    ESC: back";
    } else v->hint = "B / ESC: stop joining";
    ReleaseSRWLockExclusive(&s_lock);
}
void MpRowRects(const float (*r)[4], int n) { AcquireSRWLockExclusive(&s_lock); s_rectN = n > 16 ? 16 : n; memcpy(s_rect, r, sizeof(float) * 4 * s_rectN); ReleaseSRWLockExclusive(&s_lock); }
#ifdef SOR_DEV
void DevMp(const char* what) { if (!strncmp(what, "code", 4)) { AcquireSRWLockExclusive(&s_lock); StartEntry(what + 4, kMain); Go(kCode); CodeDone(); ReleaseSRWLockExclusive(&s_lock); return; } if (!strcmp(what, "list")) { s_joinOpenAt = GetTickCount64(); s_listAt = 0; OnlineRefreshList(); Go(kJoin); return; } if (!strcmp(what, "show")) MpShow(true); else if (!strcmp(what, "close")) Close(); else if (!strcmp(what, "single")) LeaveThen('c', 0); else if (!strncmp(what, "key", 3)) MpKey((UINT)atoi(what + 3)); else if (!strcmp(what, "chaos")) LeaveThen('h', 2); else if (!strcmp(what, "online")) LeaveThen('h', cfg.gameType == 2 ? 0 : cfg.gameType); else Log("dev: mp show|close|single|chaos|online|key<vk>"); }
#endif
