// desenhos sorteados com sombreadores de verdade; imprime um resumo da imagem de cada quadro
#include <d3d9.h>
#include <SDL2/SDL.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <unistd.h>
#define OK(x) do{HRESULT r_=(x);if(FAILED(r_)){printf("falhou %s %08x\n",#x,(unsigned)r_);exit(3);}}while(0)
static unsigned R=1; static int rn(int m){R=R*1103515245+12345;return (R>>16)%m;}
static DWORD T(int t){return ((t&7u)<<28)|((t&0x18u)<<8)|0x80000000u;}
static DWORD D(int t,int n,int m=15){return T(t)|(m<<16)|n;} static DWORD S(int t,int n){return T(t)|0xE40000u|n;}
int main(int c,char**v){ int fr=c>1?atoi(v[1]):20; R=c>2?atoi(v[2]):1; SDL_Init(SDL_INIT_VIDEO); SDL_Window*w=SDL_CreateWindow("x",0,0,640,480,SDL_WINDOW_VULKAN);
 IDirect3D9*d=Direct3DCreate9(32); D3DPRESENT_PARAMETERS pp{}; pp.BackBufferWidth=640;pp.BackBufferHeight=480;pp.BackBufferFormat=D3DFMT_A8R8G8B8;pp.BackBufferCount=1;pp.SwapEffect=D3DSWAPEFFECT_DISCARD;pp.hDeviceWindow=(HWND)w;pp.Windowed=1;pp.PresentationInterval=D3DPRESENT_INTERVAL_IMMEDIATE;pp.EnableAutoDepthStencil=1;pp.AutoDepthStencilFormat=D3DFMT_D24S8;
 IDirect3DDevice9*g; OK(d->CreateDevice(0,D3DDEVTYPE_HAL,(HWND)w,0x44,&pp,&g));
 const DWORD vs1[]={0xFFFE0300, 31|2<<24,0x80000000,D(1,0), 31|2<<24,0x80000005,D(1,1), 31|2<<24,0x80000000,D(6,0), 31|2<<24,0x80000005,D(6,1), 4|4<<24,D(6,0),S(1,0),S(2,0),S(2,1), 4|4<<24,D(6,1),S(1,1),S(2,2),S(2,5), 0xFFFF};
 const DWORD vs2[]={0xFFFE0300, 31|2<<24,0x80000000,D(1,0), 31|2<<24,0x80000005,D(1,1), 31|2<<24,0x80000000,D(6,0), 31|2<<24,0x80000005,D(6,1), 4|4<<24,D(6,0),S(1,0),S(2,0),S(2,1), 4|4<<24,D(6,1),S(1,1),S(2,40),S(2,2), 0xFFFF};
 const DWORD ps1[]={0xFFFF0300, 31|2<<24,0x80000005,D(1,0), 31|2<<24,0x90000000,D(10,0), 31|2<<24,0x90000000,D(10,1), 66|3<<24,D(0,0),S(1,0),S(10,0), 66|3<<24,D(0,1),S(1,0),S(10,1), 5|3<<24,D(0,0),S(0,0),S(2,0), 4|4<<24,D(8,0),S(0,1),S(2,1),S(0,0), 0xFFFF};
 const DWORD ps2[]={0xFFFF0300, 31|2<<24,0x80000005,D(1,0), 31|2<<24,0x90000000,D(10,3), 66|3<<24,D(0,0),S(1,0),S(10,3), 5|3<<24,D(8,0),S(0,0),S(2,7), 0xFFFF};
 const DWORD ps3[]={0xFFFF0300, 31|2<<24,0x80000005,D(1,0), 5|3<<24,D(8,0),S(1,0),S(2,3), 0xFFFF};
 IDirect3DVertexShader9*vs[2]; IDirect3DPixelShader9*ps[3]; OK(g->CreateVertexShader(vs1,&vs[0]));OK(g->CreateVertexShader(vs2,&vs[1]));OK(g->CreatePixelShader(ps1,&ps[0]));OK(g->CreatePixelShader(ps2,&ps[1]));OK(g->CreatePixelShader(ps3,&ps[2]));
 D3DVERTEXELEMENT9 el[]={{0,0,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_POSITION,0},{0,16,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_TEXCOORD,0},D3DDECL_END()}; IDirect3DVertexDeclaration9*vd; OK(g->CreateVertexDeclaration(el,&vd)); OK(g->SetVertexDeclaration(vd));
 auto mktex=[&]{IDirect3DTexture9*t; int s=4<<rn(4); OK(g->CreateTexture(s,s,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&t,0)); D3DLOCKED_RECT l; OK(t->LockRect(0,&l,0,0)); for(int y=0;y<s;y++)for(int x=0;x<s;x++)((DWORD*)((char*)l.pBits+y*l.Pitch))[x]=0xff000000|rn(32768)*511; OK(t->UnlockRect(0)); return t;};
 std::vector<IDirect3DTexture9*> tx; for(int i=0;i<60;i++)tx.push_back(mktex());
 struct IB{IDirect3DIndexBuffer9*b;int n;bool w;}; std::vector<IB> ib; std::vector<IDirect3DVertexBuffer9*> vb;
 for(int i=0;i<24;i++){IB b;b.n=6*(5+rn(60));b.w=i%3==0; OK(g->CreateIndexBuffer(b.n*(b.w?4:2),8,b.w?D3DFMT_INDEX32:D3DFMT_INDEX16,D3DPOOL_MANAGED,&b.b,0)); void*p;OK(b.b->Lock(0,0,&p,0)); for(int k=0;k<b.n;k++){int q=k/6%16,t="\0\1\2\2\1\3"[k%6]; int x=q*4+t; if(b.w)((DWORD*)p)[k]=x;else((WORD*)p)[k]=x;} OK(b.b->Unlock()); ib.push_back(b);}
 for(int i=0;i<12;i++){IDirect3DVertexBuffer9*b;OK(g->CreateVertexBuffer(32*128,8,0,D3DPOOL_MANAGED,&b,0)); float*p;OK(b->Lock(0,0,(void**)&p,0)); for(int k=0;k<128;k++){int q=k/4;*p++=(q%4)*.5f-1+(k&1)*.3f;*p++=(q/4%4)*.5f-1+(k>>1&1)*.3f;*p++=rn(100)*.01f;*p++=1;*p++=k&1;*p++=k>>1&1;*p++=rn(10)*.1f;*p++=1;} OK(b->Unlock()); vb.push_back(b);}
 IDirect3DIndexBuffer9*dib; OK(g->CreateIndexBuffer(20000,0x208,D3DFMT_INDEX16,D3DPOOL_DEFAULT,&dib,0)); int dpos=0;
 IDirect3DTexture9*rt[3]; IDirect3DSurface9*rs[3],*bb; for(int i=0;i<3;i++){OK(g->CreateTexture(640,480,1,1,D3DFMT_A8R8G8B8,D3DPOOL_DEFAULT,&rt[i],0));OK(rt[i]->GetSurfaceLevel(0,&rs[i]));} OK(g->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&bb));
 IDirect3DQuery9*qy; OK(g->CreateQuery(D3DQUERYTYPE_EVENT,&qy)); IDirect3DSurface9*off; OK(g->CreateOffscreenPlainSurface(640,480,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&off,0));
 g->SetRenderState(D3DRS_CULLMODE,1); g->SetRenderState(D3DRS_ALPHABLENDENABLE,0); unsigned long long tot=1469598103934665603ull;
 for(int f=0;f<fr;f++){ OK(g->BeginScene());
  for(int pass=0;pass<5;pass++){ IDirect3DSurface9*t=pass==4?bb:rs[pass%3]; OK(g->SetTexture(2,0)); for(int s=0;s<4;s++)g->SetTexture(s,0); OK(g->SetRenderTarget(0,t)); OK(g->Clear(0,0,rn(3)?3:2,0xff102030+pass,1,0));
   for(int k=0;k<220;k++){ if(rn(3)==0)OK(g->SetVertexShader(vs[rn(2)])); else if(!k)OK(g->SetVertexShader(vs[0])); if(!k||rn(3)==0)OK(g->SetPixelShader(ps[rn(3)]));
    float cs[16]; auto fill=[&]{for(float&x:cs)x=rn(1000)*.001f;}; if(!k||rn(2)){fill();cs[4]-=.5f;cs[5]-=.5f;cs[6]=0;cs[7]=0;cs[3]=1;cs[2]=.9f;OK(g->SetVertexShaderConstantF(0,cs,3));} if(rn(4)==0){fill();OK(g->SetVertexShaderConstantF(40,cs,1));OK(g->SetVertexShaderConstantF(5,cs+4,1));} if(!k||rn(3)==0){fill();OK(g->SetPixelShaderConstantF(rn(8),cs,2));}
    for(int s=0;s<4;s++)if(!k||rn(3)==0){ if(pass==4&&rn(12)==0)OK(g->SetTexture(s,rt[rn(3)])); else OK(g->SetTexture(s,rn(15)?tx[rn(rn(2)?6:60)]:0)); } if(rn(20)==0)OK(g->SetSamplerState(rn(4),D3DSAMP_MAGFILTER,1+rn(2)));
    if(rn(60)==0){int i=rn(60);tx[i]->Release();tx[i]=mktex();} if(rn(150)==0){OK(qy->Issue(D3DISSUE_END)); if(rn(2))while(qy->GetData(0,0,D3DGETDATA_FLUSH)==S_FALSE);}
    OK(g->SetStreamSource(0,vb[rn(12)],rn(3)*32*4,32));
    if(rn(5)==0){ int n=6*(1+rn(8)); bool dis=dpos+n>9000; if(dis)dpos=0; WORD*p; OK(dib->Lock(dpos*2,n*2,(void**)&p,dis?D3DLOCK_DISCARD:D3DLOCK_NOOVERWRITE)); int b=rn(12); for(int i=0;i<n;i++)p[i]=(b+i/6)%16*4+"\0\1\2\2\1\3"[i%6]; OK(dib->Unlock()); OK(g->SetIndices(dib)); OK(g->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,64,dpos,n/3)); dpos+=n; }
    else if(rn(6)==0) OK(g->DrawPrimitive(D3DPT_TRIANGLELIST,rn(60),2+rn(6)));
    else { IB&b=ib[rn(24)]; if(rn(4))OK(g->SetIndices(b.b)); else {OK(g->SetIndices(ib[0].b));} IB&u=rn(1)?b:b; IDirect3DIndexBuffer9*cur;OK(g->GetIndices(&cur)); IB*z=&u; for(auto&y:ib)if(y.b==cur)z=&y; cur->Release(); int q0=rn(z->n/6-1),q=1+rn(z->n/6-q0); OK(g->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,rn(3)*4,0,64,q0*6,q*2)); }
   } }
  OK(g->EndScene()); OK(g->GetRenderTargetData(bb,off)); D3DLOCKED_RECT l; OK(off->LockRect(&l,0,D3DLOCK_READONLY)); unsigned long long h=1469598103934665603ull; for(int y=0;y<480;y++)for(int x=0;x<640;x++)h=(h^(((DWORD*)((char*)l.pBits+y*l.Pitch))[x]&0xffffff))*1099511628211ull; off->UnlockRect(); tot=(tot^h)*1099511628211ull; if(f<3||f==fr-1)printf("quadro %d %016llx\n",f,h); OK(g->Present(0,0,0,0)); }
 printf("TOTAL %016llx\n",tot); fflush(stdout); _exit(0); }
