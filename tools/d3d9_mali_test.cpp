// Cena de teste das adaptações para Mali: texturas DXT, planos de recorte, texturas e buffers vazios (LINHAS=1: linhas). Uso: d3d9_mali_test saida.ppm
// texturas DXT, planos de recorte, linhas e texturas vazias; grava a imagem final
#include <d3d9.h>
#include <SDL2/SDL.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <unistd.h>
#define OK(x) do{HRESULT r_=(x);if(FAILED(r_)){printf("falhou %d %s %08x\n",__LINE__,#x,(unsigned)r_);fflush(stdout);_exit(3);}}while(0)
static unsigned R=7; static int rn(int m){R=R*1103515245+12345;return (R>>16)%m;}
static DWORD T(int t){return ((t&7u)<<28)|((t&0x18u)<<8)|0x80000000u;}
static DWORD D(int t,int n,int m=15){return T(t)|(m<<16)|n;} static DWORD S(int t,int n){return T(t)|0xE40000u|n;}
IDirect3DDevice9*g;
static void blk(BYTE*p,int bs,int smooth){ if(bs==16){for(int i=0;i<8;i++)p[i]=rn(256);p+=8;} int c=rn(32),c2=smooth?c:rn(32); WORD a=c<<11|rn(64)<<5|rn(32),b=c2<<11|rn(64)<<5|rn(32); memcpy(p,&a,2);memcpy(p+2,&b,2); for(int i=4;i<8;i++)p[i]=rn(256);}
static void fill(D3DLOCKED_RECT&l,int w,int h,int bs){for(int y=0;y<(h+3)/4;y++)for(int x=0;x<(w+3)/4;x++)blk((BYTE*)l.pBits+y*l.Pitch+x*bs,bs,x&1);}
struct V{float x,y,z,w;float u,v,s,q;}; struct FV{float x,y,z;DWORD c;float u,v,s;};
static void cell(int i,V*v){float x=-1+(i%8)*.25f,y=1-(i/8)*.25f;float P[4][2]={{0,0},{1,0},{0,1},{1,1}};for(int k=0;k<4;k++)v[k]={x+P[k][0]*.23f,y-P[k][1]*.23f,.5f,1,P[k][0],P[k][1],P[k][0]*2-1,1};}
int main(int c,char**v){ SDL_Init(SDL_INIT_VIDEO); SDL_Window*w=SDL_CreateWindow("x",0,0,512,512,SDL_WINDOW_VULKAN); IDirect3D9*d=Direct3DCreate9(32); if(!d){puts("sem d3d");_exit(4);}
 for(D3DFORMAT f:{D3DFMT_DXT1,D3DFMT_DXT3,D3DFMT_DXT5}) for(auto t:{D3DRTYPE_TEXTURE,D3DRTYPE_CUBETEXTURE}) for(DWORD u:{0,D3DUSAGE_QUERY_SRGBREAD,D3DUSAGE_QUERY_FILTER}) OK(d->CheckDeviceFormat(0,D3DDEVTYPE_HAL,D3DFMT_X8R8G8B8,u,t,f));
 D3DPRESENT_PARAMETERS pp{}; pp.BackBufferWidth=512;pp.BackBufferHeight=512;pp.BackBufferFormat=D3DFMT_A8R8G8B8;pp.BackBufferCount=1;pp.SwapEffect=D3DSWAPEFFECT_DISCARD;pp.hDeviceWindow=(HWND)w;pp.Windowed=1;pp.PresentationInterval=D3DPRESENT_INTERVAL_IMMEDIATE;
 OK(d->CreateDevice(0,D3DDEVTYPE_HAL,(HWND)w,0x44,&pp,&g));
 const DWORD vs1[]={0xFFFE0300,31|2<<24,0x80000000,D(1,0),31|2<<24,0x80000005,D(1,1),31|2<<24,0x80000000,D(6,0),31|2<<24,0x80000005,D(6,1),1|2<<24,D(6,0),S(1,0),1|2<<24,D(6,1),S(1,1),0xFFFF};
 auto mkps=[&](DWORD dim){const DWORD p[]={0xFFFF0300,31|2<<24,0x80000005,D(1,0),31|2<<24,0x80000000|dim<<27,D(10,0),66|3<<24,D(8,0),S(1,0),S(10,0),0xFFFF};IDirect3DPixelShader9*r;OK(g->CreatePixelShader(p,&r));return r;};
 IDirect3DVertexShader9*vs;OK(g->CreateVertexShader(vs1,&vs)); auto*p2=mkps(2),*pc=mkps(3);
 D3DVERTEXELEMENT9 el[]={{0,0,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_POSITION,0},{0,16,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_TEXCOORD,0},D3DDECL_END()},e2[]={{0,0,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_POSITION,0},{1,0,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_TEXCOORD,0},D3DDECL_END()};
 IDirect3DVertexDeclaration9*vd,*vd2;OK(g->CreateVertexDeclaration(el,&vd));OK(g->CreateVertexDeclaration(e2,&vd2));
 IDirect3DVertexBuffer9*vb;OK(g->CreateVertexBuffer(sizeof(V)*4*64,8,0,D3DPOOL_MANAGED,&vb,0));V*vp;OK(vb->Lock(0,0,(void**)&vp,0));for(int i=0;i<64;i++)cell(i,vp+4*i);OK(vb->Unlock());
 g->SetRenderState(D3DRS_CULLMODE,1); g->SetRenderState(D3DRS_LIGHTING,0); D3DFORMAT F[]={D3DFMT_DXT1,D3DFMT_DXT3,D3DFMT_DXT5,D3DFMT_DXT2,D3DFMT_DXT4}; int B[]={8,16,16,16,16};
 int n=0; IDirect3DSurface9*bb,*off;OK(g->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&bb));OK(g->CreateOffscreenPlainSurface(512,512,D3DFMT_A8R8G8B8,D3DPOOL_SYSTEMMEM,&off,0));
 for(int fr=0;fr<3;fr++){ n=0;R=7; OK(g->BeginScene());OK(g->Clear(0,0,1,0xff304050,1,0)); OK(g->SetStreamSource(0,vb,0,sizeof(V)));OK(g->SetVertexDeclaration(vd));OK(g->SetVertexShader(vs));OK(g->SetPixelShader(p2)); for(int s=0;s<2;s++){g->SetSamplerState(s,D3DSAMP_MIPFILTER,D3DTEXF_POINT);g->SetSamplerState(s,D3DSAMP_MAGFILTER,1);g->SetSamplerState(s,D3DSAMP_MINFILTER,1);}
  auto q=[&]{OK(g->DrawPrimitive(D3DPT_TRIANGLESTRIP,4*n,2));n++;}; std::vector<IUnknown*> del;
  for(int f=0;f<5;f++){ IDirect3DTexture9*t;D3DLOCKED_RECT l; int W=f==1?20:32,H=f==2?12:32; if(f==1)W=52,H=28; // tamanhos fora de potencia de 2
   OK(g->CreateTexture(W,H,0,0,F[f],D3DPOOL_MANAGED,&t,0)); for(unsigned m=0;m<t->GetLevelCount();m++){int a=W>>m?W>>m:1,b=H>>m?H>>m:1;OK(t->LockRect(m,&l,0,0));fill(l,a,b,B[f]);OK(t->UnlockRect(m));}
   OK(g->SetTexture(0,t)); for(int m=0;m<3;m++){g->SetSamplerState(0,D3DSAMP_MAXMIPLEVEL,m*2);q();} g->SetSamplerState(0,D3DSAMP_MAXMIPLEVEL,0); g->SetSamplerState(0,D3DSAMP_SRGBTEXTURE,1);q();g->SetSamplerState(0,D3DSAMP_SRGBTEXTURE,0);
   RECT r={8,4,20,12};OK(t->LockRect(0,&l,&r,0));fill(l,12,8,B[f]);OK(t->UnlockRect(0));q();
   IDirect3DTexture9*sy,*de;OK(g->CreateTexture(W,H,1,0,F[f],D3DPOOL_SYSTEMMEM,&sy,0));OK(g->CreateTexture(W,H,1,0,F[f],D3DPOOL_DEFAULT,&de,0));OK(sy->LockRect(0,&l,0,0));fill(l,W,H,B[f]);OK(sy->UnlockRect(0));OK(g->UpdateTexture(sy,de));OK(g->SetTexture(0,de));q();
   IDirect3DSurface9*s1,*s2;OK(t->GetSurfaceLevel(0,&s1));OK(sy->GetSurfaceLevel(0,&s1));OK(de->GetSurfaceLevel(0,&s2));RECT r2={0,0,16,8};POINT p={4,4};OK(sy->LockRect(0,&l,0,0));fill(l,W,H,B[f]);OK(sy->UnlockRect(0));OK(g->UpdateSurface(s1,&r2,s2,&p));q();
   IDirect3DCubeTexture9*cu;OK(g->CreateCubeTexture(16,1,0,F[f],D3DPOOL_MANAGED,&cu,0));for(int z=0;z<6;z++){OK(cu->LockRect((D3DCUBEMAP_FACES)z,0,&l,0,0));fill(l,16,16,B[f]);OK(cu->UnlockRect((D3DCUBEMAP_FACES)z,0));} OK(g->SetPixelShader(pc));OK(g->SetTexture(0,cu));q();OK(g->SetPixelShader(p2));
   del.push_back(t);del.push_back(sy);del.push_back(de);del.push_back(cu);if(f==4)OK(g->SetTexture(0,t)); }
  // planos de recorte: 1, 2 e 6 planos no shader; depois na funcao fixa
  float pl[6][4]={{1,.5f,0,.2f},{-1,0,0,0},{0,1,0,.75f},{0,-1,0,1},{.3f,1,0,1},{0,0,1,1}}; n=40; float c0[4]={1,0,0,.63f}; OK(g->SetClipPlane(0,c0));g->SetRenderState(D3DRS_CLIPPLANEENABLE,1);q(); n=41; float c1[4]={0,-1,0,-.35f},c2[4]={1,0,0,.65f};OK(g->SetClipPlane(1,c1));OK(g->SetClipPlane(3,c2));g->SetRenderState(D3DRS_CLIPPLANEENABLE,2|8);q(); g->SetRenderState(D3DRS_CLIPPLANEENABLE,0);q();
  OK(g->SetVertexShader(0));OK(g->SetPixelShader(0));OK(g->SetFVF(D3DFVF_XYZ|D3DFVF_DIFFUSE|D3DFVF_TEX1)); struct Q{float x,y,z;DWORD c;float u,v;}; auto ff=[&](int i){V a[4];cell(i,a);Q b[4];for(int k=0;k<4;k++)b[k]={a[k].x,a[k].y,.5f,0xffffc0ff,a[k].u,a[k].v};OK(g->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,b,sizeof(Q)));};
  ff(43); float c3[4]={1,-1,0,.25f};float o[4]={1,0,0,-.13f};OK(g->SetClipPlane(0,o));g->SetRenderState(D3DRS_CLIPPLANEENABLE,1);ff(44);g->SetRenderState(D3DRS_CLIPPLANEENABLE,0); g->SetRenderState(D3DRS_ALPHATESTENABLE,1);g->SetRenderState(D3DRS_ALPHAFUNC,D3DCMP_GREATER);g->SetRenderState(D3DRS_ALPHAREF,128);ff(45);g->SetRenderState(D3DRS_ALPHATESTENABLE,0);
  OK(g->SetTexture(0,0));ff(46); // sem textura
  // sem textura no shader e sem o segundo buffer de vertices
  OK(g->SetStreamSource(0,vb,0,sizeof(V)));OK(g->SetVertexShader(vs));OK(g->SetPixelShader(p2));OK(g->SetVertexDeclaration(vd));n=47;q();OK(g->SetPixelShader(pc));q(); OK(g->SetPixelShader(p2));OK(g->SetTexture(0,del[0]?(IDirect3DTexture9*)del[0]:0));OK(g->SetVertexDeclaration(vd2));OK(g->SetStreamSource(1,0,0,0));n=49;q(); OK(g->SetVertexDeclaration(vd));
  if(getenv("LINHAS")){g->SetRenderState(D3DRS_FILLMODE,D3DFILL_WIREFRAME);n=50;q();g->SetRenderState(D3DRS_FILLMODE,D3DFILL_SOLID);} 
  OK(g->EndScene());OK(g->GetRenderTargetData(bb,off));D3DLOCKED_RECT l;OK(off->LockRect(&l,0,D3DLOCK_READONLY)); if(fr==2){FILE*o=fopen(v[1],"wb");fprintf(o,"P6 512 512 255\n");for(int y=0;y<512;y++)for(int x=0;x<512;x++){BYTE*a=(BYTE*)l.pBits+y*l.Pitch+4*x;fputc(a[2],o);fputc(a[1],o);fputc(a[0],o);}fclose(o);} off->UnlockRect(); OK(g->Present(0,0,0,0)); g->SetTexture(0,0); for(auto*x:del)x->Release(); }
 puts("ok");fflush(stdout);_exit(0);}
