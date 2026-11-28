/**
* @file Graphics.cpp
* @brief Implementation of DirectX 11 rendering pipeline, window procedures, and texture management.
*/

#include "Graphics.h"
#include <dwmapi.h>
#include "../../resource.h"
#include "../../imgui/imgui_impl_win32.h"
#include "../../imgui/imgui_impl_dx11.h"

#define STB_IMAGE_IMPLEMENTATION
#include "../../imgui/stb_image.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dwmapi.lib")

// ============================================================================
// Global Subsystem State
// ============================================================================

ID3D11Device*           g_pd3dDevice            = nullptr;
ID3D11DeviceContext*    g_pd3dDeviceContext     = nullptr;
IDXGISwapChain*         g_pSwapChain            = nullptr;
ID3D11RenderTargetView* g_pMainRenderTargetView = nullptr;

ID3D11ShaderResourceView* g_pLogoTexture = nullptr;
int g_LogoWidth  = 0;
int g_LogoHeight = 0;

// External ImGui handler prototype defined in imgui_impl_win32.cpp
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

// ============================================================================
// Internal Helper Functions
// ============================================================================

/**
* @brief Retrieves the swap chain back buffer and creates the primary render target view.
*/
static void CreateRenderTarget() {
    ID3D11Texture2D* pBackBuffer = nullptr;
    if (SUCCEEDED(g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer))) && pBackBuffer != nullptr) {
        g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_pMainRenderTargetView);
        pBackBuffer->Release();
    }
}

/**
* @brief Releases the primary render target view.
*/
static void CleanupRenderTarget() {
    if (g_pMainRenderTargetView) {
        g_pMainRenderTargetView->Release();
        g_pMainRenderTargetView = nullptr;
    }
}

/**
* @brief Loads and decodes an embedded image resource into a DirectX 11 2D texture.
*
* @param hInstance: Application instance handle containing the resource.
* @param resourceId: Numerical identifier of the embedded resource.
* @param ppOutSrv: Pointer receiving the created shader resource view.
* @param pOutWidth: Pointer receiving the decoded pixel width.
* @param pOutHeight: Pointer receiving the decoded pixel height.
* @return True if the texture was created successfully, false otherwise.
*/
static bool LoadTextureFromResource(HINSTANCE hInstance, int resource_id, ID3D11ShaderResourceView** ppOutSrv, int* pOutWidth, int* pOutHeight) {
    HRSRC hRes = FindResource(hInstance, MAKEINTRESOURCE(resource_id), L"PNG");
    if (!hRes) return false;

    HGLOBAL hMem = LoadResource(hInstance, hRes);
    if (!hMem) return false;

    void* pData = LockResource(hMem);
    DWORD size = SizeofResource(hInstance, hRes);
    if (!pData || size == 0) return false;

    int ImageWidth  = 0;
    int ImageHeight = 0;
    unsigned char* pImageData = stbi_load_from_memory(static_cast<const stbi_uc*>(pData), size, &ImageWidth, &ImageHeight, NULL, 4);
    if (pImageData == nullptr) return false;

    D3D11_TEXTURE2D_DESC desc;
    ZeroMemory(&desc, sizeof(desc));
    desc.Width            = ImageWidth;
    desc.Height           = ImageHeight;
    desc.MipLevels        = 1;
    desc.ArraySize        = 1;
    desc.Format           = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage            = D3D11_USAGE_DEFAULT;
    desc.BindFlags        = D3D11_BIND_SHADER_RESOURCE;

    ID3D11Texture2D* pTexture = nullptr;
    D3D11_SUBRESOURCE_DATA subResource;
    ZeroMemory(&subResource, sizeof(subResource));
    subResource.pSysMem     = pImageData;
    subResource.SysMemPitch = desc.Width * 4;

    HRESULT hr = g_pd3dDevice->CreateTexture2D(&desc, &subResource, &pTexture);
    if (FAILED(hr) || pTexture == nullptr) {
        stbi_image_free(pImageData);
        return false;
    }

    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc;
    ZeroMemory(&srvDesc, sizeof(srvDesc));
    srvDesc.Format              = DXGI_FORMAT_R8G8B8A8_UNORM;
    srvDesc.ViewDimension       = D3D11_SRV_DIMENSION_TEXTURE2D;
    srvDesc.Texture2D.MipLevels = 1;

    hr = g_pd3dDevice->CreateShaderResourceView(pTexture, &srvDesc, ppOutSrv);
    pTexture->Release();

    if (FAILED(hr)) {
        stbi_image_free(pImageData);
        return false;
    }

    *pOutWidth  = ImageWidth;
    *pOutHeight = ImageHeight;
    stbi_image_free(pImageData);
    return true;
}

// ============================================================================
// Public Interface Implementations
// ============================================================================

bool CreateDeviceD3D(HWND hWnd) {
    DXGI_SWAP_CHAIN_DESC sd;
    ZeroMemory(&sd, sizeof(sd));
    sd.BufferCount                        = 2;
    sd.BufferDesc.Width                   = 0;
    sd.BufferDesc.Height                  = 0;
    sd.BufferDesc.Format                  = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator   = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags                              = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage                        = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow                       = hWnd;
    sd.SampleDesc.Count                   = 1;
    sd.SampleDesc.Quality                 = 0;
    sd.Windowed                           = TRUE;
    sd.SwapEffect                         = DXGI_SWAP_EFFECT_DISCARD;

    UINT createDeviceFlags = 0;
    D3D_FEATURE_LEVEL featureLevel;
    const D3D_FEATURE_LEVEL featureLevelArray[2] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0, };
    if (D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, createDeviceFlags,
        featureLevelArray, 2, D3D11_SDK_VERSION, &sd, &g_pSwapChain, &g_pd3dDevice, &featureLevel,
        &g_pd3dDeviceContext) != S_OK) {
        return false;
    }

    CreateRenderTarget();
    return true;
}

void CleanupDeviceD3D() {
    if (g_pLogoTexture) {
        g_pLogoTexture->Release();
        g_pLogoTexture = nullptr;
    }

    CleanupRenderTarget();
    if (g_pSwapChain) { 
        g_pSwapChain->Release(); 
        g_pSwapChain = nullptr;
    }

    if (g_pd3dDeviceContext) {
        g_pd3dDeviceContext->Release();
        g_pd3dDeviceContext = nullptr;
    }

    if (g_pd3dDevice) {
        g_pd3dDevice->Release();
        g_pd3dDevice = nullptr;
    }
}

void RenderFrame() {
    const float clearColor[4] = { 0.05f, 0.05f, 0.05f, 1.0f };
    g_pd3dDeviceContext->OMSetRenderTargets(1, &g_pMainRenderTargetView, nullptr);
    g_pd3dDeviceContext->ClearRenderTargetView(g_pMainRenderTargetView, clearColor);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    g_pSwapChain->Present(1, 0);
}

bool LoadLogoTexture(HINSTANCE hInstance) {
    return LoadTextureFromResource(hInstance, IDB_PNG1, &g_pLogoTexture, &g_LogoWidth, &g_LogoHeight);
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam))
        return true;

    switch (msg) {
    case WM_SIZE:
        if (g_pd3dDevice != nullptr && wParam != SIZE_MINIMIZED) {
            CleanupRenderTarget();
            g_pSwapChain->ResizeBuffers(0, static_cast<UINT>(LOWORD(lParam)), static_cast<UINT>(HIWORD(lParam)),
                DXGI_FORMAT_UNKNOWN, 0);
            CreateRenderTarget();
        }
        return 0;

    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU) return 0;
        break;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(hWnd, msg, wParam, lParam);
}