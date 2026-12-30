#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <d3d11.h>
#include <d3d12.h>
#include <stdio.h>
int main(void){
 HWND w=CreateWindowA("STATIC","dx",WS_OVERLAPPEDWINDOW,0,0,320,240,0,0,0,0); HRESULT r;
 IDirect3D9*d9=Direct3DCreate9(D3D_SDK_VERSION); D3DADAPTER_IDENTIFIER9 id={0}; if(d9)IDirect3D9_GetAdapterIdentifier(d9,0,0,&id);
 D3DPRESENT_PARAMETERS p={0}; p.Windowed=1;p.SwapEffect=D3DSWAPEFFECT_DISCARD;p.hDeviceWindow=w; IDirect3DDevice9*v=0;
 r=d9?IDirect3D9_CreateDevice(d9,0,D3DDEVTYPE_HAL,w,D3DCREATE_SOFTWARE_VERTEXPROCESSING,&p,&v):E_FAIL; printf("DX9  %s (%s)\n",SUCCEEDED(r)?"ok":"FAILED",id.Description); fflush(stdout);
 ID3D11Device*e=0;ID3D11DeviceContext*c=0;D3D_FEATURE_LEVEL l=0; r=D3D11CreateDevice(0,D3D_DRIVER_TYPE_HARDWARE,0,0,0,0,D3D11_SDK_VERSION,&e,&l,&c); unsigned px=0;
 if(SUCCEEDED(r)){ D3D11_TEXTURE2D_DESC t={64,64,1,1,DXGI_FORMAT_R8G8B8A8_UNORM,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_RENDER_TARGET,0,0}; ID3D11Texture2D*a,*b;ID3D11RenderTargetView*rv; ID3D11Device_CreateTexture2D(e,&t,0,&a); ID3D11Device_CreateRenderTargetView(e,(void*)a,0,&rv);
  float red[4]={1,0,0,1}; ID3D11DeviceContext_ClearRenderTargetView(c,rv,red); t.Usage=D3D11_USAGE_STAGING;t.BindFlags=0;t.CPUAccessFlags=D3D11_CPU_ACCESS_READ; ID3D11Device_CreateTexture2D(e,&t,0,&b); ID3D11DeviceContext_CopyResource(c,(void*)b,(void*)a); D3D11_MAPPED_SUBRESOURCE m; if(SUCCEEDED(ID3D11DeviceContext_Map(c,(void*)b,0,D3D11_MAP_READ,0,&m)))px=*(unsigned*)m.pData; }
 printf("DX11 %s level %x, drew %08x\n",SUCCEEDED(r)?"ok":"FAILED",l,px); fflush(stdout);
 HMODULE h=LoadLibraryA("d3d12.dll"); HRESULT(WINAPI*f)(IUnknown*,D3D_FEATURE_LEVEL,REFIID,void**)=(void*)GetProcAddress(h,"D3D12CreateDevice"); void*x=0; static const GUID g={0x189819f1,0x1db6,0x4b57,{0xbe,0x54,0x18,0x21,0x33,0x9b,0x85,0xf7}}; r=f?f(0,D3D_FEATURE_LEVEL_11_0,&g,&x):E_FAIL; printf("DX12 %s %08lx\n",SUCCEEDED(r)?"ok":"FAILED",(long)r); return 0; }
