/**
* @file main.cpp
* @brief Application entry point, Win32 window lifecycle, telemetry polling, and main event loop.
*/

#include <windows.h>
#include <dwmapi.h>
#include <string>
#include "../../resource.h"

#include "../../imgui/imgui.h"
#include "../../imgui/imgui_impl_win32.h"
#include "../../imgui/imgui_impl_dx11.h"

#include "../Graphics/Graphics.h"
#include "../UI/UI.h"
#include "../Dispatcher/Dispatcher.h"
#include "../DriverControl/DriverControl.h"
#include "../UserControl/UserControl.h"
#include "AppState.h"

// Dark mode window attribute constant for Desktop Window Manager (Windows 10 build 19041+)
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

/**
     * @brief Win32 graphical application entry point.
     * Initializes the window, sets up DirectX 11 and ImGui, executes the message and telemetry loop,
     * and ensures orderly service deactivation and resource teardown on shutdown.
     *
     * @param hInstance: Current instance handle of the application module.
     * @param hPrevInstance: Unused legacy parameter (always null in Win32).
     * @param lpCmdLine: Pointer to the null-terminated command line string.
     * @param nCmdShow: Window display state flag (e.g., SW_SHOWMAXIMIZED).
     * @return Exit code passed to PostQuitMessage or 0 upon successful termination.
     */
int WINAPI WinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE hPrevInstance, _In_ LPSTR lpCmdLine, _In_ int nCmdShow) {
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);

    // Configure per-monitor DPI scaling and boost process scheduling priority
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);

    // Load application icons from embedded resources
    HICON hTaskbarIcon = static_cast<HICON>(LoadImage(hInstance, MAKEINTRESOURCE(101), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE | LR_SHARED));
    HICON hWindowIcon  = static_cast<HICON>(LoadImage(hInstance, MAKEINTRESOURCE(102), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR | LR_SHARED));

    // Register Win32 window class
    WNDCLASSEX wc = {
        sizeof(WNDCLASSEX),
        CS_CLASSDC,
        WndProc,
        0L,
        0L,
        hInstance,
        hTaskbarIcon, 
        nullptr,
        nullptr,
        nullptr,
        L"Mithrandir Client Class",
        hWindowIcon    
    };
    RegisterClassEx(&wc);

    // Create main application window
    HWND hwnd = CreateWindow(
        wc.lpszClassName,
        L"Mithrandir Anti-Cheat Client",
        WS_OVERLAPPEDWINDOW,
        100, 100, 1280, 720,
        nullptr, nullptr, wc.hInstance, nullptr
    );

    // Enable dark title bar styling via Desktop Window Manager
    BOOL useDarkMode = TRUE;
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &useDarkMode, sizeof(useDarkMode));

    // Initialize DirectX 11 graphics subsystem
    if (!CreateDeviceD3D(hwnd)) {
        CleanupDeviceD3D();
        UnregisterClass(wc.lpszClassName, wc.hInstance);
        return 1;
    }

    ShowWindow(hwnd, SW_SHOWMAXIMIZED);
    UpdateWindow(hwnd);

    // Initialize ImGui core context and configure styling
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); 
    (void)io;
    ImGui::StyleColorsDark();

    ImGuiStyle& style = ImGui::GetStyle();
    style.FrameRounding = 4.0f;
    style.FramePadding = ImVec2(10.0f, 10.0f);

    // Load custom application fonts
    ImFont* pMainFont  = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\arial.ttf", 26.0f);
    ImFont* pTitleFont = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\arialbd.ttf", 55.0f);

    // Bind ImGui backend handlers
    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);
    LoadLogoTexture(hInstance);

    // ========================================================================
    // Application State Initialization
    // ========================================================================
	
    std::string statusText = "";
    AppState appState;
    AppState previousState  = appState; 

#ifndef GUI_CFG
    // In NCFG mode, enforce security immediately upon startup
    appState.isAntiCheatActive = true;
    for (Service& service : appState.services) {
        if (service.id == ServiceID::WNDPROC_MISMATCH_DETECTOR){
            service.active = true;
        }
    }
    statusText += "[SYSTEM] Security system activated.\n";
    Dispatcher::DispatchServices(appState, previousState, statusText);
    previousState = appState;
#endif
    // ========================================================================
    // Main Application & Telemetry Loop
    // ========================================================================

    bool done = false;
    while (!done) {
        MSG msg;
        while (PeekMessage(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
            if (msg.message == WM_QUIT) {
                done = true;
            }
        }
        if (done) {
            break;
        }
        
        // Poll pending log output from User Mode and Kernel driver monitors
        std::string umLogs = UserControl::getPendingLogs();
        std::string kmLogs = DriverControl::getPendingLogs();

        // Check for cheat detection events flagged by either layer
        if (UserControl::isCheatDetected() || DriverControl::isCheatDetected()) {
            statusText += "\n[SYSTEM] Cheat has been detected\n";
            UserControl::resetCheatDetection();
            DriverControl::resetCheatDetection();

        }
        
        // Append pending logs to the UI log buffer
        if (!umLogs.empty()) statusText += umLogs;
        if (!kmLogs.empty()) statusText += kmLogs;

        // Render frame only when the window is not minimized
        if (!IsIconic(hwnd)) {
            ImGui_ImplDX11_NewFrame();
            ImGui_ImplWin32_NewFrame();
            ImGui::NewFrame();

            bool buttonClick = RenderMainInterface(appState, statusText, pMainFont, pTitleFont);
            
#ifdef GUI_CFG
            // Handle service dispatching when user clicks "Set Services"
            if (buttonClick) {
                if (!appState.isAntiCheatActive) {
                    for (Service& service : appState.services) {
                        service.active = false;
                    }
                    statusText += "[SYSTEM] Security system deactivated.\n";
                } else if (appState.isAntiCheatActive && !previousState.isAntiCheatActive) {
                    statusText += "[SYSTEM] Security system activated.\n";
                }

                Dispatcher::DispatchServices(appState, previousState, statusText);
                previousState = appState;
            }
            
#endif

            // Prevent log terminal buffer from growing indefinitely 
            if (statusText.size() > 5000) {
                size_t cutOffPos = statusText.find('\n', statusText.size() - 4000);
                if (cutOffPos != std::string::npos) {
                    statusText.erase(0, cutOffPos + 1);
                }
            }
            

            // Render ImGui draw lists and present frame
            ImGui::Render();
            RenderFrame();
        }else {
            // Reduce CPU usage when window is minimized
            Sleep(10);
        }
    }

    // ========================================================================
    // Graceful Shutdown & Cleanup
    // ========================================================================

    // Deactivate all active protection services and unload driver handle
    appState.isAntiCheatActive = false;
    for (Service& feat : appState.services) {
        feat.active = false;
    }
    Dispatcher::DispatchServices(appState, previousState, statusText);

    // Shutdown ImGui backend and destroy context
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();

    // Cleanup DirectX 11 device, textures, and window class
    CleanupDeviceD3D();
    DestroyWindow(hwnd);
    UnregisterClass(wc.lpszClassName, wc.hInstance);

    return 0;
}