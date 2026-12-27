// Direct3D 11: the overlay, frame limiter, frame counter, screenshots, sharpening, and the post-processing switches.
//
// Post-processing: the game's shaders keep their resource names (g_BloomMap, g_FilmGrainNoise, PSToneMapCB...), so every
// pixel shader the game creates is looked at with Direct3D's own reflection, and sorted by what it reads:
//   - the tone-map pass comes in variants (PS_ToneMap + Bloom / ColorCorrection / FilmGrain / Vignette). Turning vignette
//     or color grading off swaps the variant in use for the one without that part, so nothing else in the image changes.
//   - lens dirt and lens flare are textures the tone-map pass adds on top of bloom: a black texture takes their place.
//   - enemy outlines are separate draws, skipped when off.
// Everything found is written to SunsetOverdriveReborn_shaders.txt, so a game update that renames things shows up there.
#include "common.h"
void VulkanFirstFrame();
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wincodec.h>
#include <math.h>
#include <unordered_map>
#include <vector>
#include <algorithm>
#include <string>

float g_fps = 0, g_frameMs = 0; volatile float g_frameMaxMs = 0;     // the longest frame since the stats last asked
volatile LONG g_shaderCount = 0, g_shaderReflected = 0;
static ID3D11Device* s_dev; static ID3D11DeviceContext* s_ctx; static IDXGISwapChain* s_swap;
static bool s_ready = false;
bool D3DReady() { return s_ready; }

// ------------------------------------------------------------ shader catalogue
enum Fx { kFxBloom = 1, kFxColor = 2, kFxGrain = 4, kFxVignette = 8 };
enum Kind { kOther = 0, kToneMap, kOutline, kLensFlareGen, kSunFlare, kSmaaApply, kTexCopy };
struct ShaderInfo {
    void* self = nullptr; uint64_t hash; int kind; int fx;              // tone-map variant bits
    int dirtSlot = -1, flareSlot = -1;            // texture slots to blank
    ID3D11PixelShader* noVignette = nullptr;      // filled in when the matching variant exists
    ID3D11PixelShader* noColor = nullptr;
    ID3D11PixelShader* neither = nullptr;
};
static SRWLOCK s_lock = SRWLOCK_INIT;
static std::unordered_map<void*, ShaderInfo*> s_ps;
static volatile LONG s_psGen = 1;          // changes whenever s_ps does (the per-thread caches in Lookup)
#ifdef SOR_DEV
volatile LONG g_devNoCache = 0;
#endif
static ShaderInfo* s_toneVariant[16];             // first tone-map shader seen for each combination of the four parts
static int s_toneVariants = 0;
static FILE* s_cat; static int s_catLines = 0;
static HRESULT (WINAPI *p_Reflect)(const void*, SIZE_T, REFIID, void**);
static HRESULT (WINAPI *p_Compile)(const void*, SIZE_T, const char*, const D3D_SHADER_MACRO*, ID3DInclude*, const char*, const char*, UINT, UINT, ID3DBlob**, ID3DBlob**);
// The menu's renderer (Dear ImGui) compiles its two small shaders with D3DCompile. It is looked up in d3dcompiler_47.dll
// when needed instead of being linked, so a PC without that file still starts the game (the menu is then unavailable).
extern "C" HRESULT WINAPI D3DCompile(const void* src, SIZE_T n, const char* name, const D3D_SHADER_MACRO* def, ID3DInclude* inc, const char* entry, const char* target, UINT f1, UINT f2, ID3DBlob** code, ID3DBlob** err) {
    if (!p_Compile) if (HMODULE m = LoadLibraryA("d3dcompiler_47.dll")) p_Compile = (decltype(p_Compile))GetProcAddress(m, "D3DCompile");
    return p_Compile ? p_Compile(src, n, name, def, inc, entry, target, f1, f2, code, err) : E_NOTIMPL;
}
static const GUID kIIDReflect = { 0x8d536ca1, 0x0cca, 0x4956, { 0xa8, 0x37, 0x78, 0x69, 0x63, 0x75, 0x55, 0x84 } };
static int s_found[8], s_hits[8];
static const char* kFxNames[] = { "Tone map (vignette / grading variants)", "Lens dirt texture", "Lens flare (texture and the sun's)", "Enemy outlines", "Film grain" };

static uint64_t Fnv64(const void* p, size_t n) { uint64_t h = 1469598103934665603ull; auto* b = (const uint8_t*)p; while (n--) h = (h ^ *b++) * 1099511628211ull; return h; }
static bool Has(const char* s, const char* sub) { return IFind(s, sub) != nullptr; }

static void Catalog(const char* stage, uint64_t hash, size_t size, ID3D11ShaderReflection* r, const ShaderInfo* si) {
#ifndef SOR_DEV
    if (!cfg.verbose) return;        // the full list is for development (or VerboseLog=1)
#endif
    if (g_instance != 1) return;
    if (!s_cat) { char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\SunsetOverdriveReborn_shaders.txt", ModDir()); s_cat = fopen(p, "w");
        if (s_cat) fprintf(s_cat, "# Every shader Sunset Overdrive created this run, with the names Direct3D reflection reports.\n"); }
    if (!s_cat || s_catLines > 20000) return;
    s_catLines++;
    fprintf(s_cat, "%s %016llx %6zu bytes", stage, (unsigned long long)hash, size);
    if (si && si->kind == kToneMap) fprintf(s_cat, "  [tone map%s%s%s%s]", si->fx & kFxBloom ? " +bloom" : "", si->fx & kFxColor ? " +grading" : "", si->fx & kFxGrain ? " +grain" : "", si->fx & kFxVignette ? " +vignette" : "");
    if (si && si->kind == kOutline) fprintf(s_cat, "  [outline]");
    if (!r) { fprintf(s_cat, "  (no reflection data)\n"); return; }
    D3D11_SHADER_DESC d; r->GetDesc(&d);
    fprintf(s_cat, "  instr %u\n", d.InstructionCount);
    for (UINT i = 0; i < d.BoundResources; i++) { D3D11_SHADER_INPUT_BIND_DESC b; if (SUCCEEDED(r->GetResourceBindingDesc(i, &b)))
        fprintf(s_cat, "    res %-34s type %d dim %d slot %u\n", b.Name, (int)b.Type, (int)b.Dimension, b.BindPoint); }
    for (UINT c = 0; c < d.ConstantBuffers; c++) {
        auto* cb = r->GetConstantBufferByIndex(c); D3D11_SHADER_BUFFER_DESC bd; if (FAILED(cb->GetDesc(&bd))) continue;
        fprintf(s_cat, "    cb  %s (%u bytes)\n", bd.Name, bd.Size);
        for (UINT v = 0; v < bd.Variables; v++) { auto* var = cb->GetVariableByIndex(v); D3D11_SHADER_VARIABLE_DESC vd;
            if (SUCCEEDED(var->GetDesc(&vd))) fprintf(s_cat, "        %-36s @%-4u %3u bytes%s\n", vd.Name, vd.StartOffset, vd.Size, (vd.uFlags & D3D_SVF_USED) ? "  used" : ""); }
    }
    if ((s_catLines & 63) == 0) fflush(s_cat);
}

// Sorts one pixel shader by the names in its reflection data.
static ShaderInfo* Classify(const void* code, size_t size, const char* stage) {
    auto* si = new ShaderInfo(); si->hash = Fnv64(code, size); si->kind = kOther; si->fx = 0;
    InterlockedIncrement(&g_shaderCount);
    ID3D11ShaderReflection* r = nullptr;
    if (p_Reflect && SUCCEEDED(p_Reflect(code, size, kIIDReflect, (void**)&r)) && r) {
        D3D11_SHADER_DESC d; r->GetDesc(&d); bool tone = false, outline = false, flareGen = false;
        if (d.BoundResources || d.ConstantBuffers) InterlockedIncrement(&g_shaderReflected);
        for (UINT i = 0; i < d.BoundResources; i++) {
            D3D11_SHADER_INPUT_BIND_DESC b; if (FAILED(r->GetResourceBindingDesc(i, &b))) continue;
            const char* n = b.Name; bool tex2d = b.Type == D3D_SIT_TEXTURE && b.Dimension == D3D_SRV_DIMENSION_TEXTURE2D;
            if (Has(n, "ToneMap")) tone = true;
            if (Has(n, "FilmGrain")) si->fx |= kFxGrain;
            if (Has(n, "Dirtiness") || Has(n, "LensDirt")) { if (tex2d) si->dirtSlot = (int)b.BindPoint; }
            else if (Has(n, "LensFlare")) { if (tex2d) si->flareSlot = (int)b.BindPoint; }
            else if (Has(n, "Bloom")) si->fx |= kFxBloom;
            if (Has(n, "ColorCorrect") || Has(n, "ColorGrad") || Has(n, "ColourCorrect")) si->fx |= kFxColor;
            if (Has(n, "Outline")) outline = true;
            if (Has(n, "LensFlareCB") || Has(n, "PSLensFlare")) flareGen = true;
        }
        for (UINT c = 0; c < d.ConstantBuffers; c++) {
            auto* cb = r->GetConstantBufferByIndex(c); D3D11_SHADER_BUFFER_DESC bd; if (FAILED(cb->GetDesc(&bd))) continue;
            if (Has(bd.Name, "ToneMap")) tone = true;
            if (Has(bd.Name, "Outline")) outline = true;
            for (UINT v = 0; v < bd.Variables; v++) { D3D11_SHADER_VARIABLE_DESC vd; if (FAILED(cb->GetVariableByIndex(v)->GetDesc(&vd)) || !(vd.uFlags & D3D_SVF_USED)) continue;
                if (Has(vd.Name, "Vignet")) si->fx |= kFxVignette;
                if (Has(vd.Name, "FilmGrain") || Has(vd.Name, "Grain")) si->fx |= kFxGrain;
                if (Has(vd.Name, "ColorCorrect") || Has(vd.Name, "ColorGrad")) si->fx |= kFxColor; }
        }
        if (tone) si->kind = kToneMap; else if (outline) si->kind = kOutline; else if (flareGen) si->kind = kLensFlareGen;
        // The sun's lens flare: its starburst, ghosts and rings are sprites drawn after the tone map (additive) with these
        // two pixel shaders, only while the sun is on screen (found by comparing frames facing the sun and away from it).
        // Lens Flare off skips them; the bloom's lens flare is the tone map's flare texture, blanked as before.
        if (si->hash == 0xbc2949bc1353b0f5ull || si->hash == 0x70f9a962cb1066f8ull) si->kind = kSunFlare;
        // PS_SmaaApplyBlend (SMAA T2x's neighbourhood blend: t5 the picture, t6 the blend weights): with the mod's TAA it
        // is not drawn; the picture is copied to its output as it is (the TAA resolve reads it there; see NativeTaaReady).
        if (si->hash == 0x0cfb5b4e6d27675aull) si->kind = kSmaaApply;
        if (si->hash == 0x55158fa6748e6293ull) si->kind = kTexCopy;          // PS_Tex: SMAA T2x copies its frame for the next one with it
        if (si->kind != kToneMap) { si->fx = 0; }
        Catalog(stage, si->hash, size, r, si);
        r->Release();
    } else Catalog(stage, si->hash, size, nullptr, si);
    return si;
}
static std::vector<ShaderInfo*> s_tones;
static void LinkVariants() {   // for every tone-map variant, the variant without vignette and/or without grading
    for (ShaderInfo* si : s_tones) {
        auto pick = [&](int fx) -> ID3D11PixelShader* { ShaderInfo* o = s_toneVariant[fx & 15]; return o ? (ID3D11PixelShader*)o->self : nullptr; };
        si->noVignette = (si->fx & kFxVignette) ? pick(si->fx & ~kFxVignette) : nullptr;
        si->noColor = (si->fx & kFxColor) ? pick(si->fx & ~kFxColor) : nullptr;
        si->neither = (si->fx & (kFxVignette | kFxColor)) ? pick(si->fx & ~(kFxVignette | kFxColor)) : nullptr; }
}

// ------------------------------------------------------------ device and context hooks
typedef HRESULT (STDMETHODCALLTYPE *CreatePS_t)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, ID3D11PixelShader**);
typedef HRESULT (STDMETHODCALLTYPE *CreateCS_t)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, ID3D11ComputeShader**);
typedef HRESULT (STDMETHODCALLTYPE *CreateDeferred_t)(ID3D11Device*, UINT, ID3D11DeviceContext**);
typedef void (STDMETHODCALLTYPE *PSSetShader_t)(ID3D11DeviceContext*, ID3D11PixelShader*, ID3D11ClassInstance* const*, UINT);
typedef void (STDMETHODCALLTYPE *Draw_t)(ID3D11DeviceContext*, UINT, UINT);
typedef void (STDMETHODCALLTYPE *DrawIndexed_t)(ID3D11DeviceContext*, UINT, UINT, INT);
typedef void (STDMETHODCALLTYPE *DrawInst_t)(ID3D11DeviceContext*, UINT, UINT, UINT, UINT);
typedef void (STDMETHODCALLTYPE *DrawIdxInst_t)(ID3D11DeviceContext*, UINT, UINT, UINT, INT, UINT);
static CreatePS_t o_CreatePS; static CreateCS_t o_CreateCS; static CreateDeferred_t o_CreateDeferred;
static PSSetShader_t o_PSSetShader; static Draw_t o_Draw; static DrawIndexed_t o_DrawIndexed; static DrawInst_t o_DrawInst; static DrawIdxInst_t o_DrawIdxInst;
static ID3D11ShaderResourceView* s_black;
static thread_local ShaderInfo* t_curPS;           // the shader the game set (before any swap)
static volatile LONG s_effectsOn = 0;              // something to do at all (fast path otherwise)

// Temporal anti-aliasing. The game's own is SMAA T2x (the engine's anti-aliasing mode 2, options.cpp): SMAA on every frame,
// the camera nudged between two places, and the frame before blended in. The mod offers it as "SMAA T2x", and its own TAA
// ("TAA") on the same passes: the camera visits sixteen places, SMAA's blend is given no weights (so the frame goes to the
// resolve as drawn), and the mod's resolve keeps its own past frames (below).
// SMAA T2x: Its last pass is the pixel
// shader PS_SmaaResolveReproj (the game's shader pack has it as 1760 bytes; the copy built into Sunset.exe at 0x28b4a30 is
// never used). What it does: current = t5 (point), velocity = t7 (decoded *127.5-63.5, in pixels, cb2[0].xy is the pixel
// size), previous frame = t6 at uv - velocity (bilinear), mask = t8.x; out = lerp(current, previous, 0.5 * (1 -
// max(min(|velocity| / 4, 1), mask))). Two frames with two jitter positions: 2x supersampling when still, plain SMAA once
// anything moves 4 pixels a frame, and the previous frame is never checked against the current one (ghosts where the
// velocity is wrong).
// The mod's resolve (kTaaHlsl, same inputs) keeps the previous frame while moving (up to 16 pixels a frame) because it
// first clips it to the colours around the pixel in the current frame (YCoCg, mean +- 1.25 deviations, inside min/max),
// reads it with a Catmull-Rom filter (sharp in motion, where bilinear blurs) and weights both frames by 1 / (1 + luma)
// (no flicker from very bright pixels). The mod knows TAA is on when that pass ran (TAA Sharpness then).
static const uint64_t kTaaResolveHash = 0xbbeb6c424c6b009aull;
static ID3D11PixelShader* volatile s_taaPS = nullptr; static ID3D11PixelShader* volatile s_taaBetter = nullptr; static volatile LONG s_taaFrame = -100, s_frameNo = 0;
bool TaaActive() { return s_frameNo - s_taaFrame < 3; }
bool NativeTaa() { return cfg.antiAliasing == 4; }       // Anti-aliasing: TAA (the mod's own); 3 is the game's SMAA T2x
static const char* kTaaHlsl =
"#ifndef GAMMA\n#define GAMMA 1.25\n#endif\n"
"#ifndef GSTILL\n#define GSTILL GAMMA\n#endif\n#ifndef GMOVE\n#define GMOVE GAMMA\n#endif\n#ifndef GSPEED\n#define GSPEED 2.0\n#endif\n"
"#ifndef WSTILL\n#define WSTILL 0.92\n#endif\n#ifndef WMOVE\n#define WMOVE 0.75\n#endif\n#ifndef WSPEED\n#define WSPEED 16.0\n#endif\n"
"#ifndef MASKK\n#define MASKK 1.0\n#endif\n#ifndef DILATE\n#define DILATE 0\n#endif\n#ifndef DEBUGVIEW\n#define DEBUGVIEW 0\n#endif\n"
"#ifndef CURF\n#ifdef ACCUM\n#define CURF 1\n#else\n#define CURF 0\n#endif\n#endif\n#ifndef CURSIG\n#define CURSIG 0.6\n#endif\n"
"SamplerState sP:register(s0); SamplerState sL:register(s2);\n"
"Texture2D tCur:register(t5); Texture2D tPrev:register(t6); Texture2D tVel:register(t7); Texture2D tMask:register(t8);\n"
"cbuffer PSMiscCB:register(b2){ float4 g_MiscA; float4 g_MiscB; float4 g_MiscC; float4 g_MiscD; };\n"
"struct I{ float4 p:SV_POSITION; float2 uv:TEXCOORD0; };\n"
"float3 toY(float3 c){ return float3(dot(c,float3(0.25,0.5,0.25)), dot(c,float3(0.5,0,-0.5)), dot(c,float3(-0.25,0.5,-0.25))); }\n"
"float3 toR(float3 c){ return float3(c.x+c.y-c.z, c.x+c.z, c.x-c.y-c.z); }\n"
"float3 Hist(float2 uv, float2 sz){\n"
"  float2 pos=uv*sz; float2 tc=floor(pos-0.5)+0.5; float2 f=pos-tc;\n"
"  float2 w0=f*(-0.5+f*(1.0-0.5*f)), w1=1.0+f*f*(-2.5+1.5*f), w2=f*(0.5+f*(2.0-1.5*f)), w3=f*f*(-0.5+0.5*f);\n"
"  float2 w12=w1+w2; float2 t0=(tc-1)/sz, t3=(tc+2)/sz, t12=(tc+w2/w12)/sz;\n"
"  float a=w12.x*w0.y, b=w0.x*w12.y, c=w12.x*w12.y, d=w3.x*w12.y, e=w12.x*w3.y;\n"
"  float3 r=tPrev.SampleLevel(sL,float2(t12.x,t0.y),0).rgb*a + tPrev.SampleLevel(sL,float2(t0.x,t12.y),0).rgb*b + tPrev.SampleLevel(sL,t12,0).rgb*c\n"
"         + tPrev.SampleLevel(sL,float2(t3.x,t12.y),0).rgb*d + tPrev.SampleLevel(sL,float2(t12.x,t3.y),0).rgb*e;\n"
"  return max(r/(a+b+c+d+e), 0); }\n"
"float2 Vel(float2 uv){ return tVel.SampleLevel(sP,uv,0).xy*127.5-63.5; }\n"
"#ifdef CAMREPROJ\n"
"#ifndef OBJMODE\n#define OBJMODE 0\n#endif\n"
"cbuffer VPCur:register(b0){ float4 c_W2C[4]; float4 c_V2W[4]; float4 c_V2C[4]; float4 c_Skip[15]; float2 c_LDC; };\n"
"cbuffer VPPrev:register(b3){ float4 q_W2C[4]; float4 q_V2W[4]; float4 q_V2C[4]; float4 q_Skip[15]; float2 q_LDC; };\n"
"Texture2D<float> tDepth:register(t9);\n"
"float2 CamPrevUV(float2 uv, float d){\n"
"  float z=c_LDC.y/(c_LDC.x-d); float2 n=float2(uv.x*2.0-1.0, 1.0-uv.y*2.0);\n"
"  float3 vp=float3(n.x/c_V2C[0].x*z, n.y/c_V2C[1].y*z, z);\n"
"  float3 wp=vp.x*c_V2W[0].xyz+vp.y*c_V2W[1].xyz+vp.z*c_V2W[2].xyz+c_V2W[3].xyz;\n"
"  float3 dd=wp-q_V2W[3].xyz; float3 pv=float3(dot(dd,q_V2W[0].xyz), dot(dd,q_V2W[1].xyz), dot(dd,q_V2W[2].xyz));\n"
"  float2 pn=float2(q_V2C[0].x*pv.x, q_V2C[1].y*pv.y)/max(pv.z,1e-4);\n"
"  return float2(pn.x*0.5+0.5, 0.5-pn.y*0.5); }\n"
"#endif\n"
"float3 main(I i):SV_Target{\n"
"  uint W,H; tCur.GetDimensions(W,H); int2 p=int2(i.p.xy); int2 mx=int2(W-1,H-1);\n"
"  float2 v=Vel(i.uv);\n"
"#if DILATE\n"
"  [unroll] for(int dy=-1;dy<=1;dy++) [unroll] for(int dx=-1;dx<=1;dx++){ float2 n=Vel(i.uv+float2(dx,dy)*g_MiscA.xy); if(dot(n,n)>dot(v,v)) v=n; }\n"
"#endif\n"
"#ifdef CAMREPROJ\n"
"  { float2 vc=(i.uv-CamPrevUV(i.uv, tDepth.Load(int3(p,0))))*float2(W,H);\n"
"#if OBJMODE==1\n"
"    v=v+vc;\n"
"#else\n"
"    v=dot(v,v)>0.0004 ? v : vc;\n"
"#endif\n"
"  }\n"
"#endif\n"
"  float2 puv=i.uv-v*g_MiscA.xy; float speed=length(v);\n"
"  float3 yc=toY(tCur.Load(int3(p,0)).rgb); float3 m1=yc, m2=yc*yc, lo=yc, hi=yc; float3 yf=yc; float fw=1.0;\n"
"  [unroll] for(int y=-1;y<=1;y++) [unroll] for(int x=-1;x<=1;x++){ if(x==0&&y==0) continue;\n"
"    float3 s=toY(tCur.Load(int3(clamp(p+int2(x,y),int2(0,0),mx),0)).rgb); m1+=s; m2+=s*s; lo=min(lo,s); hi=max(hi,s);\n"
"#if CURF\n"
"    { float k=exp(-float(x*x+y*y)/(2.0*CURSIG*CURSIG)); yf+=s*k; fw+=k; }\n"
"#endif\n"
"  }\n"
"#if CURF\n"
"  yc=yf/fw;\n"
"#endif\n"
"  float g=lerp(GSTILL,GMOVE,saturate(speed/GSPEED));\n"
"  m1/=9.0; m2/=9.0; float3 sd=sqrt(max(m2-m1*m1,0)); float3 bl=max(lo,m1-sd*g), bh=min(hi,m1+sd*g);\n"
"  float3 h0=toY(Hist(puv,float2(W,H))); float3 h=h0;\n"
"  float3 ctr=0.5*(bh+bl), ext=0.5*(bh-bl)+1e-5, d=h-ctr; float3 u=abs(d/ext); float m=max(u.x,max(u.y,u.z)); if(m>1) h=ctr+d/m;\n"
"  float mask=saturate(tMask.SampleLevel(sL,i.uv,0).x);\n"
"#ifdef ACCUM\n"
"  float w=lerp(WSTILL,WMOVE,saturate(speed/WSPEED))*(1.0-MASKK*mask);\n"
"#else\n"
"  float w=0.5*(1.0-max(saturate(speed/16.0), mask));\n"
"#endif\n"
"  if(any(puv<0.0) || any(puv>1.0)) w=0;\n"
"  float wc=(1.0-w)/(1.0+max(yc.x,0)), wh=w/(1.0+max(h.x,0));\n"
"  float3 o=toR((yc*wc+h*wh)/max(wc+wh,1e-5));\n"
"#if DEBUGVIEW==1\n"
"  o=lerp(toR(yc).ggg*0.6,float3(1,0,0),mask);\n"
"#elif DEBUGVIEW==2\n"
"  o=float3(frac(abs(v.x)*2.0+0.001)>0.01?1:0, saturate(speed/2.0), frac(abs(v.y)*2.0+0.001)>0.01?1:0)*0.8+toR(yc).ggg*0.2;\n"
"#elif DEBUGVIEW==4\n"
"  o=float3(saturate(0.5+v.x/8.0), saturate(0.5+v.y/8.0), 0.5);\n"
"#elif DEBUGVIEW==5\n"
"  o=float3(frac(abs(v.x)*8.0), saturate(speed/4.0), frac(abs(v.y)*8.0));\n"
"#elif DEBUGVIEW==3\n"
"  o=lerp(toR(yc).ggg*0.6,float3(1,1,0),saturate(length(h0-h)*8.0));\n"
"#endif\n"
"  return o; }\n";
// The game marks its characters (t8, the mask) and its own resolve keeps no past frame there, so the hero's edges stayed
// jagged; with motion vectors 256 times finer the mod keeps 80% of the usual past on them (MASKK 0.2).
// The mod's TAA keeps its own picture of the past frames: after the resolve its output is copied to s_hist, and the next
// frame's resolve reads that instead of the game's previous frame (the accumulating variant, ACCUM: 92% of the past
// while still, less while moving, clipped to the current frame's colours a little tighter). Together with the camera's
// sixteen places (gfx.cpp) every pixel holds up to sixteen samples instead of two. The current frame is read through a
// small Gaussian (CURF, sigma 0.6 pixel, over the 3x3 the clip box comes from): one jitter position's stair steps no
// longer go into the past frames as they are. 2.16, measured on six frames in a row of a still view at 4K (wires,
// railings, far buildings): 16 places and the Gaussian 8% less change from frame to frame on edges than 2.15's eight
// places, 92% and sigma 0.6 another 14%. s_hist follows the output's size and format.
static ID3D11PixelShader* volatile s_taaAccum = nullptr;
static ID3D11Texture2D* s_hist; static ID3D11ShaderResourceView* s_histSrv; static UINT s_histW, s_histH; static DXGI_FORMAT s_histFmt;
static volatile LONG s_histFrame = -100; static bool s_histValid = false, s_histBroken = false;
static thread_local bool t_taa;
static ID3D11PixelShader* volatile s_taaAccumNC = nullptr;      // the same without the camera's motion (no depth buffer)
static ID3D11PixelShader* volatile s_t2xCam = nullptr;          // Improved SMAA T2x: the two-frame resolve with the camera's motion
static ID3D11PixelShader* CompileTaa(bool accum, bool cam = true) {
    ID3DBlob *b = nullptr, *e = nullptr; ID3D11PixelShader* ps = nullptr;
    D3D_SHADER_MACRO m[] = { { "ACCUM", "1" }, { "GAMMA", "1.0" }, { cam ? "CAMREPROJ" : "NOCAM", "1" }, { "MASKK", "0.2" }, { nullptr, nullptr } };
    D3D_SHADER_MACRO two[] = { { "CAMREPROJ", "1" }, { nullptr, nullptr } };     // SMAA T2x's two-frame resolve, following the camera
    if (SUCCEEDED(p_Compile(kTaaHlsl, strlen(kTaaHlsl), "taa", accum ? m : cam ? two : nullptr, nullptr, "main", "ps_5_0", 1 << 15 /* O3 */, 0, &b, &e)) && b)
        o_CreatePS(s_dev, b->GetBufferPointer(), b->GetBufferSize(), nullptr, &ps);
    if (!ps) Log("TAA: the mod's %s did not compile%s%s", accum ? "accumulating resolve" : "resolve", e ? ": " : "", e ? (const char*)e->GetBufferPointer() : "");
    if (b) b->Release(); if (e) e->Release();
    return ps;
}
#ifdef SOR_DEV
extern volatile LONG g_taaNew; static bool DevTaa3Compile(const D3D_SHADER_MACRO* m);
static char s_taaDefs[512] = "";
// dev "taadef NAME=VALUE,NAME=VALUE": the accumulating resolve again with these settings (shader macros); "taadef" alone: as built
void DevTaaDefs(const char* defs) {
    snprintf(s_taaDefs, sizeof s_taaDefs, "%s", defs ? defs : "");
    static char buf[512]; snprintf(buf, sizeof buf, "%s", s_taaDefs);
    if (g_taaNew) {      // the 2.16 resolve: only the given macros
        D3D_SHADER_MACRO m[24] = {}; int n = 0;
        for (char* t = strtok(buf, ", "); t && n < 22; t = strtok(nullptr, ", ")) { char* e = strchr(t, '='); if (!e) continue; *e = 0; m[n++] = { t, e + 1 }; }
        if (DevTaa3Compile(m)) { extern volatile LONG g_taaDebugView; g_taaDebugView = strstr(s_taaDefs, "DEBUGVIEW") != nullptr; Log("dev: TAA (2.16) resolve now with \"%s\"", s_taaDefs); }
        return;
    }
    D3D_SHADER_MACRO m[24] = {}; int n = 0; m[n++] = { "ACCUM", "1" }; m[n++] = { "GAMMA", "1.0" }; m[n++] = { "CAMREPROJ", "1" };
    bool mk = strstr(s_taaDefs, "MASKK") != nullptr; if (!mk) m[n++] = { "MASKK", "0.2" };
    for (char* t = strtok(buf, ", "); t && n < 22; t = strtok(nullptr, ", ")) { char* e = strchr(t, '='); if (!e) continue; *e = 0; m[n++] = { t, e + 1 }; }
    m[n] = { nullptr, nullptr };
    ID3DBlob *b = nullptr, *er = nullptr; ID3D11PixelShader* ps = nullptr;
    if (p_Compile && SUCCEEDED(p_Compile(kTaaHlsl, strlen(kTaaHlsl), "taa", m, nullptr, "main", "ps_5_0", 1 << 15, 0, &b, &er)) && b) o_CreatePS(s_dev, b->GetBufferPointer(), b->GetBufferSize(), nullptr, &ps);
    if (ps) { InterlockedExchangePointer((void* volatile*)&s_taaAccum, ps); Log("dev: TAA resolve now with \"%s\"", s_taaDefs); }
    else Log("dev: TAA resolve did not compile: %s", er ? (const char*)er->GetBufferPointer() : "?");
    if (b) b->Release(); if (er) er->Release();
}
static void DevTaaProbe(ID3D11DeviceContext* c) {     // once, at full size: the constant buffers and depth around the resolve
    static bool said = false; if (said) return;
    ID3D11ShaderResourceView* t5 = nullptr; c->PSGetShaderResources(5, 1, &t5); if (!t5) return;
    ID3D11Resource* r5 = nullptr; t5->GetResource(&r5); t5->Release(); ID3D11Texture2D* tx = nullptr; D3D11_TEXTURE2D_DESC td = {};
    if (r5) { if (SUCCEEDED(r5->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&tx)) && tx) { tx->GetDesc(&td); tx->Release(); } r5->Release(); }
    if (td.Width < 640) return; said = true;
    Log("dev: TAA probe on thread %lu (resolve %ux%u, %s context)", GetCurrentThreadId(), td.Width, td.Height, c == s_ctx ? "the immediate" : "a deferred");
    for (int stage = 0; stage < 2; stage++) { ID3D11Buffer* b[6] = {}; if (stage) c->VSGetConstantBuffers(0, 6, b); else c->PSGetConstantBuffers(0, 6, b);
        for (int k = 0; k < 6; k++) if (b[k]) { D3D11_BUFFER_DESC bd; b[k]->GetDesc(&bd); Log("dev:   %s b%d: %u bytes, usage %d", stage ? "VS" : "PS", k, bd.ByteWidth, (int)bd.Usage);
            if (bd.ByteWidth == 736 && c == s_ctx) {   // the per-viewport constants: a copy of them to dev_cb0.bin
                D3D11_BUFFER_DESC sd = bd; sd.Usage = D3D11_USAGE_STAGING; sd.BindFlags = 0; sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ; sd.MiscFlags = 0; ID3D11Buffer* st = nullptr;
                if (SUCCEEDED(s_dev->CreateBuffer(&sd, nullptr, &st)) && st) { s_ctx->CopyResource(st, b[k]); D3D11_MAPPED_SUBRESOURCE m;
                    if (SUCCEEDED(s_ctx->Map(st, 0, D3D11_MAP_READ, 0, &m))) { char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\dev_cb0.bin", ModDir()); if (FILE* f = fopen(p, "wb")) { fwrite(m.pData, 1, 736, f); fclose(f); } s_ctx->Unmap(st, 0); Log("dev:   (written to dev_cb0.bin)"); }
                    st->Release(); } }
            b[k]->Release(); } }
    ID3D11RenderTargetView* rtv = nullptr; ID3D11DepthStencilView* dsv = nullptr; c->OMGetRenderTargets(1, &rtv, &dsv);
    if (dsv) { ID3D11Resource* r = nullptr; dsv->GetResource(&r); ID3D11Texture2D* t = nullptr; D3D11_TEXTURE2D_DESC dd = {};
        if (r && SUCCEEDED(r->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&t)) && t) { t->GetDesc(&dd); t->Release(); } if (r) r->Release();
        Log("dev:   depth bound: %ux%u format %d", dd.Width, dd.Height, (int)dd.Format); dsv->Release(); } else Log("dev:   no depth bound");
    if (rtv) rtv->Release();
}
static void DevTaaInputs(ID3D11DeviceContext* c) {
    DevTaaProbe(c);
    static bool said = false; if (said) return; said = true;
    ID3D11ShaderResourceView* v[4] = {}; c->PSGetShaderResources(5, 4, v);
    for (int k = 0; k < 4; k++) { if (!v[k]) { Log("dev: TAA input t%d: none", k + 5); continue; }
        D3D11_SHADER_RESOURCE_VIEW_DESC sd; v[k]->GetDesc(&sd); ID3D11Resource* r = nullptr; v[k]->GetResource(&r); ID3D11Texture2D* t = nullptr; D3D11_TEXTURE2D_DESC td = {};
        if (r && SUCCEEDED(r->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&t)) && t) { t->GetDesc(&td); t->Release(); }
        if (r) r->Release(); v[k]->Release();
        Log("dev: TAA input t%d: %ux%u, texture format %d, view format %d", k + 5, td.Width, td.Height, (int)td.Format, (int)sd.Format); }
}
#endif
static void MakeTaa3();
static void MakeBetterTaa() {
    if (s_taaBetter || !p_Compile || !o_CreatePS || !s_dev) return;
    if ((s_taaBetter = CompileTaa(false, false))) Log("SMAA T2x: the mod's resolve is ready (history clipped to the current frame, Catmull-Rom, up to 16 pixels of motion)");
    if (s_taaBetter) s_t2xCam = CompileTaa(false, true);
    if (s_taaBetter && (s_taaAccum = CompileTaa(true))) Log("TAA: the mod's own TAA is ready (sixteen samples a pixel, its own past frames)");
    if (s_taaAccum) s_taaAccumNC = CompileTaa(true, false);
    MakeTaa3();
}
// The mod's TAA runs on the engine's SMAA T2x passes but none of SMAA's work: with it ready, SMAA's edge detection and
// blend weight compute passes are not run, its neighbourhood blend is a plain copy of the frame, and T2x's copy of that
// for the next frame is not made (the mod keeps its own past frames). Until then (the shaders compile at start-up),
// SMAA T2x runs as it is.
static bool NativeTaaReady();
// the mod's TAA is in use (sixteen camera places, gfx.cpp; more sharpening)
bool TaaAccumOn() { return NativeTaa() && s_taaBetter && s_taaAccum && !s_histBroken && TaaActive(); }
// the resolve the game's SMAA T2x pass is swapped for: the mod's TAA, or Improved SMAA T2x (or none: the game's own)
static bool NativeTaaReady() { return NativeTaa() && s_taaBetter && s_taaAccum && !s_histBroken; }
// For cutscenes and the clothing menu the game puts its anti-aliasing (0x42aed00) at 1, plain SMAA with no resolve after it,
// and back afterwards (0x199d635 / 0x19a272a, 0x543374 / 0x54488b). SMAA does its own work there; only with SMAA fallback on
// has the mod's SMAA smoothed the frame already.
static bool SmaaWorkNotNeeded();
static bool ModResolve() { return NativeTaa() ? s_taaBetter && s_taaAccum : cfg.antiAliasing == 3 && cfg.betterTaa && s_taaBetter; }
// The camera's own motion. The game's motion vectors hold only what moves by itself (people, cars): its TAA fades out
// whenever the camera moves (gfx.cpp) and back in when it stops, the edges going jagged and smooth again. The mod's
// resolve works the camera's motion out per pixel: the depth buffer gives each pixel's place, the game's per-view
// constants (b0: camera to world, projection, depth constants) where the camera is now, and a copy of the same constants
// from the frame before (made on the GPU right after each resolve, so both belong to the frames drawn) where it was.
static ID3D11Buffer* s_prevCB; static ID3D11Resource* s_depthRes; static ID3D11ShaderResourceView* s_depthSrv;
static volatile LONG s_camOk = 0; static bool s_camBroken = false; static volatile LONG s_prevFrame = -100;
bool TaaKeepOnWhileMoving() { return s_camOk && (NativeTaa() ? s_taaAccum && !s_histBroken : cfg.antiAliasing == 3 && cfg.betterTaa && s_t2xCam); }
static ID3D11ShaderResourceView* DepthSrv(ID3D11DepthStencilView* dsv) {
    if (!dsv || s_camBroken) return nullptr;
    ID3D11Resource* r = nullptr; dsv->GetResource(&r); if (!r) return nullptr;
    if (r == s_depthRes && s_depthSrv) { r->Release(); return s_depthSrv; }
    ID3D11Texture2D* t = nullptr; D3D11_TEXTURE2D_DESC d = {}; if (SUCCEEDED(r->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&t)) && t) { t->GetDesc(&d); t->Release(); }
    DXGI_FORMAT f = d.Format == DXGI_FORMAT_R32G8X24_TYPELESS ? DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS : d.Format == DXGI_FORMAT_R32_TYPELESS ? DXGI_FORMAT_R32_FLOAT :
                    d.Format == DXGI_FORMAT_R24G8_TYPELESS ? DXGI_FORMAT_R24_UNORM_X8_TYPELESS : DXGI_FORMAT_UNKNOWN;
    ID3D11ShaderResourceView* v = nullptr;
    if (f != DXGI_FORMAT_UNKNOWN && (d.BindFlags & D3D11_BIND_SHADER_RESOURCE) && d.SampleDesc.Count == 1) {
        D3D11_SHADER_RESOURCE_VIEW_DESC sd = {}; sd.Format = f; sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; sd.Texture2D.MipLevels = 1;
        if (FAILED(s_dev->CreateShaderResourceView(r, &sd, &v))) v = nullptr;
    }
    if (!v) { Log("TAA: the depth buffer (%ux%u format %d) cannot be read, the camera's motion is not followed", d.Width, d.Height, (int)d.Format); s_camBroken = true; r->Release(); return nullptr; }
    if (s_depthSrv) s_depthSrv->Release(); s_depthSrv = v; s_depthRes = r; r->Release();   // the view keeps the texture
    static int said = 0; if (said++ < 3) Log("TAA: the camera's motion is worked out from the depth buffer (%ux%u)", d.Width, d.Height);
    return v;
}
// Around the resolve's draw. The mod's TAA: its own past frames in for the game's previous frame (once there are some), the
// output copied out for the next frame. Improved SMAA T2x: the game's previous frame stays, the camera's motion is added.
// Both: the depth buffer and the camera's last place for the camera's motion.
#include "taa3.inc"
struct TaaState { ID3D11ShaderResourceView* old6; ID3D11Texture2D* rt; bool swapped, histIn; ID3D11Buffer* b0; ID3D11RenderTargetView* rtv; ID3D11DepthStencilView* dsv;
                  bool cam; ID3D11ShaderResourceView* old9; ID3D11Buffer* old3; Taa3State t3; };
static void TaaBefore(ID3D11DeviceContext* c, TaaState& s) {
    s = {};
#ifdef SOR_DEV
    DevTaaInputs(c);
#endif
    bool native = NativeTaa();
    if (native && Taa3Before(c, s.t3)) return;          // the 2.16 resolve (taa3.inc)
    if (native ? (!s_taaAccum || s_histBroken) : !s_t2xCam) return;
    if (native) {
        ID3D11RenderTargetView* rtv = nullptr; c->OMGetRenderTargets(1, &rtv, nullptr); if (!rtv) return;
        D3D11_RENDER_TARGET_VIEW_DESC rd; rtv->GetDesc(&rd);
        ID3D11Resource* r = nullptr; rtv->GetResource(&r); rtv->Release();
        ID3D11Texture2D* tex = nullptr; if (r) { r->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&tex); r->Release(); }
        if (!tex) return;
        D3D11_TEXTURE2D_DESC d; tex->GetDesc(&d);
        if (d.SampleDesc.Count != 1 || d.ArraySize != 1 || rd.ViewDimension != D3D11_RTV_DIMENSION_TEXTURE2D) { tex->Release(); return; }
        if (!s_hist || s_histW != d.Width || s_histH != d.Height || s_histFmt != d.Format) {
            if (s_histSrv) { s_histSrv->Release(); s_histSrv = nullptr; } if (s_hist) { s_hist->Release(); s_hist = nullptr; }
            D3D11_TEXTURE2D_DESC hd = d; hd.MipLevels = 1; hd.BindFlags = D3D11_BIND_SHADER_RESOURCE; hd.Usage = D3D11_USAGE_DEFAULT; hd.CPUAccessFlags = 0; hd.MiscFlags = 0;
            D3D11_SHADER_RESOURCE_VIEW_DESC sd = {}; sd.Format = rd.Format; sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; sd.Texture2D.MipLevels = 1;
            if (FAILED(s_dev->CreateTexture2D(&hd, nullptr, &s_hist)) || FAILED(s_dev->CreateShaderResourceView(s_hist, &sd, &s_histSrv))) {
                if (s_hist) { s_hist->Release(); s_hist = nullptr; } s_histBroken = true; tex->Release(); Log("TAA: no room for the past frames (%ux%u format %d), SMAA T2x's two-frame resolve stays", d.Width, d.Height, (int)d.Format); return; }
            s_histW = d.Width; s_histH = d.Height; s_histFmt = d.Format; s_histValid = false;
            Log("TAA: past frames kept at %ux%u (format %d)", d.Width, d.Height, (int)d.Format);
        }
        s.rt = tex;
    }
    // the game's per-view constants (b0) and its depth buffer, for the camera's motion
    if (!s_camBroken) {
        c->PSGetConstantBuffers(0, 1, &s.b0);
        D3D11_BUFFER_DESC bd = {}; if (s.b0) s.b0->GetDesc(&bd);
        if (!s.b0 || bd.ByteWidth != 736) { if (s.b0) { s.b0->Release(); s.b0 = nullptr; } }
        else if (!s_prevCB) { D3D11_BUFFER_DESC nd = {}; nd.ByteWidth = 736; nd.Usage = D3D11_USAGE_DEFAULT; nd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            if (FAILED(s_dev->CreateBuffer(&nd, nullptr, &s_prevCB))) { s_prevCB = nullptr; s_camBroken = true; Log("TAA: no room for the camera's last place"); } }
    }
    // a frame skipped (a menu, a load): start again from this one
    bool past = native ? s_histValid && s_frameNo - s_histFrame <= 2 : s_frameNo - s_prevFrame <= 2;
    if (past && s.b0 && s_prevCB) {
        c->OMGetRenderTargets(1, &s.rtv, &s.dsv);
        if (ID3D11ShaderResourceView* dv = DepthSrv(s.dsv)) {
            c->OMSetRenderTargets(1, &s.rtv, nullptr);                // read the depth buffer, not draw into it
            c->PSGetShaderResources(9, 1, &s.old9); c->PSSetShaderResources(9, 1, &dv);
            c->PSGetConstantBuffers(3, 1, &s.old3); c->PSSetConstantBuffers(3, 1, &s_prevCB);
            s.cam = true;
        } else { if (s.rtv) { s.rtv->Release(); s.rtv = nullptr; } if (s.dsv) { s.dsv->Release(); s.dsv = nullptr; } if (native) past = false; }
    } else if (native && past && !s_camBroken) past = false;          // no camera motion this time: the two-frame resolve
    ID3D11PixelShader* ps = native ? (s.cam ? s_taaAccum : s_taaAccumNC) : (s.cam ? s_t2xCam : nullptr);
    if (past && ps) {
        if (native) { c->PSGetShaderResources(6, 1, &s.old6); c->PSSetShaderResources(6, 1, &s_histSrv); s.histIn = true; }
        o_PSSetShader(c, ps, nullptr, 0); s.swapped = true; GtBegin(c, 0);
    } else if (native) {     // no past frames yet (the first frame, after a menu or a load): SMAA T2x's copy of the last frame is not made any more, so this frame stands in for it
        ID3D11ShaderResourceView* cur = nullptr; c->PSGetShaderResources(5, 1, &cur);
        if (cur) { c->PSGetShaderResources(6, 1, &s.old6); c->PSSetShaderResources(6, 1, &cur); cur->Release(); s.histIn = true; }
    }
}
static volatile LONG s_resolvedSince = 0;     // the resolve ran after the last blend (see s_applyOut)
static void TaaAfter(ID3D11DeviceContext* c, TaaState& s) {
    s_resolvedSince = 1;
    if (s.t3.on) { Taa3After(c, s.t3); return; }
    if (s.histIn) { c->PSSetShaderResources(6, 1, &s.old6); if (s.old6) s.old6->Release(); }
    if (s.swapped) { GtEnd(c, 0); o_PSSetShader(c, s_taaBetter, nullptr, 0); }
    if (s.cam) {
        c->PSSetShaderResources(9, 1, &s.old9); if (s.old9) s.old9->Release();
        c->PSSetConstantBuffers(3, 1, &s.old3); if (s.old3) s.old3->Release();
        c->OMSetRenderTargets(1, &s.rtv, s.dsv);
        if (!s_camOk) { InterlockedExchange(&s_camOk, 1); Log("%s: on while the camera moves (the camera's motion followed per pixel)", NativeTaa() ? "TAA" : "SMAA T2x"); }
    }
    if (s.rtv) s.rtv->Release(); if (s.dsv) s.dsv->Release();
    if (s.b0) { c->CopyResource(s_prevCB, s.b0); s.b0->Release(); s_prevFrame = s_frameNo; }    // where the camera is now, for the next frame
    if (s.rt) { c->CopyResource(s_hist, s.rt); s.rt->Release(); s_histValid = true; s_histFrame = s_frameNo; }
}
#ifdef SOR_DEV
static void DevDumpShader(const void* code, size_t n, uint64_t hash);
#endif
bool StutterShaderReuse(BYTE, const void*, SIZE_T, void*, void**); void StutterShaderMade(BYTE, const void*, SIZE_T, void*);
void* StutterCreateBegin(); void StutterCreateEnd(void*); void StutterFrame(); void StutterHookDevice(ID3D11Device*, ID3D11DeviceContext*); void UiQualityReport();
static HRESULT STDMETHODCALLTYPE Hook_CreatePS(ID3D11Device* d, const void* code, SIZE_T n, ID3D11ClassLinkage* l, ID3D11PixelShader** out) {
    if (StutterShaderReuse(2, code, n, l, (void**)out)) return S_OK;          // the SSD stutter fix's shader cache: made already
    HRESULT h = o_CreatePS(d, code, n, l, out);
    if (SUCCEEDED(h)) StutterShaderMade(2, code, n, l);
    if (SUCCEEDED(h) && out && *out && code) {
        ShaderInfo* si = Classify(code, n, "PS");
        if (si->hash == kTaaResolveHash) { s_taaPS = *out; Log("TAA: the game's temporal anti-aliasing pass (SMAA T2x resolve) is loaded"); MakeBetterTaa(); }
#ifdef SOR_DEV
        if (si->hash == 0x55158fa6748e6293ull || si->hash == 0x0cfb5b4e6d27675aull || si->hash == 0xe58974e2c55477aeull) DevDumpShader(code, n, si->hash);
#endif
        AcquireSRWLockExclusive(&s_lock);
        si->self = *out; s_ps[*out] = si; InterlockedIncrement(&s_psGen);
        if (*out == s_taaPS && si->hash != kTaaResolveHash) s_taaPS = nullptr;     // a new shader where the game's resolve was
        if (si->kind == kToneMap) { s_tones.push_back(si); if (!s_toneVariant[si->fx & 15]) { s_toneVariant[si->fx & 15] = si; s_toneVariants++; } s_found[0]++; LinkVariants(); }
        if (si->dirtSlot >= 0) s_found[1]++; if (si->flareSlot >= 0 || si->kind == kSunFlare) s_found[2]++; if (si->kind == kOutline) s_found[3]++; if (si->fx & kFxGrain) s_found[4]++;
        ReleaseSRWLockExclusive(&s_lock);
    }
    return h;
}
// ------------------------------------------------------------ depth of field: the green glow / green flicker
// Depth of field is a chain of compute shaders that write g_DofOutput / g_DofNghOutput. When one of them produces a
// value that is not a number (a division by zero on some drivers: PCGamingWiki's "green glow and green flickering with
// depth of field"), the blur spreads it and the tone map turns it into green blocks. After each of these passes the mod
// replaces any such value with the average of its good neighbours (it costs one copy of a small picture and one tiny pass).
static std::unordered_map<void*, int> s_dofCS;          // compute shader -> the UAV slot it writes its output to
static void* volatile s_curCS = nullptr; static volatile int s_curDofSlot = -1;
// SMAA's compute passes (anti-aliasing SMAA, and SMAA T2x's first passes): edge detection (Dispatch), the size of its
// edge list for the next pass (CS_ResolveAppendBufferSize, one thread group, right after it) and blend weights
// (DispatchIndirect, that size). The mod's TAA does not run them.
static const uint64_t kSmaaEdgeCS = 0x5107caaf5a4e3e04ull, kSmaaBlendCS = 0xe1b432fc37426d9full, kAppendSizeCS = 0x1422cd297e504a94ull;
static void* volatile s_smaaEdgeCS = nullptr; static void* volatile s_smaaBlendCS = nullptr; static void* volatile s_appendSizeCS = nullptr;
static volatile LONG s_smaaSkipped = 0; static bool s_edgeSkipped = false;
static volatile LONG s_dofCleaned = 0;
static void ClassifyCS(const void* code, size_t n, void* cs) {
    ID3D11ShaderReflection* r = nullptr;
    if (!p_Reflect || FAILED(p_Reflect(code, n, kIIDReflect, (void**)&r)) || !r) return;
    D3D11_SHADER_DESC d; r->GetDesc(&d);
    for (UINT i = 0; i < d.BoundResources; i++) { D3D11_SHADER_INPUT_BIND_DESC b; if (FAILED(r->GetResourceBindingDesc(i, &b))) continue;
        if (b.Type == D3D_SIT_UAV_RWTYPED && b.Dimension == D3D_SRV_DIMENSION_TEXTURE2D && (!strcmp(b.Name, "g_DofOutput") || !strcmp(b.Name, "g_DofNghOutput"))) {
            AcquireSRWLockExclusive(&s_lock); s_dofCS[cs] = (int)b.BindPoint; ReleaseSRWLockExclusive(&s_lock); break; } }
    r->Release();
}
#ifdef SOR_DEV
// Developer: the SSAO passes' sizes (dispatches of the SSAO compute shaders, by their hashes in the shader list).
static std::unordered_map<void*, int> s_ssaoCS; static thread_local int t_ssao = -1;
static const uint64_t kSsaoHash[6] = { 0x95b2bcc3e3a2653full, 0xb48910a5ac909a3full, 0xa19e2b4670a6db54ull, 0x9ab289263549daf3ull, 0xd350857eec02f397ull, 0x0485da4179feec2aull };
static const char* kSsaoName[6] = { "depth downsample", "generate", "generate interleaved", "blur combine", "upsample", "upsample combine" };
// Developer: the game's SMAA (Anti-aliasing: SMAA, compute shaders). Its edge and blend weight passes are disassembled to
// dev_shader_<hash>.txt when made; "smaatrace" logs the passes from the next edge pass on: each shader with the textures
// it reads (t) and writes (u, o), their sizes and formats.
static std::unordered_map<void*, uint64_t> s_csHash;
volatile LONG g_devSmaaTrace = 0; static volatile LONG s_traceLeft = 0;
// "drawtrace N": the next frame's first N draws and dispatches, as the SMAA trace logs them (with the blend state);
// "skipps h,h,...": draws with these pixel shaders (hashes) are not drawn, to find which draws make an effect
volatile LONG g_devTraceArm = 0;
static uint64_t s_devSkip[48]; static volatile LONG s_devSkipN = 0;
// "pshist <name>": the next frame's pixel shaders and how many draws each made, on one line (frames with and without an
// effect on screen, compared, show which shaders draw it)
static volatile LONG s_histArm = 0, s_histOn = 0; static std::unordered_map<uint64_t, int> s_psHist; static SRWLOCK s_histLock = SRWLOCK_INIT; static char s_histName[32];
void DevPsHist(const char* name) { snprintf(s_histName, sizeof s_histName, "%s", name ? name : "-"); InterlockedExchange(&s_histArm, 1); D3DSettingsChanged(); }
static void DevPsHistFrame() {
    if (s_histOn) {
        AcquireSRWLockExclusive(&s_histLock); std::vector<std::pair<uint64_t, int>> v(s_psHist.begin(), s_psHist.end()); s_psHist.clear(); ReleaseSRWLockExclusive(&s_histLock);
        std::sort(v.begin(), v.end()); std::string line; char b[40]; int draws = 0;
        for (auto& e : v) { snprintf(b, sizeof b, " %016llx:%d", (unsigned long long)e.first, e.second); line += b; draws += e.second; }
        Log("dev: pshist %s: %d draws, %d shaders:%s", s_histName, draws, (int)v.size(), line.c_str());
        InterlockedExchange(&s_histOn, 0); D3DSettingsChanged();
    }
    if (s_histArm) { InterlockedExchange(&s_histArm, 0); AcquireSRWLockExclusive(&s_histLock); s_psHist.clear(); ReleaseSRWLockExclusive(&s_histLock); InterlockedExchange(&s_histOn, 1); }
}
static bool DevSkipped(uint64_t h) { for (LONG i = 0; i < s_devSkipN; i++) if (s_devSkip[i] == h) return true; return false; }
void DevSkipPS(const char* list) {
    LONG n = 0; char buf[1200]; snprintf(buf, sizeof buf, "%s", list ? list : "");
    for (char* t = strtok(buf, ", "); t && n < 48; t = strtok(nullptr, ", ")) s_devSkip[n++] = strtoull(t, nullptr, 16);
    InterlockedExchange(&s_devSkipN, n); Log("dev: %ld pixel shaders skipped", n); D3DSettingsChanged();
}
static void DevDumpShader(const void* code, size_t n, uint64_t hash) {
    typedef HRESULT (WINAPI *Dis_t)(LPCVOID, SIZE_T, UINT, LPCSTR, ID3DBlob**);
    static Dis_t dis = nullptr; if (!dis) if (HMODULE m = LoadLibraryA("d3dcompiler_47.dll")) dis = (Dis_t)GetProcAddress(m, "D3DDisassemble");
    ID3DBlob* b = nullptr; if (!dis || FAILED(dis(code, n, 0, nullptr, &b)) || !b) { Log("dev: shader %016llx: no disassembly", (unsigned long long)hash); return; }
    char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\dev_shader_%016llx.txt", ModDir(), (unsigned long long)hash);
    if (FILE* f = fopen(p, "wb")) { fwrite(b->GetBufferPointer(), 1, b->GetBufferSize(), f); fclose(f); }
    b->Release(); Log("dev: shader %016llx disassembled", (unsigned long long)hash);
}
static int DevViewText(ID3D11View* v, int vf, char* o, int cap) {
    if (cap <= 1) return 0; ID3D11Resource* r = nullptr; v->GetResource(&r); if (!r) return snprintf(o, cap, "?");
    D3D11_RESOURCE_DIMENSION dim; r->GetType(&dim); int k;
    if (dim == D3D11_RESOURCE_DIMENSION_TEXTURE2D) { D3D11_TEXTURE2D_DESC d; ((ID3D11Texture2D*)r)->GetDesc(&d); k = snprintf(o, cap, "%ux%u f%d v%d m%u%s #%04x", d.Width, d.Height, (int)d.Format, vf, d.MipLevels, d.SampleDesc.Count > 1 ? " msaa" : "", (unsigned)(((uintptr_t)r >> 4) & 0xffff)); }
    else if (dim == D3D11_RESOURCE_DIMENSION_BUFFER) { D3D11_BUFFER_DESC d; ((ID3D11Buffer*)r)->GetDesc(&d); k = snprintf(o, cap, "buffer %u", d.ByteWidth); }
    else k = snprintf(o, cap, "dim %d", (int)dim);
    r->Release(); return k < 0 ? 0 : k < cap ? k : cap - 1;
}
static void DevTrace(ID3D11DeviceContext* c, bool cs, UINT a, UINT b, UINT d) {
    char line[2000]; int k = 0, cap = sizeof line; uint64_t hash = 0; int kind = -1;
    if (cs) { ID3D11ComputeShader* sh = nullptr; c->CSGetShader(&sh, nullptr, nullptr); if (sh) { AcquireSRWLockShared(&s_lock); auto it = s_csHash.find(sh); if (it != s_csHash.end()) hash = it->second; ReleaseSRWLockShared(&s_lock); sh->Release(); } }
    else { ID3D11PixelShader* sh = nullptr; c->PSGetShader(&sh, nullptr, nullptr); if (sh) { AcquireSRWLockShared(&s_lock); auto it = s_ps.find(sh); if (it != s_ps.end()) { hash = it->second->hash; kind = it->second->kind; } ReleaseSRWLockShared(&s_lock); sh->Release(); } }
    k += snprintf(line + k, cap - k, "dev: trace %s %016llx%s (%u %u %u)", cs ? "CS" : "PS", (unsigned long long)hash, kind == kToneMap ? " tone map" : "", a, b, d);
    ID3D11ShaderResourceView* sr[12] = {}; if (cs) c->CSGetShaderResources(0, 12, sr); else c->PSGetShaderResources(0, 12, sr);
    for (int i = 0; i < 12; i++) if (sr[i]) { D3D11_SHADER_RESOURCE_VIEW_DESC vd; sr[i]->GetDesc(&vd); k += snprintf(line + k, cap - k, "  t%d=", i); if (k < cap) k += DevViewText(sr[i], (int)vd.Format, line + k, cap - k); sr[i]->Release(); }
    if (cs) { ID3D11UnorderedAccessView* u[4] = {}; c->CSGetUnorderedAccessViews(0, 4, u);
        for (int i = 0; i < 4; i++) if (u[i]) { D3D11_UNORDERED_ACCESS_VIEW_DESC vd; u[i]->GetDesc(&vd); k += snprintf(line + k, cap - k, "  u%d=", i); if (k < cap) k += DevViewText(u[i], (int)vd.Format, line + k, cap - k); u[i]->Release(); } }
    else { ID3D11BlendState* bs = nullptr; float bf[4]; UINT sm = 0; c->OMGetBlendState(&bs, bf, &sm);
        if (bs) { D3D11_BLEND_DESC bd; bs->GetDesc(&bd); k += snprintf(line + k, cap - k, "  blend %d:%d/%d", (int)bd.RenderTarget[0].BlendEnable, (int)bd.RenderTarget[0].SrcBlend, (int)bd.RenderTarget[0].DestBlend); bs->Release(); }
        ID3D11RenderTargetView* o[4] = {}; c->OMGetRenderTargets(4, o, nullptr);
        for (int i = 0; i < 4; i++) if (o[i]) { D3D11_RENDER_TARGET_VIEW_DESC vd; o[i]->GetDesc(&vd); k += snprintf(line + k, cap - k, "  o%d=", i); if (k < cap) k += DevViewText(o[i], (int)vd.Format, line + k, cap - k); o[i]->Release(); } }
    Log("%s", line);
}
#endif
static void CsMade(void* cs) {      // a new compute shader at this address: what the mod knew about the address goes
    if (s_smaaEdgeCS == cs) s_smaaEdgeCS = nullptr; if (s_smaaBlendCS == cs) s_smaaBlendCS = nullptr; if (s_appendSizeCS == cs) s_appendSizeCS = nullptr;
    AcquireSRWLockExclusive(&s_lock); s_dofCS.erase(cs); ReleaseSRWLockExclusive(&s_lock);
}
static HRESULT STDMETHODCALLTYPE Hook_CreateCS(ID3D11Device* d, const void* code, SIZE_T n, ID3D11ClassLinkage* l, ID3D11ComputeShader** out) {
    if (StutterShaderReuse(3, code, n, l, (void**)out)) return S_OK;
    HRESULT h = o_CreateCS(d, code, n, l, out);
    if (SUCCEEDED(h)) StutterShaderMade(3, code, n, l);
    if (SUCCEEDED(h) && out && *out && code) { ShaderInfo* si = Classify(code, n, "CS");
        // a new shader can get the address of one the game let go: whatever the mod knew about that address goes
        // (2.17: the depth of field clean-up or the skipped SMAA passes could follow a different shader there)
        CsMade(*out);
        if (si->hash == kSmaaEdgeCS) s_smaaEdgeCS = *out; else if (si->hash == kSmaaBlendCS) s_smaaBlendCS = *out; else if (si->hash == kAppendSizeCS) s_appendSizeCS = *out;
#ifdef SOR_DEV
        for (int i = 0; i < 6; i++) if (si->hash == kSsaoHash[i]) { AcquireSRWLockExclusive(&s_lock); s_ssaoCS[*out] = i; ReleaseSRWLockExclusive(&s_lock); }
        AcquireSRWLockExclusive(&s_lock); s_csHash[*out] = si->hash; ReleaseSRWLockExclusive(&s_lock);
        if (si->hash == kSmaaEdgeCS || si->hash == kSmaaBlendCS) DevDumpShader(code, n, si->hash);
#endif
        delete si; ClassifyCS(code, n, *out); }
    return h;
}
typedef void (STDMETHODCALLTYPE *CSSetShader_t)(ID3D11DeviceContext*, ID3D11ComputeShader*, ID3D11ClassInstance* const*, UINT);
typedef void (STDMETHODCALLTYPE *Dispatch_t)(ID3D11DeviceContext*, UINT, UINT, UINT);
static CSSetShader_t o_CSSetShader; static Dispatch_t o_Dispatch;
static void STDMETHODCALLTYPE Hook_CSSetShader(ID3D11DeviceContext* c, ID3D11ComputeShader* cs, ID3D11ClassInstance* const* ci, UINT n) {
    PERF(kPfCSSet); int slot = -1;
    if (cs && !s_dofCS.empty()) { AcquireSRWLockShared(&s_lock); auto it = s_dofCS.find(cs); if (it != s_dofCS.end()) slot = it->second; ReleaseSRWLockShared(&s_lock); }
    s_curCS = cs; s_curDofSlot = slot;
#ifdef SOR_DEV
    t_ssao = -1; if (cs && !s_ssaoCS.empty()) { AcquireSRWLockShared(&s_lock); auto it = s_ssaoCS.find(cs); if (it != s_ssaoCS.end()) t_ssao = it->second; ReleaseSRWLockShared(&s_lock); }
#endif
    ORIG(o_CSSetShader(c, cs, ci, n));
}
static ID3D11ComputeShader* s_cleanCS; static ID3D11ComputeShader* s_poisonCS; static bool s_cleanBroken = false;
static ID3D11Texture2D* s_dofCopy; static D3D11_TEXTURE2D_DESC s_dofCopyDesc;
// The eight neighbours are written out one by one, with no loop and no branch inside: Wine's shader compiler (Proton,
// Steam Deck) cannot unroll a loop that has an "if" in it (E5032), and a bad neighbour is masked out bit by bit
// (anything times zero would still be "not a number").
static const char kCleanHlsl[] =
    "Texture2D<float4> src : register(t0); RWTexture2D<float4> dst : register(u0);\n"
    "bool Bad(float4 v) { return any((asuint(v) & 0x7f800000) == 0x7f800000); }\n"
    "#define ADD(dx, dy) { float4 q = src[clamp(c + int2(dx, dy), int2(0, 0), hi)]; uint m = Bad(q) ? 0u : 0xffffffffu; s += asfloat(asuint(q) & m); n += (float)(m & 1u); }\n"
    "[numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID) {\n"
    "  uint w, h; src.GetDimensions(w, h); if (id.x >= w || id.y >= h) return;\n"
    "  float4 v = src[id.xy]; if (!Bad(v)) return;\n"
    "  int2 c = int2(id.xy), hi = int2(w - 1, h - 1); float4 s = float4(0, 0, 0, 0); float n = 0;\n"
    "  ADD(-1, -1) ADD(0, -1) ADD(1, -1) ADD(-1, 0) ADD(1, 0) ADD(-1, 1) ADD(0, 1) ADD(1, 1)\n"
    "  dst[id.xy] = n > 0 ? s / n : float4(0, 0, 0, 0); }\n";
static const char kPoisonHlsl[] =       // developer test: a square of values that are not numbers
    "RWTexture2D<float4> dst : register(u0);\n"
    "[numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID) { uint w, h; dst.GetDimensions(w, h);\n"
    "  uint2 p = uint2(w / 2 - 24, h / 2 - 24) + id.xy; if (p.x < w && p.y < h) dst[p] = asfloat(0x7fc00000); }\n";
static ID3D11ComputeShader* CompileCS(ID3D11Device* d, const char* src, const char* what) {
    ID3DBlob* b = nullptr; ID3DBlob* e = nullptr; ID3D11ComputeShader* cs = nullptr;
    if (SUCCEEDED(D3DCompile(src, strlen(src), what, nullptr, nullptr, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &b, &e)) && b)
        o_CreateCS ? o_CreateCS(d, b->GetBufferPointer(), b->GetBufferSize(), nullptr, &cs) : d->CreateComputeShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &cs);
    else Log("Depth of field fix: the %s pass did not compile%s%s", what, e ? ": " : "", e ? (const char*)e->GetBufferPointer() : "");
    if (b) b->Release(); if (e) e->Release(); return cs;
}
static void CleanDof(ID3D11DeviceContext* c, int slot) {
    if (s_cleanBroken) return;
    ID3D11UnorderedAccessView* uav = nullptr; c->CSGetUnorderedAccessViews(slot, 1, &uav); if (!uav) return;
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud; uav->GetDesc(&ud);
    ID3D11Resource* res = nullptr; uav->GetResource(&res); ID3D11Texture2D* tex = nullptr;
    if (ud.ViewDimension != D3D11_UAV_DIMENSION_TEXTURE2D || !res || FAILED(res->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&tex))) { if (res) res->Release(); uav->Release(); return; }
    ID3D11Device* dev = nullptr; c->GetDevice(&dev);
    if (!s_cleanCS) { s_cleanCS = CompileCS(dev, kCleanHlsl, "clean-up"); if (!s_cleanCS) s_cleanBroken = true; else Log("Depth of field fix: ready"); }
#ifdef SOR_DEV
    if (cfg.fixDofGreen >= 2 && !s_poisonCS) s_poisonCS = CompileCS(dev, kPoisonHlsl, "test");
#endif
    D3D11_TEXTURE2D_DESC td; tex->GetDesc(&td); UINT mip = ud.Texture2D.MipSlice;
    UINT w = td.Width >> mip, h = td.Height >> mip; if (!w) w = 1; if (!h) h = 1;
    if (s_cleanCS && (!s_dofCopy || s_dofCopyDesc.Width != w || s_dofCopyDesc.Height != h || s_dofCopyDesc.Format != td.Format)) {
        if (s_dofCopy) { s_dofCopy->Release(); s_dofCopy = nullptr; }
        D3D11_TEXTURE2D_DESC cd = {}; cd.Width = w; cd.Height = h; cd.MipLevels = 1; cd.ArraySize = 1; cd.Format = td.Format; cd.SampleDesc.Count = 1;
        cd.Usage = D3D11_USAGE_DEFAULT; cd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(dev->CreateTexture2D(&cd, nullptr, &s_dofCopy))) { s_dofCopy = nullptr; s_cleanBroken = true; Log("Depth of field fix: no copy of format %d", (int)td.Format); }
        else s_dofCopyDesc = cd;
    }
    ID3D11ShaderResourceView* srv = nullptr;
    if (s_dofCopy && !s_cleanBroken) {
        D3D11_SHADER_RESOURCE_VIEW_DESC sd = {}; sd.Format = ud.Format; sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; sd.Texture2D.MipLevels = 1;
        if (FAILED(dev->CreateShaderResourceView(s_dofCopy, &sd, &srv))) { srv = nullptr; s_cleanBroken = true; Log("Depth of field fix: no view of format %d", (int)ud.Format); }
    }
    if (srv) {
        // the game's compute state, put back afterwards
        ID3D11ComputeShader* gcs = nullptr; ID3D11ClassInstance* gci[8]; UINT gn = 8; c->CSGetShader(&gcs, gci, &gn);
        ID3D11ShaderResourceView* gsrv = nullptr; c->CSGetShaderResources(0, 1, &gsrv);
        ID3D11UnorderedAccessView* gu0 = nullptr; c->CSGetUnorderedAccessViews(0, 1, &gu0);
        UINT keep = (UINT)-1;
        ID3D11ShaderResourceView* none = nullptr; ID3D11UnorderedAccessView* noneU = nullptr;
        if (slot != 0) c->CSSetUnorderedAccessViews(slot, 1, &noneU, &keep);
#ifdef SOR_DEV
        if (cfg.fixDofGreen >= 2 && s_poisonCS) { o_CSSetShader(c, s_poisonCS, nullptr, 0); c->CSSetUnorderedAccessViews(0, 1, &uav, &keep); o_Dispatch(c, 6, 6, 1); }
        if (cfg.fixDofGreen == 3) goto restore;     // the poison only: shows what the fix prevents
#endif
        c->CopySubresourceRegion(s_dofCopy, 0, 0, 0, 0, tex, D3D11CalcSubresource(mip, 0, td.MipLevels), nullptr);
        o_CSSetShader(c, s_cleanCS, nullptr, 0);
        c->CSSetShaderResources(0, 1, &srv); c->CSSetUnorderedAccessViews(0, 1, &uav, &keep);
        o_Dispatch(c, (w + 7) / 8, (h + 7) / 8, 1);
        InterlockedIncrement(&s_dofCleaned);
#ifdef SOR_DEV
    restore:
#endif
        c->CSSetShaderResources(0, 1, &none); c->CSSetUnorderedAccessViews(0, 1, &noneU, &keep);
        o_CSSetShader(c, gcs, gn ? gci : nullptr, gn); c->CSSetShaderResources(0, 1, &gsrv); c->CSSetUnorderedAccessViews(0, 1, &gu0, &keep);
        if (slot != 0) c->CSSetUnorderedAccessViews(slot, 1, &uav, &keep);
        if (gcs) gcs->Release(); for (UINT i = 0; i < gn; i++) if (gci[i]) gci[i]->Release(); if (gsrv) gsrv->Release(); if (gu0) gu0->Release();
        srv->Release();
    }
    dev->Release(); tex->Release(); res->Release(); uav->Release();
}
#ifdef SOR_DEV
// Developer: what a texture holds (a copy read back): per channel the mean and how many texels are not 0.
static void DevTexStats(ID3D11DeviceContext* c, const char* what, ID3D11View* v) {
    if (!v) { Log("dev: smaa %s: none bound", what); return; }
    ID3D11Resource* r = nullptr; v->GetResource(&r); ID3D11Texture2D* t = nullptr; if (r) { r->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&t); r->Release(); }
    if (!t) { Log("dev: smaa %s: not a texture", what); return; }
    D3D11_TEXTURE2D_DESC d; t->GetDesc(&d); D3D11_TEXTURE2D_DESC sd = d; sd.MipLevels = 1; sd.ArraySize = 1; sd.Usage = D3D11_USAGE_STAGING; sd.BindFlags = 0; sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ; sd.MiscFlags = 0;
    ID3D11Texture2D* st = nullptr; ID3D11Device* dev = nullptr; c->GetDevice(&dev);
    int bpp = d.Format == DXGI_FORMAT_R8G8_UNORM ? 2 : d.Format == DXGI_FORMAT_R8_UNORM ? 1 : (d.Format == DXGI_FORMAT_R8G8B8A8_UNORM || d.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS || d.Format == DXGI_FORMAT_B8G8R8A8_UNORM) ? 4 : 0;
    if (bpp && dev && SUCCEEDED(dev->CreateTexture2D(&sd, nullptr, &st))) {
        c->CopySubresourceRegion(st, 0, 0, 0, 0, t, 0, nullptr); D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(c->Map(st, 0, D3D11_MAP_READ, 0, &m))) {
            double sum[4] = {}; long long nz[4] = {}; 
            for (UINT y = 0; y < d.Height; y++) { const uint8_t* row = (const uint8_t*)m.pData + (size_t)y * m.RowPitch;
                for (UINT x = 0; x < d.Width; x++) for (int k = 0; k < bpp; k++) { uint8_t b = row[x * bpp + k]; sum[k] += b; if (b) nz[k]++; } }
            double n = (double)d.Width * d.Height;
            Log("dev: smaa %s: %ux%u format %d: mean %.2f %.2f %.2f %.2f, not 0: %.3f%% %.3f%% %.3f%% %.3f%%", what, d.Width, d.Height, (int)d.Format,
                sum[0] / n, sum[1] / n, sum[2] / n, sum[3] / n, nz[0] * 100 / n, nz[1] * 100 / n, nz[2] * 100 / n, nz[3] * 100 / n);
            c->Unmap(st, 0);
        }
        st->Release();
    } else Log("dev: smaa %s: %ux%u format %d (not read)", what, d.Width, d.Height, (int)d.Format);
    if (dev) dev->Release(); t->Release();
}
volatile LONG g_devSmaaStats = 0;
static void DevDispatchIndirect(ID3D11DeviceContext* c, UINT off) {
    if (s_traceLeft > 0) { InterlockedDecrement(&s_traceLeft); DevTrace(c, true, 0xffffffff, off, 0); }
    if (g_devSmaaStats && s_curCS) { uint64_t hh = 0; AcquireSRWLockShared(&s_lock); auto it = s_csHash.find((void*)s_curCS); if (it != s_csHash.end()) hh = it->second; ReleaseSRWLockShared(&s_lock);
        if (hh == kSmaaBlendCS) { InterlockedExchange(&g_devSmaaStats, 0);
            ID3D11ShaderResourceView* sr[3] = {}; c->CSGetShaderResources(5, 3, sr); ID3D11UnorderedAccessView* u = nullptr; c->CSGetUnorderedAccessViews(1, 1, &u);
            DevTexStats(c, "edges (t5)", sr[0]); DevTexStats(c, "area texture (t6)", sr[1]); DevTexStats(c, "search texture (t7)", sr[2]); DevTexStats(c, "blend weights (u1, after)", u);
            for (auto* x : sr) if (x) x->Release(); if (u) u->Release(); } }
}
#endif
static bool SkipSmaaCS(void* cs) {
    // the edge list's size is a pass other effects could use too: only the one right after a skipped edge pass
    bool afterEdge = s_edgeSkipped; s_edgeSkipped = false;
    if (!cs || !SmaaWorkNotNeeded()) return false;
    if (cs == s_appendSizeCS) return afterEdge;
    if (cs != s_smaaEdgeCS && cs != s_smaaBlendCS) return false;
    if (cs == s_smaaEdgeCS) s_edgeSkipped = true;
    if (InterlockedIncrement(&s_smaaSkipped) == 1) Log("TAA: SMAA's edge detection, edge list and blend weight passes are not run");
    return true;
}
typedef void (STDMETHODCALLTYPE *DispatchIndirect_t)(ID3D11DeviceContext*, ID3D11Buffer*, UINT);
static DispatchIndirect_t o_DispatchIndirect;
static void STDMETHODCALLTYPE Hook_DispatchIndirect(ID3D11DeviceContext* c, ID3D11Buffer* b, UINT off) {
    if (SkipSmaaCS(s_curCS)) return;
    o_DispatchIndirect(c, b, off);
#ifdef SOR_DEV
    DevDispatchIndirect(c, off);
#endif
}
static void STDMETHODCALLTYPE Hook_Dispatch(ID3D11DeviceContext* c, UINT x, UINT y, UINT z) {
    PERF(kPfDispatch); if (SkipSmaaCS(s_curCS)) return;
    ORIG(o_Dispatch(c, x, y, z));
#ifdef SOR_DEV
    if (t_ssao >= 0 && s_frameNo > 900) { static volatile LONG n = 0; if (InterlockedIncrement(&n) <= 24) Log("dev: SSAO %s: %u x %u x %u groups", kSsaoName[t_ssao], x, y, z); }
    if (g_devSmaaTrace && s_curCS) { uint64_t hh = 0; AcquireSRWLockShared(&s_lock); auto it = s_csHash.find((void*)s_curCS); if (it != s_csHash.end()) hh = it->second; ReleaseSRWLockShared(&s_lock);
        if (hh == kSmaaEdgeCS) { InterlockedExchange(&g_devSmaaTrace, 0); InterlockedExchange(&s_traceLeft, 16); } }
    if (s_traceLeft > 0) { InterlockedDecrement(&s_traceLeft); DevTrace(c, true, x, y, z); }
#endif
    int slot = s_curDofSlot;
    if (slot >= 0 && cfg.fixDofGreen && s_curCS) CleanDof(c, slot);
}
long DofCleanCount() { return s_dofCleaned; }
static void HookDeferredSamplers(ID3D11DeviceContext* dc);
static HRESULT STDMETHODCALLTYPE Hook_CreateDeferred(ID3D11Device* d, UINT f, ID3D11DeviceContext** out) {
    HRESULT h = o_CreateDeferred(d, f, out); static int n = 0; if (SUCCEEDED(h) && n++ < 8) Log("The game made a deferred context (multi-threaded rendering)");
    // a deferred context may have its own methods (DXVK): the texture mip bias needs its PSSetSamplers too
    if (SUCCEEDED(h) && out && *out) HookDeferredSamplers(*out);
    return h;
}
// Every PSSetShader asks which shader it is. A small cache per thread answers without the lock and the map; it is
// thrown away (s_psGen) whenever the map changes. (2.17: 38 ns a call before, measured with the developer profiler.)
struct PsCacheE { void* k; ShaderInfo* v; LONG gen; };
static thread_local PsCacheE t_psCache[256];
static ShaderInfo* Lookup(void* ps) {
    if (!ps) return nullptr; ShaderInfo* r = nullptr;
    PsCacheE& e = t_psCache[((uintptr_t)ps >> 6) & 255]; LONG g = s_psGen;
#ifdef SOR_DEV
    if (!g_devNoCache)
#endif
    if (e.k == ps && e.gen == g) return e.v;
    AcquireSRWLockShared(&s_lock); auto it = s_ps.find(ps); if (it != s_ps.end()) r = it->second; ReleaseSRWLockShared(&s_lock);
    e.k = ps; e.v = r; e.gen = g;
    return r;
}
static void STDMETHODCALLTYPE Hook_PSSetShader(ID3D11DeviceContext* c, ID3D11PixelShader* ps, ID3D11ClassInstance* const* ci, UINT n) {
    PERF(kPfPSSet); t_taa = false;
    if (ps && ps == s_taaPS) { bool mod = ModResolve();
        if (s_taaFrame < s_frameNo - 100) Log("Temporal anti-aliasing on: %s", NativeTaa() ? (mod ? "TAA (the mod's)" : "SMAA T2x (the mod's TAA did not compile)") : mod ? "SMAA T2x with the mod's resolve" : "SMAA T2x (the game's resolve)");
        s_taaFrame = s_frameNo; if (mod) { ps = s_taaBetter; t_taa = true; }
        extern volatile LONG g_smaaFrame; static volatile LONG said = 0;
        if (NativeTaa() && cfg.taaSmaa && g_smaaFrame == s_frameNo && !InterlockedExchange(&said, 1)) Log("TAA: SMAA fallback: SMAA ran on this frame before the TAA resolve"); }
    if (!s_effectsOn) { t_curPS = nullptr; ORIG(o_PSSetShader(c, ps, ci, n)); return; }
    ShaderInfo* si = Lookup(ps); t_curPS = si;
    if (si && si->kind == kToneMap) {
        bool v = !cfg.vignette && (si->fx & kFxVignette), g = !cfg.colorGrading && (si->fx & kFxColor);
        ID3D11PixelShader* swap = v && g ? si->neither : v ? si->noVignette : g ? si->noColor : nullptr;
        if (!swap && v && g) swap = si->noVignette ? si->noVignette : si->noColor;   // closest we have
        if (swap) { ps = swap; s_hits[0]++; }
    }
    ORIG(o_PSSetShader(c, ps, ci, n));
}
#ifdef SOR_DEV
// Developer tool: every texture the UI draws with in one frame (draws after the tone map), written to dev_ui_textures.bin
// as  [u32 w, h, format, rowPitch][rows of mip 0]  per texture, to find the button prompt art.
static volatile LONG s_capState = 0;      // 1 armed (waits for the frame to start), 2 capturing, 0 idle
static bool s_capAfterTone = false;
static ID3D11Texture2D* s_capTex[512]; static int s_capN = 0;
static char s_capName[64] = "ui";
void RequestUiTextureCapture(const char* name) { snprintf(s_capName, sizeof s_capName, "%s", name && *name ? name : "ui"); InterlockedExchange(&s_capState, 1); }
static void CaptureDraw(ID3D11DeviceContext* c) {
    if (s_capState != 2 || !s_capAfterTone) return;
    ID3D11ShaderResourceView* v[4] = {}; c->PSGetShaderResources(0, 4, v);
    for (auto* sv : v) { if (!sv) continue; ID3D11Resource* r = nullptr; sv->GetResource(&r); ID3D11Texture2D* t = nullptr;
        if (r && SUCCEEDED(r->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&t)) && t) { bool have = false; for (int i = 0; i < s_capN; i++) if (s_capTex[i] == t) have = true;
            if (!have && s_capN < 512) s_capTex[s_capN++] = t; else t->Release(); }
        if (r) r->Release(); sv->Release(); }
}
static void CaptureFrameBoundary() {
    if (s_capState == 1) { s_capState = 2; s_capAfterTone = false; return; }
    if (s_capState != 2) { s_capAfterTone = false; return; }
    s_capState = 0; char path[MAX_PATH]; snprintf(path, sizeof path, "%s\\dev_tex_%s.bin", ModDir(), s_capName);
    FILE* f = fopen(path, "wb"); int wrote = 0;
    for (int i = 0; i < s_capN; i++) { ID3D11Texture2D* t = s_capTex[i]; D3D11_TEXTURE2D_DESC d; t->GetDesc(&d);
        D3D11_TEXTURE2D_DESC sd = d; sd.MipLevels = 1; sd.ArraySize = 1; sd.Usage = D3D11_USAGE_STAGING; sd.BindFlags = 0; sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ; sd.MiscFlags = 0; sd.SampleDesc.Count = 1; sd.SampleDesc.Quality = 0;
        ID3D11Texture2D* st = nullptr;
        if (f && d.SampleDesc.Count == 1 && SUCCEEDED(s_dev->CreateTexture2D(&sd, nullptr, &st)) && st) {
            s_ctx->CopySubresourceRegion(st, 0, 0, 0, 0, t, 0, nullptr); D3D11_MAPPED_SUBRESOURCE m;
            if (SUCCEEDED(s_ctx->Map(st, 0, D3D11_MAP_READ, 0, &m))) {
                UINT rows = d.Height; DXGI_FORMAT fm = d.Format; if ((fm >= 70 && fm <= 84) || (fm >= 94 && fm <= 99)) rows = (d.Height + 3) / 4;   // block formats
                uint32_t hdr[4] = { d.Width, d.Height, (uint32_t)d.Format, m.RowPitch }; fwrite(hdr, 4, 4, f); fwrite(m.pData, m.RowPitch, rows, f); wrote++;
                if (fm == 98 || fm == 99) { uint64_t h = 1469598103934665603ull; uint32_t rb = (d.Width + 3) / 4 * 16;
                    for (UINT r = 0; r < rows; r++) { const uint8_t* q = (const uint8_t*)m.pData + (size_t)r * m.RowPitch; for (uint32_t k = 0; k < rb; k++) { h ^= q[k]; h *= 1099511628211ull; } }
                    Log("dev:   texture %d: %ux%u BC7, %u mips, usage %d, hash %016llx", wrote - 1, d.Width, d.Height, d.MipLevels, (int)d.Usage, (unsigned long long)h); }
                s_ctx->Unmap(st, 0); }
            st->Release(); }
        t->Release(); }
    s_capN = 0; if (f) fclose(f); Log("dev: wrote %d UI textures to %s", wrote, path);
}
#else
static void CaptureDraw(ID3D11DeviceContext*) {}
static void CaptureFrameBoundary() {}
void RequestUiTextureCapture(const char*) {}
#endif
// Returns false to skip the draw; blanks the lens textures around it.
struct Blank { int slot[2]; ID3D11ShaderResourceView* was[2]; int n; };
// The mod's TAA in SMAA's place: SMAA T2x's neighbourhood blend (t5 the frame -> its output, which the resolve reads) is
// a copy of the frame instead; T2x's copy of that output for the next frame (PS_Tex reading it) is not made.
// That copy comes after the resolve. Plain SMAA (cutscenes, the clothing menu) has a copy too, but BEFORE its blend: the tone
// mapped frame to where the blend reads it, and the blend's output is the tone map's own target. With that one left out
// (2.12 to 2.21) the picture stood still until the anti-aliasing was put back, so it is only left out after a resolve.
static void* volatile s_applyOut = nullptr; static volatile LONG s_copies = 0;
static ID3D11Resource* ViewRes(ID3D11View* v) { ID3D11Resource* r = nullptr; if (v) v->GetResource(&r); return r; }
static bool TaaCopyFrame(ID3D11DeviceContext* c) {
    ID3D11ShaderResourceView* in = nullptr; ID3D11RenderTargetView* out = nullptr;
    c->PSGetShaderResources(5, 1, &in); c->OMGetRenderTargets(1, &out, nullptr);
    ID3D11Resource* src = ViewRes(in); ID3D11Resource* dst = ViewRes(out); bool ok = false;
    ID3D11Texture2D *ts = nullptr, *td = nullptr;
    if (src && dst && src != dst && SUCCEEDED(src->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&ts)) && SUCCEEDED(dst->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&td))) {
        D3D11_TEXTURE2D_DESC a, b; ts->GetDesc(&a); td->GetDesc(&b);
        if (a.Width == b.Width && a.Height == b.Height && a.Format == b.Format && a.SampleDesc.Count == b.SampleDesc.Count && a.MipLevels == b.MipLevels && a.ArraySize == b.ArraySize) {
            c->CopyResource(dst, src); s_applyOut = dst; s_resolvedSince = 0; ok = true;
            if (InterlockedIncrement(&s_copies) == 1) Log("TAA: SMAA's blend is a copy of the frame (%ux%u format %d)", a.Width, a.Height, (int)a.Format);
        } else if (InterlockedIncrement(&s_copies) == 1) Log("TAA: SMAA's blend cannot be a copy (%ux%u format %d -> %ux%u format %d); it is drawn with no weights", a.Width, a.Height, (int)a.Format, b.Width, b.Height, (int)b.Format);
    }
    if (ts) ts->Release(); if (td) td->Release(); if (src) src->Release(); if (dst) dst->Release(); if (in) in->Release(); if (out) out->Release();
    return ok;
}
static bool ReadsApplyOut(ID3D11DeviceContext* c) {
    ID3D11ShaderResourceView* v = nullptr; c->PSGetShaderResources(5, 1, &v); ID3D11Resource* r = ViewRes(v);
    bool yes = r && (void*)r == s_applyOut; if (r) r->Release(); if (v) v->Release(); return yes;
}
static bool BeforeDraw(ID3D11DeviceContext* c, Blank& b) {
    b.n = 0; ShaderInfo* si = t_curPS; if (!si) return true;
#ifdef SOR_DEV
    if (si->kind == kToneMap) s_capAfterTone = true;
    if (s_histOn) { AcquireSRWLockExclusive(&s_histLock); s_psHist[si->hash]++; ReleaseSRWLockExclusive(&s_histLock); }
    if (s_devSkipN && DevSkipped(si->hash)) return false;
#endif
    if (si->kind == kOutline && !cfg.outlines) { s_hits[3]++; return false; }
    if (si->kind == kSunFlare && !cfg.lensFlare) { s_hits[2]++; return false; }
    if (si->kind == kSmaaApply && SmaaWorkNotNeeded()) {
        if (TaaCopyFrame(c)) return false;
        if (s_black) { b.slot[b.n] = 6; c->PSGetShaderResources(6, 1, &b.was[b.n]); c->PSSetShaderResources(6, 1, &s_black); b.n++; }   // drawn with no blend weights: the frame unchanged
        return true; }
    if (si->kind == kTexCopy && s_applyOut && s_resolvedSince && NativeTaaReady() && ReadsApplyOut(c)) {
        static volatile LONG once = 0; if (!InterlockedExchange(&once, 1)) Log("TAA: SMAA T2x's copy of the frame for the next one is not made");
        return false; }
    if (s_black) {
        if (si->dirtSlot >= 0 && !cfg.lensDirt) { b.slot[b.n] = si->dirtSlot; c->PSGetShaderResources(si->dirtSlot, 1, &b.was[b.n]); c->PSSetShaderResources(si->dirtSlot, 1, &s_black); b.n++; s_hits[1]++; }
        if (si->flareSlot >= 0 && !cfg.lensFlare) { b.slot[b.n] = si->flareSlot; c->PSGetShaderResources(si->flareSlot, 1, &b.was[b.n]); c->PSSetShaderResources(si->flareSlot, 1, &s_black); b.n++; s_hits[2]++; }
    }
    return true;
}
#ifdef SOR_DEV
#define DEVTRACE(a, b, d) if (s_traceLeft > 0) { InterlockedDecrement(&s_traceLeft); DevTrace(c, false, a, b, d); }
#else
#define DEVTRACE(a, b, d)
#endif
static void Fxaa(ID3D11DeviceContext* c); static void Smaa(ID3D11DeviceContext* c); bool ModSmaaReady();
// SMAA fallback (TAA): the mod's SMAA (the Anti-aliasing: SMAA pass, below) on every frame right after the tone map, so
// the frame the TAA resolves has its edges smoothed already: still pictures get SMAA's edges, and wherever TAA has no
// past frames to blend (fast motion, things coming into view, the frame after a cut) SMAA's edges are what is left.
static bool TaaSmaaOn() { return NativeTaa() && cfg.taaSmaa; }
static bool SmaaWorkNotNeeded() {
    static volatile int* mode = (volatile int*)((uint8_t*)GetModuleHandleW(nullptr) + 0x42aed00);
    return NativeTaaReady() && (*mode != 1 || (TaaSmaaOn() && ModSmaaReady()));
}
#ifdef SOR_DEV
extern volatile LONG g_devGameSmaa;
#endif
static void AfterDraw(ID3D11DeviceContext* c, Blank& b) { for (int i = 0; i < b.n; i++) { c->PSSetShaderResources(b.slot[i], 1, &b.was[i]); if (b.was[i]) b.was[i]->Release(); }
    extern bool ModFxaaOn(); if (t_curPS && t_curPS->kind == kToneMap) { if (ModFxaaOn()) Fxaa(c); else if ((cfg.antiAliasing == 2 || TaaSmaaOn()) && ModSmaaReady()
#ifdef SOR_DEV
        && !g_devGameSmaa
#endif
        ) Smaa(c); } }
static void STDMETHODCALLTYPE Hook_Draw(ID3D11DeviceContext* c, UINT a, UINT s) { PERF(kPfDraw); DEVTRACE(a, s, 0); if (t_taa) { TaaState ts; TaaBefore(c, ts); ORIG(o_Draw(c, a, s)); TaaAfter(c, ts); return; } CaptureDraw(c); Blank b; if (!t_curPS) { ORIG(o_Draw(c, a, s)); return; } if (BeforeDraw(c, b)) { ORIG(o_Draw(c, a, s)); AfterDraw(c, b); } }
static void STDMETHODCALLTYPE Hook_DrawIndexed(ID3D11DeviceContext* c, UINT a, UINT s, INT v) { PERF(kPfDraw); DEVTRACE(a, s, (UINT)v); if (t_taa) { TaaState ts; TaaBefore(c, ts); ORIG(o_DrawIndexed(c, a, s, v)); TaaAfter(c, ts); return; } CaptureDraw(c); Blank b; if (!t_curPS) { ORIG(o_DrawIndexed(c, a, s, v)); return; } if (BeforeDraw(c, b)) { ORIG(o_DrawIndexed(c, a, s, v)); AfterDraw(c, b); } }
static void STDMETHODCALLTYPE Hook_DrawInst(ID3D11DeviceContext* c, UINT a, UINT i, UINT s, UINT si) { PERF(kPfDraw); DEVTRACE(a, i, s); if (t_taa) { TaaState ts; TaaBefore(c, ts); ORIG(o_DrawInst(c, a, i, s, si)); TaaAfter(c, ts); return; } CaptureDraw(c); Blank b; if (!t_curPS) { ORIG(o_DrawInst(c, a, i, s, si)); return; } if (BeforeDraw(c, b)) { ORIG(o_DrawInst(c, a, i, s, si)); AfterDraw(c, b); } }
static void STDMETHODCALLTYPE Hook_DrawIdxInst(ID3D11DeviceContext* c, UINT a, UINT i, UINT s, INT v, UINT si) { PERF(kPfDraw); DEVTRACE(a, i, s); if (t_taa) { TaaState ts; TaaBefore(c, ts); ORIG(o_DrawIdxInst(c, a, i, s, v, si)); TaaAfter(c, ts); return; } CaptureDraw(c); Blank b; if (!t_curPS) { ORIG(o_DrawIdxInst(c, a, i, s, v, si)); return; } if (BeforeDraw(c, b)) { ORIG(o_DrawIdxInst(c, a, i, s, v, si)); AfterDraw(c, b); } }

int EffectStats(EffectStat* out, int max) {
    int n = 0; for (int i = 0; i < 5 && n < max; i++) { out[n].name = kFxNames[i]; out[n].shaders = s_found[i]; out[n].hits = s_hits[i]; n++; }
    return n;
}
void D3DSettingsChanged() {
    extern bool ModFxaaOn(); extern void ApplyGameVideoOptions(); ApplyGameVideoOptions();
    extern void SmaaWanted(); SmaaWanted();
    bool any = !cfg.vignette || !cfg.colorGrading || !cfg.lensDirt || !cfg.lensFlare || !cfg.outlines || ModFxaaOn() || cfg.antiAliasing == 2 || NativeTaa();
#ifdef SOR_DEV
    if (s_devSkipN || s_histArm || s_histOn) any = true;
#endif
    InterlockedExchange(&s_effectsOn, any ? 1 : 0);
}

static void* VT(void* obj, int i) { return (*(void***)obj)[i]; }
// Textures: the Xbox button pictures are recognised as they are made (prompts.cpp).
bool PromptsBeforeCreate(const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, D3D11_TEXTURE2D_DESC*, int*);
void PromptsAfterCreate(ID3D11Texture2D*, const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, int);
void PromptsFrame(ID3D11DeviceContext*);
typedef HRESULT (STDMETHODCALLTYPE *CreateTex2D_t)(ID3D11Device*, const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Texture2D**);
static CreateTex2D_t o_CreateTex2D;
// Motion vectors. The game keeps them in an R8G8 render target (two bytes, -63.5 to 64 pixels): half-pixel steps. Its own
// TAA uses the past frame only half and drops it from 4 pixels of motion, so it never mattered; the mod's TAA keeps far
// more of the past, and a history put back up to a quarter pixel off each frame made edges go soft and sharp again
// while the camera moves. With the mod's TAA (or Improved SMAA T2x) the game's R8G8 render targets are made R16G16 instead (the same values,
// 256 times finer; the game's shaders read and write them the same way), and their views follow.
static volatile LONG s_rgPromoted = 0;
static bool PromoteRg(const D3D11_TEXTURE2D_DESC* desc, D3D11_TEXTURE2D_DESC* nd) {
    if (!desc || !(cfg.antiAliasing == 4 || (cfg.antiAliasing == 3 && cfg.betterTaa)) || !(desc->BindFlags & D3D11_BIND_RENDER_TARGET) || desc->Width < 64 || desc->Height < 64) return false;
    if (desc->Format != DXGI_FORMAT_R8G8_UNORM && desc->Format != DXGI_FORMAT_R8G8_TYPELESS) return false;
    *nd = *desc; nd->Format = desc->Format == DXGI_FORMAT_R8G8_UNORM ? DXGI_FORMAT_R16G16_UNORM : DXGI_FORMAT_R16G16_TYPELESS; return true;
}
static DXGI_FORMAT RgView(ID3D11Resource* r, DXGI_FORMAT f) {   // a view asked as R8G8 of a texture made R16G16
    if (f != DXGI_FORMAT_R8G8_UNORM && f != DXGI_FORMAT_R8G8_TYPELESS && f != DXGI_FORMAT_R8G8_SNORM && f != DXGI_FORMAT_R8G8_UINT) return f;
    ID3D11Texture2D* t = nullptr; if (!r || FAILED(r->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&t)) || !t) return f;
    D3D11_TEXTURE2D_DESC d; t->GetDesc(&d); t->Release();
    if (d.Format != DXGI_FORMAT_R16G16_UNORM && d.Format != DXGI_FORMAT_R16G16_TYPELESS) return f;
    DXGI_FORMAT n = f == DXGI_FORMAT_R8G8_SNORM ? DXGI_FORMAT_R16G16_SNORM : f == DXGI_FORMAT_R8G8_UINT ? DXGI_FORMAT_R16G16_UINT : DXGI_FORMAT_R16G16_UNORM;
#ifdef SOR_DEV
    { static volatile LONG k = 0; if (InterlockedIncrement(&k) <= 12) Log("dev: a view of a motion-vector texture (%ux%u): format %d made %d", d.Width, d.Height, (int)f, (int)n); }
#endif
    return n;
}
typedef HRESULT (STDMETHODCALLTYPE *CreateSRV_t)(ID3D11Device*, ID3D11Resource*, const D3D11_SHADER_RESOURCE_VIEW_DESC*, ID3D11ShaderResourceView**);
typedef HRESULT (STDMETHODCALLTYPE *CreateUAV_t)(ID3D11Device*, ID3D11Resource*, const D3D11_UNORDERED_ACCESS_VIEW_DESC*, ID3D11UnorderedAccessView**);
typedef HRESULT (STDMETHODCALLTYPE *CreateRTV_t)(ID3D11Device*, ID3D11Resource*, const D3D11_RENDER_TARGET_VIEW_DESC*, ID3D11RenderTargetView**);
static CreateSRV_t o_CreateSRV; static CreateUAV_t o_CreateUAV; static CreateRTV_t o_CreateRTV;
static HRESULT STDMETHODCALLTYPE Hook_CreateSRV(ID3D11Device* d, ID3D11Resource* r, const D3D11_SHADER_RESOURCE_VIEW_DESC* v, ID3D11ShaderResourceView** o) {
    if (s_rgPromoted && v) { DXGI_FORMAT f = RgView(r, v->Format); if (f != v->Format) { D3D11_SHADER_RESOURCE_VIEW_DESC n = *v; n.Format = f; return o_CreateSRV(d, r, &n, o); } }
    return o_CreateSRV(d, r, v, o);
}
static HRESULT STDMETHODCALLTYPE Hook_CreateUAV(ID3D11Device* d, ID3D11Resource* r, const D3D11_UNORDERED_ACCESS_VIEW_DESC* v, ID3D11UnorderedAccessView** o) {
    if (s_rgPromoted && v) { DXGI_FORMAT f = RgView(r, v->Format); if (f != v->Format) { D3D11_UNORDERED_ACCESS_VIEW_DESC n = *v; n.Format = f; return o_CreateUAV(d, r, &n, o); } }
    return o_CreateUAV(d, r, v, o);
}
static HRESULT STDMETHODCALLTYPE Hook_CreateRTV(ID3D11Device* d, ID3D11Resource* r, const D3D11_RENDER_TARGET_VIEW_DESC* v, ID3D11RenderTargetView** o) {
    if (s_rgPromoted && v) { DXGI_FORMAT f = RgView(r, v->Format); if (f != v->Format) { D3D11_RENDER_TARGET_VIEW_DESC n = *v; n.Format = f; return o_CreateRTV(d, r, &n, o); } }
    return o_CreateRTV(d, r, v, o);
}
static HRESULT STDMETHODCALLTYPE Hook_CreateTex2D(ID3D11Device* d, const D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* init, ID3D11Texture2D** out) {
    struct T { void* t = StutterCreateBegin(); ~T() { StutterCreateEnd(t); } } stutterTimer;      // the SSD stutter fix's loader budget
    D3D11_TEXTURE2D_DESC nd; int art;
    if (out && !init && PromoteRg(desc, &nd)) {
        HRESULT h = o_CreateTex2D(d, &nd, init, out);
        if (SUCCEEDED(h)) { if (InterlockedIncrement(&s_rgPromoted) <= 4) Log("TAA: motion vectors kept finer (%ux%u, R16G16 for the game's R8G8)", desc->Width, desc->Height); return h; }
        Log("TAA: the finer motion vectors could not be made (%08lx), the game's stay", (unsigned long)h);
    }
#ifdef SOR_DEV   // developer: the depth and shadow textures the game makes (their sizes)
    if (desc && desc->Width >= 256 && ((desc->BindFlags & D3D11_BIND_DEPTH_STENCIL) || desc->ArraySize > 1)) { static volatile LONG n = 0;
        if (InterlockedIncrement(&n) <= 60) Log("dev: texture %ux%u x%u, format %d, mips %u, bind %x", desc->Width, desc->Height, desc->ArraySize, (int)desc->Format, desc->MipLevels, desc->BindFlags); }
#endif
    if (out && PromptsBeforeCreate(desc, init, &nd, &art)) { HRESULT h = o_CreateTex2D(d, &nd, init, out); if (SUCCEEDED(h)) PromptsAfterCreate(*out, &nd, init, art); return h; }
    return o_CreateTex2D(d, desc, init, out);
}
// ---- Texture detail with TAA: the scene's own textures (wrapping, filtered with mips) sampled with a mip bias of -0.5,
// so a pixel takes its texture from a finer level than native resolution picks; the TAA's sixteen camera places then
// average it as supersampling would. Measured against a 1.5x render scale picture: closer to it in three still scenes
// (-0.5 better than -0.6 and -1), no more shimmer while turning. Done by swapping the game's sampler for a copy with
// the bias as it is bound (PSSetSamplers), so it follows the anti-aliasing choice at once; clamped samplers
// (post-processing, the HUD and menus) are left alone.
typedef HRESULT (STDMETHODCALLTYPE *CreateSampler_t)(ID3D11Device*, const D3D11_SAMPLER_DESC*, ID3D11SamplerState**);
typedef void (STDMETHODCALLTYPE *PSSetSamplers_t)(ID3D11DeviceContext*, UINT, UINT, ID3D11SamplerState* const*);
static CreateSampler_t o_CreateSampler; static PSSetSamplers_t o_PSSetSamplers, o_PSSetSamplersD;
static SRWLOCK s_smpLock = SRWLOCK_INIT; static std::unordered_map<ID3D11SamplerState*, D3D11_SAMPLER_DESC> s_smpWorld;
static std::unordered_map<ID3D11SamplerState*, ID3D11SamplerState*> s_smpTwin; static float s_smpTwinBias = 0;
volatile float g_mipBias = -0.5f;            // with the mod's TAA (dev "mipbias")
static volatile LONG s_smpSwaps = 0;
static volatile LONG s_smpGen = 1;          // the per-thread twin caches below are thrown away when this changes
static void SamplerMade(ID3D11SamplerState* p, const D3D11_SAMPLER_DESC* desc);
static HRESULT STDMETHODCALLTYPE Hook_CreateSampler(ID3D11Device* d, const D3D11_SAMPLER_DESC* desc, ID3D11SamplerState** out) {
    HRESULT h = o_CreateSampler(d, desc, out);
    if (SUCCEEDED(h) && out && *out && desc) SamplerMade(*out, desc);
    return h;
}
static void SamplerMade(ID3D11SamplerState* p, const D3D11_SAMPLER_DESC* desc) {
    ID3D11SamplerState** out = &p;
    {
        bool world = desc->AddressU == D3D11_TEXTURE_ADDRESS_WRAP && desc->MaxLOD > 0.0f &&
            (desc->Filter == D3D11_FILTER_ANISOTROPIC || desc->Filter == D3D11_FILTER_MIN_MAG_MIP_LINEAR || desc->Filter == D3D11_FILTER_MIN_LINEAR_MAG_POINT_MIP_LINEAR);
        // Direct3D gives the same object for the same settings, but a new sampler can also get the address of one the
        // game let go: then the twin made for the old settings goes (2.17: it was kept, with the old filter and wrap).
        AcquireSRWLockExclusive(&s_smpLock);
        auto w = s_smpWorld.find(*out); bool same = world && w != s_smpWorld.end() && !memcmp(&w->second, desc, sizeof *desc);
        if (!same) { if (w != s_smpWorld.end()) s_smpWorld.erase(w); auto t = s_smpTwin.find(*out); if (t != s_smpTwin.end()) { t->second->Release(); s_smpTwin.erase(t); }
            if (world) s_smpWorld[*out] = *desc; InterlockedIncrement(&s_smpGen); }
        ReleaseSRWLockExclusive(&s_smpLock);
    }
}
static bool MipBiasOn() { return g_mipBias < -0.01f && TaaAccumOn(); }
struct SmpCacheE { ID3D11SamplerState* k; ID3D11SamplerState* v; LONG gen; float bias; };
static thread_local SmpCacheE t_smpCache[256];
static ID3D11SamplerState* BiasedTwinSlow(ID3D11SamplerState* s);
static ID3D11SamplerState* BiasedTwin(ID3D11SamplerState* s) {      // with a per-thread cache in front (no lock, no map)
    SmpCacheE& e = t_smpCache[((uintptr_t)s >> 6) & 255]; LONG g = s_smpGen; float b = g_mipBias;
#ifdef SOR_DEV
    extern volatile LONG g_devNoCache; if (!g_devNoCache)
#endif
    if (e.k == s && e.gen == g && e.bias == b) return e.v;
    ID3D11SamplerState* r = BiasedTwinSlow(s); e.k = s; e.v = r; e.gen = g; e.bias = b; return r;
}
static ID3D11SamplerState* BiasedTwinSlow(ID3D11SamplerState* s) {
    ID3D11SamplerState* r = s;
    AcquireSRWLockShared(&s_smpLock);
    auto w = s_smpWorld.find(s); bool world = w != s_smpWorld.end(); D3D11_SAMPLER_DESC d = world ? w->second : D3D11_SAMPLER_DESC{};
    bool same = s_smpTwinBias == g_mipBias; auto t = s_smpTwin.find(s); if (world && same && t != s_smpTwin.end()) r = t->second;
    ReleaseSRWLockShared(&s_smpLock);
    if (!world || r != s) return r;
    AcquireSRWLockExclusive(&s_smpLock);
    if (s_smpTwinBias != g_mipBias) { for (auto& x : s_smpTwin) x.second->Release(); s_smpTwin.clear(); s_smpTwinBias = g_mipBias; InterlockedIncrement(&s_smpGen); }
    auto t2 = s_smpTwin.find(s);
    if (t2 != s_smpTwin.end()) r = t2->second;
    else { d.MipLODBias = d.MipLODBias + s_smpTwinBias; if (d.MipLODBias < -16) d.MipLODBias = -16; ID3D11SamplerState* n = nullptr;
        if (SUCCEEDED(o_CreateSampler(s_dev, &d, &n)) && n) { s_smpTwin[s] = n; r = n; } }
    ReleaseSRWLockExclusive(&s_smpLock);
    return r;
}
static void SwapSamplers(UINT n, ID3D11SamplerState* const* in, ID3D11SamplerState** out) {
    for (UINT i = 0; i < n; i++) { out[i] = in[i] ? BiasedTwin(in[i]) : nullptr;
#ifdef SOR_DEV
        if (out[i] != in[i]) InterlockedIncrement(&s_smpSwaps);      // (a locked count for every sampler: developer builds only)
#endif
    }
}
static void STDMETHODCALLTYPE Hook_PSSetSamplers(ID3D11DeviceContext* c, UINT a, UINT n, ID3D11SamplerState* const* p) { PERF(kPfPSSmp);
    if (p && n && n <= 16 && MipBiasOn()) { ID3D11SamplerState* q[16]; SwapSamplers(n, p, q); ORIG(o_PSSetSamplers(c, a, n, q)); return; }
    ORIG(o_PSSetSamplers(c, a, n, p));
}
static void STDMETHODCALLTYPE Hook_PSSetSamplersD(ID3D11DeviceContext* c, UINT a, UINT n, ID3D11SamplerState* const* p) { PERF(kPfPSSmp);
    if (p && n && n <= 16 && MipBiasOn()) { ID3D11SamplerState* q[16]; SwapSamplers(n, p, q); ORIG(o_PSSetSamplersD(c, a, n, q)); return; }
    ORIG(o_PSSetSamplersD(c, a, n, p));
}
static void HookDeferredSamplers(ID3D11DeviceContext* dc) {
    static bool hooked = false; if (hooked) return; hooked = true;
    void* f2 = VT(dc, 10); void* fi = s_ctx ? VT(s_ctx, 10) : nullptr;
    if (f2 && f2 != fi && f2 != (void*)Hook_PSSetSamplers) Hook(f2, (void*)Hook_PSSetSamplersD, (void**)&o_PSSetSamplersD, "PSSetSamplers (deferred)");
}
#ifdef SOR_DEV
void DevMipBias(float b) { g_mipBias = b; Log("dev: TAA texture mip bias %.2f (%ld sampler swaps so far, %zu scene samplers)", b, (long)s_smpSwaps, s_smpWorld.size()); }
#endif
static void HookDevice(ID3D11Device* d, ID3D11DeviceContext* c) {
    static bool done = false; if (done) return; done = true;
    if (HMODULE m = LoadLibraryA("d3dcompiler_47.dll")) { p_Reflect = (decltype(p_Reflect))GetProcAddress(m, "D3DReflect"); p_Compile = (decltype(p_Compile))GetProcAddress(m, "D3DCompile"); }
    if (!p_Reflect) Log("d3dcompiler_47.dll is missing: the extra post-processing switches are unavailable");
    Hook(VT(d, 5), (void*)Hook_CreateTex2D, (void**)&o_CreateTex2D, "CreateTexture2D");
    Hook(VT(d, 7), (void*)Hook_CreateSRV, (void**)&o_CreateSRV, "CreateShaderResourceView");
    Hook(VT(d, 8), (void*)Hook_CreateUAV, (void**)&o_CreateUAV, "CreateUnorderedAccessView");
    Hook(VT(d, 9), (void*)Hook_CreateRTV, (void**)&o_CreateRTV, "CreateRenderTargetView");
    Hook(VT(d, 15), (void*)Hook_CreatePS, (void**)&o_CreatePS, "CreatePixelShader");
    Hook(VT(d, 18), (void*)Hook_CreateCS, (void**)&o_CreateCS, "CreateComputeShader");
    Hook(VT(d, 27), (void*)Hook_CreateDeferred, (void**)&o_CreateDeferred, "CreateDeferredContext");
    Hook(VT(c, 9), (void*)Hook_PSSetShader, (void**)&o_PSSetShader, "PSSetShader");
    Hook(VT(d, 23), (void*)Hook_CreateSampler, (void**)&o_CreateSampler, "CreateSamplerState");
    Hook(VT(c, 10), (void*)Hook_PSSetSamplers, (void**)&o_PSSetSamplers, "PSSetSamplers");
    Hook(VT(c, 69), (void*)Hook_CSSetShader, (void**)&o_CSSetShader, "CSSetShader");
    Hook(VT(c, 41), (void*)Hook_Dispatch, (void**)&o_Dispatch, "Dispatch");
    Hook(VT(c, 42), (void*)Hook_DispatchIndirect, (void**)&o_DispatchIndirect, "DispatchIndirect");
    Hook(VT(c, 12), (void*)Hook_DrawIndexed, (void**)&o_DrawIndexed, "DrawIndexed");
    Hook(VT(c, 13), (void*)Hook_Draw, (void**)&o_Draw, "Draw");
    Hook(VT(c, 20), (void*)Hook_DrawIdxInst, (void**)&o_DrawIdxInst, "DrawIndexedInstanced");
    Hook(VT(c, 21), (void*)Hook_DrawInst, (void**)&o_DrawInst, "DrawInstanced");
    StutterHookDevice(d, c);
    // a black texture for the lens dirt / flare slots
    uint32_t px = 0; D3D11_TEXTURE2D_DESC td = { 1, 1, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
    D3D11_SUBRESOURCE_DATA sd = { &px, 4, 4 }; ID3D11Texture2D* t = nullptr;
    if (SUCCEEDED(d->CreateTexture2D(&td, &sd, &t))) { d->CreateShaderResourceView(t, nullptr, &s_black); t->Release(); }
    D3DSettingsChanged();
}

// ------------------------------------------------------------ swap chain
typedef HRESULT (STDMETHODCALLTYPE *Present_t)(IDXGISwapChain*, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *Present1_t)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
typedef HRESULT (STDMETHODCALLTYPE *ResizeBuffers_t)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
typedef HRESULT (STDMETHODCALLTYPE *SetFullscreen_t)(IDXGISwapChain*, BOOL, IDXGIOutput*);
typedef HRESULT (STDMETHODCALLTYPE *CreateSwapChain_t)(IDXGIFactory*, IUnknown*, DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**);
typedef HRESULT (STDMETHODCALLTYPE *CreateSwapChainHwnd_t)(IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*, IDXGIOutput*, IDXGISwapChain1**);
static Present_t o_Present; static Present1_t o_Present1; static ResizeBuffers_t o_Resize; static SetFullscreen_t o_SetFullscreen;

static ID3D11RenderTargetView* s_rtv; static UINT s_bbW, s_bbH; static DXGI_FORMAT s_bbFmt;
static volatile LONG s_shotRequest = 0;
void RequestScreenshot() { InterlockedExchange(&s_shotRequest, 1); }

static void ReleaseTargets();
#ifdef SOR_DEV
// Developer: "hitch <ms> [times] [every ms]": frames that take that long (a sudden stall: shaders compiling, a disk read).
volatile LONG g_devHitchMs = 0, g_devHitchTimes = 0, g_devHitchEvery = 0;
#endif
static void Limit() {
#ifdef SOR_DEV
    if (g_devHitchTimes > 0) { static ULONGLONG last = 0; ULONGLONG t = GetTickCount64();
        if (t - last >= (ULONGLONG)g_devHitchEvery) { last = t; InterlockedDecrement(&g_devHitchTimes); Sleep((DWORD)g_devHitchMs); } }
#endif
    static LARGE_INTEGER freq, next; static HANDLE timer; if (!freq.QuadPart) { QueryPerformanceFrequency(&freq);
        timer = CreateWaitableTimerExW(nullptr, nullptr, 2 /* high resolution */, TIMER_ALL_ACCESS); if (!timer) timer = CreateWaitableTimerW(nullptr, TRUE, nullptr); }
    LARGE_INTEGER now; QueryPerformanceCounter(&now);
    if (cfg.fpsCap <= 0) { next = now; return; }
    LONGLONG period = freq.QuadPart / cfg.fpsCap;
    if (next.QuadPart == 0 || now.QuadPart - next.QuadPart > period * 4) next = now;   // fell far behind: start again
    LONGLONG left = next.QuadPart - now.QuadPart;
    if (left > 0) {
        LONGLONG us = left * 1000000 / freq.QuadPart;
        if (us > 1500 && timer) { LARGE_INTEGER due; due.QuadPart = -(LONGLONG)(us - 1000) * 10; SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE); WaitForSingleObject(timer, 100); }
        do { YieldProcessor(); QueryPerformanceCounter(&now); } while (now.QuadPart < next.QuadPart);
    }
    next.QuadPart += period;
}
// Frame times, recorded on request (the stutter measurement: "ftime start" / "ftime stop" in developer builds, and the
// frame time graph in the menu): every frame's time until the buffer is full.
static float s_ft[65536]; static volatile LONG s_ftN = 0, s_ftOn = 0;
void FrameTimesStart() { InterlockedExchange(&s_ftN, 0); InterlockedExchange(&s_ftOn, 1); }
static int CmpF(const void* a, const void* b) { float x = *(const float*)a, y = *(const float*)b; return x < y ? -1 : x > y; }
// Stops recording and writes a summary to the log: median, the slow end, and how many frames took far longer than usual.
void FrameTimesStop(const char* label) {
    InterlockedExchange(&s_ftOn, 0); int n = s_ftN; if (n < 10) { Log("Frame times (%s): too few frames (%d)", label, n); return; }
    static float t[65536]; memcpy(t, s_ft, n * sizeof(float)); double sum = 0; for (int i = 0; i < n; i++) sum += t[i];
    int spikes2 = 0, s33 = 0, s50 = 0, s100 = 0; qsort(t, n, sizeof(float), CmpF); float med = t[n / 2];
    for (int i = 0; i < n; i++) { float v = s_ft[i]; if (v > med * 2.5f && v > 8.0f) spikes2++; if (v > 33.4f) s33++; if (v > 50) s50++; if (v > 100) s100++; }
    Log("Frame times (%s): %d frames in %.1f s, average %.1f fps; median %.2f ms, 99%% %.2f ms, 99.9%% %.2f ms, worst %.1f ms; "
        "hitches (2.5x the median) %d, over 33 ms %d, over 50 ms %d, over 100 ms %d",
        label, n, sum / 1000.0, n * 1000.0 / sum, med, t[(int)(n * 0.99)], t[(int)(n * 0.999)], t[n - 1], spikes2, s33, s50, s100);
    char line[512]; int k = 0;                 // the worst frames, in the order they happened
    for (int i = 0; i < n && k < (int)sizeof line - 24; i++) if (s_ft[i] > med * 2.5f && s_ft[i] > 8.0f) k += snprintf(line + k, sizeof line - k, " %.0f@%d", s_ft[i], i);
    if (k) Log("Frame times (%s): hitches (ms@frame):%s", label, line);
}
#ifdef SOR_DEV
volatile LONG g_devPresentSync = -1, g_devPresentFlags = 0;
static float s_presentCallMs = 0;
void PerfBeforePresent(); void PerfAfterPresent(); void PerfFrame(float, float); void PerfDevice(ID3D11Device*, ID3D11DeviceContext*);
#endif
static void Measure() {
    static LARGE_INTEGER freq, last; if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    LARGE_INTEGER now; QueryPerformanceCounter(&now);
    if (last.QuadPart) { float ms = (float)((now.QuadPart - last.QuadPart) * 1000.0 / freq.QuadPart); if (ms > g_frameMaxMs) g_frameMaxMs = ms; g_frameMs = g_frameMs ? g_frameMs * 0.9f + ms * 0.1f : ms; g_fps = g_frameMs > 0 ? 1000.0f / g_frameMs : 0;
        if (s_ftOn) { LONG i = s_ftN; if (i < 65536) { s_ft[i] = ms; s_ftN = i + 1; } }
#ifdef SOR_DEV
        PerfFrame(ms, s_presentCallMs);
#endif
        }
    last = now;
}

// ---- sharpening (contrast adaptive, after AMD FidelityFX CAS, MIT)
static const char* kSharpenHlsl =
"Texture2D t0:register(t0); cbuffer C:register(b0){float k; float3 pad;};\n"
"struct V{float4 p:SV_Position;};\n"
"V vs(uint id:SV_VertexID){V o; float2 uv=float2((id<<1)&2,id&2); o.p=float4(uv*float2(2,-2)+float2(-1,1),0,1); return o;}\n"
"float3 L(int2 p,int2 o){uint w,h; t0.GetDimensions(w,h); return t0.Load(int3(clamp(p+o,int2(0,0),int2(w-1,h-1)),0)).rgb;}\n"
"float4 ps(V i):SV_Target{int2 p=int2(i.p.xy);\n"
" float3 a=L(p,int2(-1,-1)),b=L(p,int2(0,-1)),c=L(p,int2(1,-1)),d=L(p,int2(-1,0)),e=L(p,int2(0,0)),f=L(p,int2(1,0)),g=L(p,int2(-1,1)),h=L(p,int2(0,1)),j=L(p,int2(1,1));\n"
" float3 mn=min(min(min(d,e),min(f,b)),h); mn+=min(mn,min(min(a,c),min(g,j)));\n"
" float3 mx=max(max(max(d,e),max(f,b)),h); mx+=max(mx,max(max(a,c),max(g,j)));\n"
" float3 amp=sqrt(saturate(min(mn,2.0-mx)/max(mx,1e-5))); float3 w=amp*(-1.0/lerp(8.0,5.0,k));\n"
" return float4(saturate((b*w+d*w+f*w+h*w+e)/(1.0+4.0*w)),1);}\n";
static ID3D11VertexShader* s_shVS; static ID3D11PixelShader* s_shPS; static ID3D11Buffer* s_shCB;
static ID3D11Texture2D* s_copy; static ID3D11ShaderResourceView* s_copySRV; static bool s_sharpenBroken = false;
static bool SharpenInit() {
    if (s_shPS) return true; if (s_sharpenBroken || !p_Compile) return false;
    ID3DBlob *v = nullptr, *p = nullptr, *e = nullptr;
    bool ok = SUCCEEDED(p_Compile(kSharpenHlsl, strlen(kSharpenHlsl), "sharpen", nullptr, nullptr, "vs", "vs_5_0", 0, 0, &v, &e)) &&
              SUCCEEDED(p_Compile(kSharpenHlsl, strlen(kSharpenHlsl), "sharpen", nullptr, nullptr, "ps", "ps_5_0", 0, 0, &p, &e));
    if (ok) ok = SUCCEEDED(o_CreatePS ? s_dev->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(), nullptr, &s_shVS) : E_FAIL) &&
                 SUCCEEDED(o_CreatePS(s_dev, p->GetBufferPointer(), p->GetBufferSize(), nullptr, &s_shPS));
    D3D11_BUFFER_DESC bd = { 16, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 };
    if (ok) ok = SUCCEEDED(s_dev->CreateBuffer(&bd, nullptr, &s_shCB));
    if (e) { Log("Sharpening shader: %s", (const char*)e->GetBufferPointer()); e->Release(); }
    if (v) v->Release(); if (p) p->Release();
    if (!ok) { s_sharpenBroken = true; Log("Sharpening unavailable"); }
    return ok;
}
static void Sharpen(ID3D11Texture2D* bb) {
    bool sharpened = s_sharpFrame == s_frameNo;        // the 2.16 resolve sharpens the 3D picture itself, before the HUD
    InterlockedIncrement(&s_frameNo);
#ifdef SOR_DEV
    DevPsHistFrame();
    if (g_devTraceArm) { LONG n = InterlockedExchange(&g_devTraceArm, 0); Log("dev: draw trace of frame %ld", s_frameNo); InterlockedExchange(&s_traceLeft, n); }
#endif
    // TAA Sharpness: only while the mod's TAA is on (it brings back what sixteen samples soften); nothing with SMAA T2x
    int amount = TaaAccumOn() && !sharpened && !(g_taaNew && s_taa3 && !s_taa3Broken) ? cfg.taaSharpen * 3 / 2 : 0; if (amount > 100) amount = 100;
    if (amount <= 0 || !s_rtv || !SharpenInit()) return;
    GtBegin(s_ctx, 1);
    struct GtE { ~GtE() { GtEnd(s_ctx, 1); } } gte;
    D3D11_TEXTURE2D_DESC d; bb->GetDesc(&d);
    if (d.SampleDesc.Count > 1) return;
    if (!s_copy) { D3D11_TEXTURE2D_DESC c = d; c.BindFlags = D3D11_BIND_SHADER_RESOURCE; c.Usage = D3D11_USAGE_DEFAULT; c.CPUAccessFlags = 0; c.MiscFlags = 0; c.MipLevels = 1; c.ArraySize = 1;
        if (FAILED(s_dev->CreateTexture2D(&c, nullptr, &s_copy)) || FAILED(s_dev->CreateShaderResourceView(s_copy, nullptr, &s_copySRV))) { s_sharpenBroken = true; Log("Sharpening: no copy of format %d", (int)d.Format); return; } }
    ID3D11DeviceContext* c = s_ctx; c->CopyResource(s_copy, bb);
    // keep what the game had bound
    ID3D11RenderTargetView* rt[8] = {}; ID3D11DepthStencilView* ds = nullptr; c->OMGetRenderTargets(8, rt, &ds);
    ID3D11BlendState* bs = nullptr; float bf[4]; UINT sm; c->OMGetBlendState(&bs, bf, &sm);
    ID3D11DepthStencilState* dss = nullptr; UINT sref; c->OMGetDepthStencilState(&dss, &sref);
    ID3D11RasterizerState* rs = nullptr; c->RSGetState(&rs);
    UINT nv = 16; D3D11_VIEWPORT vp[16]; c->RSGetViewports(&nv, vp);
    ID3D11VertexShader* vs = nullptr; c->VSGetShader(&vs, nullptr, nullptr); ID3D11PixelShader* ps = nullptr; c->PSGetShader(&ps, nullptr, nullptr);
    ID3D11GeometryShader* gs = nullptr; c->GSGetShader(&gs, nullptr, nullptr);
    ID3D11ShaderResourceView* srv0 = nullptr; c->PSGetShaderResources(0, 1, &srv0); ID3D11Buffer* cb0 = nullptr; c->PSGetConstantBuffers(0, 1, &cb0);
    D3D11_PRIMITIVE_TOPOLOGY topo; c->IAGetPrimitiveTopology(&topo); ID3D11InputLayout* il = nullptr; c->IAGetInputLayout(&il);
    D3D11_MAPPED_SUBRESOURCE m; if (SUCCEEDED(c->Map(s_shCB, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) { float k[4] = { amount / 100.0f, 0, 0, 0 }; memcpy(m.pData, k, 16); c->Unmap(s_shCB, 0); }
    D3D11_VIEWPORT v = { 0, 0, (float)d.Width, (float)d.Height, 0, 1 };
    c->OMSetRenderTargets(1, &s_rtv, nullptr); c->OMSetBlendState(nullptr, nullptr, 0xffffffff); c->OMSetDepthStencilState(nullptr, 0); c->RSSetState(nullptr); c->RSSetViewports(1, &v);
    c->IASetInputLayout(nullptr); c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); c->VSSetShader(s_shVS, nullptr, 0); c->GSSetShader(nullptr, nullptr, 0);
    o_PSSetShader(c, s_shPS, nullptr, 0); c->PSSetShaderResources(0, 1, &s_copySRV); c->PSSetConstantBuffers(0, 1, &s_shCB);
    o_Draw(c, 3, 0);
    ID3D11ShaderResourceView* none = nullptr; c->PSSetShaderResources(0, 1, &none);
    c->OMSetRenderTargets(8, rt, ds); c->OMSetBlendState(bs, bf, sm); c->OMSetDepthStencilState(dss, sref); c->RSSetState(rs); c->RSSetViewports(nv, vp);
    c->VSSetShader(vs, nullptr, 0); o_PSSetShader(c, ps, nullptr, 0); c->GSSetShader(gs, nullptr, 0); c->PSSetShaderResources(0, 1, &srv0); c->PSSetConstantBuffers(0, 1, &cb0);
    c->IASetPrimitiveTopology(topo); c->IASetInputLayout(il);
    for (auto* r : rt) if (r) r->Release(); if (ds) ds->Release(); if (bs) bs->Release(); if (dss) dss->Release(); if (rs) rs->Release();
    if (vs) vs->Release(); if (ps) ps->Release(); if (gs) gs->Release(); if (srv0) srv0->Release(); if (cb0) cb0->Release(); if (il) il->Release();
}

// ---- FXAA (Anti-Aliasing: FXAA). The mod's own pass, after Timothy Lottes' FXAA 3.11 "quality" algorithm at its highest
// settings (12 search steps 1,1,1,1,1,1.5,2,2,2,2,4,8; edge threshold 0.125, minimum 0.0312; sub-pixel 0.75), run on the
// tone-mapped picture right after the game's tone map pass, so the HUD and menus drawn later stay sharp. Luma is worked out
// per sample (square root for sRGB targets, whose samples come back linear).
static const char* kFxaaHlsl =
"Texture2D t0:register(t0); SamplerState s0:register(s0); cbuffer C:register(b0){ float4 k; };\n"
"struct V{ float4 p:SV_Position; float2 uv:TEXCOORD0; };\n"
"V vs(uint id:SV_VertexID){ V o; float2 uv=float2((id<<1)&2,id&2); o.p=float4(uv*float2(2,-2)+float2(-1,1),0,1); o.uv=uv; return o; }\n"
"float Lu(float3 c){ float l=dot(saturate(c),float3(0.299,0.587,0.114)); return k.z>0.5?sqrt(l):l; }\n"
"float Lp(float2 uv){ return Lu(t0.SampleLevel(s0,uv,0).rgb); }\n"
"float4 ps(V i):SV_Target{\n"
" float2 uv=i.uv, px=k.xy; float4 cM=t0.SampleLevel(s0,uv,0); float lM=Lu(cM.rgb);\n"
" float lS=Lp(uv+float2(0,px.y)), lE=Lp(uv+float2(px.x,0)), lN=Lp(uv-float2(0,px.y)), lW=Lp(uv-float2(px.x,0));\n"
" float mx=max(max(lN,lW),max(lE,max(lS,lM))), mn=min(min(lN,lW),min(lE,min(lS,lM))), range=mx-mn;\n"
" if(range<max(0.0312,mx*0.125)) return cM;\n"
" float lNW=Lp(uv-px), lSE=Lp(uv+px), lNE=Lp(uv+float2(px.x,-px.y)), lSW=Lp(uv+float2(-px.x,px.y));\n"
" float lNS=lN+lS, lWE=lW+lE;\n"
" float sub=saturate(abs((2*(lNS+lWE)+(lNW+lSW+lNE+lSE))/12.0-lM)/range); sub=(-2*sub+3)*sub*sub; sub=sub*sub*0.75;\n"
" float eH=abs(-2*lW+lNW+lSW)+2*abs(-2*lM+lNS)+abs(-2*lE+lNE+lSE), eV=abs(-2*lN+lNW+lNE)+2*abs(-2*lM+lWE)+abs(-2*lS+lSW+lSE);\n"
" bool hz=eH>=eV; float l1=hz?lN:lW, l2=hz?lS:lE, g1=abs(l1-lM), g2=abs(l2-lM); float st=hz?px.y:px.x; float la, gr;\n"
" if(g1>=g2){ st=-st; la=0.5*(l1+lM); gr=g1; } else { la=0.5*(l2+lM); gr=g2; }\n"
" float2 c=uv; if(hz) c.y+=st*0.5; else c.x+=st*0.5; float2 o=hz?float2(px.x,0):float2(0,px.y); float gs=gr*0.25;\n"
" float2 u1=c-o, u2=c+o; float e1=Lp(u1)-la, e2=Lp(u2)-la; bool d1=abs(e1)>=gs, d2=abs(e2)>=gs;\n"
" const float Q[12]={1.0,1.0,1.0,1.0,1.0,1.5,2.0,2.0,2.0,2.0,4.0,8.0};\n"
" if(!d1) u1-=o*Q[0]; if(!d2) u2+=o*Q[0];\n"
" [loop] for(int n=1;n<12 && !(d1&&d2);n++){\n"
"  if(!d1){ e1=Lp(u1)-la; d1=abs(e1)>=gs; if(!d1) u1-=o*Q[n]; }\n"
"  if(!d2){ e2=Lp(u2)-la; d2=abs(e2)>=gs; if(!d2) u2+=o*Q[n]; } }\n"
" float a1=hz?uv.x-u1.x:uv.y-u1.y, a2=hz?u2.x-uv.x:u2.y-uv.y; bool cl=a1<a2; float dm=min(a1,a2), el=a1+a2;\n"
" float po=-dm/el+0.5; bool good=((cl?e1:e2)<0)!=(lM<la); float fo=max(good?po:0,sub);\n"
" float2 f=uv; if(hz) f.y+=fo*st; else f.x+=fo*st; return float4(t0.SampleLevel(s0,f,0).rgb,cM.a); }\n";
static ID3D11VertexShader* s_fxVS; static ID3D11PixelShader* s_fxPS; static ID3D11Buffer* s_fxCB; static ID3D11SamplerState* s_fxSmp; static bool s_fxBroken = false;
static ID3D11Texture2D* s_fxCopy; static ID3D11ShaderResourceView* s_fxSRV; static D3D11_TEXTURE2D_DESC s_fxDesc;
static SRWLOCK s_fxLock = SRWLOCK_INIT;
static bool FxaaInit() {
    if (s_fxPS) return true; if (s_fxBroken || !p_Compile || !o_CreatePS) return false;
    ID3DBlob *v = nullptr, *p = nullptr, *e = nullptr;
    bool ok = SUCCEEDED(p_Compile(kFxaaHlsl, strlen(kFxaaHlsl), "fxaa", nullptr, nullptr, "vs", "vs_5_0", 1 << 15, 0, &v, &e)) &&
              SUCCEEDED(p_Compile(kFxaaHlsl, strlen(kFxaaHlsl), "fxaa", nullptr, nullptr, "ps", "ps_5_0", 1 << 15, 0, &p, &e));
    if (ok) ok = SUCCEEDED(s_dev->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(), nullptr, &s_fxVS)) && SUCCEEDED(o_CreatePS(s_dev, p->GetBufferPointer(), p->GetBufferSize(), nullptr, &s_fxPS));
    D3D11_BUFFER_DESC bd = { 16, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 };
    if (ok) ok = SUCCEEDED(s_dev->CreateBuffer(&bd, nullptr, &s_fxCB));
    D3D11_SAMPLER_DESC sd = {}; sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (ok) ok = SUCCEEDED(s_dev->CreateSamplerState(&sd, &s_fxSmp));
    if (e) { Log("FXAA shader: %s", (const char*)e->GetBufferPointer()); e->Release(); }
    if (v) v->Release(); if (p) p->Release();
    if (!ok) { s_fxBroken = true; Log("FXAA unavailable"); } else Log("FXAA: ready");
    return ok;
}
static bool IsSrgb(DXGI_FORMAT f) { return f == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || f == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB || f == DXGI_FORMAT_B8G8R8X8_UNORM_SRGB; }
static DXGI_FORMAT Typeless(DXGI_FORMAT f) {
    switch (f) { case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return DXGI_FORMAT_R8G8B8A8_TYPELESS;
    case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return DXGI_FORMAT_B8G8R8A8_TYPELESS;
    case DXGI_FORMAT_R10G10B10A2_UNORM: return DXGI_FORMAT_R10G10B10A2_TYPELESS; case DXGI_FORMAT_R16G16B16A16_FLOAT: return DXGI_FORMAT_R16G16B16A16_TYPELESS;
    default: return f; }
}
static void Fxaa(ID3D11DeviceContext* c) {
    if (!s_dev || !FxaaInit()) return;
    ID3D11RenderTargetView* rt[8] = {}; ID3D11DepthStencilView* ds = nullptr; c->OMGetRenderTargets(8, rt, &ds);
    ID3D11Texture2D* tex = nullptr; D3D11_RENDER_TARGET_VIEW_DESC rvd = {};
    if (rt[0]) { ID3D11Resource* r = nullptr; rt[0]->GetResource(&r); rt[0]->GetDesc(&rvd); if (r) { r->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&tex); r->Release(); } }
    D3D11_TEXTURE2D_DESC d = {}; if (tex) tex->GetDesc(&d);
    bool ok = tex && d.SampleDesc.Count == 1 && rvd.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D && d.Width >= 64;
    AcquireSRWLockExclusive(&s_fxLock);
    if (ok && (!s_fxCopy || s_fxDesc.Width != d.Width || s_fxDesc.Height != d.Height || s_fxDesc.Format != d.Format)) {
        if (s_fxSRV) { s_fxSRV->Release(); s_fxSRV = nullptr; } if (s_fxCopy) { s_fxCopy->Release(); s_fxCopy = nullptr; }
        D3D11_TEXTURE2D_DESC cd = d; cd.MipLevels = 1; cd.ArraySize = 1; cd.Usage = D3D11_USAGE_DEFAULT; cd.BindFlags = D3D11_BIND_SHADER_RESOURCE; cd.CPUAccessFlags = 0; cd.MiscFlags = 0; cd.Format = Typeless(d.Format);
        D3D11_SHADER_RESOURCE_VIEW_DESC sv = {}; sv.Format = rvd.Format; sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; sv.Texture2D.MipLevels = 1;
        if (FAILED(s_dev->CreateTexture2D(&cd, nullptr, &s_fxCopy)) || FAILED(s_dev->CreateShaderResourceView(s_fxCopy, &sv, &s_fxSRV))) {
            static int n = 0; if (n++ < 3) Log("FXAA: no copy of the picture (format %d)", (int)d.Format);
            if (s_fxCopy) { s_fxCopy->Release(); s_fxCopy = nullptr; } ok = false; }
        else { s_fxDesc = d; static int n = 0; if (n++ < 3) Log("FXAA: on the tone-mapped picture, %ux%u format %d", d.Width, d.Height, (int)d.Format); }
    }
    if (ok && s_fxCopy) {
        if (d.MipLevels == 1 && d.ArraySize == 1) c->CopyResource(s_fxCopy, tex); else c->CopySubresourceRegion(s_fxCopy, 0, 0, 0, 0, tex, rvd.Texture2D.MipSlice, nullptr);
        ID3D11BlendState* bs = nullptr; float bf[4]; UINT sm; c->OMGetBlendState(&bs, bf, &sm);
        ID3D11DepthStencilState* dss = nullptr; UINT sref; c->OMGetDepthStencilState(&dss, &sref);
        ID3D11RasterizerState* rs = nullptr; c->RSGetState(&rs); UINT nv = 16; D3D11_VIEWPORT vp[16]; c->RSGetViewports(&nv, vp);
        ID3D11VertexShader* vs = nullptr; c->VSGetShader(&vs, nullptr, nullptr); ID3D11PixelShader* ps = nullptr; c->PSGetShader(&ps, nullptr, nullptr);
        ID3D11GeometryShader* gs = nullptr; c->GSGetShader(&gs, nullptr, nullptr);
        ID3D11ShaderResourceView* srv0 = nullptr; c->PSGetShaderResources(0, 1, &srv0); ID3D11Buffer* cb0 = nullptr; c->PSGetConstantBuffers(0, 1, &cb0);
        ID3D11SamplerState* smp0 = nullptr; c->PSGetSamplers(0, 1, &smp0);
        D3D11_PRIMITIVE_TOPOLOGY topo; c->IAGetPrimitiveTopology(&topo); ID3D11InputLayout* il = nullptr; c->IAGetInputLayout(&il);
        D3D11_MAPPED_SUBRESOURCE m; if (SUCCEEDED(c->Map(s_fxCB, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) { float k[4] = { 1.0f / d.Width, 1.0f / d.Height, IsSrgb(rvd.Format) ? 1.0f : 0.0f, 0 }; memcpy(m.pData, k, 16); c->Unmap(s_fxCB, 0); }
        D3D11_VIEWPORT v = { 0, 0, (float)d.Width, (float)d.Height, 0, 1 };
        c->OMSetRenderTargets(1, rt, nullptr); c->OMSetBlendState(nullptr, nullptr, 0xffffffff); c->OMSetDepthStencilState(nullptr, 0); c->RSSetState(nullptr); c->RSSetViewports(1, &v);
        c->IASetInputLayout(nullptr); c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); c->VSSetShader(s_fxVS, nullptr, 0); c->GSSetShader(nullptr, nullptr, 0);
        o_PSSetShader(c, s_fxPS, nullptr, 0); c->PSSetShaderResources(0, 1, &s_fxSRV); c->PSSetConstantBuffers(0, 1, &s_fxCB); c->PSSetSamplers(0, 1, &s_fxSmp);
        o_Draw(c, 3, 0);
        ID3D11ShaderResourceView* none = nullptr; c->PSSetShaderResources(0, 1, &none);
        c->OMSetRenderTargets(8, rt, ds); c->OMSetBlendState(bs, bf, sm); c->OMSetDepthStencilState(dss, sref); c->RSSetState(rs); c->RSSetViewports(nv, vp);
        c->VSSetShader(vs, nullptr, 0); o_PSSetShader(c, ps, nullptr, 0); c->GSSetShader(gs, nullptr, 0); c->PSSetShaderResources(0, 1, &srv0); c->PSSetConstantBuffers(0, 1, &cb0); c->PSSetSamplers(0, 1, &smp0);
        c->IASetPrimitiveTopology(topo); c->IASetInputLayout(il);
        if (bs) bs->Release(); if (dss) dss->Release(); if (rs) rs->Release(); if (vs) vs->Release(); if (ps) ps->Release(); if (gs) gs->Release();
        if (srv0) srv0->Release(); if (cb0) cb0->Release(); if (smp0) smp0->Release(); if (il) il->Release();
    }
    ReleaseSRWLockExclusive(&s_fxLock);
    for (auto* r : rt) if (r) r->Release(); if (ds) ds->Release(); if (tex) tex->Release();
}

// ---- SMAA (Anti-aliasing: SMAA). The mod's own pass: the reference SMAA by Jimenez, Echevarria, Sousa and Gutierrez
// (third_party/smaa, MIT licence) at its highest preset (Ultra: threshold 0.05, 32 search steps, 16 diagonal, corner
// rounding 25), on the tone-mapped picture right after the game's tone map pass like FXAA, with the game's own SMAA off.
// The game's own (a compute shader version, threshold 0.1, 16 steps) left the edges nearly as they were: compared with
// anti-aliasing off it changed a few percent of the edge pixels, by a few levels. Its shaders are compiled on a thread of
// their own the first time SMAA is chosen (the blend weight pass takes a moment); until they are ready the game's SMAA runs.
#include "smaa_hlsl.h"
#include "../third_party/smaa/AreaTex.h"
#include "../third_party/smaa/SearchTex.h"
static const char* kSmaaHead =
"#define SMAA_CUSTOM_SL 1\n"
"SamplerState LinearSampler:register(s0); SamplerState PointSampler:register(s1);\n"
"#define SMAATexture2D(tex) Texture2D tex\n#define SMAATexturePass2D(tex) tex\n"
"#define SMAASampleLevelZero(tex, coord) tex.SampleLevel(LinearSampler, coord, 0)\n"
"#define SMAASampleLevelZeroPoint(tex, coord) tex.SampleLevel(PointSampler, coord, 0)\n"
"#define SMAASampleLevelZeroOffset(tex, coord, offset) tex.SampleLevel(LinearSampler, coord, 0, offset)\n"
"#define SMAASample(tex, coord) tex.Sample(LinearSampler, coord)\n#define SMAASamplePoint(tex, coord) tex.Sample(PointSampler, coord)\n"
"#define SMAASampleOffset(tex, coord, offset) tex.Sample(LinearSampler, coord, offset)\n"
"#define SMAA_FLATTEN [flatten]\n#define SMAA_BRANCH [branch]\n"
"#define SMAATexture2DMS2(tex) Texture2DMS<float4, 2> tex\n#define SMAALoad(tex, pos, sample) tex.Load(pos, sample)\n"
"#define SMAAGather(tex, coord) tex.Gather(LinearSampler, coord, 0)\n"
"cbuffer SmaaCB:register(b0){ float4 g_rt; };\n#define SMAA_RT_METRICS g_rt\n#define SMAA_PRESET_ULTRA 1\n";
static const char* kSmaaTail =
"Texture2D colorTex:register(t0); Texture2D edgesTex:register(t1); Texture2D blendTex:register(t2); Texture2D areaTex:register(t3); Texture2D searchTex:register(t4);\n"
"void Full(uint id, out float4 p, out float2 uv){ uv=float2((id<<1)&2,id&2); p=float4(uv*float2(2,-2)+float2(-1,1),0,1); }\n"
"struct V1{ float4 p:SV_Position; float2 uv:TEXCOORD0; float4 o0:TEXCOORD1; float4 o1:TEXCOORD2; float4 o2:TEXCOORD3; };\n"
"V1 vsEdge(uint id:SV_VertexID){ V1 v; Full(id,v.p,v.uv); float4 o[3]; SMAAEdgeDetectionVS(v.uv,o); v.o0=o[0]; v.o1=o[1]; v.o2=o[2]; return v; }\n"
"float2 psEdge(V1 i):SV_Target{ float4 o[3]={i.o0,i.o1,i.o2}; return SMAAColorEdgeDetectionPS(i.uv,o,colorTex); }\n"
"struct V2{ float4 p:SV_Position; float2 uv:TEXCOORD0; float2 pix:TEXCOORD1; float4 o0:TEXCOORD2; float4 o1:TEXCOORD3; float4 o2:TEXCOORD4; };\n"
"V2 vsBlend(uint id:SV_VertexID){ V2 v; Full(id,v.p,v.uv); float4 o[3]; SMAABlendingWeightCalculationVS(v.uv,v.pix,o); v.o0=o[0]; v.o1=o[1]; v.o2=o[2]; return v; }\n"
"float4 psBlend(V2 i):SV_Target{ float4 o[3]={i.o0,i.o1,i.o2}; return SMAABlendingWeightCalculationPS(i.uv,i.pix,o,edgesTex,areaTex,searchTex,float4(0,0,0,0)); }\n"
"struct V3{ float4 p:SV_Position; float2 uv:TEXCOORD0; float4 o:TEXCOORD1; };\n"
"V3 vsNb(uint id:SV_VertexID){ V3 v; Full(id,v.p,v.uv); SMAANeighborhoodBlendingVS(v.uv,v.o); return v; }\n"
"float4 psNb(V3 i):SV_Target{ return SMAANeighborhoodBlendingPS(i.uv,i.o,colorTex,blendTex); }\n";
static ID3D11VertexShader* s_smVS[3]; static ID3D11PixelShader* s_smPS[3]; static ID3D11Buffer* s_smCB; static ID3D11SamplerState* s_smSmp[2];
static ID3D11ShaderResourceView *s_smAreaSRV, *s_smSearchSRV;
static ID3D11Texture2D *s_smCopy, *s_smEdges, *s_smBlend; static ID3D11ShaderResourceView *s_smCopySRV, *s_smEdgesSRV, *s_smBlendSRV;
static ID3D11RenderTargetView *s_smEdgesRTV, *s_smBlendRTV; static D3D11_TEXTURE2D_DESC s_smDesc; static DXGI_FORMAT s_smView;
static volatile LONG s_smState = 0;       // 0 not started, 1 compiling, 2 ready, 3 unavailable
bool ModSmaaReady() { return s_smState == 2; }
static DWORD WINAPI SmaaCompile(void*) {
    DWORD t0 = GetTickCount(); bool ok = p_Compile && o_CreatePS && s_dev;
    std::string src = std::string(kSmaaHead) + kSmaaLib + "\n" + kSmaaTail;
    static const char* kVS[3] = { "vsEdge", "vsBlend", "vsNb" }; static const char* kPS[3] = { "psEdge", "psBlend", "psNb" };
    for (int i = 0; i < 3 && ok; i++) {
        ID3DBlob *v = nullptr, *p = nullptr, *e = nullptr;
        ok = SUCCEEDED(p_Compile(src.data(), src.size(), "SMAA.hlsl", nullptr, nullptr, kVS[i], "vs_5_0", 1 << 15, 0, &v, &e));
        if (e) { if (!ok) Log("SMAA shader: %s", (const char*)e->GetBufferPointer()); e->Release(); e = nullptr; }
        if (ok) ok = SUCCEEDED(p_Compile(src.data(), src.size(), "SMAA.hlsl", nullptr, nullptr, kPS[i], "ps_5_0", 1 << 15, 0, &p, &e));
        if (e) { if (!ok) Log("SMAA shader: %s", (const char*)e->GetBufferPointer()); e->Release(); }
        if (ok) ok = SUCCEEDED(s_dev->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(), nullptr, &s_smVS[i])) &&
                     SUCCEEDED(o_CreatePS(s_dev, p->GetBufferPointer(), p->GetBufferSize(), nullptr, &s_smPS[i]));
        if (v) v->Release(); if (p) p->Release();
    }
    if (ok) { D3D11_BUFFER_DESC bd = { 16, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 }; ok = SUCCEEDED(s_dev->CreateBuffer(&bd, nullptr, &s_smCB)); }
    for (int i = 0; i < 2 && ok; i++) {
        D3D11_SAMPLER_DESC sd = {}; sd.Filter = i == 0 ? D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT : D3D11_FILTER_MIN_MAG_MIP_POINT;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sd.MaxLOD = D3D11_FLOAT32_MAX; ok = SUCCEEDED(s_dev->CreateSamplerState(&sd, &s_smSmp[i]));
    }
    struct { UINT w, h, pitch; DXGI_FORMAT f; const void* data; ID3D11ShaderResourceView** srv; } tex[2] = {
        { AREATEX_WIDTH, AREATEX_HEIGHT, AREATEX_PITCH, DXGI_FORMAT_R8G8_UNORM, areaTexBytes, &s_smAreaSRV },
        { SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, SEARCHTEX_PITCH, DXGI_FORMAT_R8_UNORM, searchTexBytes, &s_smSearchSRV } };
    for (auto& t : tex) if (ok) {
        D3D11_TEXTURE2D_DESC d = {}; d.Width = t.w; d.Height = t.h; d.MipLevels = 1; d.ArraySize = 1; d.Format = t.f; d.SampleDesc.Count = 1; d.Usage = D3D11_USAGE_IMMUTABLE; d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA sd = { t.data, t.pitch, 0 }; ID3D11Texture2D* tx = nullptr;
        ok = SUCCEEDED(s_dev->CreateTexture2D(&d, &sd, &tx)) && SUCCEEDED(s_dev->CreateShaderResourceView(tx, nullptr, t.srv)); if (tx) tx->Release();
    }
    InterlockedExchange(&s_smState, ok ? 2 : 3);
    if (ok) Log("SMAA: the mod's own (Ultra) ready, %.1f s to compile; the game's SMAA is off", (GetTickCount() - t0) / 1000.0);
    else Log("SMAA: the mod's own could not be set up; the game's SMAA stays");
    extern void ApplyGameVideoOptions(); ApplyGameVideoOptions();
    return 0;
}
void SmaaWanted() {
    if ((cfg.antiAliasing != 2 && !TaaSmaaOn()) || !s_dev || InterlockedCompareExchange(&s_smState, 1, 0) != 0) return;
    if (HANDLE h = CreateThread(nullptr, 0, SmaaCompile, nullptr, 0, nullptr)) CloseHandle(h); else InterlockedExchange(&s_smState, 3);
}
static bool SmaaTargets(const D3D11_TEXTURE2D_DESC& d, DXGI_FORMAT view) {
    if (s_smCopy && s_smDesc.Width == d.Width && s_smDesc.Height == d.Height && s_smDesc.Format == d.Format && s_smView == view) return true;
    ID3D11DeviceChild** all[8] = { (ID3D11DeviceChild**)&s_smCopySRV, (ID3D11DeviceChild**)&s_smCopy, (ID3D11DeviceChild**)&s_smEdgesSRV, (ID3D11DeviceChild**)&s_smEdgesRTV,
                                   (ID3D11DeviceChild**)&s_smEdges, (ID3D11DeviceChild**)&s_smBlendSRV, (ID3D11DeviceChild**)&s_smBlendRTV, (ID3D11DeviceChild**)&s_smBlend };
    for (auto* x : all) if (*x) { (*x)->Release(); *x = nullptr; }
    D3D11_TEXTURE2D_DESC cd = d; cd.MipLevels = 1; cd.ArraySize = 1; cd.Usage = D3D11_USAGE_DEFAULT; cd.BindFlags = D3D11_BIND_SHADER_RESOURCE; cd.CPUAccessFlags = 0; cd.MiscFlags = 0; cd.Format = Typeless(d.Format);
    D3D11_SHADER_RESOURCE_VIEW_DESC sv = {}; sv.Format = view; sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; sv.Texture2D.MipLevels = 1;
    bool ok = SUCCEEDED(s_dev->CreateTexture2D(&cd, nullptr, &s_smCopy)) && SUCCEEDED(s_dev->CreateShaderResourceView(s_smCopy, &sv, &s_smCopySRV));
    D3D11_TEXTURE2D_DESC td = {}; td.Width = d.Width; td.Height = d.Height; td.MipLevels = 1; td.ArraySize = 1; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    td.Format = DXGI_FORMAT_R8G8_UNORM;
    if (ok) ok = SUCCEEDED(s_dev->CreateTexture2D(&td, nullptr, &s_smEdges)) && SUCCEEDED(s_dev->CreateShaderResourceView(s_smEdges, nullptr, &s_smEdgesSRV)) && SUCCEEDED(s_dev->CreateRenderTargetView(s_smEdges, nullptr, &s_smEdgesRTV));
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    if (ok) ok = SUCCEEDED(s_dev->CreateTexture2D(&td, nullptr, &s_smBlend)) && SUCCEEDED(s_dev->CreateShaderResourceView(s_smBlend, nullptr, &s_smBlendSRV)) && SUCCEEDED(s_dev->CreateRenderTargetView(s_smBlend, nullptr, &s_smBlendRTV));
    if (ok) { s_smDesc = d; s_smView = view; Log("SMAA: on the tone-mapped picture, %ux%u format %d", d.Width, d.Height, (int)d.Format); }
    else { static int n = 0; if (n++ < 3) Log("SMAA: no room for its textures (%ux%u format %d)", d.Width, d.Height, (int)d.Format);
        for (auto* x : all) if (*x) { (*x)->Release(); *x = nullptr; } }
    return ok;
}
volatile LONG g_smaaFrame = -1; static LONG s_smWFrame = -100;
ID3D11ShaderResourceView* SmaaWeightsThisFrame() { return s_smWFrame == s_frameNo && s_smBlendSRV ? s_smBlendSRV : nullptr; }
static void Smaa(ID3D11DeviceContext* c) {
    if (!s_dev || s_smState != 2) return;
    g_smaaFrame = s_frameNo;
    ID3D11RenderTargetView* rt[8] = {}; ID3D11DepthStencilView* ds = nullptr; c->OMGetRenderTargets(8, rt, &ds);
    ID3D11Texture2D* tex = nullptr; D3D11_RENDER_TARGET_VIEW_DESC rvd = {};
    if (rt[0]) { ID3D11Resource* r = nullptr; rt[0]->GetResource(&r); rt[0]->GetDesc(&rvd); if (r) { r->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&tex); r->Release(); } }
    D3D11_TEXTURE2D_DESC d = {}; if (tex) tex->GetDesc(&d);
    bool ok = tex && d.SampleDesc.Count == 1 && rvd.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D && d.Width >= 64;
    AcquireSRWLockExclusive(&s_fxLock);
    if (ok) ok = SmaaTargets(d, rvd.Format);
    if (ok) {
        if (d.MipLevels == 1 && d.ArraySize == 1) c->CopyResource(s_smCopy, tex); else c->CopySubresourceRegion(s_smCopy, 0, 0, 0, 0, tex, rvd.Texture2D.MipSlice, nullptr);
        ID3D11BlendState* bs = nullptr; float bf[4]; UINT sm; c->OMGetBlendState(&bs, bf, &sm);
        ID3D11DepthStencilState* dss = nullptr; UINT sref; c->OMGetDepthStencilState(&dss, &sref);
        ID3D11RasterizerState* rs = nullptr; c->RSGetState(&rs); UINT nv = 16; D3D11_VIEWPORT vp[16]; c->RSGetViewports(&nv, vp);
        ID3D11VertexShader* vs = nullptr; c->VSGetShader(&vs, nullptr, nullptr); ID3D11PixelShader* ps = nullptr; c->PSGetShader(&ps, nullptr, nullptr);
        ID3D11GeometryShader* gs = nullptr; c->GSGetShader(&gs, nullptr, nullptr);
        ID3D11ShaderResourceView* srv[5] = {}; c->PSGetShaderResources(0, 5, srv); ID3D11Buffer* pcb = nullptr; c->PSGetConstantBuffers(0, 1, &pcb);
        ID3D11Buffer* vcb = nullptr; c->VSGetConstantBuffers(0, 1, &vcb); ID3D11SamplerState* smp[2] = {}; c->PSGetSamplers(0, 2, smp);
        D3D11_PRIMITIVE_TOPOLOGY topo; c->IAGetPrimitiveTopology(&topo); ID3D11InputLayout* il = nullptr; c->IAGetInputLayout(&il);
        D3D11_MAPPED_SUBRESOURCE m; if (SUCCEEDED(c->Map(s_smCB, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) { float k[4] = { 1.0f / d.Width, 1.0f / d.Height, (float)d.Width, (float)d.Height }; memcpy(m.pData, k, 16); c->Unmap(s_smCB, 0); }
        D3D11_VIEWPORT v = { 0, 0, (float)d.Width, (float)d.Height, 0, 1 }; static const float zero[4] = {};
        ID3D11ShaderResourceView* none[5] = {};
        c->OMSetBlendState(nullptr, nullptr, 0xffffffff); c->OMSetDepthStencilState(nullptr, 0); c->RSSetState(nullptr); c->RSSetViewports(1, &v);
        c->IASetInputLayout(nullptr); c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); c->GSSetShader(nullptr, nullptr, 0);
        c->VSSetConstantBuffers(0, 1, &s_smCB); c->PSSetConstantBuffers(0, 1, &s_smCB); c->PSSetSamplers(0, 2, s_smSmp);
        bool weightsOnly = cfg.antiAliasing != 2 && TaaSmaaOn() && g_taaNew && s_taa3 && !s_taa3Broken; if (weightsOnly) GtBegin(c, 2);
        // 1: edges (from the copy of the picture)
        c->PSSetShaderResources(0, 5, none); c->ClearRenderTargetView(s_smEdgesRTV, zero); c->OMSetRenderTargets(1, &s_smEdgesRTV, nullptr);
        c->VSSetShader(s_smVS[0], nullptr, 0); o_PSSetShader(c, s_smPS[0], nullptr, 0); c->PSSetShaderResources(0, 1, &s_smCopySRV); o_Draw(c, 3, 0);
        // 2: blend weights (from the edges, with the area and search textures)
        c->ClearRenderTargetView(s_smBlendRTV, zero); c->OMSetRenderTargets(1, &s_smBlendRTV, nullptr);
        ID3D11ShaderResourceView* b2[5] = { nullptr, s_smEdgesSRV, nullptr, s_smAreaSRV, s_smSearchSRV }; c->PSSetShaderResources(0, 5, b2);
        c->VSSetShader(s_smVS[1], nullptr, 0); o_PSSetShader(c, s_smPS[1], nullptr, 0); o_Draw(c, 3, 0);
        // 3: neighbourhood blending, into the picture itself (not for TAA's fallback: the resolve blends with the weights
        // only where a pixel has too few past frames)
        c->PSSetShaderResources(0, 5, none);
        if (weightsOnly) { s_smWFrame = s_frameNo; GtEnd(c, 2); }
        else { c->OMSetRenderTargets(1, rt, nullptr);
            ID3D11ShaderResourceView* b3[5] = { s_smCopySRV, nullptr, s_smBlendSRV, nullptr, nullptr }; c->PSSetShaderResources(0, 5, b3);
            c->VSSetShader(s_smVS[2], nullptr, 0); o_PSSetShader(c, s_smPS[2], nullptr, 0); o_Draw(c, 3, 0); }
        c->PSSetShaderResources(0, 5, none);
        c->OMSetRenderTargets(8, rt, ds); c->OMSetBlendState(bs, bf, sm); c->OMSetDepthStencilState(dss, sref); c->RSSetState(rs); c->RSSetViewports(nv, vp);
        c->VSSetShader(vs, nullptr, 0); o_PSSetShader(c, ps, nullptr, 0); c->GSSetShader(gs, nullptr, 0); c->PSSetShaderResources(0, 5, srv);
        c->PSSetConstantBuffers(0, 1, &pcb); c->VSSetConstantBuffers(0, 1, &vcb); c->PSSetSamplers(0, 2, smp);
        c->IASetPrimitiveTopology(topo); c->IASetInputLayout(il);
        if (bs) bs->Release(); if (dss) dss->Release(); if (rs) rs->Release(); if (vs) vs->Release(); if (ps) ps->Release(); if (gs) gs->Release();
        for (auto* x : srv) if (x) x->Release(); if (pcb) pcb->Release(); if (vcb) vcb->Release(); for (auto* x : smp) if (x) x->Release(); if (il) il->Release();
    }
    ReleaseSRWLockExclusive(&s_fxLock);
    for (auto* r : rt) if (r) r->Release(); if (ds) ds->Release(); if (tex) tex->Release();
}

// ---- screenshots: PNG in "Screenshots" next to the game
struct Shot { std::vector<uint8_t> px; UINT w, h; char path[MAX_PATH]; bool jpeg; };
static char s_shotPath[MAX_PATH]; static volatile LONG s_shotUi = 0;
static DWORD WINAPI SaveShot(void* p) {
    Shot* s = (Shot*)p; CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    wchar_t path[MAX_PATH];
    if (*s->path) MultiByteToWideChar(CP_UTF8, 0, s->path, -1, path, MAX_PATH);
    else { char dir[MAX_PATH]; snprintf(dir, sizeof dir, "%s\\Screenshots", GameDir()); CreateDirectoryA(dir, nullptr);
        SYSTEMTIME t; GetLocalTime(&t); _snwprintf(path, MAX_PATH, L"%hs\\Sunset Overdrive %04d-%02d-%02d %02d-%02d-%02d.png", dir, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond); }
    IWICImagingFactory* f = nullptr; IWICBitmapEncoder* e = nullptr; IWICStream* st = nullptr; IWICBitmapFrameEncode* fr = nullptr; bool ok = false;
    std::vector<uint8_t> rgb;
    if (s->jpeg) { rgb.resize((size_t)s->w * s->h * 3); for (size_t i = 0, n = (size_t)s->w * s->h; i < n; i++) { rgb[i*3] = s->px[i*4]; rgb[i*3+1] = s->px[i*4+1]; rgb[i*3+2] = s->px[i*4+2]; } }
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) && SUCCEEDED(f->CreateStream(&st)) &&
        SUCCEEDED(st->InitializeFromFilename(path, GENERIC_WRITE)) && SUCCEEDED(f->CreateEncoder(s->jpeg ? GUID_ContainerFormatJpeg : GUID_ContainerFormatPng, nullptr, &e)) &&
        SUCCEEDED(e->Initialize(st, WICBitmapEncoderNoCache)) && SUCCEEDED(e->CreateNewFrame(&fr, nullptr)) && SUCCEEDED(fr->Initialize(nullptr)) &&
        SUCCEEDED(fr->SetSize(s->w, s->h))) {
        WICPixelFormatGUID pf = s->jpeg ? GUID_WICPixelFormat24bppBGR : GUID_WICPixelFormat32bppBGRA; fr->SetPixelFormat(&pf);
        if (s->jpeg) ok = SUCCEEDED(fr->WritePixels(s->h, s->w * 3, (UINT)rgb.size(), rgb.data()));
        else ok = SUCCEEDED(fr->WritePixels(s->h, s->w * 4, (UINT)s->px.size(), s->px.data()));
        ok = ok && SUCCEEDED(fr->Commit()) && SUCCEEDED(e->Commit());
    }
    if (fr) fr->Release(); if (e) e->Release(); if (st) st->Release(); if (f) f->Release();
    Log(ok ? "Screenshot saved: %ls" : "Screenshot failed: %ls", path); delete s; CoUninitialize(); return 0;
}
// Developer test hook: a half-size JPEG at the given path; ui = after the menu is drawn.
static volatile LONG s_shotCrop[4] = {};
void DevShotCrop(int x, int y, int w, int h) { s_shotCrop[0] = x; s_shotCrop[1] = y; s_shotCrop[2] = w; s_shotCrop[3] = h; }
static volatile LONG s_shotsTaken = 0;
LONG ScreenshotsTaken() { return s_shotsTaken; }
void RequestScreenshotTo(const char* path, bool ui) { strncpy(s_shotPath, path, MAX_PATH - 1); InterlockedExchange(&s_shotUi, ui ? 1 : 0); InterlockedExchange(&s_shotRequest, 1); }
static float Half(uint16_t h) { uint32_t s = (h >> 15) & 1, e = (h >> 10) & 31, m = h & 1023; float v = e == 0 ? m / 1024.0f / 16384.0f : e == 31 ? 65504.f : ldexpf(1.0f + m / 1024.0f, (int)e - 15); return s ? -v : v; }
static void TakeShot(ID3D11Texture2D* bb) {
    D3D11_TEXTURE2D_DESC d; bb->GetDesc(&d); ID3D11Texture2D* src = bb; ID3D11Texture2D* res = nullptr;
    if (d.SampleDesc.Count > 1) { D3D11_TEXTURE2D_DESC r = d; r.SampleDesc = { 1, 0 }; r.BindFlags = 0; if (FAILED(s_dev->CreateTexture2D(&r, nullptr, &res))) return; s_ctx->ResolveSubresource(res, 0, bb, 0, d.Format); src = res; }
    D3D11_TEXTURE2D_DESC sd = d; sd.SampleDesc = { 1, 0 }; sd.Usage = D3D11_USAGE_STAGING; sd.BindFlags = 0; sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ; sd.MiscFlags = 0; sd.MipLevels = 1; sd.ArraySize = 1;
    ID3D11Texture2D* stg = nullptr; if (FAILED(s_dev->CreateTexture2D(&sd, nullptr, &stg))) { if (res) res->Release(); return; }
    s_ctx->CopyResource(stg, src); D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(s_ctx->Map(stg, 0, D3D11_MAP_READ, 0, &m))) {
        Shot* s = new Shot(); s->w = d.Width; s->h = d.Height; s->px.resize((size_t)d.Width * d.Height * 4); strcpy(s->path, s_shotPath); s->jpeg = *s_shotPath != 0 && !strstr(s_shotPath, ".png"); *s_shotPath = 0;   // dev: .png = full size
        for (UINT y = 0; y < d.Height; y++) { const uint8_t* row = (const uint8_t*)m.pData + (size_t)y * m.RowPitch; uint8_t* o = &s->px[(size_t)y * d.Width * 4];
            for (UINT x = 0; x < d.Width; x++, o += 4) {
                switch (d.Format) {
                case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: case DXGI_FORMAT_B8G8R8X8_UNORM: o[0] = row[x*4]; o[1] = row[x*4+1]; o[2] = row[x*4+2]; break;
                case DXGI_FORMAT_R10G10B10A2_UNORM: { uint32_t v = ((const uint32_t*)row)[x]; o[2] = (uint8_t)((v & 1023) >> 2); o[1] = (uint8_t)(((v >> 10) & 1023) >> 2); o[0] = (uint8_t)(((v >> 20) & 1023) >> 2); break; }
                case DXGI_FORMAT_R16G16B16A16_FLOAT: { const uint16_t* h = (const uint16_t*)row + x * 4; for (int k = 0; k < 3; k++) { float f = Half(h[k]); f = f < 0 ? 0 : f > 1 ? 1 : f; o[2 - k] = (uint8_t)(powf(f, 1 / 2.2f) * 255 + .5f); } break; }
                default: o[2] = row[x*4]; o[1] = row[x*4+1]; o[0] = row[x*4+2]; break;   // RGBA8
                }
                o[3] = 255;
            } }
        s_ctx->Unmap(stg, 0);
        if (!s->jpeg && s_shotCrop[2] > 0 && s_shotCrop[3] > 0) {   // dev "crop x y w h": full-size pictures of that part only
            UINT cx = (UINT)s_shotCrop[0], cy = (UINT)s_shotCrop[1], cw = (UINT)s_shotCrop[2], ch = (UINT)s_shotCrop[3];
            if (cx < s->w && cy < s->h) { if (cx + cw > s->w) cw = s->w - cx; if (cy + ch > s->h) ch = s->h - cy;
                std::vector<uint8_t> o((size_t)cw * ch * 4);
                for (UINT y = 0; y < ch; y++) memcpy(&o[(size_t)y * cw * 4], &s->px[((size_t)(cy + y) * s->w + cx) * 4], (size_t)cw * 4);
                s->px.swap(o); s->w = cw; s->h = ch; } }
        if (s->jpeg && s->w >= 1280) {   // half size for test pictures
            UINT w2 = s->w / 2, h2 = s->h / 2; std::vector<uint8_t> o((size_t)w2 * h2 * 4);
            for (UINT y = 0; y < h2; y++) for (UINT x = 0; x < w2; x++) for (int c = 0; c < 4; c++) { size_t a = ((size_t)(y*2) * s->w + x*2) * 4 + c, b = a + (size_t)s->w * 4;
                o[((size_t)y * w2 + x) * 4 + c] = (uint8_t)((s->px[a] + s->px[a+4] + s->px[b] + s->px[b+4] + 2) / 4); }
            s->px.swap(o); s->w = w2; s->h = h2; }
        CloseHandle(CreateThread(nullptr, 0, SaveShot, s, 0, nullptr));
    }
    stg->Release(); if (res) res->Release();
    InterlockedIncrement(&s_shotsTaken);
}

static void ReleaseTargets() {
    if (s_rtv) { s_rtv->Release(); s_rtv = nullptr; }
    if (s_copySRV) { s_copySRV->Release(); s_copySRV = nullptr; } if (s_copy) { s_copy->Release(); s_copy = nullptr; }
}
static volatile ULONGLONG s_lastPresentAt = 0;    // when the game last showed a frame (the Vulkan watch below)
unsigned long long LastPresentAt() { return s_lastPresentAt; }
static volatile LONG s_fakeFreeze = 0;            // dev test: frames stop counting, as if the game froze
static volatile DWORD s_presentTid = 0; DWORD PresentThreadId() { return s_presentTid; }
static void OnPresent(IDXGISwapChain* sw) {
    s_presentTid = GetCurrentThreadId();
    if (!s_fakeFreeze) s_lastPresentAt = GetTickCount64();
    if (!s_ready) {
        DXGI_SWAP_CHAIN_DESC d; if (FAILED(sw->GetDesc(&d))) return;
        ID3D11Device* dev = nullptr; if (FAILED(sw->GetDevice(__uuidof(ID3D11Device), (void**)&dev)) || !dev) return;
        if (!s_dev) { s_dev = dev; dev->GetImmediateContext(&s_ctx); HookDevice(s_dev, s_ctx); } else dev->Release();
#ifdef SOR_DEV
        PerfDevice(s_dev, s_ctx);
#endif
        s_swap = sw; OverlayInit(d.OutputWindow, s_dev, s_ctx); s_ready = true; CheckGameBuild(); UpdateGameHooks(); InstallFixes();
        Log("First frame: %ux%u, format %d, %u buffers, %s, swap effect %d", d.BufferDesc.Width, d.BufferDesc.Height, (int)d.BufferDesc.Format, d.BufferCount, d.Windowed ? "windowed" : "exclusive fullscreen", (int)d.SwapEffect);
        VulkanFirstFrame();
    }
    CaptureFrameBoundary();
    PromptsFrame(s_ctx);
    ID3D11Texture2D* bb = nullptr; if (FAILED(sw->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb)) || !bb) return;
    D3D11_TEXTURE2D_DESC bd; bb->GetDesc(&bd);
    if (!s_rtv || bd.Width != s_bbW || bd.Height != s_bbH || bd.Format != s_bbFmt) { ReleaseTargets(); s_bbW = bd.Width; s_bbH = bd.Height; s_bbFmt = bd.Format; s_dev->CreateRenderTargetView(bb, nullptr, &s_rtv); }
    Sharpen(bb);
    if (!s_shotUi && InterlockedExchange(&s_shotRequest, 0)) TakeShot(bb);
    if (s_rtv) OverlayFrame(s_rtv, bd.Width, bd.Height);
    if (s_shotUi && InterlockedExchange(&s_shotRequest, 0)) { InterlockedExchange(&s_shotUi, 0); TakeShot(bb); }
    bb->Release();
}
static void Summary() {
    static DWORD first = 0; static bool done = false; if (done) return; if (!first) first = GetTickCount(); if (GetTickCount() - first < 30000) return; done = true;
    Log("Shaders: %ld seen, %ld with names; tone-map variants %d/16, lens dirt %d, lens flare %d, outlines %d", (long)g_shaderCount, (long)g_shaderReflected, s_toneVariants, s_found[1], s_found[2], s_found[3]);
}
#ifdef SOR_DEV
template <class F> static HRESULT TimedPresent(F call) {
    PerfBeforePresent(); LARGE_INTEGER a, b, f; QueryPerformanceCounter(&a); HRESULT h = call(); QueryPerformanceCounter(&b); QueryPerformanceFrequency(&f);
    s_presentCallMs = (float)((b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart); PerfAfterPresent(); return h;
}
#define PRESENT_CALL(x) TimedPresent([&] { return x; })
#else
#define PRESENT_CALL(x) (x)
#endif
static HRESULT STDMETHODCALLTYPE Hook_Present(IDXGISwapChain* sw, UINT sync, UINT fl) {
    Summary();
    if (!(fl & DXGI_PRESENT_TEST)) { PERF(kPfPresentMod); OnPresent(sw); DisplayPump(); Limit(); Measure(); StutterFrame(); UiQualityReport(); }
#ifdef SOR_DEV
    g_devPresentSync = (LONG)sync; g_devPresentFlags = (LONG)fl;
#endif
    return PRESENT_CALL(o_Present(sw, sync, fl));
}
static HRESULT STDMETHODCALLTYPE Hook_Present1(IDXGISwapChain1* sw, UINT sync, UINT fl, const DXGI_PRESENT_PARAMETERS* p) {
    if (!(fl & DXGI_PRESENT_TEST)) { PERF(kPfPresentMod); OnPresent(sw); DisplayPump(); Limit(); Measure(); StutterFrame(); UiQualityReport(); }
    return PRESENT_CALL(o_Present1(sw, sync, fl, p));
}
static HRESULT STDMETHODCALLTYPE Hook_Resize(IDXGISwapChain* sw, UINT n, UINT w, UINT h, DXGI_FORMAT f, UINT fl) {
    ReleaseTargets(); OverlayShutdown();
#ifdef SOR_DEV
    Log("dev: ResizeBuffers asked for %ux%u", w, h);
#endif
    { DXGI_SWAP_CHAIN_DESC d0; UINT nw, nh; if (SUCCEEDED(sw->GetDesc(&d0)) && d0.Windowed) {
        UINT rw = w, rh = h; if (!rw || !rh) { RECT cr; GetClientRect(d0.OutputWindow, &cr); rw = cr.right - cr.left; rh = cr.bottom - cr.top; }
        if (WindowedBufferSize(rw, rh, &nw, &nh)) { w = nw; h = nh; } } }
    HRESULT r = o_Resize(sw, n, w, h, f, fl);
    DXGI_SWAP_CHAIN_DESC d; if (SUCCEEDED(sw->GetDesc(&d))) { Log("Resolution %ux%u (%s)", d.BufferDesc.Width, d.BufferDesc.Height, d.Windowed ? "windowed" : "fullscreen");
        DisplayOnSwapChain(d.OutputWindow, d.BufferDesc.Width, d.BufferDesc.Height, d.Windowed != 0); }
    return r;
}
static HRESULT STDMETHODCALLTYPE Hook_SetFullscreen(IDXGISwapChain* sw, BOOL full, IDXGIOutput* o) {
    if (full && DisplayForceWindowed()) { static int n = 0; if (n++ < 3) Log("Exclusive fullscreen asked for: staying in a borderless window"); full = FALSE; o = nullptr; HRESULT r = o_SetFullscreen(sw, FALSE, nullptr); DisplayApply(); return r; }
    return o_SetFullscreen(sw, full, o);
}
static void HookSwapChain(IDXGISwapChain* sw) {
    static bool done = false; if (done) return; done = true;
    Hook(VT(sw, 8), (void*)Hook_Present, (void**)&o_Present, "Present");
    Hook(VT(sw, 10), (void*)Hook_SetFullscreen, (void**)&o_SetFullscreen, "SetFullscreenState");
    Hook(VT(sw, 13), (void*)Hook_Resize, (void**)&o_Resize, "ResizeBuffers");
    IDXGISwapChain1* s1 = nullptr; if (SUCCEEDED(sw->QueryInterface(__uuidof(IDXGISwapChain1), (void**)&s1)) && s1) { Hook(VT(s1, 22), (void*)Hook_Present1, (void**)&o_Present1, "Present1"); s1->Release(); }
}
static void FixDesc(DXGI_SWAP_CHAIN_DESC* d) {
    Log("Swap chain asked for: %ux%u format %d, %u buffers, %s, swap effect %d, flags %x, window %p", d->BufferDesc.Width, d->BufferDesc.Height, (int)d->BufferDesc.Format, d->BufferCount,
        d->Windowed ? "windowed" : "fullscreen", (int)d->SwapEffect, d->Flags, (void*)d->OutputWindow);
    if (!d->Windowed && DisplayForceWindowed()) { d->Windowed = TRUE; Log("  made windowed (borderless)"); }
    { UINT nw, nh; if (d->Windowed && WindowedBufferSize(d->BufferDesc.Width, d->BufferDesc.Height, &nw, &nh)) { d->BufferDesc.Width = nw; d->BufferDesc.Height = nh; Log("  picture size %ux%u (resolution / render scale)", nw, nh); } }
    DisplayOnSwapChain(d->OutputWindow, d->BufferDesc.Width, d->BufferDesc.Height, d->Windowed != 0);
}
// Factories come in two kinds while Vulkan is on: DXVK's, and Windows' (the Steam overlay makes its own). Each kind's
// CreateSwapChain is hooked with its own trampoline. A DXVK device handed to a Windows factory is sent to DXVK's.
bool IsDxvkObject(void* com);
static CreateSwapChain_t o_CS[2]; static CreateSwapChainHwnd_t o_CSH[2];
static bool InDxvk(uintptr_t a);
static void Where(const char* what, void* p) { char d[160]; DescribeAddress(p, d, sizeof d); Log("  %s: %s%s", what, d, InDxvk((uintptr_t)p) ? "  [DXVK]" : ""); }
template <int K> static HRESULT STDMETHODCALLTYPE Hook_CS(IDXGIFactory* f, IUnknown* dev, DXGI_SWAP_CHAIN_DESC* d, IDXGISwapChain** out) {
    static int n = 0; if (cfg.verbose && n++ < 3) { Log("CreateSwapChain (slot %d) called", K); Where("caller", __builtin_return_address(0)); Where("factory QI", (*(void***)f)[0]); Where("factory CreateSwapChain", (*(void***)f)[10]); if (dev) Where("device QI", (*(void***)dev)[0]); Where("this hook's original", (void*)o_CS[K]); }
    DXGI_SWAP_CHAIN_DESC c; if (d) { c = *d; FixDesc(&c); d = &c; }
    HRESULT h = o_CS[K](f, dev, d, out);
    if (SUCCEEDED(h) && out && *out) HookSwapChain(*out); else Log("CreateSwapChain failed: %08lx (%s factory, %s device)", (unsigned long)h, K ? "DXVK" : "Windows", dev && IsDxvkObject(dev) ? "DXVK" : "Windows");
    return h;
}
template <int K> static HRESULT STDMETHODCALLTYPE Hook_CSH(IDXGIFactory2* f, IUnknown* dev, HWND w, const DXGI_SWAP_CHAIN_DESC1* d, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fs, IDXGIOutput* o, IDXGISwapChain1** out) {
    DXGI_SWAP_CHAIN_FULLSCREEN_DESC c; if (fs && !fs->Windowed && DisplayForceWindowed()) { c = *fs; c.Windowed = TRUE; fs = &c; o = nullptr; }
    HRESULT h = o_CSH[K](f, dev, w, d, fs, o, out);
    if (d && SUCCEEDED(h) && FromGame(__builtin_return_address(0))) DisplayOnSwapChain(w, d->Width, d->Height, !fs || fs->Windowed);   // the game's own, once made
    if (SUCCEEDED(h) && out && *out) HookSwapChain(*out);
    else {      // something asking again and again (once a frame) is logged a few times, with who asked, then counted
        static volatile LONG n = 0; LONG k = InterlockedIncrement(&n);
        if (k <= 3 || (k & (k - 1)) == 0) { char who[160]; DescribeAddress(__builtin_return_address(0), who, sizeof who);
            Log("CreateSwapChainForHwnd failed: %08lx (%s factory, asked from %s%s, %ld time(s) so far)", (unsigned long)h, K ? "DXVK" : "Windows", who, FromGame(__builtin_return_address(0)) ? ", the game" : "", (long)k); }
    }
    return h;
}
static void HookFactory(IUnknown* f) {
    static bool done[2]; if (!f) return; int k = IsDxvkObject(f) ? 1 : 0; if (done[k]) return; done[k] = true;
    IDXGIFactory* f0 = nullptr; if (SUCCEEDED(f->QueryInterface(__uuidof(IDXGIFactory), (void**)&f0)) && f0) { Hook(VT(f0, 10), k ? (void*)Hook_CS<1> : (void*)Hook_CS<0>, (void**)&o_CS[k], k ? "CreateSwapChain (DXVK)" : "CreateSwapChain"); f0->Release(); }
    IDXGIFactory2* f2 = nullptr; if (SUCCEEDED(f->QueryInterface(__uuidof(IDXGIFactory2), (void**)&f2)) && f2) { Hook(VT(f2, 15), k ? (void*)Hook_CSH<1> : (void*)Hook_CSH<0>, (void**)&o_CSH[k], k ? "CreateSwapChainForHwnd (DXVK)" : "CreateSwapChainForHwnd"); f2->Release(); }
}

// ------------------------------------------------------------ entry points the game imports
typedef HRESULT (WINAPI *CreateFactory_t)(REFIID, void**);
typedef HRESULT (WINAPI *CreateDevice_t)(IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*, UINT, UINT, ID3D11Device**, D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);
typedef HRESULT (WINAPI *CreateDeviceSC_t)(IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*, UINT, UINT, const DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**, ID3D11Device**, D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);
static CreateFactory_t o_CF1, o_CF; static CreateDevice_t o_CD; static CreateDeviceSC_t o_CDSC;

// ------------------------------------------------------------ Vulkan through DXVK
// DXVK lives in the "dxvk" folder next to Sunset.exe, so turning it off is a setting rather than a file to delete.
// The game's own import slots for CreateDXGIFactory1 and D3D11CreateDevice are pointed at DXVK, so from the game's side
// it is exactly as if DXVK's DLLs sat next to Sunset.exe. Windows' d3d11.dll and dxgi.dll stay loaded for everyone else:
// the Steam overlay asks Windows' DXGI for factories of its own, some of them while DXVK is creating its Vulkan instance.
// If DXVK cannot start (no Vulkan driver, no suitable GPU) the game quietly gets DirectX 11.
static CreateFactory_t vk_CF1, vk_CF; static CreateDevice_t vk_CD; static CreateDeviceSC_t vk_CDSC;
static bool s_vkTried, s_vkOn; static char s_vkGpu[128];
static uintptr_t s_vkLo, s_vkHi, s_vkDxgiLo, s_vkDxgiHi;    // DXVK's d3d11.dll and dxgi.dll in memory
static void Range(HMODULE m, uintptr_t* lo, uintptr_t* hi) { auto* dos = (IMAGE_DOS_HEADER*)m; auto* nt = (IMAGE_NT_HEADERS*)((char*)m + dos->e_lfanew); *lo = (uintptr_t)m; *hi = *lo + nt->OptionalHeader.SizeOfImage; }
static bool InDxvk(uintptr_t a) { return (a >= s_vkLo && a < s_vkHi) || (a >= s_vkDxgiLo && a < s_vkDxgiHi); }
static void** FindImport(HMODULE mod, const char* dll, const char* fn) {
    char* base = (char*)mod; auto* nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT]; if (!dir.VirtualAddress) return nullptr;
    for (auto* id = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); id->Name; id++) {
        if (_stricmp(base + id->Name, dll)) continue;
        auto* names = (IMAGE_THUNK_DATA*)(base + (id->OriginalFirstThunk ? id->OriginalFirstThunk : id->FirstThunk)); auto* slots = (void**)(base + id->FirstThunk);
        for (int i = 0; names[i].u1.AddressOfData; i++)
            if (!IMAGE_SNAP_BY_ORDINAL(names[i].u1.Ordinal) && !strcmp(((IMAGE_IMPORT_BY_NAME*)(base + names[i].u1.AddressOfData))->Name, fn)) return &slots[i];
    }
    return nullptr;
}
static bool PatchSlot(void** slot, void* to, void** old) { DWORD pr; if (!slot || !VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &pr)) return false; *old = *slot; *slot = to; VirtualProtect(slot, sizeof(void*), pr, &pr); return true; }
static void MarkerPath(char* out, size_t n) { snprintf(out, n, "%s\\SunsetOverdriveReborn.vulkan-starting", ModDir()); }
static DWORD WINAPI VulkanWatch(void*);
static bool VulkanReady() {
    if (s_vkTried) return s_vkOn; s_vkTried = true;
    if (!cfg.vulkan) { Log("Renderer: DirectX 11"); return false; }
    char marker[MAX_PATH]; MarkerPath(marker, sizeof marker);
    WIN32_FILE_ATTRIBUTE_DATA md;
    if (GetFileAttributesExA(marker, GetFileExInfoStandard, &md) && md.nFileSizeLow > 0) {   // the last Vulkan start never showed a frame
        DeleteFileA(marker); cfg.vulkan = 0; SaveOneSetting("Display", "Vulkan", 0); VulkanFellBack();
        Log("Renderer: the last start with Vulkan did not reach the first frame, so Vulkan is now off (DirectX 11)"); return false;
    }
    char dir[MAX_PATH]; snprintf(dir, sizeof dir, "%s\\dxvk", GameDir());
    char v[MAX_PATH + 32];
    if (!GetEnvironmentVariableA("DXVK_CONFIG_FILE", nullptr, 0)) { snprintf(v, sizeof v, "%s\\dxvk.conf", dir); SetEnvironmentVariableA("DXVK_CONFIG_FILE", v); }
    if (!GetEnvironmentVariableA("DXVK_LOG_PATH", nullptr, 0)) SetEnvironmentVariableA("DXVK_LOG_PATH", dir);
    if (!GetEnvironmentVariableA("DXVK_LOG_LEVEL", nullptr, 0)) SetEnvironmentVariableA("DXVK_LOG_LEVEL", cfg.verbose ? "info" : "warn");
    snprintf(v, sizeof v, "%s\\dxgi.dll", dir);  HMODULE g = LoadLibraryExA(v, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    snprintf(v, sizeof v, "%s\\d3d11.dll", dir); HMODULE d = g ? LoadLibraryExA(v, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH) : nullptr;
    if (!g || !d) { Log("Renderer: DXVK is not in %s (error %lu), using DirectX 11", dir, GetLastError()); return false; }
    vk_CF1 = (CreateFactory_t)GetProcAddress(g, "CreateDXGIFactory1"); vk_CF = (CreateFactory_t)GetProcAddress(g, "CreateDXGIFactory");
    vk_CD = (CreateDevice_t)GetProcAddress(d, "D3D11CreateDevice"); vk_CDSC = (CreateDeviceSC_t)GetProcAddress(d, "D3D11CreateDeviceAndSwapChain");
    if (!vk_CF1 || !vk_CF || !vk_CD || !vk_CDSC) { Log("Renderer: the DXVK files are incomplete, using DirectX 11"); return false; }
    Range(d, &s_vkLo, &s_vkHi); Range(g, &s_vkDxgiLo, &s_vkDxgiHi);
    // DXVK's d3d11 imports CreateDXGIFactory1 from "dxgi.dll", which the loader bound to the copy already in memory:
    // Windows'. Point it at DXVK's dxgi, as if both sat in one folder (a DXVK device on a Windows adapter cannot make a swap chain).
    { void* old; void** slot = FindImport(d, "dxgi.dll", "CreateDXGIFactory1"); if (slot && *slot != (void*)vk_CF1 && !PatchSlot(slot, (void*)vk_CF1, &old)) Log("Renderer: could not join DXVK's d3d11 and dxgi"); }
    if (cfg.verbose) Log("Renderer: DXVK dxgi at %p (Windows' at %p), DXVK d3d11 at %p (Windows' at %p)", (void*)g, (void*)GetModuleHandleA("C:\\Windows\\System32\\dxgi.dll"), (void*)d, (void*)GetModuleHandleA("C:\\Windows\\System32\\d3d11.dll"));
    IDXGIFactory1* f = nullptr; IDXGIAdapter1* a = nullptr; HRESULT h = vk_CF1(__uuidof(IDXGIFactory1), (void**)&f);
    if (SUCCEEDED(h) && f) h = f->EnumAdapters1(0, &a);
    if (FAILED(h) || !a) { if (f) f->Release(); Log("Renderer: Vulkan found no usable graphics card (%08lx), using DirectX 11", (unsigned long)h); return false; }
    DXGI_ADAPTER_DESC1 ad; if (SUCCEEDED(a->GetDesc1(&ad))) WideCharToMultiByte(CP_UTF8, 0, ad.Description, -1, s_vkGpu, sizeof s_vkGpu, nullptr, nullptr);
    a->Release(); f->Release();
    if (HANDLE m = CreateFileA(marker, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); m != INVALID_HANDLE_VALUE) { DWORD w; WriteFile(m, "starting", 8, &w, nullptr); CloseHandle(m); }
    Log("Renderer: Vulkan through DXVK " DXVK_VERSION " on %s", s_vkGpu);
    CloseHandle(CreateThread(nullptr, 0, VulkanWatch, nullptr, 0, nullptr));
    return s_vkOn = true;
}
// ------------------------------------------------------------ Vulkan: the graphics driver lost the device
// On some drivers the GPU can hang under Vulkan (seen on an AMD Radeon RX 9070 XT with DXVK 3.2.1: the game sitting on
// the title screen, alone or in split screen): the driver resets the GPU and DXVK reports VK_ERROR_DEVICE_LOST. DXVK
// cannot go on after that: the game's next wait for the GPU (a Map that reads a result back) never ends and the picture
// freezes for good. The mod watches for it (no frame for 6 seconds, and DXVK's log saying the device was lost) and
// restarts the game with DirectX 11 at once, so a freeze costs only what was played since the last autosave. When it
// happens again within a day, Vulkan is turned off in the settings (Display page) until the player turns it back on.
static bool DxvkSaysLost(const char* path, const FILETIME& since) {
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    FILETIME w; LARGE_INTEGER sz; bool lost = false;
    if (GetFileTime(f, nullptr, nullptr, &w) && CompareFileTime(&w, &since) >= 0 && GetFileSizeEx(f, &sz)) {
        static char buf[65537]; LONGLONG from = sz.QuadPart > 65536 ? sz.QuadPart - 65536 : 0; LARGE_INTEGER at; at.QuadPart = from;
        DWORD got = 0; if (SetFilePointerEx(f, at, nullptr, FILE_BEGIN) && ReadFile(f, buf, 65536, &got, nullptr)) { buf[got] = 0; lost = strstr(buf, "VK_ERROR_DEVICE_LOST") != nullptr; }
    }
    CloseHandle(f); return lost;
}
void RestartGameWith(const wchar_t* extra);
#ifdef SOR_DEV
// Dev test of the watch: DXVK's log gets a device-lost line and frames stop counting.
void DevFakeDeviceLost() {
    char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\dxvk\\Sunset_d3d11.log", GameDir());
    HANDLE f = CreateFileA(p, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) { const char t[] = "err:   DxvkSubmissionQueue: Command submission failed: VK_ERROR_DEVICE_LOST (test)\n"; DWORD w; WriteFile(f, t, sizeof t - 1, &w, nullptr); CloseHandle(f); }
    InterlockedExchange(&s_fakeFreeze, 1); Log("dev: pretending the Vulkan device was lost");
}
#endif
static DWORD WINAPI VulkanWatch(void*) {
    FILETIME start; GetSystemTimeAsFileTime(&start);
    char logp[MAX_PATH]; snprintf(logp, sizeof logp, "%s\\dxvk\\Sunset_d3d11.log", GameDir());
    for (;;) {
        Sleep(2000);
        ULONGLONG last = s_lastPresentAt; if (!last || GetTickCount64() - last < 6000) continue;
        HWND w = GameWindow(); if (w && IsIconic(w)) continue;          // minimized: no frames is normal
        if (!DxvkSaysLost(logp, start)) continue;
        char mk[MAX_PATH]; snprintf(mk, sizeof mk, "%s\\SunsetOverdriveReborn.vulkan-lost", ModDir());
        WIN32_FILE_ATTRIBUTE_DATA md; FILETIME now; GetSystemTimeAsFileTime(&now);
        bool again = GetFileAttributesExA(mk, GetFileExInfoStandard, &md) &&
            ((((uint64_t)now.dwHighDateTime << 32) | now.dwLowDateTime) - (((uint64_t)md.ftLastWriteTime.dwHighDateTime << 32) | md.ftLastWriteTime.dwLowDateTime)) < 864000000000ull;
        if (again) { DeleteFileA(mk); cfg.vulkan = 0; SaveOneSetting("Display", "Vulkan", 0);
            Log("Renderer: the graphics driver lost the Vulkan device again (VK_ERROR_DEVICE_LOST, the second time today): Vulkan is now off (Display page), and the game restarts with DirectX 11"); }
        else { if (HANDLE m = CreateFileA(mk, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); m != INVALID_HANDLE_VALUE) { DWORD wr; WriteFile(m, "lost", 4, &wr, nullptr); CloseHandle(m); }
            Log("Renderer: the graphics driver lost the Vulkan device (VK_ERROR_DEVICE_LOST in DXVK's log, no frame for %llu s): the game froze there, so it restarts with DirectX 11 (Vulkan stays on for the next start)", (unsigned long long)((GetTickCount64() - last) / 1000)); }
        RestartGameWith(L" -sor_dx11");
        return 0;
    }
}
void VulkanFirstFrame() { if (s_vkOn) { char m[MAX_PATH]; MarkerPath(m, sizeof m); DeleteFileA(m); } }
bool IsDxvkObject(void* com) { void** vt = *(void***)com; return InDxvk((uintptr_t)vt[0]) || InDxvk((uintptr_t)vt[1]) || InDxvk((uintptr_t)vt[2]) || InDxvk((uintptr_t)vt[10]); }
bool RendererIsVulkan(const char** gpu) { if (gpu) *gpu = s_vkGpu; return s_vkOn; }

static void NoteCall(const char* what, void* ret, HRESULT h) { static LONG n = 0; if (!cfg.verbose || InterlockedIncrement(&n) > 24) return; char d[160]; DescribeAddress(ret, d, sizeof d); Log("%s from %s -> %08lx", what, d, (unsigned long)h); }
static bool FromDxvk(void* ret) { uintptr_t r = (uintptr_t)ret; return s_vkOn && r >= s_vkLo && r < s_vkHi; }
static HRESULT WINAPI Hook_CF1(REFIID r, void** f) { HRESULT h = FromDxvk(__builtin_return_address(0)) ? vk_CF1(r, f) : o_CF1(r, f); if (SUCCEEDED(h) && f && *f) HookFactory((IUnknown*)*f); return h; }
static HRESULT WINAPI Hook_CF(REFIID r, void** f) { HRESULT h = FromDxvk(__builtin_return_address(0)) ? vk_CF(r, f) : o_CF(r, f); if (SUCCEEDED(h) && f && *f) HookFactory((IUnknown*)*f); return h; }
static void LogAdapter(IDXGIAdapter* a, ID3D11Device* d) {
    IDXGIAdapter* own = nullptr;
    if (!a && d) { IDXGIDevice* dx = nullptr; if (SUCCEEDED(d->QueryInterface(__uuidof(IDXGIDevice), (void**)&dx)) && dx) { dx->GetAdapter(&own); dx->Release(); a = own; } }
    DXGI_ADAPTER_DESC ad; if (a && SUCCEEDED(a->GetDesc(&ad))) Log("Graphics card: %ls, %llu MB", ad.Description, (unsigned long long)(ad.DedicatedVideoMemory >> 20));
    if (own) own->Release();
}
static void AfterCreateDevice(HRESULT h, IDXGIAdapter* a, ID3D11Device** d, void* ret) {
    if (FAILED(h)) Log("Creating the Direct3D device failed: %08lx", (unsigned long)h);
    if (SUCCEEDED(h) && d && *d) { ID3D11DeviceContext* ctx = nullptr; (*d)->GetImmediateContext(&ctx);
        if (!s_dev && FromGame(ret)) { s_dev = *d; s_dev->AddRef(); s_ctx = ctx; HookDevice(s_dev, s_ctx); LogAdapter(a, s_dev);
            CheckGameBuild(); UpdateGameHooks(); InstallFixes();      // the game's code is decrypted by now
            IDXGIDevice* dx = nullptr; if (SUCCEEDED((*d)->QueryInterface(__uuidof(IDXGIDevice), (void**)&dx)) && dx) { IDXGIAdapter* ad = nullptr; if (SUCCEEDED(dx->GetAdapter(&ad)) && ad) { IDXGIFactory* f = nullptr; if (SUCCEEDED(ad->GetParent(__uuidof(IDXGIFactory), (void**)&f)) && f) { HookFactory(f); f->Release(); } ad->Release(); } dx->Release(); }
        } else if (ctx) ctx->Release(); }
}
static HRESULT WINAPI Hook_CD(IDXGIAdapter* a, D3D_DRIVER_TYPE t, HMODULE s, UINT fl, const D3D_FEATURE_LEVEL* lv, UINT nl, UINT sdk, ID3D11Device** d, D3D_FEATURE_LEVEL* got, ID3D11DeviceContext** c) {
    HRESULT h = o_CD(a, t, s, fl, lv, nl, sdk, d, got, c);
    AfterCreateDevice(h, a, d, __builtin_return_address(0));
    return h;
}
// The game's import slots, while Vulkan is on.
static CreateFactory_t s_iatCF1; static CreateDevice_t s_iatCD;      // what the slots held before (Windows' entry points)
static HRESULT WINAPI Vk_CF1(REFIID r, void** f) {
    if (!VulkanReady()) return s_iatCF1(r, f);
    HRESULT h = vk_CF1(r, f);
    { static int n = 0; if (cfg.verbose && n++ < 4) { Log("Game asked for a DXGI factory: DXVK's (%08lx)", (unsigned long)h); Where("caller", __builtin_return_address(0)); if (SUCCEEDED(h) && f && *f) { Where("factory QI", (*(void***)*f)[0]); Where("factory CreateSwapChain", (*(void***)*f)[10]); } } } if (SUCCEEDED(h) && f && *f) HookFactory((IUnknown*)*f); return h;
}
static HRESULT WINAPI Vk_CD(IDXGIAdapter* a, D3D_DRIVER_TYPE t, HMODULE s, UINT fl, const D3D_FEATURE_LEVEL* lv, UINT nl, UINT sdk, ID3D11Device** d, D3D_FEATURE_LEVEL* got, ID3D11DeviceContext** c) {
    if (!VulkanReady()) return s_iatCD(a, t, s, fl, lv, nl, sdk, d, got, c);
    if (a && !IsDxvkObject(a)) a = nullptr;                          // an adapter from Windows' DXGI: let DXVK pick its own
    HRESULT h = vk_CD(a, t, s, fl, lv, nl, sdk, d, got, c);
    if (cfg.verbose) { Log("Game asked for a device: DXVK's (%08lx)", (unsigned long)h); Where("caller", __builtin_return_address(0)); }
    AfterCreateDevice(h, a, d, __builtin_return_address(0));
    return h;
}
static void PointGameAtDxvk() {
    if (!cfg.vulkan) { extern bool SettingsOverridden(); Log("Renderer: DirectX 11%s", SettingsOverridden() ? " for this run (chosen on the command line, or after Vulkan stopped working)" : ""); return; }
    char p[MAX_PATH]; snprintf(p, sizeof p, "%s\\dxvk\\d3d11.dll", GameDir()); if (GetFileAttributesA(p) == INVALID_FILE_ATTRIBUTES) return;
    bool a = PatchSlot(FindImport(GetModuleHandleA(nullptr), "dxgi.dll", "CreateDXGIFactory1"), (void*)Vk_CF1, (void**)&s_iatCF1);
    bool b = PatchSlot(FindImport(GetModuleHandleA(nullptr), "d3d11.dll", "D3D11CreateDevice"), (void*)Vk_CD, (void**)&s_iatCD);
    if (!a || !b) Log("Renderer: the game's Direct3D imports were not found, Vulkan stays off");
}
static HRESULT WINAPI Hook_CDSC(IDXGIAdapter* a, D3D_DRIVER_TYPE t, HMODULE s, UINT fl, const D3D_FEATURE_LEVEL* lv, UINT nl, UINT sdk, const DXGI_SWAP_CHAIN_DESC* sd, IDXGISwapChain** sw, ID3D11Device** d, D3D_FEATURE_LEVEL* got, ID3D11DeviceContext** c) {
    DXGI_SWAP_CHAIN_DESC cp; if (sd && FromGame(__builtin_return_address(0))) { cp = *sd; FixDesc(&cp); sd = &cp; }
    HRESULT h = o_CDSC(a, t, s, fl, lv, nl, sdk, sd, sw, d, got, c);
    if (SUCCEEDED(h) && sw && *sw && FromGame(__builtin_return_address(0))) HookSwapChain(*sw);
    return h;
}
void InstallD3D() {
    HookExport("dxgi.dll", "CreateDXGIFactory1", (void*)Hook_CF1, (void**)&o_CF1);
    HookExport("dxgi.dll", "CreateDXGIFactory", (void*)Hook_CF, (void**)&o_CF);
    HookExport("d3d11.dll", "D3D11CreateDevice", (void*)Hook_CD, (void**)&o_CD);
    HookExport("d3d11.dll", "D3D11CreateDeviceAndSwapChain", (void*)Hook_CDSC, (void**)&o_CDSC);
    PointGameAtDxvk();
}
#ifdef SOR_DEV
// Developer: "selftest" - regression tests for 2.18's address fixes and lookup caches. Each line says PASS or FAIL.
void DevSelfTest() {
    int fails = 0; auto check = [&](bool ok, const char* what) { if (!ok) fails++; Log("selftest: %s %s", ok ? "PASS" : "FAIL", what); };
    // 1. a sampler the mod gave a sharper twin, then a different sampler at the same address: the twin must go
    D3D11_SAMPLER_DESC w = {}; w.Filter = D3D11_FILTER_ANISOTROPIC; w.AddressU = w.AddressV = w.AddressW = D3D11_TEXTURE_ADDRESS_WRAP; w.MaxAnisotropy = 7; w.MaxLOD = D3D11_FLOAT32_MAX; w.ComparisonFunc = D3D11_COMPARISON_NEVER;
    D3D11_SAMPLER_DESC c = w; c.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT; c.AddressU = c.AddressV = c.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    ID3D11SamplerState* x = nullptr;
    if (s_dev && o_CreateSampler && SUCCEEDED(o_CreateSampler(s_dev, &w, &x)) && x) {
        SamplerMade(x, &w); ID3D11SamplerState* t1 = BiasedTwin(x), *t2 = BiasedTwin(x);
        check(t1 != x && t1 == t2, "sampler: a world sampler gets a twin, and the cache gives the same one again");
        SamplerMade(x, &c);   // as if the game made a clamp/point sampler at this address
        AcquireSRWLockShared(&s_smpLock); bool gone = !s_smpWorld.count(x) && !s_smpTwin.count(x); ReleaseSRWLockShared(&s_smpLock);
        check(gone, "sampler: the old settings and twin are forgotten for the new sampler at the same address");
        check(BiasedTwin(x) == x, "sampler: the cache no longer gives the old twin");
        SamplerMade(x, &w); check(BiasedTwin(x) != x, "sampler: made again as a world sampler, it gets a twin again");
        SamplerMade(x, &c); x->Release();
    } else check(false, "sampler: could not make a test sampler");
    // 2. compute shaders: what the mod knew about an address goes when a new shader comes there
    void* fake = (void*)(uintptr_t)0x10000ull;
    AcquireSRWLockExclusive(&s_lock); s_dofCS[(ID3D11ComputeShader*)fake] = 3; ReleaseSRWLockExclusive(&s_lock);
    void* oldEdge = s_smaaEdgeCS; s_smaaEdgeCS = fake; CsMade(fake);
    AcquireSRWLockShared(&s_lock); bool dofGone = !s_dofCS.count((ID3D11ComputeShader*)fake); ReleaseSRWLockShared(&s_lock);
    check(dofGone, "compute shader: the depth of field clean-up no longer follows a new shader at a known address");
    check(s_smaaEdgeCS == nullptr, "compute shader: a new shader at the SMAA edge pass's address is not skipped");
    s_smaaEdgeCS = oldEdge;
    // 3. the pixel shader cache follows the map
    ShaderInfo a = {}, b = {}; void* fp = (void*)(uintptr_t)0x20000ull;
    AcquireSRWLockExclusive(&s_lock); s_ps[fp] = &a; ReleaseSRWLockExclusive(&s_lock); InterlockedIncrement(&s_psGen);
    bool first = Lookup(fp) == &a && Lookup(fp) == &a;
    AcquireSRWLockExclusive(&s_lock); s_ps[fp] = &b; ReleaseSRWLockExclusive(&s_lock); InterlockedIncrement(&s_psGen);
    bool second = Lookup(fp) == &b;
    AcquireSRWLockExclusive(&s_lock); s_ps.erase(fp); ReleaseSRWLockExclusive(&s_lock); InterlockedIncrement(&s_psGen);
    check(first && second && Lookup(fp) == nullptr, "pixel shader: the cache gives what the map has now (added, changed, gone)");
    Log("selftest: %s (%d failed)", fails ? "FAILED" : "all passed", fails);
}
#endif
