/**
* @file DriverControl.h
* @brief Kernel driver interface, inverted call listener, and input verification hub.
*
* Serves as the primary bridge to the Mithrandir kernel driver (\\.\Mithrandir):
* - Manages device handle lifecycle and runtime driver feature bitmasks
* - Runs an asynchronous inverted-call listener thread for kernel detection events
* - Performs cross-layer telemetry verification comparing user input with physical kernel counts
* - Coordinates kernel latency benchmark sessions
*/

#pragma once
#include <vector>
#include <windows.h>
#include <string>
#include "../Core/AppState.h"

namespace DriverControl {

    // ========================================================================
    // Input Capture Methods
    // ========================================================================

    /**
    * @brief Input interception mechanisms evaluated during kernel mismatch verification.
    *
    * @param INPUT_METHOD_LEGACY Low-level mouse hook or standard Windows Message capture
    * @param INPUT_METHOD_RAW_HOOK Injected DLL mouse hook processing raw input
    * @param INPUT_METHOD_RAW_WND Injected DLL subclassed WndProc processing raw input
    */
    enum InputMethod {
        INPUT_METHOD_LEGACY = 0,
        INPUT_METHOD_RAW_HOOK = 1,
        INPUT_METHOD_RAW_WND = 2
    };

    // ========================================================================
    // Thread-Safe Logging API
    // ========================================================================

    /**
    * @brief Appends thread-safe log entries to the pending queue.
    *
    * @param logMessage: Message string to append to the log buffer
    */
    void threadLog(const std::string& logMessage);

    // ========================================================================
    // Status & Telemetry API
    // ========================================================================

    /**
    * @brief Retrieves and clears all accumulated log messages from DriverControl.
    *
    * @return std::string : Concatenated log output ready for UI display
    */
    std::string getPendingLogs();

    /**
    * @brief Returns whether a cheat was flagged by the driver monitor thread or input verification.
    *
    * @return True if a kernel detection event or input mismatch was flagged
    */
    bool isCheatDetected();

    /**
    * @brief Resets the cheat detection flag back to false.
    */
    void resetCheatDetection();

    // ========================================================================
    // Driver Lifecycle API
    // ========================================================================

    /**
    * @brief Opens an exclusive overlapped connection to the Mithrandir driver and starts the monitor thread.
    */
    void connectDriver();

    /**
    * @brief Stops the inverted call listener thread and closes the kernel device handle.
    */
    void disconnectDriver();

    /**
    * @brief Sends updated feature bitmasks to configure Kernel Mode driver protections.
    *
    * @param activeKmIds: List of currently active Kernel Mode service identifiers
    */
    void updateDriver(const std::vector<ServiceID>& activeKmIds);

    // ========================================================================
    // Input Verification API
    // ========================================================================

    /**
    * @brief Compares User Mode input telemetry against physical hardware counters from the kernel driver.
    * Queries physical mouse counters via IOCTL_MITHRANDIR_CHECK_INPUT and evaluates deltas
    * against capture method tolerances to detect synthetic or injected inputs.
    *
    * @param isClick: True when verifying mouse clicks, false when verifying mouse movements
    * @param umCount: Monotonic input counter received from user-mode telemetry
    * @param inputMethod: Interception mechanism used to capture the user-mode input
    */
	void verifyInput(bool isClick,ULONG umCount,InputMethod inputMethod);

    // ========================================================================
    // Latency Measurement API
    // ========================================================================

    /**
    * @brief Signals the driver to start recording timestamped mouse latency samples.
    *
    * @return True if IOCTL_MITHRANDIR_START_MEASURE succeeded
    */
    bool startLatencyMeasurement();

    /**
    * @brief Stops kernel latency recording and retrieves recorded sample data from the driver buffer.
    *
    * @param pOutBuffer: Pointer to destination buffer receiving kernel MEASURE_DATA
    * @param bufferSize: Size of destination buffer in bytes
    * @return True if IOCTL_MITHRANDIR_GET_MEASURE_DATA succeeded
    */
    bool stopLatencyMeasurement(PVOID pOutBuffer, DWORD bufferSize);
}