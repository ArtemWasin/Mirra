#pragma once
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstring>

namespace mirra {
using Microsoft::WRL::ComPtr;
constexpr unsigned Horizontal = 1, Vertical = 2;
constexpr DWORD ExcludeFromCapture = 0x11;

inline HWND makeProjection(HINSTANCE instance, const RECT& screen, const wchar_t* name) {
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = instance;
    wc.lpszClassName = name;
    RegisterClassExW(&wc);
    // Layering combined with WS_EX_TRANSPARENT passes clicks across process boundaries.
    HWND w = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW |
                            WS_EX_NOACTIVATE | WS_EX_TOPMOST, name, L"", WS_POPUP,
                            screen.left, screen.top, screen.right - screen.left,
                            screen.bottom - screen.top, nullptr, nullptr, instance, nullptr);
    if (!w) return nullptr;
    if (!SetLayeredWindowAttributes(w, 0, 255, LWA_ALPHA) ||
        !SetWindowDisplayAffinity(w, ExcludeFromCapture)) {
        DestroyWindow(w);
        return nullptr;
    }
    return w;
}

// One GPU pass samples the original desktop for BOTH parts of the image. No frame
// is copied to system memory. The render window is excluded from the input.
class FrameMirror {
    struct Constants {
        int left, top, right, bottom;
        int width, height, flags, rotation;
    };
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGIOutputDuplication> capture;
    ComPtr<IDXGISwapChain> swap;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11Texture2D> original;
    ComPtr<ID3D11ShaderResourceView> source;
    ComPtr<ID3D11VertexShader> vertex;
    ComPtr<ID3D11PixelShader> pixel;
    ComPtr<ID3D11Buffer> constants;
    int width = 0, height = 0, rotation = 0;
    bool populated = false;
    unsigned lastFlags = 0;
    RECT lastRegion{};

    static constexpr char shader[] = R"hlsl(
        Texture2D<float4> screen : register(t0);
        cbuffer Transform : register(b0) {
            int4 region;
            int2 size;
            int flags;
            int rotation;
        };
        float4 VS(uint id : SV_VertexID) : SV_Position {
            return float4(id == 1 ? 3.0 : -1.0, id == 2 ? -3.0 : 1.0, 0, 1);
        }
        float4 PS(float4 pos : SV_Position) : SV_Target {
            int2 p = (int2)pos.xy;
            if (all(p >= region.xy) && all(p < region.zw)) {
                if (flags & 1) p.x = region.x + region.z - 1 - p.x;
                if (flags & 2) p.y = region.y + region.w - 1 - p.y;
            }
            if      (rotation == 2) p = int2(p.y, size.x - 1 - p.x);
            else if (rotation == 3) p = size - 1 - p;
            else if (rotation == 4) p = int2(size.y - 1 - p.y, p.x);
            return float4(screen.Load(int3(p, 0)).rgb, 1.0);
        }
    )hlsl";
    static HRESULT bytecode(const char* entry, const char* profile, ID3DBlob** compiled) {
        ComPtr<ID3DBlob> diagnostics;
        HRESULT result = D3DCompile(shader, sizeof(shader)-1, nullptr, nullptr, nullptr,
                                    entry, profile, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                                    compiled, &diagnostics);
        if (FAILED(result) && diagnostics)
            OutputDebugStringA(static_cast<const char*>(diagnostics->GetBufferPointer()));
        return result;
    }
    HRESULT draw(const RECT& area, unsigned flags) {
        Constants data{area.left, area.top, area.right, area.bottom,
                       width, height, static_cast<int>(flags), rotation};
        context->UpdateSubresource(constants.Get(), 0, nullptr, &data, 0, 0);
        D3D11_VIEWPORT viewport{0, 0, float(width), float(height), 0, 1};
        context->RSSetViewports(1, &viewport);
        context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vertex.Get(), nullptr, 0);
        context->PSSetShader(pixel.Get(), nullptr, 0);
        context->PSSetConstantBuffers(0, 1, constants.GetAddressOf());
        context->PSSetShaderResources(0, 1, source.GetAddressOf());
        context->Draw(3, 0);
        ID3D11ShaderResourceView* empty = nullptr;
        context->PSSetShaderResources(0, 1, &empty);
#ifdef MIRRA_TEST
        if (checkFrame) {
            ComPtr<ID3D11Texture2D> result;
            swap->GetBuffer(0, IID_PPV_ARGS(&result));
            checkFrame(device.Get(), context.Get(), result.Get(), original.Get(), flags);
        }
#endif
        lastFlags = flags;
        lastRegion = area;
        return swap->Present(1, 0);
    }
public:
#ifdef MIRRA_TEST
    void (*checkFrame)(ID3D11Device*, ID3D11DeviceContext*, ID3D11Texture2D*, ID3D11Texture2D*, unsigned) = nullptr;
#endif
    const wchar_t* stage = L"DXGI";
    HRESULT initialize(HWND window, HMONITOR display, const RECT& bounds) {
#define MIRRA_TRY(expr) do { HRESULT _hr = (expr); if (FAILED(_hr)) return _hr; } while (0)
        width = bounds.right - bounds.left;
        height = bounds.bottom - bounds.top;
        ComPtr<IDXGIFactory1> factory;
        MIRRA_TRY(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        ComPtr<IDXGIAdapter1> adapter;
        ComPtr<IDXGIOutput1> output;
        for (UINT i=0; !output; ++i) {
            adapter.Reset();
            MIRRA_TRY(factory->EnumAdapters1(i, &adapter));
            for (UINT j=0; ; ++j) {
                ComPtr<IDXGIOutput> current;
                if (FAILED(adapter->EnumOutputs(j, &current))) break;
                DXGI_OUTPUT_DESC info{};
                if (SUCCEEDED(current->GetDesc(&info)) && info.Monitor == display &&
                    info.AttachedToDesktop) {
                    MIRRA_TRY(current.As(&output));
                    break;
                }
            }
        }
        stage = L"Direct3D 11";
        MIRRA_TRY(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
            &device, nullptr, &context));
        ComPtr<IDXGIDevice1> dxgiDevice;
        if (SUCCEEDED(device.As(&dxgiDevice))) dxgiDevice->SetMaximumFrameLatency(1);
        stage = L"DuplicateOutput";
        MIRRA_TRY(output->DuplicateOutput(device.Get(), &capture));
        DXGI_OUTDUPL_DESC info{};
        capture->GetDesc(&info);
        rotation = info.Rotation;
        const bool sideways = rotation == DXGI_MODE_ROTATION_ROTATE90 ||
                              rotation == DXGI_MODE_ROTATION_ROTATE270;
        if (info.ModeDesc.Width != unsigned(sideways ? height : width) ||
            info.ModeDesc.Height != unsigned(sideways ? width : height))
            return DXGI_ERROR_UNSUPPORTED;
        stage = L"SwapChain";
        DXGI_SWAP_CHAIN_DESC desc{};
        desc.BufferDesc.Width = width;
        desc.BufferDesc.Height = height;
        desc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 1;
        desc.OutputWindow = window;
        desc.Windowed = TRUE;
        desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        MIRRA_TRY(factory->CreateSwapChain(device.Get(), &desc, &swap));
        factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
        ComPtr<ID3D11Texture2D> buffer;
        MIRRA_TRY(swap->GetBuffer(0, IID_PPV_ARGS(&buffer)));
        MIRRA_TRY(device->CreateRenderTargetView(buffer.Get(), nullptr, &target));
        D3D11_TEXTURE2D_DESC tex{};
        tex.Width = info.ModeDesc.Width;
        tex.Height = info.ModeDesc.Height;
        tex.MipLevels = tex.ArraySize = tex.SampleDesc.Count = 1;
        tex.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        tex.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        MIRRA_TRY(device->CreateTexture2D(&tex, nullptr, &original));
        MIRRA_TRY(device->CreateShaderResourceView(original.Get(), nullptr, &source));
        stage = L"HLSL";
        ComPtr<ID3DBlob> vs, ps;
        MIRRA_TRY(bytecode("VS","vs_4_0",&vs));
        MIRRA_TRY(bytecode("PS","ps_4_0",&ps));
        MIRRA_TRY(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &vertex));
        MIRRA_TRY(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &pixel));
        D3D11_BUFFER_DESC cb{};
        cb.ByteWidth = sizeof(Constants);
        cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        MIRRA_TRY(device->CreateBuffer(&cb, nullptr, &constants));
        stage = L"AcquireNextFrame";
        return S_OK;
    }
    // S_FALSE means the desktop has not changed. Redraw if the user changed a flag.
    HRESULT advance(const RECT& region, unsigned flags, UINT waitMs = 22) {
        ComPtr<IDXGIResource> desktop;
        DXGI_OUTDUPL_FRAME_INFO frame{};
        HRESULT hr = capture->AcquireNextFrame(waitMs, &frame, &desktop);
        bool changed = false;
        if (SUCCEEDED(hr)) {
            if (frame.LastPresentTime.QuadPart || !populated) {
                ComPtr<ID3D11Texture2D> texture;
                hr = desktop.As(&texture);
                if (SUCCEEDED(hr)) {
                    context->CopyResource(original.Get(), texture.Get());
                    populated = changed = true;
                }
            }
            desktop.Reset();
            HRESULT release = capture->ReleaseFrame();
            if (FAILED(hr)) return hr;
            if (FAILED(release)) return release;
        } else if (hr != DXGI_ERROR_WAIT_TIMEOUT) return hr;
        if (!populated || (!changed && lastFlags == flags && EqualRect(&region, &lastRegion)))
            return S_FALSE;
        return draw(region, flags);
    }
#undef MIRRA_TRY
};
}
