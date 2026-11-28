/**
* @file MeasurementManager.h
* @brief Latency benchmarking coordinator and CSV export manager.
*
* Coordinates high-precision latency measurement sessions:
* - Monitors hotkey triggers and session durations
* - Collects synchronized timestamps from User Mode hooks and Kernel filter driver
* - Exports formatted CSV telemetry directly to the Windows Desktop
*/

#pragma once
#include <windows.h>
#include "../DLLManager/DLLManager.h"
#include "../../../Shared/MellonIOCTL.h"

namespace MeasurementManager {

    // ========================================================================
    // Service Bitmasks (Mirrored from UserControl)
    // ========================================================================

    constexpr ULONG LLMH_FLAG_DETECTION = (1 << 0);
    constexpr ULONG LLMH_MISMATCH_DETECTOR = (1 << 1);
    constexpr ULONG HANDLE_SCANNER = (1 << 2);
    constexpr ULONG DLL_MOUSE_HOOK = (1 << 3);
    constexpr ULONG DLL_WNDPROC = (1 << 4);
    constexpr ULONG DLL_RAW_INPUT = (1 << 5);
    constexpr ULONG DLL_LATENCY_MEASURE = (1 << 6);

    // ========================================================================
    // Measurement Session API
    // ========================================================================

    /**
    * @brief Evaluates hotkey input "M" and session timeout to manage measurement recording.
    * Called periodically from the User Mode monitor loop while latency measuring is enabled.
    *
    * @param activeMask: Bitmask of currently active User Mode detection services
    */
    void update(ULONG activeMask);

    /**
    * @brief Queries whether a latency measurement session is currently in progress.
    *
    * @return True if actively recording latency samples
    */
    bool isMeasuring();
}
