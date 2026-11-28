/**
* @file Dispatcher.h
* @brief Coordinates state transitions and dispatches Kernel and User Mode protection services.
*/

#pragma once
#include "../Core/AppState.h"

namespace Dispatcher {

    // ========================================================================
    // Service Dispatch API
    // ========================================================================
     
    /**
    * @brief Evaluates delta changes between current and previous application states,
    *        activating or deactivating Kernel and User Mode protection services accordingly.
    *
    * @param currentState: Current application state containing security feature configurations.
    * @param previousState: Snapshot of the prior application state used for delta detection.
    * @param statusText: Output log string receiving service lifecycle notifications.
    */
    void DispatchServices(AppState& currentState, const AppState& previousState, std::string& statusText);
}