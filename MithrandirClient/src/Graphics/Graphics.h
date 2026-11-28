/**
* @file Graphics.h
* @brief DirectX 11 device lifecycle, swap chain management, texture loading, and rendering pipeline.
*/

#pragma once
#include <windows.h>
#include <d3d11.h>
#include "../../imgui/imgui.h"

// ============================================================================
// Exported DirectX 11 Core Handles
// ============================================================================

extern ID3D11Device* g_pd3dDevice;
extern ID3D11DeviceContext* g_pd3dDeviceContext;

// ============================================================================
// Exported Texture Resources
// ============================================================================

extern ID3D11ShaderResourceView* g_pLogoTexture;
extern int g_LogoWidth;
extern int g_LogoHeight;

// ============================================================================
// Public Graphics Pipeline API
// ============================================================================

/**
* @brief Initializes the DirectX 11 device, immediate device context, swap chain, and default render target.
* @param hWnd: Target Win32 window handle receiving the swap chain presentation output.
* @return True if device and swap chain creation succeeded, false otherwise.
*/
bool CreateDeviceD3D(HWND hWnd);

/**
* @brief Releases all DirectX 11 resources including the swap chain, device context, render target, and loaded textures.
*/
void CleanupDeviceD3D();

/**
* @brief Clears the render target, renders the ImGui draw data, and presents the swap chain frame.
*/
void RenderFrame();

/**
* @brief Decodes the embedded Mithrandir PNG logo from application resources into a DirectX 11 shader resource.
* @param hInstance: Module instance handle containing application binary resources.
* @return True if the texture was successfully loaded into VRAM, false otherwise.
*/
bool LoadLogoTexture(HINSTANCE hInstance);

/**
* @brief Standard Win32 Window Procedure processing OS messages, window resizing, and ImGui input events.
* @param hWnd: Window handle receiving the message.
* @param msg: Windows message identifier.
* @param wParam: First message parameter.
* @param lParam: Second message parameter.
* @return Result of message processing.
*/
LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);