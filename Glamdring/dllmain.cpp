/**
* @file dllmain.cpp
* @brief User-mode telemetry and input interception module (Glamdring).
*
* Dynamically loaded into the target process (AssaultCube) when activated by
* MithrandirClient. Once loaded, it intercepts and monitors User Mode input
* messages and latency data via window subclassing (SubclassedWndProc) or
* Windows hooks (WH_MOUSE, WH_GETMESSAGE).     
* It also provides a latency measurement session feature,
logging timestamps of user input events for analysis.
*/

#include "pch.h"
#include "../Shared/GlamdringSharedMem.h"
#include "MinHook/include/MinHook.h"
#include <atomic>
#include <cmath>
#include <limits>
#include <windowsx.h>

// ============================================================================
// Constants & Enums
// ============================================================================

// Rate-limiting for mouse movement processing (prevents message/IOCTL flooding)
constexpr ULONGLONG THROTTLE_INTERVAL_MS = 15;

// Windows signature flags for detecting synthetic / touch input via GetMessageExtraInfo()
constexpr ULONG_PTR SIGNATURE_MASK  = 0xFFFFFF00;
constexpr ULONG_PTR MI_WP_SIGNATURE = 0xFF515700;

// Maximum expected drift when compensating for game-engine SetCursorPos resets
constexpr int FAKE_MOVE_RESET_CLAMP = 2;

// Active Windows Hook mechanism
enum HookType {
    HOOK_NONE = 0,
    HOOK_WH_MOUSE = 1,
    HOOK_WH_GETMESSAGE = 2
};

// ============================================================================
// Global State & IPC Handles
// ============================================================================
DllBridge*        g_pSharedData           = nullptr;
HANDLE            g_hMapFile              = NULL;
HANDLE            g_hSyncEvent            = NULL;
WNDPROC           g_pOriginalWndProc      = NULL;
HWND              g_hGameWnd              = NULL;

HHOOK             g_hMouseHook            = NULL;
HMODULE           g_hModule               = NULL;
std::atomic<bool> g_bThreadRunning(true);
HANDLE            g_hSetupThread          = NULL;
HookType          g_CurrentHookType       = HOOK_NONE; 

// Counters to compensate for AssaultCube's cursor-centering resets
std::atomic<int> g_FakeMovesWnd(0);
std::atomic<int> g_FakeMovesHook(0);

// Original SetCursorPos function pointer for MinHook trampoline
typedef BOOL(WINAPI* PSETCURSORPOS)(int, int);
PSETCURSORPOS g_pOriginalSetCursorPos = nullptr;

// ============================================================================
// MinHook Detours
// ============================================================================

/**
* @brief Intercepts SetCursorPos calls from the game engine.
*
* FPS engines (like SDL in AssaultCube) continuously reset the mouse cursor to
* the center of the screen. Windows generates synthetic WM_MOUSEMOVE messages
* for each reset. We count these expected resets so the mismatch detection
* logic does not falsely flag them as injected input.
*/
BOOL WINAPI DetourSetCursorPos(int X, int Y) {
    if (g_pSharedData) {
        if (g_pSharedData->isMeasuring || (g_pSharedData->activeMask & MASK_DLL_WNDPROC_HOOK)) {
            g_FakeMovesWnd++;
        }

        if (g_pSharedData->activeMask & MASK_DLL_MOUSE_HOOK) {
            g_FakeMovesHook++;
        }
    }
    return g_pOriginalSetCursorPos(X, Y);
}

// ============================================================================
// Helper Functions
// ============================================================================

/**
* @brief Rate-limits mouse movement processing to prevent flooding message queues and IOCTLs.
*/
bool ShouldProcessMove(ULONGLONG& lastTime) {
    ULONGLONG now = GetTickCount64();
    if (now - lastTime > THROTTLE_INTERVAL_MS) {
        lastTime = now;
        return true;
    }
    return false;
}

/**
* @brief Locates the target game window by PID and SDL window class ("SDL_app").
*/
HWND GetGameWindow() {
    DWORD currentPID = GetCurrentProcessId();
    for (HWND hwnd = GetTopWindow(NULL); hwnd != NULL; hwnd = GetNextWindow(hwnd, GW_HWNDNEXT)) {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid == currentPID) {
            char className[256];
            if (GetClassNameA(hwnd, className, sizeof(className))) {
                if (strcmp(className, "SDL_app") == 0) {
                    return hwnd;
                }
            }
        }
    }
    return NULL;
}

/**
* @brief Captures a high-resolution QPC timestamp during a latency measurement session.
*/
void LogLatencyTick(ULONG isClick) {   
    if (g_pSharedData && g_pSharedData->measureCount < MAX_MEASURE_SAMPLES) {
	    LARGE_INTEGER qpc;
		QueryPerformanceCounter(&qpc);
		g_pSharedData->userItems[g_pSharedData->measureCount].tick = qpc.QuadPart;
		g_pSharedData->userItems[g_pSharedData->measureCount].isClick = isClick; 
		g_pSharedData->measureCount++;
    }
}

// ============================================================================
// Window Procedure Subclass Callback
// ============================================================================

/**
* @brief Intercepts window messages dispatched directly to AssaultCube's window queue.
* Filters both Raw Input (WM_INPUT) and Legacy Input (WM_LBUTTONDOWN, WM_MOUSEMOVE).
*/
LRESULT CALLBACK SubclassedWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (!g_pSharedData) return CallWindowProc(g_pOriginalWndProc, hwnd, msg, wParam, lParam);

	ULONG isMeasuring = g_pSharedData->isMeasuring;
    bool isWndProcActive = (g_pSharedData->activeMask & MASK_DLL_WNDPROC_HOOK) != 0;
    bool isRawInputEnabled = (g_pSharedData->activeMask & MASK_DLL_RAW_INPUT) != 0;

    // Path A: Raw Input Processing (WM_INPUT)
    if(isRawInputEnabled && msg == WM_INPUT) {
        BYTE rawBuffer[sizeof(RAWINPUT)] = { 0 };
        UINT dwSize = sizeof(RAWINPUT);

        if (GetRawInputData((HRAWINPUT)lParam, RID_INPUT, rawBuffer, &dwSize, sizeof(RAWINPUTHEADER)) > 0) {
            RAWINPUT* raw = (RAWINPUT*)rawBuffer;
            if (raw->header.dwType == RIM_TYPEMOUSE) {
                bool isClick = (raw->data.mouse.usButtonFlags & RI_MOUSE_LEFT_BUTTON_DOWN) != 0;
                bool isMove = (raw->data.mouse.lLastX != 0 || raw->data.mouse.lLastY != 0);

                if (isMeasuring) {
                    if (isClick) LogLatencyTick(INPUT_TYPE_CLICK);
                    else if (isMove) LogLatencyTick(INPUT_TYPE_MOVE);
                }

                if (isWndProcActive) {
                    if (isClick) {
                        InterlockedIncrement((LONG volatile*)&g_pSharedData->rawWndClickCount);
                        if (g_hSyncEvent) SetEvent(g_hSyncEvent);
                    }
                    if (isMove) {
                        static ULONGLONG lastRawWndMove = 0;
                        InterlockedIncrement((LONG volatile*)&g_pSharedData->rawWndMoveCount);
                        if (ShouldProcessMove(lastRawWndMove) && g_hSyncEvent) SetEvent(g_hSyncEvent);
                    }
                }
            }
        }

    // Path B: Legacy Windows Messages (WM_LBUTTONDOWN, WM_MOUSEMOVE)
    }else if (!isRawInputEnabled) {
        if (msg == WM_LBUTTONDOWN) {
            if (isWndProcActive) {
                InterlockedIncrement((LONG volatile*)&g_pSharedData->wndClickCount);
                if (g_hSyncEvent) SetEvent(g_hSyncEvent);
            }
            if (isMeasuring) LogLatencyTick(INPUT_TYPE_CLICK);

        }else if (msg == WM_MOUSEMOVE) {
            static int lastX_screen = INT_MIN, lastY_screen = INT_MIN;
            int currentX = GET_X_LPARAM(lParam);
            int currentY = GET_Y_LPARAM(lParam);

            // Filter redundant duplicate coordinates
            if (currentX == lastX_screen && currentY == lastY_screen) {
                return CallWindowProc(g_pOriginalWndProc, hwnd, msg, wParam, lParam);
            }

            lastX_screen = currentX;
            lastY_screen = currentY;

            // Log benchmark sample if not flagged as synthetic input signature
            if (isMeasuring) {
				ULONG_PTR extraInfo = GetMessageExtraInfo();
                if ((extraInfo & SIGNATURE_MASK) != MI_WP_SIGNATURE) {
                    LogLatencyTick(INPUT_TYPE_MOVE);
                }
            }

            // Consume expected SetCursorPos fake moves, or count genuine user moves
            if(g_FakeMovesWnd > 0) {
                if (g_FakeMovesWnd > FAKE_MOVE_RESET_CLAMP) {
                    g_FakeMovesWnd = 0;
                }else {
                    g_FakeMovesWnd--;
                }
			}else {
                if (isWndProcActive) {
                    static ULONGLONG lastLegacyWndMove = 0;
                    InterlockedIncrement((LONG volatile*)&g_pSharedData->wndMoveCount);
                    if (ShouldProcessMove(lastLegacyWndMove)) {
                        if (g_hSyncEvent) SetEvent(g_hSyncEvent);
                    }
                }
            }
        }
    }
    
    return CallWindowProc(g_pOriginalWndProc, hwnd, msg, wParam, lParam);
}

// ============================================================================
// Windows Hook Callbacks
// ============================================================================

/**
* @brief WH_MOUSE hook callback for intercepting legacy mouse messages.
*/
extern "C" __declspec(dllexport) LRESULT CALLBACK DllMouseProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode >= 0 && g_pSharedData && (g_pSharedData->activeMask & MASK_DLL_MOUSE_HOOK)) {
        static ULONGLONG lastHookMove = 0;

        if (wParam == WM_LBUTTONDOWN) {
            InterlockedIncrement((LONG volatile*)&g_pSharedData->hookClickCount);
            if (g_hSyncEvent) SetEvent(g_hSyncEvent);

        }else if (wParam == WM_MOUSEMOVE) {
            MOUSEHOOKSTRUCT* mhs = (MOUSEHOOKSTRUCT*)lParam;
            static POINT lastPtHook = { LONG_MIN, LONG_MIN };

            if (mhs->pt.x == lastPtHook.x && mhs->pt.y == lastPtHook.y) {
                return CallNextHookEx(NULL, nCode, wParam, lParam);
            }

            lastPtHook = mhs->pt;
            
            if (g_FakeMovesHook >0) {
                if (g_FakeMovesHook > FAKE_MOVE_RESET_CLAMP) {
                    g_FakeMovesHook = 0;
                }else {
                    g_FakeMovesHook--;
                }
            }else{ 
                InterlockedIncrement((LONG volatile*)&g_pSharedData->hookMoveCount);
                if (ShouldProcessMove(lastHookMove)) {
                    if (g_hSyncEvent) SetEvent(g_hSyncEvent);
                }
            }
        }
    }

    return CallNextHookEx(NULL, nCode, wParam, lParam);
}

/**
* @brief WH_GETMESSAGE hook callback for intercepting Raw Input (WM_INPUT).
*/
extern "C" __declspec(dllexport) LRESULT CALLBACK DllGetMsgProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode >= 0 && g_pSharedData && (g_pSharedData->activeMask & MASK_DLL_MOUSE_HOOK)) {
        if (g_pSharedData->activeMask & MASK_DLL_RAW_INPUT) {
            MSG* pMsg = (MSG*)lParam;
            if (pMsg->message == WM_INPUT) {
                static ULONGLONG lastTime = 0;
                BYTE rawBuffer[sizeof(RAWINPUT)] = { 0 };
                UINT dwSize = sizeof(RAWINPUT);

                if (GetRawInputData((HRAWINPUT)pMsg->lParam, RID_INPUT, rawBuffer, &dwSize,
                    sizeof(RAWINPUTHEADER)) > 0) {
                    RAWINPUT* raw = (RAWINPUT*)rawBuffer;
                    if (raw->header.dwType == RIM_TYPEMOUSE) {
                        if (raw->data.mouse.lLastX != 0 || raw->data.mouse.lLastY != 0) {
                            InterlockedIncrement((LONG volatile*)&g_pSharedData->rawHookMoveCount);
                            if (ShouldProcessMove(lastTime) && g_hSyncEvent) SetEvent(g_hSyncEvent);
                        }
                        if (raw->data.mouse.usButtonFlags & RI_MOUSE_LEFT_BUTTON_DOWN) {
                            InterlockedIncrement((LONG volatile*)&g_pSharedData->rawHookClickCount);
                            if (g_hSyncEvent) SetEvent(g_hSyncEvent);
                        }
                    }
                }
            }
        }
    }
    return CallNextHookEx(NULL, nCode, wParam, lParam);
}


// ============================================================================
// Setup & State Synchronisation Thread
// ============================================================================

/**
* @brief Polling loop that dynamically configures hooks, subclassing, and
* Raw Input registrations based on DllBridge::activeMask set by MithrandirClient.
*/
DWORD WINAPI SetupThread(LPVOID lpParam) {
    bool rawRegistered = false;

    while (g_bThreadRunning) { 
        if (g_pSharedData) {
            HWND hwnd = GetGameWindow();
            if (hwnd) {
				bool wantsRaw = (g_pSharedData->activeMask & MASK_DLL_RAW_INPUT) != 0;

                // 1. Raw Input Device Registration (Generic Desktop / Mouse: UsagePage 0x01, Usage 0x02)
                if (wantsRaw && !rawRegistered) {
                    RAWINPUTDEVICE rid[1];
                    rid[0].usUsagePage = 0x01; // HID Generic Desktop Controls
                    rid[0].usUsage     = 0x02; // HID Mouse
                    rid[0].dwFlags     = RIDEV_INPUTSINK;
                    rid[0].hwndTarget  = hwnd;
                    RegisterRawInputDevices(rid, 1, sizeof(rid[0]));
                    rawRegistered = true;

                }else if (!wantsRaw && rawRegistered) {  
                    RAWINPUTDEVICE rid[1];
                    rid[0].usUsagePage = 0x01;
                    rid[0].usUsage     = 0x02;
                    rid[0].dwFlags     = RIDEV_REMOVE;
                    rid[0].hwndTarget  = NULL; // hwndTarget must be NULL when RIDEV_REMOVE is specified
                    RegisterRawInputDevices(rid, 1, sizeof(rid[0]));
                    rawRegistered = false;
                }

                // 2. WndProc Subclassing (Install / Remove)
				bool needsWndProc = (g_pSharedData->activeMask & (MASK_DLL_WNDPROC_HOOK|
                    MASK_DLL_LATENCY_MEASURE)) != 0;

                if (needsWndProc && !g_pOriginalWndProc) {
                    g_hGameWnd = hwnd;
                    g_pOriginalWndProc = (WNDPROC)SetWindowLongPtrW(g_hGameWnd, GWLP_WNDPROC,(LONG_PTR)SubclassedWndProc);

                }else if (!needsWndProc && g_pOriginalWndProc && g_hGameWnd) {
                    SetWindowLongPtrW(g_hGameWnd, GWLP_WNDPROC, (LONG_PTR)g_pOriginalWndProc);
                    g_pOriginalWndProc = NULL;
                }

                // 3. Windows Hook Installation / Switching (WH_MOUSE vs WH_GETMESSAGE)
                if (g_pSharedData->activeMask & MASK_DLL_MOUSE_HOOK) {
                    DWORD pid = 0;
                    DWORD tid = GetWindowThreadProcessId(hwnd, &pid);

                    if (wantsRaw && g_CurrentHookType != HOOK_WH_GETMESSAGE) {
						if (g_hMouseHook) UnhookWindowsHookEx(g_hMouseHook);
                        g_hMouseHook = SetWindowsHookExW(WH_GETMESSAGE, DllGetMsgProc, g_hModule, tid);
						g_CurrentHookType = HOOK_WH_GETMESSAGE;

                    }else if(!wantsRaw && g_CurrentHookType != HOOK_WH_MOUSE) {
						if (g_hMouseHook) UnhookWindowsHookEx(g_hMouseHook);
                        g_hMouseHook = SetWindowsHookExW(WH_MOUSE, DllMouseProc, g_hModule, tid);
						g_CurrentHookType = HOOK_WH_MOUSE;
                    }

                }else if (g_hMouseHook) {
                    UnhookWindowsHookEx(g_hMouseHook);
                    g_hMouseHook = NULL;
                    g_CurrentHookType = HOOK_NONE;
                }
            }
        }
        Sleep(500); // Poll activeMask configuration twice per second
    }
    return 0;
}

// ============================================================================
// DLL Entry Point
// ============================================================================

BOOL APIENTRY DllMain( HMODULE hModule, DWORD  ul_reason_for_call,LPVOID lpReserved){
    switch (ul_reason_for_call){

    case DLL_PROCESS_ATTACH:
		g_hModule = hModule;
        DisableThreadLibraryCalls(hModule);

        // Open shared memory and synchronization event created by Mithrandir Client
        g_hMapFile = OpenFileMappingW(FILE_MAP_WRITE, FALSE, SHM_NAME);
        if (g_hMapFile) {
            g_pSharedData = (DllBridge*)MapViewOfFile(g_hMapFile, FILE_MAP_WRITE, 0, 0, sizeof(DllBridge));
        }
		g_hSyncEvent = OpenEventW(EVENT_MODIFY_STATE, FALSE, SYNC_EVENT_NAME);

        // Hook SetCursorPos via MinHook to track game-engine center resets
        if (MH_Initialize() == MH_OK) {
			MH_CreateHook(&SetCursorPos, &DetourSetCursorPos, reinterpret_cast<LPVOID*>(&g_pOriginalSetCursorPos));
			MH_EnableHook(&SetCursorPos);
        }

		g_bThreadRunning = true;
        g_hSetupThread = CreateThread(nullptr, 0, SetupThread, nullptr, 0, nullptr);
        break;

    case DLL_THREAD_ATTACH:
        break;
    case DLL_THREAD_DETACH:
        break;
    case DLL_PROCESS_DETACH:
		g_bThreadRunning = false; 

        // Gracefully terminate setup worker thread (timeout after 2000ms)
        if (g_hSetupThread) {
            WaitForSingleObject(g_hSetupThread, 2000); // max wait = 2 secs
            CloseHandle(g_hSetupThread);
        }

        // Unhook Windows Hook
        if (g_hMouseHook) {
            UnhookWindowsHookEx(g_hMouseHook);
            g_hMouseHook = NULL;
        }

        // Disable and uninitialize MinHook
		MH_DisableHook(&SetCursorPos);
		MH_Uninitialize();

        // Restore original window procedure using explicit Unicode API
        if (g_pOriginalWndProc && g_hGameWnd) {
            SetWindowLongPtrW(g_hGameWnd, GWLP_WNDPROC, (LONG_PTR)g_pOriginalWndProc);
            g_pOriginalWndProc = NULL;
        }

        // Release IPC resources and clean handles    
        if (g_pSharedData) {
            UnmapViewOfFile(g_pSharedData);
			g_pSharedData = nullptr;
        }
            
        if (g_hMapFile){
            CloseHandle(g_hMapFile);
			g_hMapFile = NULL;
        }
            
		if (g_hSyncEvent){
            CloseHandle(g_hSyncEvent);
			g_hSyncEvent = NULL;
        }
            
        break;
    }
    return TRUE;
}