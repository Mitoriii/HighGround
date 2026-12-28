// Host copies of Xbox resources.
//
// Xbox resources live in game memory (headers + contiguous data). Host D3D9
// resources are created from them on demand and keyed by the data address, so
// a texture and the surfaces of its levels share one host object. Render
// targets are host-owned: once the game renders into a surface, sampling it
// later uses the host render-target texture instead of the (stale) guest bytes.

#include "d3d/d3d.h"

#include <unordered_map>

#include "core/log.h"

namespace swrots::d3d {

using namespace xd3d;

IDirect3DSurface9* HostBackBuffer();
IDirect3DTexture9* HostBackBufferTexture();
IDirect3DSurface9* HostDepthBuffer();
void LogFrameStats(DWORD frame);

struct HostRenderTarget {
    IDirect3DTexture9* texture = nullptr; // color targets are textures so they can be sampled
    IDirect3DSurface9* surface = nullptr;
    UINT width = 0, height = 0;
    UINT hostWidth = 0;       // wider than width x RenderScale() for true widescreen (d3d.h)
    DWORD lastUsed = 0;
};

static std::unordered_map<DWORD, HostRenderTarget> g_RenderTargets; // key: Data | depth bit
static DWORD g_Frame = 0;

void XboxSurfaceSize(const PixelContainer* s, UINT& w, UINT& h)
{
    if (s->Size) {
        w = (s->Size & SIZE_WIDTH_MASK) + 1;
        h = ((s->Size & SIZE_HEIGHT_MASK) >> SIZE_HEIGHT_SHIFT) + 1;
    } else {
        w = 1u << ((s->Format >> FORMAT_USIZE_SHIFT) & 0xF);
        h = 1u << ((s->Format >> FORMAT_VSIZE_SHIFT) & 0xF);
    }
}

IDirect3DSurface9* HostSurfaceFor(Surface* surface, bool depth)
{
    if (surface == State().backBuffer)
        return HostBackBuffer();
    if (surface == State().depthBuffer)
        return HostDepthBuffer();

    DWORD key = surface->Data | (depth ? 0x80000000 : 0);
    UINT w, h;
    XboxSurfaceSize(surface, w, h);
    HostRenderTarget& rt = g_RenderTargets[key];
    if (rt.surface && (rt.width != w || rt.height != h)) {
        if (rt.texture) rt.texture->Release();
        rt.surface->Release();
        rt = {};
    }
    if (!rt.surface) {
        HRESULT hr;
        const UINT hw = HostWidthFor(w, h), hh = h * RenderScale();
        if (depth) {
            hr = Device()->CreateDepthStencilSurface(hw, hh, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, FALSE, &rt.surface, nullptr);
        } else {
            hr = Device()->CreateTexture(hw, hh, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &rt.texture, nullptr);
            if (SUCCEEDED(hr))
                rt.texture->GetSurfaceLevel(0, &rt.surface);
        }
        if (FAILED(hr))
            Fatal("Could not create a %ux%u %s target (%08lX)", w, h, depth ? "depth" : "render", hr);
        rt.width = w;
        rt.height = h;
        rt.hostWidth = hw;
        LOG_DEBUG("Render target %08lX: %ux%u %s, host %ux%u", surface->Data, w, h, depth ? "depth" : "color", hw, hh);
    }
    rt.lastUsed = g_Frame;
    return rt.surface;
}

static bool IsDepthBufferData(DWORD data) { return State().depthBuffer && data == State().depthBuffer->Data; }

bool IsRenderTargetData(DWORD data) { return g_RenderTargets.count(data) != 0 || IsDepthBufferData(data); }

bool IsWideData(DWORD data)
{
    if (State().backBuffer && data == State().backBuffer->Data)
        return MapFor(State().backBuffer).wide;
    if (IsDepthBufferData(data))
        return MapFor(State().depthBuffer).wide;
    auto it = g_RenderTargets.find(data);
    return it != g_RenderTargets.end() && it->second.hostWidth > it->second.width * RenderScale();
}

// The depth buffer sampled as a picture. The glow around the character picked with the right stick is made this way
// (0x1FDD40): the character is drawn with stencil bit 0x40 (renderer state 13), then the depth buffer's memory is
// read as an A8R8G8B8 texture, whose blue is the stencil, and that shape is blurred and added in blue around it.
// D3D9 cannot sample a D24S8 surface, so the stencil is drawn into a texture's blue, one bit at a time. The depth
// (the other channels) is left 0: nothing known reads it. The top bit is the port's own (kAboveMark, draw.cpp).
static IDirect3DTexture9* g_StencilTexture = nullptr;

static IDirect3DTexture9* HostStencilTexture()
{
    IDirect3DDevice9* dev = Device();
    D3DSURFACE_DESC depth;
    if (!HostDepthBuffer() || FAILED(HostDepthBuffer()->GetDesc(&depth)))
        return nullptr;
    if (!g_StencilTexture && FAILED(dev->CreateTexture(depth.Width, depth.Height, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8,
                                 D3DPOOL_DEFAULT, &g_StencilTexture, nullptr))) {
        g_StencilTexture = nullptr;
        return nullptr;
    }
    IDirect3DSurface9 *target = nullptr, *oldTarget = nullptr, *oldDepth = nullptr;
    IDirect3DStateBlock9* saved = nullptr;
    if (FAILED(g_StencilTexture->GetSurfaceLevel(0, &target)))
        return nullptr;
    if (FAILED(dev->CreateStateBlock(D3DSBT_ALL, &saved))) { // (the viewport too, which a new target resets)
        target->Release();
        return nullptr;
    }
    dev->GetRenderTarget(0, &oldTarget);
    dev->GetDepthStencilSurface(&oldDepth);
    for (DWORD i = 0; i < 4; ++i)
        dev->SetTexture(i, nullptr); // it may still be bound from the last time
    dev->SetRenderTarget(0, target);
    dev->SetDepthStencilSurface(HostDepthBuffer());
    dev->SetVertexShader(nullptr);
    dev->SetPixelShader(nullptr);
    dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    dev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    dev->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
    dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0, 1.0f, 0);
    dev->SetRenderState(D3DRS_ZENABLE, FALSE);
    dev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    dev->SetRenderState(D3DRS_STENCILENABLE, TRUE);
    dev->SetRenderState(D3DRS_TWOSIDEDSTENCILMODE, FALSE);
    dev->SetRenderState(D3DRS_STENCILFUNC, D3DCMP_EQUAL);
    dev->SetRenderState(D3DRS_STENCILWRITEMASK, 0);
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    dev->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
    dev->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
    dev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
    dev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    dev->SetRenderState(D3DRS_FOGENABLE, FALSE);
    dev->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
    dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    dev->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
    dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
    dev->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    dev->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    const float x1 = float(depth.Width) - 0.5f, y1 = float(depth.Height) - 0.5f;
    for (DWORD bit = 1; bit < 0x80; bit <<= 1) {
        dev->SetRenderState(D3DRS_STENCILREF, bit);
        dev->SetRenderState(D3DRS_STENCILMASK, bit);
        const struct { float x, y, z, rhw; D3DCOLOR c; } quad[4] = {
            { -0.5f, -0.5f, 0, 1, bit }, { x1, -0.5f, 0, 1, bit }, { -0.5f, y1, 0, 1, bit }, { x1, y1, 0, 1, bit } };
        dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof quad[0]);
    }
    dev->SetRenderTarget(0, oldTarget);
    dev->SetDepthStencilSurface(oldDepth);
    saved->Apply();
    saved->Release();
    target->Release();
    if (oldTarget) oldTarget->Release();
    if (oldDepth) oldDepth->Release();
    return g_StencilTexture;
}

IDirect3DBaseTexture9* HostRenderTargetTexture(DWORD data)
{
    if (IsDepthBufferData(data))
        return HostStencilTexture();
    // The Xbox back buffer is sampled by post effects (e.g. the glow pass).
    if (State().backBuffer && data == State().backBuffer->Data)
        return HostBackBufferTexture();
    auto it = g_RenderTargets.find(data);
    if (it == g_RenderTargets.end() || !it->second.texture)
        return nullptr;
    it->second.lastUsed = g_Frame;
    return it->second.texture;
}

IDirect3DBaseTexture9* UploadTexture(BaseTexture* texture, Palette* palette);
void CollectTextures(DWORD frame);
void ReleaseTextures();

IDirect3DBaseTexture9* HostTextureFor(BaseTexture* texture, Palette* palette)
{
    return texture ? UploadTexture(texture, palette) : nullptr;
}

void ReleaseDrawResources();
void ReleaseShaders();
void InvalidateHostStateCache();

void ReleaseHostResources()
{
    ReleaseDrawResources();
    ReleaseShaders();
    InvalidateHostStateCache();
    for (auto& [key, rt] : g_RenderTargets) {
        if (rt.surface) rt.surface->Release();
        if (rt.texture) rt.texture->Release();
    }
    g_RenderTargets.clear();
    if (g_StencilTexture) g_StencilTexture->Release();
    g_StencilTexture = nullptr;
    ReleaseTextures();
}

void CollectResources(DWORD frame)
{
    g_Frame = frame;
    LogFrameStats(frame);
    CollectTextures(frame);
}

} // namespace swrots::d3d
