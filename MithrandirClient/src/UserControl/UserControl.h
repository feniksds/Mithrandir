/**
* @file UserControl.h
* @brief Central controller for User Mode detection and the monitor thread.
*
* Controls the User Mode detection pipeline:
* - Runs the background monitor thread and manages the low-level mouse hook (WH_MOUSE_LL)
* - Reads shared memory telemetry from Glamdring.dll and forwards counters to DriverControl
* - Houses an extensible threadpool timer stub for future background scanners
*/

#pragma once
#include <windows.h>
#include <vector>
#include <string>
#include "../Core/AppState.h"

namespace UserControl {

    // ========================================================================
    // Service Bitmasks (32-bit feature flags)
    // ========================================================================
    constexpr ULONG LLMH_FLAG_DETECTION    = (1 << 0);
    constexpr ULONG LLMH_MISMATCH_DETECTOR = (1 << 1);
    constexpr ULONG HANDLE_SCANNER         = (1 << 2);
    constexpr ULONG DLL_MOUSE_HOOK         = (1 << 3);    
    constexpr ULONG DLL_WNDPROC            = (1 << 4);
    constexpr ULONG DLL_RAW_INPUT          = (1 << 5);
	constexpr ULONG DLL_LATENCY_MEASURE    = (1 << 6);

    // ========================================================================
    // Thread-safe Logging
    // ========================================================================

    /**
    * @brief Appends thread-safe log entries to the pending queue for UI display.
    *
    * @param message: String message to append to the log buffer
    */
    void threadLog(const std::string& message);

    // ========================================================================
    // Status & Telemetry API
    // ========================================================================
    
    /**
    * @brief Retrieves and clears all accumulated log messages.
    *
    * @return std::string: Concatenated log output ready for UI display
    */
    std::string getPendingLogs();

    /**
    * @brief Queries whether a cheat detection event was triggered in User Mode.
    *
    * @return True if suspicious synthetic input or an input mismatch was detected
    */
    bool isCheatDetected();

    /**
    * @brief Resets the User Mode cheat detection flag.
    */
    void resetCheatDetection();

    // ========================================================================
    // Monitor Lifecycle API
    // ========================================================================

    /**
    * @brief Starts the background User Mode monitor thread.
    */
    void startMonitor();

    /**
    * @brief Stops the monitor thread and releases active threadpool timers.
    */
    void stopMonitor();

    /**
    * @brief Synchronizes active service bitmasks and manages threadpool timer states.
    *
    * @param activeUmIds: List of currently enabled User Mode service identifiers
    */
    void updateMonitor(const std::vector<ServiceID>& activeUmIds);
}