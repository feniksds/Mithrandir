/**
* @file DriverControl.cpp
* @brief Kernel driver interface, inverted call listener, and input verification implementation.
*
* Internal Architecture:
* The driver handle (g_hDriver) is opened with exclusive access (dwShareMode = 0) to prevent
* unauthorized processes from opening concurrent handles or tampering with the connection.
*
* Opening the device with FILE_FLAG_OVERLAPPED configures the handle for asynchronous communication.
* In Windows, overlapped I/O uses an OVERLAPPED structure containing an event object (hEvent) to track
* requests independently, allowing multiple operations to share the same handle concurrently.
*
* This module uses overlapped I/O in two distinct ways:
* - For inverted calls (monitorLoop), the thread waits on the event inside a loop with a 500ms timeout.
*   This allows the request to remain active indefinitely in kernel space while still enabling the client
*   to detect shutdown and exit cleanly without freezing on an infinite wait.
* - For regular driver queries (updateDriver and verifyInput), an OVERLAPPED structure is required by the
*   handle, but the functions wait immediately for completion via GetOverlappedResult with bWait = TRUE.
*   In the driver, these queries execute on the parallel default queue without affecting the inverted call.
*/

#include "DriverControl.h"
#include "../../../Shared/MellonIOCTL.h" 
#include <thread>
#include <atomic>
#include <mutex>
#include <windows.h>

namespace DriverControl {
	
    // ========================================================================
    // Global State & Synchronization
    // ========================================================================
    std::atomic<bool> g_DriverMonitorRunning{ false };
    std::atomic<bool> g_CheatDetected { false };

    std::thread g_DriverMonitorThread;
    HANDLE      g_hDriver = INVALID_HANDLE_VALUE;

    std::mutex  g_LogMutex;
    std::string g_PendingLogs;

    // ========================================================================
    // Thread-safe Logging
    // ========================================================================
    
    void threadLog(const std::string& logMessage) {
        std::lock_guard<std::mutex> lock(g_LogMutex);
        g_PendingLogs += logMessage;
    }

    // ========================================================================
    // Inverted Call: Driver -> Usermode Listener
    // ========================================================================

    /**
    * @brief Background listener thread processing Kernel Mode inverted call notifications.
    * Issues IOCTL_MITHRANDIR_WAIT_FOR_EVENT requests to receive real-time security alerts
    * emitted by the Mithrandir driver.
    */
    void monitorLoop() {
        OVERLAPPED overlapped = { 0 };
        overlapped.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
        if (!overlapped.hEvent) return;

        DetectionEvent evt = { 0 };

        while (g_DriverMonitorRunning.load() && g_hDriver != INVALID_HANDLE_VALUE) {
            DWORD bytesReturned = 0;
            ResetEvent(overlapped.hEvent);
            memset(&evt, 0, sizeof(evt));

            // Issue asynchronous notification request to the driver manual queue 
            BOOL success = DeviceIoControl(
                g_hDriver, IOCTL_MITHRANDIR_WAIT_FOR_EVENT,
                NULL, 0, &evt, sizeof(evt),
                NULL, &overlapped  
            );

            // Wait with a 500ms timeout to allow responsive shutdown checks
            if (!success && GetLastError() == ERROR_IO_PENDING) {
                while (g_DriverMonitorRunning.load()) {
                    DWORD waitResult = WaitForSingleObject(overlapped.hEvent, 500);
                    if (waitResult == WAIT_OBJECT_0) {
                        success = GetOverlappedResult(g_hDriver, &overlapped, &bytesReturned, FALSE);
                        break;
                    }
                }
            }

            // Relay kernel security event to log queue and trigger cheat state
            if (success && bytesReturned == sizeof(DetectionEvent) && g_DriverMonitorRunning.load()) {
                threadLog(evt.message);
                g_CheatDetected.store(true);
            }

            // Cancel pending I/O request cleanly before thread exit
            if (!g_DriverMonitorRunning.load()) {
                CancelIoEx(g_hDriver, &overlapped);
                GetOverlappedResult(g_hDriver, &overlapped, &bytesReturned, TRUE);
                break;
            }
        }
        CloseHandle(overlapped.hEvent);
    }

    // ========================================================================
    // Status & Telemetry API
    // ========================================================================

    std::string getPendingLogs() {
        std::lock_guard<std::mutex> lock(g_LogMutex);
        std::string post = g_PendingLogs;
        g_PendingLogs.clear();
        return post;
    }

    bool isCheatDetected() {
        return g_CheatDetected.load();
    }

    void resetCheatDetection() {
        g_CheatDetected.store(false);
    }
    
    // ========================================================================
    // Driver Lifecycle API
    // ========================================================================

    void connectDriver() {
        if (g_hDriver == INVALID_HANDLE_VALUE) {
            // Open device handle with exclusive access (dwShareMode = 0) and overlapped I/O support
            g_hDriver = CreateFile(L"\\\\.\\Mithrandir", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
        } 

        if (g_hDriver != INVALID_HANDLE_VALUE && !g_DriverMonitorRunning.load()) {
            g_DriverMonitorRunning.store(true);
            g_DriverMonitorThread = std::thread(monitorLoop);
            threadLog("[DRIVER] Connected to Mithrandir Kernel.\n");

        }else if(g_hDriver == INVALID_HANDLE_VALUE) {
            threadLog("[DRIVER-ERROR] Could not reach kernel driver.\n");
        }
    }

    void disconnectDriver() {
        if (g_DriverMonitorRunning.load()) {
            g_DriverMonitorRunning.store(false);

            if (g_DriverMonitorThread.joinable()) {
                g_DriverMonitorThread.join();
            }
        }

        // Close driver device handle cleanly regardless of monitor thread state
        if (g_hDriver != INVALID_HANDLE_VALUE) {
            CloseHandle(g_hDriver); 
            g_hDriver = INVALID_HANDLE_VALUE;
        }

        threadLog("[DRIVER] User mode disconnected. Driver remains active in the kernel.\n");
    }

    void updateDriver(const std::vector<ServiceID>& activeKmIds) {
        if (g_hDriver == INVALID_HANDLE_VALUE) return;

        ULONG newMask = 0;
        for (auto id : activeKmIds) {
            if (id == ServiceID::LLMH_MISMATCH_DETECTOR ||
                id == ServiceID::MH_MISMATCH_DETECTOR   ||
                id == ServiceID::WNDPROC_MISMATCH_DETECTOR) {
                newMask |= MISMATCH_DETECTOR;
            }
			if (id == ServiceID::ANTI_CHEAT_CLIENT_PROTECTION) newMask |= SELF_DEFENSE;
        }

        DriverConfiguration config;
        config.activeFeatures = newMask;
        DWORD bytesReturned = 0;

        // Dedicated overlapped structure for synchronous request multiplexed on g_hDriver
        OVERLAPPED overlapped = { 0 };
        overlapped.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
        if (!overlapped.hEvent) return;

        DeviceIoControl(
            g_hDriver, IOCTL_MITHRANDIR_UPDATE_CONFIG,
            &config, sizeof(config), NULL, 0,
            NULL, &overlapped
        );

        // Synchronously wait for completion on driver default parallel queue
        GetOverlappedResult(g_hDriver, &overlapped, &bytesReturned, TRUE);
        CloseHandle(overlapped.hEvent);
    }

    // ========================================================================
    // Input Verification 
    // ========================================================================

    void verifyInput(bool isClick,ULONG umCount,InputMethod method) {
        if (g_hDriver == INVALID_HANDLE_VALUE) return;

        ULONG currentCounter = 0;
        DWORD bytesReturned = 0;

        // Dedicated overlapped structure for synchronous counter query multiplexed on g_hDriver
        OVERLAPPED overlapped = { 0 };
        overlapped.hEvent = CreateEvent(NULL, TRUE, FALSE, NULL);
        if (!overlapped.hEvent) return;

        ULONG checkType = isClick ? INPUT_TYPE_CLICK : INPUT_TYPE_MOVE;

        // Query physical hardware counter directly from kernel filter driver
        BOOL success = DeviceIoControl(
            g_hDriver, IOCTL_MITHRANDIR_CHECK_INPUT,
            &checkType, sizeof(ULONG),
            &currentCounter, sizeof(ULONG),
            &bytesReturned, &overlapped
        );

        if (!success && GetLastError() == ERROR_IO_PENDING) {
            success = GetOverlappedResult(g_hDriver, &overlapped, &bytesReturned, TRUE);
        }
        
        CloseHandle(overlapped.hEvent);

        if (success) {
			static LONGLONG legacyClickOffset  = 0;
			static LONGLONG legacyMoveOffset   = 0;

			static LONGLONG rawHookClickOffset = 0;
			static LONGLONG rawHookMoveOffset  = 0;

            static LONGLONG rawWndClickOffset  = 0;
            static LONGLONG rawWndMoveOffset   = 0;

            // Verify Left Mouse Button clicks
            if (isClick) {
				LONG crudeDiff = static_cast<LONG>(umCount - currentCounter);
                LONGLONG& currentClickOffset = (method == INPUT_METHOD_RAW_HOOK) ? rawHookClickOffset :
                                               (method == INPUT_METHOD_RAW_WND)  ? rawWndClickOffset  :
                                                                                   legacyClickOffset  ;
				
                LONGLONG diff = static_cast<LONGLONG>(crudeDiff) - currentClickOffset;
                
                // Mismatch detected: user mode recorded more clicks than physical hardware
                if (diff > 0) {
                    std::string logMsg = 
                        "[DRIVER] Mismatch! Fake Click Detected. (Diff: " + std::to_string(diff) 
                        + " | UM: " + std::to_string(umCount) + " KM: " + std::to_string(currentCounter) + ")\n";

                    threadLog(logMsg);
                    g_CheatDetected.store(true);
                    currentClickOffset += diff;
                
                // Automatic offset calibration for newly initialized or lagging counters
                }else if (diff < 0) { 
                    currentClickOffset += diff;
                }
            
            // Verify Mouse Movements
            }else {
                LONG crudeDiff = static_cast<LONG>(umCount - currentCounter);
                LONGLONG& currentMoveOffset = (method == INPUT_METHOD_RAW_HOOK) ? rawHookMoveOffset :
                                              (method == INPUT_METHOD_RAW_WND)  ? rawWndMoveOffset  :
                                                                                  legacyMoveOffset  ;

				LONGLONG diff = static_cast<LONGLONG>(crudeDiff) - currentMoveOffset;

                // Per-method movement jitter tolerances
                LONGLONG moveTolerance = (method == INPUT_METHOD_RAW_HOOK) ? 7 :
                                         (method == INPUT_METHOD_RAW_WND)  ? 4 :
                                                                             3 ;   

                // Per-method negative drift recalibration thresholds
                LONGLONG negativeFloor = (method == INPUT_METHOD_RAW_HOOK) ? -50 :
                                         (method == INPUT_METHOD_RAW_WND)  ? -50 :
                                                                             -5  ;

                // Mismatch detected: user mode movement exceeds physical hardware tolerance
                if (diff > moveTolerance) { 
                    std::string logMsg = 
                        "[DRIVER] Mismatch!! Fake Move Detected. (Diff: " + std::to_string(diff) 
                        + " | UM: " + std::to_string(umCount) + " KM: " + std::to_string(currentCounter) + ")\n";

                    threadLog(logMsg);
                    g_CheatDetected.store(true);
                    currentMoveOffset += diff;
                
                // Recalibrate offset when drift drops below method threshold
                }else if (diff < negativeFloor) { 
                    currentMoveOffset += diff;
                }
            }
        }
    }

    // ========================================================================
    // Latency Measurement API
    // ========================================================================

    bool startLatencyMeasurement() {
        if (g_hDriver == INVALID_HANDLE_VALUE) return false;
        DWORD bytesReturned = 0;
        return DeviceIoControl(g_hDriver, IOCTL_MITHRANDIR_START_MEASURE, nullptr, 0, nullptr, 0, &bytesReturned, nullptr);
    }

    bool stopLatencyMeasurement(PVOID pOutBuffer, DWORD bufferSize) {
        if (g_hDriver == INVALID_HANDLE_VALUE || pOutBuffer == nullptr) return false;
        DWORD bytesReturned = 0;

        return DeviceIoControl(g_hDriver, IOCTL_MITHRANDIR_GET_MEASURE_DATA, nullptr, 0, pOutBuffer, bufferSize,
            &bytesReturned, nullptr);
    }
}