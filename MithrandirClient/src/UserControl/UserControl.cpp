/**
* @file UserControl.cpp
* @brief Implementation of User Mode detection, Monitor Thread, and telemetry forwarding.
*/

#include "UserControl.h"
#include "../DriverControl/DriverControl.h"
#include "../DLLManager/DllManager.h"
#include "../MeasurementManager/MeasurementManager.h"
#include <thread>
#include <atomic>
#include <mutex>

namespace UserControl {

    // ========================================================================
    // Constants
    // ========================================================================
    constexpr ULONGLONG MOVE_THROTTLE_MS = 15;

    // ========================================================================
    // Scanner Framework (Stub for future background scans)
    // ========================================================================
    
    /**
    * @brief Placeholder scanner demonstrating periodic threadpool execution.
    */
	void scanHandles() { 
        threadLog("[USER] Handle scanner is running in background...\n");
    }
    
    // Function pointer to a target scanner routine
    typedef void (*PSCANNER_ROUTINE)();

    /**
    * @brief Configuration entry for periodic threadpool scanner tasks.
    *
    * @param BitMask: Associated service bitmask triggering the scanner
    * @param IntervalMs: Scanner execution frequency in milliseconds
    * @param pScannerRoutine: Function pointer to the target scan routine
    * @param pTimer: Active Windows threadpool timer pointer
    */
    struct Scanner {
        ULONG BitMask;  
        DWORD IntervalMs; 
        PSCANNER_ROUTINE pScannerRoutine;  
		PTP_TIMER pTimer; 
	}; 
    
    // Registry holding scanner configurations managed via threadpool timers
    std::vector<Scanner> g_Scanners = {
        {HANDLE_SCANNER, 5000, scanHandles, nullptr }
    };

    // ========================================================================
    // Global State & Synchronization
    // ========================================================================
    std::atomic<ULONG> g_ActiveServices{ 0 };
    std::atomic<bool> g_DriverMonitorRunning{ false };
    std::atomic<bool> g_CheatDetected{ false };

    std::thread g_MonitorThread;
	HHOOK g_hMouseHook = NULL; 

    std::mutex g_LogMutex;
    std::string g_PendingLogs;
    
    void threadLog(const std::string& message) {
        std::lock_guard<std::mutex> lock(g_LogMutex);
        g_PendingLogs += message;
    }

    // ========================================================================
    // Callbacks
    // ========================================================================
    
    /**
    * @brief Universal callback dispatcher for threadpool scanner timers.
    * Invokes the assigned scanner routine when its timer triggers.
    *
    * @param Instance: Unused threadpool callback instance
    * @param Context: Pointer to the associated Scanner configuration
    * @param Timer: Unused threadpool timer handle
    */
    VOID CALLBACK universalScannerCallback(PTP_CALLBACK_INSTANCE Instance, PVOID Context, PTP_TIMER Timer) {
        UNREFERENCED_PARAMETER(Instance);
        UNREFERENCED_PARAMETER(Timer);

        Scanner* pScanner = static_cast<Scanner*>(Context);
        if (pScanner && pScanner->pScannerRoutine) {
            pScanner->pScannerRoutine();
        }
    }

    /**
    * @brief Low-level mouse hook callback procedure (WH_MOUSE_LL).
    * Inspects mouse events for synthetic injection flags and forwards rate-limited
    * telemetry to DriverControl for kernel-level mismatch verification.
    *
    * @param nCode Hook code determining whether to process the message
    * @param wParam Mouse message identifier (e.g. WM_LBUTTONDOWN, WM_MOUSEMOVE)
    * @param lParam Pointer to the MSLLHOOKSTRUCT structure containing event details
    * @return LRESULT Message processing result passed to CallNextHookEx
    */
    LRESULT CALLBACK mouseHookProc(int nCode, WPARAM wParam, LPARAM lParam) {
        if (nCode >= 0) { 
            if (wParam == WM_LBUTTONDOWN || wParam == WM_MOUSEMOVE) {
                MSLLHOOKSTRUCT* pMouse = reinterpret_cast<MSLLHOOKSTRUCT*>(lParam);
				ULONG active = g_ActiveServices.load();

                // Flag detection: identify synthetic input generated via SendInput or mouse_event
                if ((active & LLMH_FLAG_DETECTION) && (pMouse->flags & (LLMHF_INJECTED | LLMHF_LOWER_IL_INJECTED)) != 0) { 
                    threadLog("[USER] Detection artifact: Injected Virtual Mouse Input!\n");
                    g_CheatDetected.store(true);
                }

                // Mismatch detection: relay click and movement telemetry to DriverControl
                if (active & LLMH_MISMATCH_DETECTOR) {
                    static ULONGLONG lastMoveCheckTime = 0;
					static ULONG totalUmMoves = 0; 
					static ULONG totalUmClicks = 0; 

                    // Forward left mouse clicks
                    if (wParam == WM_LBUTTONDOWN) {
                        DriverControl::verifyInput(true, ++totalUmClicks, DriverControl::INPUT_METHOD_LEGACY);

                    // Forward mouse movements throttled to prevent IOCTL flooding 
                    }else if (wParam == WM_MOUSEMOVE) {
                        ++totalUmMoves;
                        ULONGLONG currentTime = GetTickCount64();
                        if (currentTime - lastMoveCheckTime > MOVE_THROTTLE_MS) {
                            DriverControl::verifyInput(false, totalUmMoves, DriverControl::INPUT_METHOD_LEGACY);
                            lastMoveCheckTime = currentTime;
                        }
                    }
                }
            }
        }
        return CallNextHookEx(g_hMouseHook, nCode, wParam, lParam); 
    }

    //=========================================================================
	// Monitor Loop
	//=========================================================================
    
    /**
    * @brief Main User Mode monitor thread loop.
    * Manages low-level mouse hooks, synchronizes telemetry with Glamdring.dll
    * via shared memory, and forwards input counts to DriverControl.
    */
    void monitorLoop() {
        DllManager::SetupSharedMemory();
        HANDLE g_hSyncEvent = DllManager::GetSyncEvent();

        // Shared memory telemetry trackers initialized per monitoring session
        ULONG lastHookClick = 0;
        ULONG lastHookMove = 0;
        ULONG lastWndClick = 0;
        ULONG lastWndMove = 0;

        ULONG lastRawHookClick = 0;
        ULONG lastRawHookMove = 0;
        ULONG lastRawWndClick = 0;
        ULONG lastRawWndMove = 0;

        while (g_DriverMonitorRunning.load()) {
            ULONG active = g_ActiveServices.load();

            // Low-level mouse hook lifecycle management
            bool needsLLHook = (active & (LLMH_FLAG_DETECTION | LLMH_MISMATCH_DETECTOR));
            if (needsLLHook && g_hMouseHook == NULL) {
                g_hMouseHook = SetWindowsHookEx(WH_MOUSE_LL, mouseHookProc, NULL, 0);
                threadLog("[USER] Low-Level Mouse Hook Activated.\n");

            }else if (!needsLLHook && g_hMouseHook != NULL) {
                UnhookWindowsHookEx(g_hMouseHook);
                g_hMouseHook = NULL;
                threadLog("[USER] Low-Level Mouse Hook Deactivated.\n");
            }

            // Synchronize DLL injection and feature masks
            DllManager::UpdateDllState(active);

            if (active & DLL_LATENCY_MEASURE) {
                MeasurementManager::update(active);
            }

            // Wait for shared memory sync events or incoming thread messages
            HANDLE waitHandles[1] = { g_hSyncEvent };
            DWORD result = MsgWaitForMultipleObjects(1, waitHandles, FALSE, 500, QS_ALLINPUT);

            if (result == WAIT_OBJECT_0) {
                DllBridge* pData = DllManager::GetSharedData();
                if (pData) {

                    // Process DLL Mouse Hook telemetry
                    if (active & DLL_MOUSE_HOOK) {
                        if (active & DLL_RAW_INPUT) { 
							ULONG currentRawClicks = pData->rawHookClickCount;
							ULONG currentRawMoves = pData->rawHookMoveCount;

                            if (currentRawClicks > lastRawHookClick) {
								DriverControl::verifyInput(true, currentRawClicks, DriverControl::INPUT_METHOD_RAW_HOOK);
								lastRawHookClick = currentRawClicks;
                            }
                            if (currentRawMoves > lastRawHookMove) {
                                DriverControl::verifyInput(false, currentRawMoves, DriverControl::INPUT_METHOD_RAW_HOOK);
								lastRawHookMove = currentRawMoves;
                            }

                        }else {
                            ULONG currentClicks = pData->hookClickCount;
                            ULONG currentMoves = pData->hookMoveCount;

                            if (currentClicks > lastHookClick) {
                                DriverControl::verifyInput(true, currentClicks, DriverControl::INPUT_METHOD_LEGACY);
                                lastHookClick = currentClicks;
                            }
                            if (currentMoves > lastHookMove) {
                                DriverControl::verifyInput(false, currentMoves, DriverControl::INPUT_METHOD_LEGACY);
                                lastHookMove = currentMoves;
                            }
                        }
                    }

                    // Process DLL WndProc subclass telemetry
                    if (active & DLL_WNDPROC) {
                        if (active & DLL_RAW_INPUT) {
							ULONG currentRawWndClicks = pData->rawWndClickCount;
                            ULONG currentRawWndMoves = pData->rawWndMoveCount;

							if (currentRawWndClicks > lastRawWndClick) {
								DriverControl::verifyInput(true, currentRawWndClicks, DriverControl::INPUT_METHOD_RAW_WND);
                                lastRawWndClick = currentRawWndClicks;
                            }

                            if (currentRawWndMoves > lastRawWndMove) {
                                DriverControl::verifyInput(false, currentRawWndMoves, DriverControl::INPUT_METHOD_RAW_WND);
                                lastRawWndMove = currentRawWndMoves;
                            }

                        }else {
                            ULONG currentWndClicks = pData->wndClickCount;
                            ULONG currentWndMoves = pData->wndMoveCount;

                            if (currentWndClicks > lastWndClick) {
                                DriverControl::verifyInput(true, currentWndClicks, DriverControl::INPUT_METHOD_LEGACY);
                                lastWndClick = currentWndClicks;
                            }
                            if (currentWndMoves > lastWndMove) {
                                DriverControl::verifyInput(false, currentWndMoves, DriverControl::INPUT_METHOD_LEGACY);
                                lastWndMove = currentWndMoves;
                            }
                        }
                    }
                    
                }

            // Process incoming Windows messages for the active hook thread
            }else if (result == WAIT_OBJECT_0 + 1) {
                MSG msg;
                while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
                    TranslateMessage(&msg);
                    DispatchMessage(&msg);
                }
            }
        }

        // Cleanup hooks and shared memory on thread exit
        if (g_hMouseHook) {
            UnhookWindowsHookEx(g_hMouseHook);
            g_hMouseHook = NULL;
        }
        DllManager::Cleanup();
    }


    // ========================================================================
    // Status & Telemetry API
    // ========================================================================

    std::string getPendingLogs() {
        std::lock_guard<std::mutex> lock(g_LogMutex);
        std::string logs = g_PendingLogs;
        g_PendingLogs.clear();
        return logs;
    }

    bool isCheatDetected() {
        return g_CheatDetected.load();
    }

    void resetCheatDetection() {
        g_CheatDetected.store(false);
    }

    // ========================================================================
    // Monitor Lifecycle API
    // ========================================================================

    void startMonitor() {
        if (!g_DriverMonitorRunning.load()) {
            g_DriverMonitorRunning.store(true);
            g_MonitorThread = std::thread(monitorLoop);
        }
    }

    void stopMonitor() {
        if (g_DriverMonitorRunning.load()) {
            g_DriverMonitorRunning.store(false);

            if (g_MonitorThread.joinable()) {
                g_MonitorThread.join();
            }

            // Cancel and clean up all active threadpool timers 
            for (auto& scanner : g_Scanners) {
                if (scanner.pTimer) {
                    SetThreadpoolTimer(scanner.pTimer, NULL, 0, 0);
                    WaitForThreadpoolTimerCallbacks(scanner.pTimer, TRUE);
                    CloseThreadpoolTimer(scanner.pTimer);
                    scanner.pTimer = nullptr;
                }
            }

            g_ActiveServices.store(0);
        }
    }

    void updateMonitor(const std::vector<ServiceID>& activeUmIds) {
        ULONG newMask = 0;

        for (auto id : activeUmIds) {
            if (id == ServiceID::LLMH_FLAG_DETECTION)       newMask |= LLMH_FLAG_DETECTION;
			if (id == ServiceID::LLMH_MISMATCH_DETECTOR)    newMask |= LLMH_MISMATCH_DETECTOR;
            if (id == ServiceID::MH_MISMATCH_DETECTOR)      newMask |= DLL_MOUSE_HOOK;
            if (id == ServiceID::WNDPROC_MISMATCH_DETECTOR) newMask |= DLL_WNDPROC;
			if (id == ServiceID::RAW_INPUT)                 newMask |= DLL_RAW_INPUT;
			if (id == ServiceID::LATENCY_MEASURE)           newMask |= DLL_LATENCY_MEASURE; 
        }

        ULONG oldMask = g_ActiveServices.load();
        g_ActiveServices.store(newMask);

        // Dynamically activate or deactivate threadpool timers based on bitmask changes
        for (auto& scanner : g_Scanners) {
            bool wasActive   = (oldMask & scanner.BitMask) != 0;
            bool isNowActive = (newMask & scanner.BitMask) != 0;

            // Activate newly enabled scanner
            if (isNowActive && !wasActive) {
				if (!scanner.pTimer) { 
                    scanner.pTimer = CreateThreadpoolTimer(universalScannerCallback, &scanner, NULL);
                }

                if (scanner.pTimer != NULL) {
                    // Windows threadpool timers require a 64-bit FILETIME structure split into two 32-bit parts
                    // We use ULARGE_INTEGER to construct the 64-bit relative due time in 100-nanosecond units
                    // A negative value specifies relative time: -10 represents an initial delay of 1 microsecond 
                    ULARGE_INTEGER dueTime;  
                    dueTime.QuadPart = static_cast<ULONGLONG>(-10);

                    FILETIME FileDueTime;
                    FileDueTime.dwLowDateTime = dueTime.LowPart; 
					FileDueTime.dwHighDateTime = dueTime.HighPart;

                    // Arms the timer to fire initially after 1 microsecond and repeat every IntervalMs thereafter
                    SetThreadpoolTimer(scanner.pTimer, &FileDueTime, scanner.IntervalMs, 0);
                }
            
            // Deactivate disabled scanner
            }else if (!isNowActive && wasActive) { 
                if (scanner.pTimer) {
                    SetThreadpoolTimer(scanner.pTimer, NULL, 0, 0);
                    WaitForThreadpoolTimerCallbacks(scanner.pTimer, TRUE);
					CloseThreadpoolTimer(scanner.pTimer);
					scanner.pTimer = nullptr;
                }
            }
        }
    }
}