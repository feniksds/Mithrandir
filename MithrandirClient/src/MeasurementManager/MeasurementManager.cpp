/**
* @file MeasurementManager.cpp
* @brief Implementation of latency benchmarking, QPC synchronization, and CSV export.
*/

#define NOMINMAX
#include "MeasurementManager.h"
#include "../DriverControl/DriverControl.h"
#include "../UserControl/UserControl.h"
#include "../../../Shared/MellonIOCTL.h"
#include <iostream>
#include <fstream>
#include <shlobj.h>
#include <chrono>
#include <algorithm>

namespace MeasurementManager {

    // ========================================================================
    // Constants & Global Session State
    // ========================================================================
    constexpr int MEASUREMENT_DURATION_SECONDS = 20;

    enum class State { IDLE, MEASURING };
    static State g_CurrentState = State::IDLE;
    static std::chrono::steady_clock::time_point g_StartTime;
    
    // ========================================================================
    // Internal Helper Functions
    // ========================================================================

    /**
    * @brief Determines the descriptive scenario name based on active service bitmask.
    *
    * @param mask: Bitmask of active detection services
    * @return std::string : Identifier used for CSV file naming and logging
    */
    std::string getMethodName(ULONG mask) {
        bool hasDetection = (mask & (LLMH_FLAG_DETECTION | LLMH_MISMATCH_DETECTOR | DLL_MOUSE_HOOK | DLL_WNDPROC));
        bool isRaw = (mask & DLL_RAW_INPUT) != 0;

        if (!hasDetection) {
            return isRaw ? "baseline_raw" : "baseline_legacy";
        }

        if (mask & LLMH_FLAG_DETECTION) return "flag";
        if (mask & LLMH_MISMATCH_DETECTOR) return "LL_mouse_hook";

        std::string name = "";
        if (mask & DLL_MOUSE_HOOK) {
            name = "mouse_hook";
        }else if (mask & DLL_WNDPROC) {
            name = "wndproc";
        }

        if (!name.empty()) {
            if (mask & DLL_RAW_INPUT) {
                name += "_raw";
            }
            return name;
        }

        return "baseline_legacy";
    }

    /**
    * @brief Exports captured Kernel and User Mode latency sample pairs to a desktop CSV file.
    *
    * @param pShared: Pointer to mapped DllBridge shared memory structure
    * @param pKernelData: Pointer to kernel MEASURE_DATA structure containing driver samples
    * @param activeMask: Bitmask of active detection services
    */
    void generateCSV(DllBridge* pShared, MEASURE_DATA* pKernelData, ULONG activeMask) {
        wchar_t desktopPath[MAX_PATH];

        if (FAILED(SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, 0, desktopPath))) {
            UserControl::threadLog("[MEASUREMENT] ERROR: Failed to resolve Desktop path\n");
            pShared->measureCount = 0;
            return;
        }
        
        std::string methodName = getMethodName(activeMask);
        std::wstring wMethodName(methodName.begin(), methodName.end());
        std::wstring csvPath = std::wstring(desktopPath) + L"\\InputDelay_Log_" + wMethodName + L".csv";

        std::ofstream csvFile(csvPath);
        if (!csvFile.is_open()) {
            UserControl::threadLog("[MEASUREMENT] ERROR: Failed to create CSV file on Desktop\n");
            pShared->measureCount = 0;
            return;
        }

        // Section 1: Metadata
        LARGE_INTEGER freq;
        QueryPerformanceFrequency(&freq);
        csvFile << "Frequency," << freq.QuadPart << "\n\n";

        // Section 2: Kernel Data
        ULONG maxKernelPackets = pKernelData->Count;
        csvFile << "K_Index,IsClick,Kernel_Tick\n";
        for (ULONG k = 0; k < maxKernelPackets; k++) {
            csvFile << k << ","
                << pKernelData->Items[k].IsClick << ","
                << pKernelData->Items[k].Tick << "\n";
        }
        csvFile << "\n"; // Blank line separator between datasets

        // Section 3: User Mode Data
        ULONG maxUserPackets = pShared->measureCount;
        csvFile << "U_Index,IsClick,UM_Tick\n";
        for (ULONG u = 0; u < maxUserPackets; u++) {
            csvFile << u << ","
                << pShared->userItems[u].isClick << ","
                << pShared->userItems[u].tick << "\n";
        }

        csvFile.close();
        pShared->measureCount = 0;

        std::string logMsg = 
            "[MEASUREMENT] Raw telemetry data exported: " + methodName +
            " (K:" + std::to_string(maxKernelPackets) + " U:" + std::to_string(maxUserPackets) + ")\n";
        UserControl::threadLog(logMsg);
    }

    /**
    * @brief Starts recording latency samples in shared memory and the kernel driver.
    *
    * @param pShared: Pointer to mapped DllBridge shared memory structure
    */
    void start(DllBridge* pShared) {
        pShared->measureCount = 0;
        pShared->isMeasuring  = TRUE;
        DriverControl::startLatencyMeasurement();

        g_StartTime = std::chrono::steady_clock::now();
        g_CurrentState = State::MEASURING;
    }

    /**
    * @brief Stops recording, retrieves driver samples, and triggers CSV file generation.
    *
    * @param pShared: Pointer to mapped DllBridge shared memory structure
    * @param activeMask: Bitmask of active detection services
    */
    void stopAndProcess(DllBridge* pShared, ULONG activeMask) {
        pShared->isMeasuring = FALSE;

        std::unique_ptr<MEASURE_DATA> pKernelData = std::make_unique<MEASURE_DATA>();
        if (DriverControl::stopLatencyMeasurement(pKernelData.get(), sizeof(MEASURE_DATA))) {
            generateCSV(pShared, pKernelData.get(), activeMask);
        }else {
            DriverControl::threadLog("[KERNEL] ERROR: Failed to retrieve measurement data from kernel\n");
        }

        g_CurrentState = State::IDLE;
    }

    // ========================================================================
    // Measurement Session API
    // ========================================================================

    void update(ULONG activeMask) {
        DllBridge*  pShared = DllManager::GetSharedData();
        if (!pShared) return;

        static bool wasMPressed = false;
        bool isMPressed = (GetAsyncKeyState('M') & 0x8000) != 0;

        if (g_CurrentState == State::IDLE) {
            if (isMPressed && !wasMPressed) {
                start(pShared);
				UserControl::threadLog("[USER] Latency measurement started.\n");
            }

        }else if (g_CurrentState == State::MEASURING) {
            auto now = std::chrono::steady_clock::now();
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - g_StartTime).count();

            if (elapsed >= MEASUREMENT_DURATION_SECONDS || pShared->measureCount >= MAX_MEASURE_SAMPLES) {
                stopAndProcess(pShared,activeMask);
            }
        }

        wasMPressed = isMPressed;
    }

    bool isMeasuring() {
        return (g_CurrentState == State::MEASURING);
    }
} 