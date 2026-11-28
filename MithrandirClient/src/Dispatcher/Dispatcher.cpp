/**
* @file Dispatcher.cpp
* @brief Implementation of the service dispatcher.
*
* Internal Architecture:
* - Compares active states between currentState and previousState
* - Manages driver connection lifecycle based on whether any Kernel services are active
* - Manages User Mode monitor lifecycle based on whether any User Mode services are active
* - Routes active service IDs to DriverControl::updateDriver and UserControl::updateMonitor
*/

#include "Dispatcher.h"
#include "../DriverControl/DriverControl.h"
#include "../UserControl/UserControl.h"

namespace Dispatcher {

    // ========================================================================
    // Internal State Trackers
    // ========================================================================

    static bool g_IsDriverUsed     = false;
    static bool g_IsMonitorRunning = false;

    // ========================================================================
    // Service Dispatch API
    // ========================================================================

    void DispatchServices(AppState& currentState, const AppState& previousState, std::string& statusText) {
        std::vector<ServiceID> activeKmIds;
        std::vector<ServiceID> activeUmIds;
        const size_t serviceCount = currentState.services.size();
        activeKmIds.reserve(serviceCount);
        activeUmIds.reserve(serviceCount);
        bool kmChanged = false;
        bool umChanged = false;
        
        for (size_t i = 0; i < serviceCount; i++) {
            const Service& currentSvc = currentState.services[i];
            const Service& prevSvc    = previousState.services[i];

            const bool isKm = (currentSvc.type != Mode::USER);
            const bool isUm = (currentSvc.type != Mode::KERNEL);

            // Detect state toggles between sessions
            if (currentSvc.active != prevSvc.active) {
                if (isKm) kmChanged = true;
                if (isUm) umChanged = true;
            }

            // Collect active service identifiers
            if (currentSvc.active) {
                if (isKm) activeKmIds.push_back(currentSvc.id);
                if (isUm) activeUmIds.push_back(currentSvc.id);
            }
        }

        // ====================================================================
        // Kernel-Mode Service Handling
        // ====================================================================
        if (kmChanged) {
            if (!activeKmIds.empty()) {
                if (!g_IsDriverUsed) {
                    DriverControl::connectDriver();
                    g_IsDriverUsed = true;
                    statusText += "\n[KERNEL] Driver loaded\n";
                }
                DriverControl::updateDriver(activeKmIds);
            }
            else if (g_IsDriverUsed) {
                // Inform driver that mask is 0 before closing the handle
                DriverControl::updateDriver(activeKmIds);
                DriverControl::disconnectDriver();
                g_IsDriverUsed = false;
                statusText += "\n[KERNEL] Driver unloaded\n";
            }
        }

        // ====================================================================
        // User-Mode Service Handling
        // ====================================================================
        if (umChanged) {
            if (!activeUmIds.empty()) {
                if (!g_IsMonitorRunning) {
                    UserControl::startMonitor();
                    g_IsMonitorRunning = true;
                    statusText += "\n[USER] Monitor started.\n";
                }
                UserControl::updateMonitor(activeUmIds);
            }
            else if (g_IsMonitorRunning) {
                // Disable threadpool timers before stopping the monitor thread
                UserControl::updateMonitor(activeUmIds);
                UserControl::stopMonitor();
                g_IsMonitorRunning = false;
                statusText += "\n[USER] Monitor stopped.\n";
            }
        }
    }
}