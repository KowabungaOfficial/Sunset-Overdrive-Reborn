// Network helpers for playing together (see online.cpp and CHAOS-SQUAD-NOTES.md).
//
// The game's own LAN network layer does the work: Net::SessionLan, Net::ConnectionManagerLan (TCP for reliable
// messages, UDP for the rest) and RoomListLan (a game search over UDP multicast 226.0.0.1:59003). This file:
//   - keeps the game's WinSock error codes intact in every hook (the game reads them right after each call),
//   - points a game search answer at the address it really came from (VPNs, second network cards),
//   - sends the game search straight to an address as well ("Join by address", invite codes),
//   - records which ports the game uses, for the log and the Multiplayer page,
//   - keeps UPnP helpers for internet play without a VPN (not used yet).
#include "common.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <oleauto.h>

// The engine's own -autohost and -autojoin switches are parsed but nothing in this build reads them: only the testers'
// own options from the Multiplayer page are added.
void BuildMultiplayerArgs(char* out, size_t n) { snprintf(out, n, "%s", cfg.mpArgs); }

static CRITICAL_SECTION s_cs; static NetStatus s_st;
void NetGetStatus(NetStatus* s) { EnterCriticalSection(&s_cs); *s = s_st; LeaveCriticalSection(&s_cs); }
static const char* Addr(const sockaddr* a, char* b, size_t n) {
    if (!a) { snprintf(b, n, "-"); return b; }
    if (a->sa_family == AF_INET) { auto* i = (const sockaddr_in*)a; unsigned char* q = (unsigned char*)&i->sin_addr; snprintf(b, n, "%u.%u.%u.%u:%u", q[0], q[1], q[2], q[3], ntohs(i->sin_port)); }
    else snprintf(b, n, "(family %d)", a->sa_family);
    return b;
}
static void LocalIp();
static int SockType(SOCKET s) { int t = 0, l = sizeof t; getsockopt(s, SOL_SOCKET, SO_TYPE, (char*)&t, &l); return t; }

// ------------------------------------------------------------ UPnP (Windows' own NAT traversal, hnetcfg.dll)
struct IStaticPortMapping : IDispatch {
    virtual HRESULT STDMETHODCALLTYPE get_ExternalIPAddress(BSTR*) = 0; virtual HRESULT STDMETHODCALLTYPE get_ExternalPort(long*) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_InternalPort(long*) = 0; virtual HRESULT STDMETHODCALLTYPE get_Protocol(BSTR*) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_InternalClient(BSTR*) = 0; virtual HRESULT STDMETHODCALLTYPE get_Enabled(VARIANT_BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Description(BSTR*) = 0;
};
struct IStaticPortMappingCollection : IDispatch {
    virtual HRESULT STDMETHODCALLTYPE get__NewEnum(IUnknown**) = 0; virtual HRESULT STDMETHODCALLTYPE get_Item(long, BSTR, IStaticPortMapping**) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Count(long*) = 0; virtual HRESULT STDMETHODCALLTYPE Remove(long, BSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE Add(long, BSTR, long, BSTR, VARIANT_BOOL, BSTR, IStaticPortMapping**) = 0;
};
struct IUPnPNAT : IDispatch {
    virtual HRESULT STDMETHODCALLTYPE get_StaticPortMappingCollection(IStaticPortMappingCollection**) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_DynamicPortMappingCollection(IUnknown**) = 0; virtual HRESULT STDMETHODCALLTYPE get_NATEventManager(IUnknown**) = 0;
};
static const CLSID kUPnPNAT = { 0xAE1E00AA, 0x3FD5, 0x403C, { 0x8A, 0x27, 0x2B, 0xBD, 0xC3, 0x0C, 0xD0, 0xE1 } };
static const IID kIUPnPNAT = { 0xB171C812, 0xCC76, 0x485A, { 0x94, 0xD8, 0xB6, 0xB3, 0xA2, 0x79, 0x4E, 0x99 } };
struct PortReq { int port; bool tcp; };
static PortReq s_req[16]; static volatile LONG s_reqN = 0, s_reqDone = 0; static HANDLE s_reqEvent;
static struct { int port; bool tcp; } s_mapped[16]; static int s_mappedN = 0;
static DWORD WINAPI UpnpThread(void*) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    for (;;) {
        WaitForSingleObject(s_reqEvent, INFINITE);
        while (s_reqDone < s_reqN) {
            PortReq r = s_req[s_reqDone]; InterlockedIncrement(&s_reqDone);
            IUPnPNAT* nat = nullptr; IStaticPortMappingCollection* col = nullptr; IStaticPortMapping* m = nullptr; HRESULT h = E_FAIL;
            char ipA[32]; EnterCriticalSection(&s_cs); strcpy(ipA, s_st.localIp); LeaveCriticalSection(&s_cs);
            wchar_t ipW[32]; MultiByteToWideChar(CP_ACP, 0, ipA, -1, ipW, 32);
            if (SUCCEEDED(CoCreateInstance(kUPnPNAT, nullptr, CLSCTX_INPROC_SERVER, kIUPnPNAT, (void**)&nat)) && nat) {
                for (int tries = 0; tries < 3 && !col; tries++) { nat->get_StaticPortMappingCollection(&col); if (!col) Sleep(1500); }
                if (col) {
                    BSTR proto = SysAllocString(r.tcp ? L"TCP" : L"UDP"), ip = SysAllocString(ipW), desc = SysAllocString(L"Sunset Overdrive Reborn (Chaos Squad)");
                    col->Remove(r.port, proto);
                    h = col->Add(r.port, proto, r.port, ip, VARIANT_TRUE, desc, &m);
                    if (SUCCEEDED(h) && m) { BSTR ext = nullptr; if (SUCCEEDED(m->get_ExternalIPAddress(&ext)) && ext) { EnterCriticalSection(&s_cs); WideCharToMultiByte(CP_ACP, 0, ext, -1, s_st.publicHint, sizeof s_st.publicHint, nullptr, nullptr); LeaveCriticalSection(&s_cs); SysFreeString(ext); } m->Release();
                        if (s_mappedN < 16) { s_mapped[s_mappedN].port = r.port; s_mapped[s_mappedN].tcp = r.tcp; s_mappedN++; } }
                    SysFreeString(proto); SysFreeString(ip); SysFreeString(desc); col->Release();
                }
                nat->Release();
            }
            EnterCriticalSection(&s_cs); s_st.upnp = SUCCEEDED(h) ? 1 : -1; LeaveCriticalSection(&s_cs);
            Log(SUCCEEDED(h) ? "UPnP: router opened %s port %d (public address %s)" : "UPnP: the router did not open %s port %d (no UPnP router, or UPnP is off): forward it by hand to play over the internet",
                r.tcp ? "TCP" : "UDP", r.port, s_st.publicHint);
        }
    }
}
static void OpenPort(int port, bool tcp) {
    if (!cfg.upnp || port <= 0) return;
    for (int i = 0; i < s_reqN; i++) if (s_req[i].port == port && s_req[i].tcp == tcp) return;
    if (s_reqN >= 16) return;
    s_req[s_reqN] = { port, tcp }; InterlockedIncrement(&s_reqN);
    static bool started = false; if (!started) { started = true; s_reqEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr); CloseHandle(CreateThread(nullptr, 0, UpnpThread, nullptr, 0, nullptr)); }
    SetEvent(s_reqEvent);
}
void NetOpenPort(int port) { OpenPort(port, true); }     // the link's port, when hosting over the internet
bool NetUpnpState(char* pub, size_t n) { EnterCriticalSection(&s_cs); bool ok = s_st.upnp > 0; snprintf(pub, n, "%s", s_st.publicHint); LeaveCriticalSection(&s_cs); return ok; }
static void ClosePorts() {   // at exit: take the mappings off the router again
    if (!s_mappedN) return; CoInitializeEx(nullptr, COINIT_MULTITHREADED); IUPnPNAT* nat = nullptr; IStaticPortMappingCollection* col = nullptr;
    if (SUCCEEDED(CoCreateInstance(kUPnPNAT, nullptr, CLSCTX_INPROC_SERVER, kIUPnPNAT, (void**)&nat)) && nat && SUCCEEDED(nat->get_StaticPortMappingCollection(&col)) && col) {
        for (int i = 0; i < s_mappedN; i++) { BSTR p = SysAllocString(s_mapped[i].tcp ? L"TCP" : L"UDP"); col->Remove(s_mapped[i].port, p); SysFreeString(p); } col->Release(); }
    if (nat) nat->Release();
}

// ------------------------------------------------------------ peers for the LAN game search
static sockaddr_in s_peer[16]; static int s_peerN = 0;
static void ParsePeersFrom(const char* list);
static void ParsePeers() { ParsePeersFrom(cfg.mpPeers); }
// "Join by address": the LAN game search is also sent straight to this address (an IP, a host name or a VPN address).
bool NetSetPeer(const char* host) {
    EnterCriticalSection(&s_cs); s_peerN = 0; LeaveCriticalSection(&s_cs);
    if (!host || !*host) return true;
    ParsePeersFrom(host); return s_peerN > 0;
}
const char* NetLocalIp() { static char ip[32]; EnterCriticalSection(&s_cs); if (!*s_st.localIp) LocalIp(); strcpy(ip, s_st.localIp); LeaveCriticalSection(&s_cs); return ip; }
static void ParsePeersFrom(const char* list) {
    char buf[256]; strncpy(buf, list, sizeof buf - 1); buf[sizeof buf - 1] = 0;
    for (char* t = strtok(buf, ", ;"); t && s_peerN < 16; t = strtok(nullptr, ", ;")) {
        addrinfo hint = {}, *res = nullptr; hint.ai_family = AF_INET;
        if (getaddrinfo(t, nullptr, &hint, &res) == 0 && res) { s_peer[s_peerN++] = *(sockaddr_in*)res->ai_addr; freeaddrinfo(res); }
        else Log("Peer \"%s\" could not be found", t);
    }
    s_st.peers = s_peerN;
}
static void LocalIp() {
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP); if (s == INVALID_SOCKET) return;
    sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_port = htons(53); inet_pton(AF_INET, "8.8.8.8", &a.sin_addr);
    if (connect(s, (sockaddr*)&a, sizeof a) == 0) { sockaddr_in me = {}; int l = sizeof me; if (getsockname(s, (sockaddr*)&me, &l) == 0) inet_ntop(AF_INET, &me.sin_addr, s_st.localIp, sizeof s_st.localIp); }
    closesocket(s);    // nothing is sent: a UDP "connect" only picks the network card
}

// ------------------------------------------------------------ WinSock calls the game makes
typedef int (WSAAPI *bind_t)(SOCKET, const sockaddr*, int); typedef int (WSAAPI *listen_t)(SOCKET, int);
typedef int (WSAAPI *connect_t)(SOCKET, const sockaddr*, int); typedef SOCKET (WSAAPI *accept_t)(SOCKET, sockaddr*, int*);
typedef int (WSAAPI *sendto_t)(SOCKET, const char*, int, int, const sockaddr*, int); typedef int (WSAAPI *setsockopt_t)(SOCKET, int, int, const char*, int);
typedef hostent* (WSAAPI *gethostbyname_t)(const char*);
static bind_t o_bind; static listen_t o_listen; static connect_t o_connect; static accept_t o_accept; static sendto_t o_sendto; static setsockopt_t o_setsockopt; static gethostbyname_t o_ghbn;
// Every hook below keeps the WinSock error of the original call: logging calls getsockname/getsockopt, which reset it,
// and the game reads WSAGetLastError() right after (a non-blocking connect must still report WSAEWOULDBLOCK).
struct KeepWsaError { int e; KeepWsaError() : e(WSAGetLastError()) {} ~KeepWsaError() { WSASetLastError(e); } };
static int s_logs = 0; static bool More() { return s_logs++ < 300 || cfg.verbose; }
static bool Profiler(int port) { return port == 7533 || port == 7534; }   // Scaleform's AMP profiler server, always open: not the game
static int WSAAPI Hook_bind(SOCKET s, const sockaddr* a, int n) {
    int r = o_bind(s, a, n);
    KeepWsaError keep;
    if (FromGame(__builtin_return_address(0))) { char b[64]; int t = SockType(s);
        sockaddr_in me = {}; int l = sizeof me; getsockname(s, (sockaddr*)&me, &l); int port = ntohs(me.sin_port);
        if (More()) Log("net: bind %s socket %s -> port %d%s", t == SOCK_STREAM ? "TCP" : "UDP", Addr(a, b, sizeof b), port, r ? " (failed)" : "");
        if (!r && t == SOCK_DGRAM && port && !Profiler(port)) { EnterCriticalSection(&s_cs); if (port != 59003 && port != s_st.discoveryPort) s_st.udpPort = port; LeaveCriticalSection(&s_cs); }
    }
    return r;
}
typedef int (WSAAPI *connect_t2)(SOCKET, const sockaddr*, int);
bool LinkConnect(SOCKET s, const sockaddr* a, int n, int* result, connect_t2 real);
static int WSAAPI Hook_connect(SOCKET s, const sockaddr* a, int n) {
    int r;
    if (FromGame(__builtin_return_address(0)) && LinkConnect(s, a, n, &r, o_connect)) { KeepWsaError keep; if (More()) { char b[64]; Log("net: connect TCP %s through the link -> %d (%d)", Addr(a, b, sizeof b), r, r ? keep.e : 0); } return r; }
    r = o_connect(s, a, n);
    KeepWsaError keep;
    if (FromGame(__builtin_return_address(0)) && More()) { char b[64]; Log("net: connect %s %s -> %d (%d)", SockType(s) == SOCK_STREAM ? "TCP" : "UDP", Addr(a, b, sizeof b), r, r ? keep.e : 0); }
    return r;
}
static SOCKET WSAAPI Hook_accept(SOCKET s, sockaddr* a, int* n) {
    SOCKET r = o_accept(s, a, n);
    KeepWsaError keep;
    if (r != INVALID_SOCKET && FromGame(__builtin_return_address(0))) { sockaddr_in me = {}; int l = sizeof me; getsockname(s, (sockaddr*)&me, &l); if (Profiler(ntohs(me.sin_port))) return r;
        char b[64]; Log("net: a player connected from %s", Addr(a, b, sizeof b)); EnterCriticalSection(&s_cs); s_st.sessions++; LeaveCriticalSection(&s_cs); }
    return r;
}
static void Trace(const char* dir, SOCKET s, const char* buf, int len, const sockaddr* a);
static volatile long s_trace = 0;
static volatile long s_rawLeft = 0;
bool LinkSendTo(SOCKET s, const char* buf, int len, const sockaddr* a);
int LinkRecvFrom(SOCKET s, char* buf, int len, sockaddr* from, int* fromLen);
static int WSAAPI Hook_sendto(SOCKET s, const char* buf, int len, int fl, const sockaddr* a, int n) {
    if (FromGame(__builtin_return_address(0)) && LinkSendTo(s, buf, len, a)) { if (s_trace > 0) Trace(">", s, buf, len, a); WSASetLastError(0); return len; }
    int r = o_sendto(s, buf, len, fl, a, n);
    KeepWsaError keep;
    if (s_trace > 0) Trace(">", s, buf, len, a);
    if (a && a->sa_family == AF_INET && FromGame(__builtin_return_address(0))) {
        auto* in = (const sockaddr_in*)a; uint32_t ip = ntohl(in->sin_addr.s_addr);
        bool search = (ip >> 28) == 14 || (ip & 0xff) == 0xff;     // multicast or broadcast: the LAN game search
        static int shown = 0; if (search && shown++ < 6) { char b[64]; Log("net: LAN game search sent to %s (%d bytes)%s", Addr(a, b, sizeof b), len, s_peerN ? ", copied to the peers" : ""); }
        if (search) for (int i = 0; i < s_peerN; i++) { sockaddr_in p = s_peer[i]; p.sin_port = in->sin_port; o_sendto(s, buf, len, fl, (sockaddr*)&p, sizeof p); }
    }
    return r;
}
static int WSAAPI Hook_setsockopt(SOCKET s, int lvl, int opt, const char* v, int n) {
    int r = o_setsockopt(s, lvl, opt, v, n);
    KeepWsaError keep;
    if (lvl == IPPROTO_IP && opt == IP_ADD_MEMBERSHIP && v && n >= 8 && FromGame(__builtin_return_address(0))) {
        auto* m = (const ip_mreq*)v; char g[32]; inet_ntop(AF_INET, &m->imr_multiaddr, g, sizeof g);
        sockaddr_in me = {}; int l = sizeof me; getsockname(s, (sockaddr*)&me, &l);
        Log("net: LAN game search listens on %s port %d", g, ntohs(me.sin_port));
        EnterCriticalSection(&s_cs); strncpy(s_st.multicast, g, sizeof s_st.multicast - 1); s_st.discoveryPort = ntohs(me.sin_port); if (s_st.udpPort == s_st.discoveryPort) s_st.udpPort = 0; LeaveCriticalSection(&s_cs);
    }
    return r;
}
// Packet trace (developer builds, "net trace <n>"): the first n game packets each way, size, peer and first bytes.
volatile long s_traceLeft;
void NetTrace(int n) { InterlockedExchange(&s_trace, n); InterlockedExchange(&s_rawLeft, 300); Log("net: tracing the next %d packets", n); }
static void Trace(const char* dir, SOCKET s, const char* buf, int len, const sockaddr* a) {
    s_traceLeft = s_trace;
    if (len <= 0 || s_trace <= 0 || InterlockedDecrement(&s_trace) < 0) return;
    sockaddr_in me = {}; int l = sizeof me; getsockname(s, (sockaddr*)&me, &l); if (Profiler(ntohs(me.sin_port))) return;
    sockaddr_in peer = {}; if (!a) { l = sizeof peer; if (getpeername(s, (sockaddr*)&peer, &l) == 0) a = (sockaddr*)&peer; }
    if (a && a->sa_family == AF_INET) { int pp = ntohs(((const sockaddr_in*)a)->sin_port); if (pp == 443 || pp == 80) { InterlockedIncrement(&s_trace); return; } }
    char b[64] = "?"; if (a) Addr(a, b, sizeof b); char hex[3 * 32 + 1] = ""; int n = len < 32 ? len : 32;
    for (int i = 0; i < n; i++) sprintf(hex + i * 3, "%02x ", (uint8_t)buf[i]);
    Log("net: %s %s %d bytes %s port %d | %s", dir, SockType(s) == SOCK_STREAM ? "TCP" : "UDP", len, b, ntohs(me.sin_port), hex);
}
typedef int (WSAAPI *send_t)(SOCKET, const char*, int, int); typedef int (WSAAPI *recv_t)(SOCKET, char*, int, int);
typedef int (WSAAPI *wsasend_t)(SOCKET, LPWSABUF, DWORD, LPDWORD, DWORD, LPWSAOVERLAPPED, LPWSAOVERLAPPED_COMPLETION_ROUTINE);
typedef int (WSAAPI *wsarecv_t)(SOCKET, LPWSABUF, DWORD, LPDWORD, LPDWORD, LPWSAOVERLAPPED, LPWSAOVERLAPPED_COMPLETION_ROUTINE);
typedef int (WSAAPI *wsasendto_t)(SOCKET, LPWSABUF, DWORD, LPDWORD, DWORD, const sockaddr*, int, LPWSAOVERLAPPED, LPWSAOVERLAPPED_COMPLETION_ROUTINE);
typedef int (WSAAPI *wsarecvfrom_t)(SOCKET, LPWSABUF, DWORD, LPDWORD, LPDWORD, sockaddr*, LPINT, LPWSAOVERLAPPED, LPWSAOVERLAPPED_COMPLETION_ROUTINE);
static send_t o_send; static recv_t o_recv; static wsasend_t o_wsasend; static wsarecv_t o_wsarecv; static wsasendto_t o_wsasendto; static wsarecvfrom_t o_wsarecvfrom;
volatile long g_netCalls[8];   // dev: send, recv, recvfrom, WSASend, WSARecv, WSASendTo, WSARecvFrom, sendto
// dev: every TCP send/recv that is not web traffic, while "net trace" is on
static void Raw(const char* what, SOCKET s, const char* b, int n, int r) {
    if (s_rawLeft <= 0) return;
    sockaddr_in peer = {}; int l = sizeof peer; int pr = getpeername(s, (sockaddr*)&peer, &l); int pp = pr == 0 ? ntohs(peer.sin_port) : -1;
    if (pp == 443 || pp == 80) return;
    if (r <= 0 && !strcmp(what, "recv")) return;          // polling an empty socket
    if (InterlockedDecrement(&s_rawLeft) < 0) return;
    char hex[3 * 24 + 1] = ""; int k = r > 0 ? (r < 24 ? r : 24) : 0; for (int i = 0; i < k; i++) sprintf(hex + i * 3, "%02x ", (uint8_t)b[i]);
    Log("net: %s socket %llu asked %d -> %d (peer port %d, error %d) | %s", what, (unsigned long long)s, n, r, pp, r < 0 ? WSAGetLastError() : 0, hex);
}
static int WSAAPI Hook_send(SOCKET s, const char* b, int n, int f) { int r = o_send(s, b, n, f); KeepWsaError keep; InterlockedIncrement(&g_netCalls[0]); Raw("send", s, b, n, r); if (s_trace > 0) Trace(">", s, b, r, nullptr); return r; }
static int WSAAPI Hook_recv(SOCKET s, char* b, int n, int f) { int r = o_recv(s, b, n, f); KeepWsaError keep; InterlockedIncrement(&g_netCalls[1]); Raw("recv", s, b, n, r); if (s_trace > 0) Trace("<", s, b, r, nullptr); return r; }

static int WSAAPI Hook_wsasend(SOCKET s, LPWSABUF bu, DWORD c, LPDWORD sent, DWORD f, LPWSAOVERLAPPED o, LPWSAOVERLAPPED_COMPLETION_ROUTINE cr) {
    InterlockedIncrement(&g_netCalls[3]); if (s_trace > 0 && c) Trace(">", s, bu[0].buf, (int)bu[0].len, nullptr); WSASetLastError(0); return o_wsasend(s, bu, c, sent, f, o, cr); }
static int WSAAPI Hook_wsarecv(SOCKET s, LPWSABUF bu, DWORD c, LPDWORD got, LPDWORD f, LPWSAOVERLAPPED o, LPWSAOVERLAPPED_COMPLETION_ROUTINE cr) {
    int r = o_wsarecv(s, bu, c, got, f, o, cr); KeepWsaError keep; InterlockedIncrement(&g_netCalls[4]); if (s_trace > 0 && r == 0 && got && c) Trace("<", s, bu[0].buf, (int)*got, nullptr); return r; }
static int WSAAPI Hook_wsasendto(SOCKET s, LPWSABUF bu, DWORD c, LPDWORD sent, DWORD f, const sockaddr* a, int al, LPWSAOVERLAPPED o, LPWSAOVERLAPPED_COMPLETION_ROUTINE cr) {
    InterlockedIncrement(&g_netCalls[5]); if (s_trace > 0 && c) Trace(">", s, bu[0].buf, (int)bu[0].len, a); WSASetLastError(0); return o_wsasendto(s, bu, c, sent, f, a, al, o, cr); }
static int WSAAPI Hook_wsarecvfrom(SOCKET s, LPWSABUF bu, DWORD c, LPDWORD got, LPDWORD f, sockaddr* a, LPINT al, LPWSAOVERLAPPED o, LPWSAOVERLAPPED_COMPLETION_ROUTINE cr) {
    int r = o_wsarecvfrom(s, bu, c, got, f, a, al, o, cr); KeepWsaError keep; InterlockedIncrement(&g_netCalls[6]); if (s_trace > 0 && r == 0 && got && c) Trace("<", s, bu[0].buf, (int)*got, a); return r; }
// A game search answer ("RmRespon", 0x118 bytes) carries the room and, at +0xbc, the host's address as the host sees
// itself: on a VPN or across a router that is not where the answer came from. The joining PC connects to the address
// the answer really came from.
static void FixAnswer(char* b, int r, const sockaddr* a) {
    if (r < 0x118 || memcmp(b, "RmRespon", 8) || !a || a->sa_family != AF_INET) return;
    uint32_t from = ((const sockaddr_in*)a)->sin_addr.s_addr, said; memcpy(&said, b + 0xbc + 8, 4);
    static int shown = 0; char x[64], y[32]; Addr(a, x, sizeof x); inet_ntop(AF_INET, &said, y, sizeof y);
    if (said != from && from) { memcpy(b + 0xbc + 8, &from, 4); if (shown++ < 8) Log("net: a game answered from %s (it gave its address as %s; using %s)", x, y, x); }
    else if (shown++ < 8) Log("net: a game answered from %s", x);
}
typedef int (WSAAPI *recvfrom_t)(SOCKET, char*, int, int, sockaddr*, int*); static recvfrom_t o_recvfrom;
static int WSAAPI Hook_recvfrom(SOCKET s, char* b, int n, int f, sockaddr* a, int* al) {
    if (FromGame(__builtin_return_address(0))) { int k = LinkRecvFrom(s, b, n, a, al); if (k >= 0) { InterlockedIncrement(&g_netCalls[2]); FixAnswer(b, k, a); if (s_trace > 0) Trace("<", s, b, k, a); WSASetLastError(0); return k; } }
    int r = o_recvfrom(s, b, n, f, a, al); KeepWsaError keep; InterlockedIncrement(&g_netCalls[2]);
    if (r > 0 && b && FromGame(__builtin_return_address(0))) FixAnswer(b, r, a);
    if (s_trace > 0) Trace("<", s, b, r, a);
    return r;
}
void InstallNet() {
    InitializeCriticalSection(&s_cs);
    // network set-up waits for a thread of its own: nothing that loads more libraries may run inside DllMain
    CloseHandle(CreateThread(nullptr, 0, [](void*) -> DWORD {
        WSADATA w; WSAStartup(MAKEWORD(2, 2), &w); EnterCriticalSection(&s_cs); LocalIp(); LeaveCriticalSection(&s_cs); ParsePeers();
        if (*cfg.mpArgs) Log("Multiplayer test options: %s", cfg.mpArgs);
        Log("Network: this PC is %s on the local network", s_st.localIp);
        return 0; }, nullptr, 0, nullptr));
    HookExport("ws2_32.dll", "bind", (void*)Hook_bind, (void**)&o_bind);
    HookExport("ws2_32.dll", "connect", (void*)Hook_connect, (void**)&o_connect);
    HookExport("ws2_32.dll", "accept", (void*)Hook_accept, (void**)&o_accept);
    HookExport("ws2_32.dll", "sendto", (void*)Hook_sendto, (void**)&o_sendto);
    HookExport("ws2_32.dll", "setsockopt", (void*)Hook_setsockopt, (void**)&o_setsockopt);
    HookExport("ws2_32.dll", "recvfrom", (void*)Hook_recvfrom, (void**)&o_recvfrom);
#ifdef SOR_DEV
    HookExport("ws2_32.dll", "send", (void*)Hook_send, (void**)&o_send); HookExport("ws2_32.dll", "recv", (void*)Hook_recv, (void**)&o_recv);
    HookExport("ws2_32.dll", "WSASend", (void*)Hook_wsasend, (void**)&o_wsasend); HookExport("ws2_32.dll", "WSARecv", (void*)Hook_wsarecv, (void**)&o_wsarecv);
    HookExport("ws2_32.dll", "WSASendTo", (void*)Hook_wsasendto, (void**)&o_wsasendto); HookExport("ws2_32.dll", "WSARecvFrom", (void*)Hook_wsarecvfrom, (void**)&o_wsarecvfrom);
#endif
    atexit(ClosePorts);
}
