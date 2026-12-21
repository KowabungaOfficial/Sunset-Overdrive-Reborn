// ---- The mod's TAA, 2.16 (included by d3d.cpp just before TaaBefore)
// One pass in place of SMAA T2x's resolve, with three targets: the game's (the picture that goes on), the mod's own past
// frames at 16-bit float (colour and, in alpha, how many frames each pixel holds) and per-pixel statistics (view depth,
// luma mean and mean square over the past frames). Each choice below was measured in the game against a 1.5x render
// scale picture (dev crop/pngseq, tools in the 2.16 notes) before it was kept. Per pixel:
//  - motion: the game's own motion vectors, taken at the nearest pixel of the 3x3 (an edge moves with what is in front).
//    They are drawn with the jittered camera: a still pixel reads exactly this frame's jitter, which is taken off
//    (JVEL 2). Kept raw, the past was moved by up to half a pixel every frame (the softness of 2.12 to 2.15). With the
//    jitter off they match the mod's camera reprojection from the depth buffer (CamPrev, kept for the debug views);
//  - the current frame: the 3x3 around the pixel, each sample weighted by its distance to the pixel's centre after the
//    camera's jitter is taken off (exp(-4 d^2) still, exp(-2 d^2) from 4 pixels a frame at 1080p: softer where the
//    past counts for less), so every frame adds a correctly placed sample instead of a shifted one;
//  - the past frame: Catmull-Rom at the place the pixel came from, kept within the four texels around it (no rings);
//    thrown away where none of those four held this point's depth (uncovered: it was behind something) or off screen;
//  - clipped to the current 3x3's colours (YCoCg, mean +- gamma deviations within min/max); a still pixel that has
//    not changed beyond its own past variation (the jitter moving thin lines in and out) keeps its past instead of
//    being clipped each frame (flicker); how far it had to be pulled in lowers the count of frames it is worth;
//  - blended by count: 1/2, 2/3, 3/4 ... up to 98% while still (92% at 8 pixels a frame at 1080p and faster), less on
//    the characters' mask; where a pixel has fewer than 3 frames (just uncovered, off screen before, after a cut) the
//    current frame is taken from SMAA (the mod's SMAA 1x weights, blended here) when SMAA Fallback is on.
// Sharpening (TAA Sharpness) follows on the picture before the HUD and menus are drawn (FSR 1's RCAS: it never goes
// past the brightest and darkest of the four neighbours, so no halos and no new stair steps).
static const char* kTaa3Hlsl = R"TAA3(
#ifndef KFILT
#define KFILT 4.0
#endif
#ifndef JSRC
#define JSRC 1
#endif
#ifndef JSIGN
#define JSIGN 1.0
#endif
#ifndef GSTILL
#define GSTILL 1.25
#endif
#ifndef GMOVE
#define GMOVE 1.0
#endif
#ifndef WMAX
#define WMAX 0.98
#endif
#ifndef WMOVE
#define WMOVE 0.92
#endif
#ifndef SPEEDREF
#define SPEEDREF 8.0
#endif
#ifndef NMAX
#define NMAX 64.0
#endif
#ifndef KT
#define KT 2.0
#endif
#ifndef TEPS
#define TEPS 0.01
#endif
#ifndef STILLSPD
#define STILLSPD 0.5
#endif
#ifndef SWMAX
#define SWMAX 0.9
#endif
#ifndef HRING
#define HRING 1
#endif
#ifndef TSTAT
#define TSTAT 1
#endif
#ifndef DTOL
#define DTOL 0.04
#endif
#ifndef MASKK
#define MASKK 0.2
#endif
#ifndef FALLN
#define FALLN 3.0
#endif
#ifndef CLIPN
#define CLIPN 1
#endif
#ifndef DEBUGVIEW
#define DEBUGVIEW 0
#endif
#ifndef JVEL
#define JVEL 2
#endif
#ifndef KMOVE
#define KMOVE 2.0
#endif
#ifndef KSPD
#define KSPD 4.0
#endif
#ifndef VSRC
#define VSRC 1
#endif
#ifndef DISOCC
#define DISOCC 3
#endif
#ifndef DREL
#define DREL 0.25
#endif
#ifndef VTOL
#define VTOL 1.0
#endif
#ifndef VREL
#define VREL 0.2
#endif
#ifndef OBJM
#define OBJM 0
#endif
#ifndef OBJT
#define OBJT 0.5
#endif
#ifndef JVSX
#define JVSX 1.0
#endif
#ifndef JVSY
#define JVSY 1.0
#endif
SamplerState sP:register(s0); SamplerState sL:register(s2);
Texture2D tCur:register(t5); Texture2D tPrev:register(t6); Texture2D tVel:register(t7); Texture2D tMask:register(t8);
Texture2D<float> tDepth:register(t9); Texture2D tPrevS:register(t10); Texture2D tSmaaW:register(t11);
cbuffer PSMiscCB:register(b2){ float4 g_MiscA; float4 g_MiscB; float4 g_MiscC; float4 g_MiscD; };
cbuffer VPCur:register(b0){ float4 c_W2C[4]; float4 c_V2W[4]; float4 c_V2C[4]; float4 c_Skip[15]; float2 c_LDC; };
cbuffer VPPrev:register(b3){ float4 q_W2C[4]; float4 q_V2W[4]; float4 q_V2C[4]; float4 q_Skip[15]; float2 q_LDC; };
cbuffer SorTaa:register(b5){ float4 s_K; };     // x: past frames to use, y: SMAA weights bound, zw: the mod's jitter (dev)
struct I{ float4 p:SV_POSITION; float2 uv:TEXCOORD0; };
struct O{ float3 c:SV_Target0; float4 h:SV_Target1; float4 s:SV_Target2; };     // s: view depth, luma mean, luma mean square (this pixel's own over the past frames)
float3 toY(float3 c){ return float3(dot(c,float3(0.25,0.5,0.25)), dot(c,float3(0.5,0,-0.5)), dot(c,float3(-0.25,0.5,-0.25))); }
float3 toR(float3 c){ return float3(c.x+c.y-c.z, c.x+c.z, c.x-c.y-c.z); }
float LinZ(float d){ return clamp(c_LDC.y/(c_LDC.x-d), 0.0, 60000.0); }
float3 Hist(float2 uv, float2 sz){
  float2 pos=uv*sz; float2 tc=floor(pos-0.5)+0.5; float2 f=pos-tc;
  float2 w0=f*(-0.5+f*(1.0-0.5*f)), w1=1.0+f*f*(-2.5+1.5*f), w2=f*(0.5+f*(2.0-1.5*f)), w3=f*f*(-0.5+0.5*f);
  float2 w12=w1+w2; float2 t0=(tc-1)/sz, t3=(tc+2)/sz, t12=(tc+w2/w12)/sz;
  float a=w12.x*w0.y, b=w0.x*w12.y, c=w12.x*w12.y, d=w3.x*w12.y, e=w12.x*w3.y;
  float3 r=tPrev.SampleLevel(sL,float2(t12.x,t0.y),0).rgb*a + tPrev.SampleLevel(sL,float2(t0.x,t12.y),0).rgb*b + tPrev.SampleLevel(sL,t12,0).rgb*c
         + tPrev.SampleLevel(sL,float2(t3.x,t12.y),0).rgb*d + tPrev.SampleLevel(sL,float2(t12.x,t3.y),0).rgb*e;
  r=max(r/(a+b+c+d+e), 0);
#if HRING      // no overshoot past the four texels around the place (Catmull-Rom rings at hard edges)
  int2 q=int2(floor(pos-0.5)); int2 mx=int2(sz)-1; float3 t0_=tPrev.Load(int3(clamp(q,int2(0,0),mx),0)).rgb, t1_=tPrev.Load(int3(clamp(q+int2(1,0),int2(0,0),mx),0)).rgb,
    t2_=tPrev.Load(int3(clamp(q+int2(0,1),int2(0,0),mx),0)).rgb, t3_=tPrev.Load(int3(clamp(q+int2(1,1),int2(0,0),mx),0)).rgb;
  r=clamp(r, min(min(t0_,t1_),min(t2_,t3_)), max(max(t0_,t1_),max(t2_,t3_)));
#endif
  return r; }
float2 Vel(int2 p){ return tVel.Load(int3(p,0)).xy*127.5-63.5; }
float3 CamPrev(float2 uv, float d){      // where this pixel's point was in the frame before (uv, and its view depth then)
  float z=c_LDC.y/(c_LDC.x-d); float2 n=float2(uv.x*2.0-1.0, 1.0-uv.y*2.0);
  float3 vp=float3(n.x/c_V2C[0].x*z, n.y/c_V2C[1].y*z, z);
  float3 wp=vp.x*c_V2W[0].xyz+vp.y*c_V2W[1].xyz+vp.z*c_V2W[2].xyz+c_V2W[3].xyz;
  float3 dd=wp-q_V2W[3].xyz; float3 pv=float3(dot(dd,q_V2W[0].xyz), dot(dd,q_V2W[1].xyz), dot(dd,q_V2W[2].xyz));
  float2 pn=float2(q_V2C[0].x*pv.x, q_V2C[1].y*pv.y)/max(pv.z,1e-4);
  return float3(pn.x*0.5+0.5, 0.5-pn.y*0.5, pv.z); }
float2 Jit(float2 sz){                   // how far the camera's jitter moved the picture this frame, in pixels
#if JSRC==1
  return JSIGN*float2(c_V2C[2].x*sz.x*0.5, -c_V2C[2].y*sz.y*0.5);
#elif JSRC==2
  return JSIGN*s_K.zw;
#else
  return 0;
#endif
}
float3 SmaaPx(float2 uv, float2 px){     // SMAA 1x's neighbourhood blending for this pixel (after SMAA.hlsl, MIT)
  float4 a; a.x=tSmaaW.SampleLevel(sL,uv+float2(px.x,0),0).a; a.y=tSmaaW.SampleLevel(sL,uv+float2(0,px.y),0).g; a.wz=tSmaaW.SampleLevel(sL,uv,0).xz;
  if(dot(a,1.0)<1e-5) return tCur.SampleLevel(sL,uv,0).rgb;
  bool h=max(a.x,a.z)>max(a.y,a.w);
  float4 bo=h?float4(a.x,0,a.z,0):float4(0,a.y,0,a.w); float2 bw=h?a.xz:a.yw; bw/=dot(bw,1.0);
  float4 bc=bo*float4(px,-px)+uv.xyxy;
  return bw.x*tCur.SampleLevel(sL,bc.xy,0).rgb+bw.y*tCur.SampleLevel(sL,bc.zw,0).rgb; }
O main(I i){
  uint W,H; tCur.GetDimensions(W,H); float2 sz=float2(W,H), px=1.0/sz; int2 p=int2(i.p.xy); int2 mx=int2(W-1,H-1);
  float2 uv=(float2(p)+0.5)*px; float hs=1080.0/H;
  // motion, from the nearest pixel of the 3x3
  float dc=tDepth.Load(int3(p,0)); float zc=LinZ(dc); float zn=zc, dn=dc; int2 pn=p;
  [unroll] for(int y=-1;y<=1;y++) [unroll] for(int x=-1;x<=1;x++){ if(x==0&&y==0) continue;
    int2 q=clamp(p+int2(x,y),int2(0,0),mx); float d=tDepth.Load(int3(q,0)); float z=LinZ(d); if(z<zn){ zn=z; dn=d; pn=q; } }
  float2 uvn=(float2(pn)+0.5)*px; float3 cp=CamPrev(uvn,dn);
  float2 jc=float2(c_V2C[2].x*sz.x*0.5, -c_V2C[2].y*sz.y*0.5), jp=float2(q_V2C[2].x*sz.x*0.5, -q_V2C[2].y*sz.y*0.5);
  float2 vraw=Vel(pn), vo=vraw;
#if JVEL==1
  vo-=float2(JVSX,JVSY)*(jc-jp);
#elif JVEL==2   // the game's motion vectors include this frame's own jitter (measured: a still pixel reads exactly jc): out
  vo-=jc;
#endif
  float2 vc=(uvn-cp.xy)*sz;
#if VSRC==1     // the game's own motion (measured: it lines the past up far better than the mod's camera reprojection in motion)
  bool obj=true; float2 v=vo;
#elif OBJM
  bool obj=length(vo-vc)*hs>OBJT; float2 v=obj?vo:vc;
#else
  bool obj=dot(vo,vo)>0.0004; float2 v=obj?vo:vc;
#endif
  float2 puv=uv-v*px; float speed=length(v)*hs;
  // the current frame: 3x3 moments and the jitter-corrected filter
  float2 j=Jit(sz);
  float3 m1=0, m2=0, lo=1e5, hi=-1e5, cf=0, c0=0; float fw=0;
  float kf=lerp(KFILT,KMOVE,saturate(speed/KSPD));      // a softer current frame in motion, where the past counts for less
  [unroll] for(int y2=-1;y2<=1;y2++) [unroll] for(int x2=-1;x2<=1;x2++){
    float3 s=toY(tCur.Load(int3(clamp(p+int2(x2,y2),int2(0,0),mx),0)).rgb);
    if(x2==0&&y2==0) c0=s; m1+=s; m2+=s*s; lo=min(lo,s); hi=max(hi,s);
    float2 o=float2(x2,y2)-j; float k=exp(-kf*dot(o,o)); cf+=s*k; fw+=k; }
  cf/=fw; m1/=9.0; float3 sd=sqrt(max(m2/9.0-m1*m1,0));
  // the past
  bool ok=s_K.x>0.5 && all(puv>=0.0) && all(puv<=1.0);
  float n=0, rej=0, mu=cf.x, mt2=cf.x*cf.x; float3 h=cf;
  if(ok){
    h=toY(Hist(puv,sz)); n=tPrev.SampleLevel(sP,puv,0).a;
    // the 2x2 it came from: its depths then (uncovered: none of them had this point's depth) and its luma statistics
    float2 pp=puv*sz-0.5; int2 b=int2(floor(pp)); float2 fq=pp-b; float best=1e9; float2 st=0;
    [unroll] for(int k2=0;k2<4;k2++){ int2 o=int2(k2&1,k2>>1); int2 q=clamp(b+o,int2(0,0),mx); float4 S=tPrevS.Load(int3(q,0));
      float wb=(o.x?fq.x:1.0-fq.x)*(o.y?fq.y:1.0-fq.y); st+=S.yz*wb;
#if DISOCC==3   // uncovered: none of the four places it came from was at this point's depth (the past held another surface)
      best=min(best,abs(S.x-zn)/max(min(S.x,zn),0.01)); }
    if(best>DREL){ n=0; rej=1; }
#elif DISOCC==2
      best=min(best,length(S.xw-v)*hs); }
    if(best>VTOL+VREL*speed){ n=0; rej=1; }
#else
      best=min(best,abs(S.x-cp.z)/max(cp.z,0.01)); }
    if(!obj && best>DTOL){ n=0; rej=1; }
#endif
    else { mu=st.x; mt2=st.y; }
  }
  // this pixel's own variation over the past frames (the jitter moving thin lines and edges in and out): a pixel that
  // is still and has not changed beyond it keeps its past even where the current 3x3 alone would clip it (flicker)
  float sig=sqrt(max(mt2-mu*mu,0.0)); bool changed=abs(cf.x-mu)>KT*sig+TEPS;
  float g=lerp(GSTILL,GMOVE,saturate(speed/SPEEDREF));
  float3 bl=max(lo,m1-sd*g), bh=min(hi,m1+sd*g);
#if TSTAT
  { float still=saturate(1.0-speed/STILLSPD)*(n>=4.0?1.0:0.0)*(changed?0.0:1.0);
    bl.x=min(bl.x,mu-KT*sig*still); bh.x=max(bh.x,mu+KT*sig*still); }
#endif
  float nPre=n;
  float3 ctr=0.5*(bh+bl), ext=0.5*(bh-bl)+1e-5, dd=h-ctr; float3 u=abs(dd/ext); float m=max(u.x,max(u.y,u.z));
  if(m>1.0){ h=ctr+dd/m;
#if CLIPN
    n=n/m;
#endif
  }
  float mask=saturate(tMask.SampleLevel(sL,uv,0).x);
  float wmax=lerp(WMAX,WMOVE,saturate(speed/SPEEDREF))*(1.0-MASKK*mask);
  float w=ok?min(wmax,n/(n+1.0)):0.0;
  float3 cur=cf;
  if(s_K.y>0.5){ float3 sm=toY(SmaaPx(uv,px)); cur=lerp(sm,cf,saturate((n-1.0)/(FALLN-1.0))); }
  float wc=(1.0-w)/(1.0+max(cur.x,0)), wh=w/(1.0+max(h.x,0));
  float3 oy=(cur*wc+h*wh)/max(wc+wh,1e-5);
  float ws=(nPre>0.0 && !changed)?min(nPre/(nPre+1.0),SWMAX):0.0;
  O r; r.c=toR(oy); r.h=float4(r.c, min(n+1.0,NMAX)); r.s=float4(zc, lerp(cf.x,mu,ws), lerp(cf.x*cf.x,mt2,ws), 0);
#if DISOCC==2
  r.s.xw=v;
#endif
#if DEBUGVIEW==1
  r.c=float3(rej, saturate(n/NMAX), m>1.0?saturate((m-1.0)*0.5):0.0)*0.8+toR(c0).ggg*0.2;
#elif DEBUGVIEW==7
  r.c=uv.x<0.5?float3(saturate(0.5+vraw*0.5),0.0):float3(saturate(0.5+(jc-jp)*0.5),1.0);
#elif DEBUGVIEW==8
  r.c=float3(saturate(0.5+vo*0.5), obj?1.0:0.0);
#elif DEBUGVIEW==9
  r.c=float3(saturate(0.5+(vo-vc)*2.0), saturate(length(vc)*0.05));
#elif DEBUGVIEW==10   // which motion lines the past up with this frame: R game motion, G camera reprojection, B how far apart
  { float a=abs(cf.x-toY(Hist(uv-vo*px,sz)).x), b=abs(cf.x-toY(Hist(uv-vc*px,sz)).x);
    r.c=float3(saturate(a*4.0), saturate(b*4.0), saturate(length(vo-vc)*0.25)); }
#elif DEBUGVIEW==11   // R view depth (log), G the character mask, B depth of the past at the place it came from (log)
  { float z2=c_V2C[3].z/(dc*c_V2C[2].w-c_V2C[2].z);
    r.c=float3(saturate((log2(max(zc,1e-3))+10.0)/30.0), saturate((log2(max(abs(z2),1e-3))+10.0)/30.0), z2<0.0?1.0:0.0); }
#elif DEBUGVIEW==6
  r.c=float3(changed?1.0:0.0, saturate(sig*20.0), m>1.0?1.0:0.0);
#elif DEBUGVIEW==2
  r.c=float3(saturate(abs(v.x)*0.25), saturate(abs(v.y)*0.25), obj?1.0:0.0);
#elif DEBUGVIEW==3
  { float st=floor(uv.x*5.0); float3 a;
    if(st<1) a=float3(c_V2C[2].x*sz.x*0.5, c_V2C[2].y*sz.y*0.5, c_V2C[0].z*sz.x*0.5);
    else if(st<2) a=float3(c_V2C[1].z*sz.y*0.5, c_V2C[0].w*sz.x*0.5, c_V2C[1].w*sz.y*0.5);
    else if(st<3) a=float3(c_V2C[3].x*sz.x*0.5, c_V2C[3].y*sz.y*0.5, c_V2C[2].w);
    else if(st<4) a=float3(q_V2C[2].x*sz.x*0.5, q_V2C[2].y*sz.y*0.5, c_W2C[2].x*sz.x*0.5);
    else a=float3(s_K.z, s_K.w, c_W2C[2].y*sz.y*0.5);
    r.c=saturate(0.5+0.5*a); }
#elif DEBUGVIEW==4
  r.c=toR(c0);
#elif DEBUGVIEW==5
  r.c=toR(cf);
#endif
  return r; }
)TAA3";
// RCAS (AMD FidelityFX FSR 1's robust contrast adaptive sharpening, MIT): one lobe from the four neighbours, limited so
// the result stays between their darkest and brightest (no halos, no ringing), less where the picture is noisy.
static const char* kRcasHlsl = R"RCAS(
Texture2D t0:register(t0); cbuffer C:register(b0){ float k; float3 pad; };
struct V{ float4 p:SV_Position; };
V vs(uint id:SV_VertexID){ V o; float2 uv=float2((id<<1)&2,id&2); o.p=float4(uv*float2(2,-2)+float2(-1,1),0,1); return o; }
float3 L(int2 p,int2 o){ uint w,h; t0.GetDimensions(w,h); return t0.Load(int3(clamp(p+o,int2(0,0),int2(w-1,h-1)),0)).rgb; }
float Lu(float3 c){ return c.b*0.5+(c.r*0.5+c.g); }
float4 ps(V i):SV_Target{ int2 p=int2(i.p.xy);
  float3 b=saturate(L(p,int2(0,-1))), d=saturate(L(p,int2(-1,0))), e=saturate(L(p,int2(0,0))), f=saturate(L(p,int2(1,0))), h=saturate(L(p,int2(0,1)));
  float3 mn4=min(min(b,d),min(f,h)), mx4=max(max(b,d),max(f,h));
  float3 hitMin=mn4/(4.0*mx4+1e-5), hitMax=(1.0-mx4)/(4.0*mn4-4.0-1e-5);
  float3 lobeRGB=max(-hitMin,hitMax);
  float lobe=max(-0.1875,min(max(lobeRGB.r,max(lobeRGB.g,lobeRGB.b)),0.0))*k;
  float bL=Lu(b), dL=Lu(d), eL=Lu(e), fL=Lu(f), hL=Lu(h);
  float nz=0.25*(bL+dL+fL+hL)-eL; float rg=max(max(max(bL,dL),max(fL,hL)),eL)-min(min(min(bL,dL),min(fL,hL)),eL);
  nz=saturate(abs(nz)/max(rg,1e-5)); lobe*=-0.5*nz+1.0;
  return float4(saturate((lobe*(b+d+h+f)+e)/(4.0*lobe+1.0)),1); }
)RCAS";
static ID3D11PixelShader* volatile s_taa3 = nullptr; static ID3D11PixelShader* s_rcasPS = nullptr; static ID3D11VertexShader* s_rcasVS = nullptr;
static ID3D11Buffer *s_taa3CB = nullptr, *s_rcasCB = nullptr; static bool s_taa3Broken = false;
struct Tex3 { ID3D11Texture2D* t; ID3D11ShaderResourceView* s; ID3D11RenderTargetView* r; };
static Tex3 s_h3[2] = {}, s_z3[2] = {}; static UINT s_h3W = 0, s_h3H = 0; static int s_h3i = 0; static bool s_h3Valid = false; static LONG s_h3Frame = -100;
volatile LONG g_taaNew = 1; volatile LONG g_taaDebugView = 0;          // dev "taanew 0": the 2.16 resolve before this one, for comparisons
static void Rel3(Tex3& x) { if (x.r) x.r->Release(); if (x.s) x.s->Release(); if (x.t) x.t->Release(); x = {}; }
static bool Make3(Tex3& x, UINT w, UINT h, DXGI_FORMAT f) {
    D3D11_TEXTURE2D_DESC d = {}; d.Width = w; d.Height = h; d.MipLevels = 1; d.ArraySize = 1; d.Format = f; d.SampleDesc.Count = 1; d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    return SUCCEEDED(s_dev->CreateTexture2D(&d, nullptr, &x.t)) && SUCCEEDED(s_dev->CreateShaderResourceView(x.t, nullptr, &x.s)) && SUCCEEDED(s_dev->CreateRenderTargetView(x.t, nullptr, &x.r));
}
static ID3D11PixelShader* CompileTaa3(const D3D_SHADER_MACRO* m) {
    ID3DBlob *b = nullptr, *e = nullptr; ID3D11PixelShader* ps = nullptr;
    if (p_Compile && SUCCEEDED(p_Compile(kTaa3Hlsl, strlen(kTaa3Hlsl), "taa3", m, nullptr, "main", "ps_5_0", 1 << 15, 0, &b, &e)) && b) o_CreatePS(s_dev, b->GetBufferPointer(), b->GetBufferSize(), nullptr, &ps);
    if (!ps) Log("TAA: the 2.16 resolve did not compile%s%s", e ? ": " : "", e ? (const char*)e->GetBufferPointer() : "");
    if (b) b->Release(); if (e) e->Release();
    return ps;
}
static void MakeTaa3() {
    if (s_taa3 || s_taa3Broken || !p_Compile || !o_CreatePS || !s_dev) return;
    s_taa3 = CompileTaa3(nullptr);
    ID3DBlob *v = nullptr, *p = nullptr, *e = nullptr;
    bool ok = s_taa3 && SUCCEEDED(p_Compile(kRcasHlsl, strlen(kRcasHlsl), "rcas", nullptr, nullptr, "vs", "vs_5_0", 0, 0, &v, &e)) && SUCCEEDED(p_Compile(kRcasHlsl, strlen(kRcasHlsl), "rcas", nullptr, nullptr, "ps", "ps_5_0", 1 << 15, 0, &p, &e));
    if (ok) ok = SUCCEEDED(s_dev->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(), nullptr, &s_rcasVS)) && SUCCEEDED(o_CreatePS(s_dev, p->GetBufferPointer(), p->GetBufferSize(), nullptr, &s_rcasPS));
    D3D11_BUFFER_DESC bd = { 16, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 };
    if (ok) ok = SUCCEEDED(s_dev->CreateBuffer(&bd, nullptr, &s_taa3CB)) && SUCCEEDED(s_dev->CreateBuffer(&bd, nullptr, &s_rcasCB));
    if (e) { if (!ok) Log("TAA sharpening: %s", (const char*)e->GetBufferPointer()); e->Release(); }
    if (v) v->Release(); if (p) p->Release();
    if (!ok) { s_taa3Broken = true; Log("TAA: the 2.16 resolve is not available; the one before it is used"); return; }
    Log("TAA: ready (sixteen samples a pixel, jitter-corrected, depth-checked past frames at 16-bit, sharpening before the HUD)");
}
// ---- GPU timings (dev "gputime"): the resolve, the sharpening and SMAA's passes, averaged over the frames since asked
struct GpuTimer { ID3D11Query* q[4][3]; int i; double sum; int n; bool open; };
static GpuTimer s_gt[3] = {};      // 0 resolve, 1 sharpening, 2 SMAA (edges and weights)
static void GtBegin(ID3D11DeviceContext* c, int k) {
#ifdef SOR_DEV
    GpuTimer& t = s_gt[k]; int i = t.i & 3;
    if (!t.q[i][0]) { D3D11_QUERY_DESC d = { D3D11_QUERY_TIMESTAMP_DISJOINT, 0 }; D3D11_QUERY_DESC s = { D3D11_QUERY_TIMESTAMP, 0 };
        if (FAILED(s_dev->CreateQuery(&d, &t.q[i][0])) || FAILED(s_dev->CreateQuery(&s, &t.q[i][1])) || FAILED(s_dev->CreateQuery(&s, &t.q[i][2]))) return; }
    else {      // the oldest set (four frames ago): its result
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj; UINT64 a, b;
        if (c->GetData(t.q[i][0], &dj, sizeof dj, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK && c->GetData(t.q[i][1], &a, 8, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK &&
            c->GetData(t.q[i][2], &b, 8, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK && !dj.Disjoint && dj.Frequency && b >= a) { t.sum += (double)(b - a) * 1000.0 / dj.Frequency; t.n++; } }
    c->Begin(t.q[i][0]); c->End(t.q[i][1]); t.open = true;
#endif
}
static void GtEnd(ID3D11DeviceContext* c, int k) {
#ifdef SOR_DEV
    GpuTimer& t = s_gt[k]; if (!t.open) return; int i = t.i & 3; c->End(t.q[i][2]); c->End(t.q[i][0]); t.i++; t.open = false;
#endif
}
#ifdef SOR_DEV
static bool DevTaa3Compile(const D3D_SHADER_MACRO* m) { ID3D11PixelShader* ps = CompileTaa3(m); if (ps) InterlockedExchangePointer((void* volatile*)&s_taa3, ps); return ps != nullptr; }
void DevGpuTime() {
    static const char* nm[3] = { "resolve", "sharpening", "SMAA edges and weights" };
    for (int k = 0; k < 3; k++) { if (s_gt[k].n) Log("dev: GPU %s: %.3f ms (%d frames)", nm[k], s_gt[k].sum / s_gt[k].n, s_gt[k].n); else Log("dev: GPU %s: no frames", nm[k]); s_gt[k].sum = 0; s_gt[k].n = 0; }
}
void DevTaaNew(int on) { InterlockedExchange(&g_taaNew, on ? 1 : 0); s_h3Valid = false; Log("dev: TAA resolve: %s", on ? "2.16 (new)" : "2.16 before the rework"); }
#endif
// One full-screen pass of the mod's (src -> dst), keeping what the game had bound.
static void ModPass(ID3D11DeviceContext* c, ID3D11VertexShader* vsh, ID3D11PixelShader* psh, ID3D11ShaderResourceView* src, ID3D11RenderTargetView* dst, ID3D11Buffer* cb, UINT w, UINT h) {
    ID3D11RenderTargetView* rt[8] = {}; ID3D11DepthStencilView* ds = nullptr; c->OMGetRenderTargets(8, rt, &ds);
    ID3D11BlendState* bs = nullptr; float bf[4]; UINT sm; c->OMGetBlendState(&bs, bf, &sm);
    ID3D11DepthStencilState* dss = nullptr; UINT sref; c->OMGetDepthStencilState(&dss, &sref);
    ID3D11RasterizerState* rs = nullptr; c->RSGetState(&rs); UINT nv = 16; D3D11_VIEWPORT vp[16]; c->RSGetViewports(&nv, vp);
    ID3D11VertexShader* vs = nullptr; c->VSGetShader(&vs, nullptr, nullptr); ID3D11PixelShader* ps = nullptr; c->PSGetShader(&ps, nullptr, nullptr);
    ID3D11GeometryShader* gs = nullptr; c->GSGetShader(&gs, nullptr, nullptr);
    ID3D11ShaderResourceView* srv0 = nullptr; c->PSGetShaderResources(0, 1, &srv0); ID3D11Buffer* cb0 = nullptr; c->PSGetConstantBuffers(0, 1, &cb0);
    D3D11_PRIMITIVE_TOPOLOGY topo; c->IAGetPrimitiveTopology(&topo); ID3D11InputLayout* il = nullptr; c->IAGetInputLayout(&il);
    D3D11_VIEWPORT v = { 0, 0, (float)w, (float)h, 0, 1 };
    c->OMSetRenderTargets(1, &dst, nullptr); c->OMSetBlendState(nullptr, nullptr, 0xffffffff); c->OMSetDepthStencilState(nullptr, 0); c->RSSetState(nullptr); c->RSSetViewports(1, &v);
    c->IASetInputLayout(nullptr); c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); c->VSSetShader(vsh, nullptr, 0); c->GSSetShader(nullptr, nullptr, 0);
    o_PSSetShader(c, psh, nullptr, 0); c->PSSetShaderResources(0, 1, &src); c->PSSetConstantBuffers(0, 1, &cb);
    o_Draw(c, 3, 0);
    ID3D11ShaderResourceView* none = nullptr; c->PSSetShaderResources(0, 1, &none);
    c->OMSetRenderTargets(8, rt, ds); c->OMSetBlendState(bs, bf, sm); c->OMSetDepthStencilState(dss, sref); c->RSSetState(rs); c->RSSetViewports(nv, vp);
    c->VSSetShader(vs, nullptr, 0); o_PSSetShader(c, ps, nullptr, 0); c->GSSetShader(gs, nullptr, 0); c->PSSetShaderResources(0, 1, &srv0); c->PSSetConstantBuffers(0, 1, &cb0);
    c->IASetPrimitiveTopology(topo); c->IASetInputLayout(il);
    for (auto* r : rt) if (r) r->Release(); if (ds) ds->Release(); if (bs) bs->Release(); if (dss) dss->Release(); if (rs) rs->Release();
    if (vs) vs->Release(); if (ps) ps->Release(); if (gs) gs->Release(); if (srv0) srv0->Release(); if (cb0) cb0->Release(); if (il) il->Release();
}
ID3D11ShaderResourceView* SmaaWeightsThisFrame();      // the SMAA fallback's blend weights, when made this frame (below)
static LONG s_sharpFrame = -100;                       // the frame the picture was sharpened in (before the HUD)
struct Taa3State { bool on; ID3D11ShaderResourceView* old[7]; ID3D11Buffer *b0, *old3, *old5; ID3D11RenderTargetView* rt[8]; ID3D11DepthStencilView* ds; UINT w, h; int cur; };
static bool Taa3Before(ID3D11DeviceContext* c, Taa3State& s) {
    s = {};
    if (!g_taaNew || !s_taa3 || s_taa3Broken || s_camBroken) return false;
    c->OMGetRenderTargets(8, s.rt, &s.ds);
    bool ok = false;
    do {
        if (!s.rt[0] || !s.ds) break;
        ID3D11Resource* r = nullptr; s.rt[0]->GetResource(&r); ID3D11Texture2D* tex = nullptr; if (r) { r->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&tex); r->Release(); }
        if (!tex) break; D3D11_TEXTURE2D_DESC d; tex->GetDesc(&d); tex->Release();
        if (d.SampleDesc.Count != 1 || d.Width < 64) break;
        c->PSGetConstantBuffers(0, 1, &s.b0); D3D11_BUFFER_DESC bd = {}; if (s.b0) s.b0->GetDesc(&bd);
        if (!s.b0 || bd.ByteWidth != 736) break;
        if (!s_prevCB) { D3D11_BUFFER_DESC nd = {}; nd.ByteWidth = 736; nd.Usage = D3D11_USAGE_DEFAULT; nd.BindFlags = D3D11_BIND_CONSTANT_BUFFER; if (FAILED(s_dev->CreateBuffer(&nd, nullptr, &s_prevCB))) { s_prevCB = nullptr; break; } }
        ID3D11ShaderResourceView* dv = DepthSrv(s.ds); if (!dv) break;
        if (s_h3W != d.Width || s_h3H != d.Height || !s_h3[0].t) {
            for (int k = 0; k < 2; k++) { Rel3(s_h3[k]); Rel3(s_z3[k]); }
            bool made = true; for (int k = 0; k < 2 && made; k++) made = Make3(s_h3[k], d.Width, d.Height, DXGI_FORMAT_R16G16B16A16_FLOAT) && Make3(s_z3[k], d.Width, d.Height, DXGI_FORMAT_R16G16B16A16_FLOAT);
            if (!made) { for (int k = 0; k < 2; k++) { Rel3(s_h3[k]); Rel3(s_z3[k]); } s_taa3Broken = true; Log("TAA: no room for the 2.16 resolve's past frames (%ux%u); the one before it is used", d.Width, d.Height); break; }
            s_h3W = d.Width; s_h3H = d.Height; s_h3Valid = false; Log("TAA: past frames kept at %ux%u (16-bit colour, frame counts, depth and luma statistics)", d.Width, d.Height);
        }
        s.w = d.Width; s.h = d.Height; s.cur = s_h3i ^ 1;
        bool past = s_h3Valid && s_frameNo - s_h3Frame <= 2 && s_prevFrame == s_h3Frame;
#ifdef SOR_DEV
        { static int nlog = 0; if (s_h3Valid && !past && nlog < 40) { nlog++; Log("dev: TAA past dropped: frame %ld, history from %ld, camera from %ld", (long)s_frameNo, (long)s_h3Frame, (long)s_prevFrame); } }
#endif
        ID3D11ShaderResourceView* sw = SmaaWeightsThisFrame();
        extern volatile float g_taaJitX, g_taaJitY;
        D3D11_MAPPED_SUBRESOURCE m; if (SUCCEEDED(c->Map(s_taa3CB, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) { float k[4] = { past ? 1.0f : 0.0f, sw ? 1.0f : 0.0f, g_taaJitX, g_taaJitY }; memcpy(m.pData, k, 16); c->Unmap(s_taa3CB, 0); }
        c->PSGetShaderResources(5, 7, s.old); c->PSGetConstantBuffers(3, 1, &s.old3); c->PSGetConstantBuffers(5, 1, &s.old5);
        ID3D11ShaderResourceView* in[7] = { s.old[0], s_h3[s_h3i].s, s.old[2], s.old[3], dv, s_z3[s_h3i].s, sw };
        // the render targets first, without the depth buffer: an SRV of a depth buffer still bound for drawing is forced to
        // nothing by D3D11 (measured: the resolve read a constant depth until this order)
        ID3D11RenderTargetView* out[3] = { s.rt[0], s_h3[s.cur].r, s_z3[s.cur].r }; c->OMSetRenderTargets(3, out, nullptr);
        c->PSSetShaderResources(5, 7, in);
        ID3D11Buffer* b3 = past ? s_prevCB : s.b0; c->PSSetConstantBuffers(3, 1, &b3); c->PSSetConstantBuffers(5, 1, &s_taa3CB);
        o_PSSetShader(c, s_taa3, nullptr, 0);
        GtBegin(c, 0);
        ok = true;
    } while (0);
    if (!ok) { for (auto*& r : s.rt) if (r) { r->Release(); r = nullptr; } if (s.ds) { s.ds->Release(); s.ds = nullptr; } if (s.b0) { s.b0->Release(); s.b0 = nullptr; } return false; }
    s.on = true; return true;
}
static void Taa3After(ID3D11DeviceContext* c, Taa3State& s) {
    if (!s.on) return;
    GtEnd(c, 0);
    c->PSSetShaderResources(5, 7, s.old); for (auto* x : s.old) if (x) x->Release();
    c->PSSetConstantBuffers(3, 1, &s.old3); if (s.old3) s.old3->Release(); c->PSSetConstantBuffers(5, 1, &s.old5); if (s.old5) s.old5->Release();
    o_PSSetShader(c, s_taaBetter, nullptr, 0);
    c->OMSetRenderTargets(8, s.rt, s.ds);
    // TAA Sharpness, here: on the 3D picture only, before the HUD, menus and subtitles are drawn over it
    int amount = cfg.taaSharpen; if (amount > 100) amount = 100;
#ifdef SOR_DEV
    if (g_taaDebugView) amount = 0;           // a debug picture: as the resolve drew it
#endif
    if (amount > 0 && s_rcasPS) {
        D3D11_MAPPED_SUBRESOURCE m; if (SUCCEEDED(c->Map(s_rcasCB, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) { float k[4] = { amount / 100.0f, 0, 0, 0 }; memcpy(m.pData, k, 16); c->Unmap(s_rcasCB, 0); }
        GtBegin(c, 1); ModPass(c, s_rcasVS, s_rcasPS, s_h3[s.cur].s, s.rt[0], s_rcasCB, s.w, s.h); GtEnd(c, 1);
        s_sharpFrame = s_frameNo;
    }
    c->CopyResource(s_prevCB, s.b0); s_prevFrame = s_frameNo;
    s_h3i = s.cur; s_h3Valid = true; s_h3Frame = s_frameNo;
    if (!s_camOk) { InterlockedExchange(&s_camOk, 1); Log("TAA: on while the camera moves (the camera's motion followed per pixel)"); }
    for (auto* r : s.rt) if (r) r->Release(); if (s.ds) s.ds->Release(); if (s.b0) s.b0->Release();
}
