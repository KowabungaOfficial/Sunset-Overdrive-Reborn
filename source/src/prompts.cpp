// PlayStation and Nintendo button pictures.
//
// The game has only Xbox and keyboard pictures (ui/textures/buttons/xb1 and pc). Each Xbox picture is its own small
// BC7 texture. When the game makes one of those textures, the mod recognises it by a hash of its pixels
// (prompts_data.h, made by tools/prompts.py), makes it updatable, and keeps a copy of the game's own pixels. Every
// frame, before the picture is shown, the right set goes in: the game's own (Xbox), or the mod's PlayStation or
// Nintendo pictures, drawn in the game's style. "Automatic" follows the controller in use (SDL tells its type).
// Nothing on disk changes and none of the game's pictures is shipped: the Xbox set is the copy made while the game runs.
#include "common.h"
#include "MinHook.h"
#include <d3d11.h>
#include "prompts_data.h"

struct Tracked { ID3D11Texture2D* tex; int art; uint32_t pitch, rows; uint8_t* xbox; };
static Tracked s_tracked[96]; static volatile LONG s_trackedN = 0;
static SRWLOCK s_lock = SRWLOCK_INIT;
static int s_applied = 0;                       // the set the tracked textures hold now (0 Xbox, 1 PlayStation, 2 Nintendo)
static volatile LONG s_dirty = 0;               // a texture was added since the last apply

static uint64_t Hash(const uint8_t* p, uint32_t pitch, uint32_t rows, uint32_t rowBytes) {
    uint64_t h = 1469598103934665603ull;
    for (uint32_t r = 0; r < rows; r++) { const uint8_t* q = p + (size_t)r * pitch; for (uint32_t i = 0; i < rowBytes; i++) { h ^= q[i]; h *= 1099511628211ull; } }
    return h;
}
static int FindArt(uint64_t h, uint32_t w, uint32_t hgt) {
    for (int i = 0; i < kPromptArts; i++) if (k_promptArts[i].hash == h && k_promptArts[i].w == w && k_promptArts[i].h == hgt) return i;
    return -1;
}

// Called by the CreateTexture2D hook before the texture is made: returns true (and the changed description) when the
// texture is one of the Xbox pictures.
bool PromptsBeforeCreate(const D3D11_TEXTURE2D_DESC* d, const D3D11_SUBRESOURCE_DATA* init, D3D11_TEXTURE2D_DESC* out, int* art) {
    if (!d || !init || !init->pSysMem || d->ArraySize != 1 || d->SampleDesc.Count != 1) return false;
    if (d->Format != DXGI_FORMAT_BC7_UNORM && d->Format != DXGI_FORMAT_BC7_UNORM_SRGB) return false;
    if (d->Width > 512 || d->Height > 512) return false;
    uint32_t rows = (d->Height + 3) / 4, rowBytes = (d->Width + 3) / 4 * 16;
    uint64_t h = Hash((const uint8_t*)init->pSysMem, init->SysMemPitch, rows, rowBytes);
#ifdef SOR_DEV
    // every small BC7 texture the game makes, written to dev_created.bin (the format of the UI texture capture) with
    // its hash in the log, to find the Xbox button pictures among them
    if (d->Width <= 128 && d->Height <= 128) {
        static FILE* f = nullptr; static int n = 0; static SRWLOCK lk = SRWLOCK_INIT;
        AcquireSRWLockExclusive(&lk);
        if (!f && n == 0) { char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\dev_created.bin", ModDir()); f = fopen(p, "wb"); }
        if (f && n < 3000) { uint32_t hdr[4] = { d->Width, d->Height, (uint32_t)d->Format, rowBytes }; fwrite(hdr, 4, 4, f);
            for (uint32_t r = 0; r < rows; r++) fwrite((const uint8_t*)init->pSysMem + (size_t)r * init->SysMemPitch, rowBytes, 1, f); fflush(f);
            Log("dev: made %d: BC7 %ux%u, %u mips, usage %d, hash %016llx", n, d->Width, d->Height, d->MipLevels, (int)d->Usage, (unsigned long long)h); }
        n++;
        ReleaseSRWLockExclusive(&lk);
    }
#endif
    int a = FindArt(h, d->Width, d->Height); if (a < 0) return false;
    *out = *d; if (out->Usage == D3D11_USAGE_IMMUTABLE) out->Usage = D3D11_USAGE_DEFAULT;
    *art = a; return true;
}
void PromptsAfterCreate(ID3D11Texture2D* t, const D3D11_TEXTURE2D_DESC* d, const D3D11_SUBRESOURCE_DATA* init, int art) {
    if (!t) return;
    uint32_t rows = (d->Height + 3) / 4, pitch = (d->Width + 3) / 4 * 16;
    uint8_t* copy = (uint8_t*)malloc((size_t)pitch * rows); if (!copy) return;
    for (uint32_t r = 0; r < rows; r++) memcpy(copy + (size_t)r * pitch, (const uint8_t*)init->pSysMem + (size_t)r * init->SysMemPitch, pitch);
    AcquireSRWLockExclusive(&s_lock);
    // a texture the game has let go of (only the mod holds it) gives its place up
    for (LONG i = 0; i < s_trackedN; i++) {
        s_tracked[i].tex->AddRef(); ULONG refs = s_tracked[i].tex->Release();
        if (refs == 1) { s_tracked[i].tex->Release(); free(s_tracked[i].xbox); s_tracked[i] = s_tracked[--s_trackedN]; i--; }
    }
    if (s_trackedN < (LONG)(sizeof s_tracked / sizeof *s_tracked)) {
        t->AddRef(); s_tracked[s_trackedN++] = { t, art, pitch, rows, copy };
        InterlockedExchange(&s_dirty, 1);
    } else free(copy);
    ReleaseSRWLockExclusive(&s_lock);
    static bool told = false; if (!told) { told = true; Log("Button pictures: the game's Xbox pictures found (PlayStation and Nintendo sets ready)"); }
}

int PromptStyleWanted() {
    switch (cfg.buttonPrompts) {
    case 1: return 0; case 2: return 1; case 3: return 2;
    default: return g_padKind == kPadPlayStation ? 1 : g_padKind == kPadNintendo ? 2 : 0;
    }
}
// Called once a frame on the thread that draws (the Present hook): puts the wanted set into every tracked texture.
void PromptsFrame(ID3D11DeviceContext* ctx) {
    if (!ctx || !s_trackedN) return;
    int want = PromptStyleWanted();
    if (want == s_applied && !InterlockedExchange(&s_dirty, 0)) return;
    AcquireSRWLockShared(&s_lock);
    for (LONG i = 0; i < s_trackedN; i++) {
        const Tracked& t = s_tracked[i]; const PromptArt& a = k_promptArts[t.art];
        const uint8_t* src = want == 1 ? a.ps : want == 2 ? a.nin : t.xbox;
        if (!src) src = t.xbox;
        if (src == t.xbox && s_applied == 0 && want == 0) continue;      // still the game's own
        ctx->UpdateSubresource(t.tex, 0, nullptr, src, t.pitch, 0);
    }
    ReleaseSRWLockShared(&s_lock);
    if (want != s_applied) Log("Button pictures: %s", want == 1 ? "PlayStation" : want == 2 ? "Nintendo" : "Xbox");
    s_applied = want;
}
