/**
* @file DllManager.h
* @brief Manages loading Glamdring into the game and shared memory communication.
*
* Handles the game telemetry module (Glamdring):
* - Sets up shared memory and sync events to communicate with the game
* - Extracts Glamdring.dll and GlamdringLoader.exe from application resources
* - Loads and unloads Glamdring.dll into the AssaultCube game process
* - Updates active feature masks in shared memory
*/

#pragma once
#include <windows.h>
#include <string>
#include "../../../Shared/GlamdringSharedMem.h"

namespace DllManager {

    // ========================================================================
    // Shared Memory & IPC Management
    // ========================================================================

    /**
    * @brief Creates and maps shared memory and synchronization events for IPC with Glamdring.
    * Configures a hardened security descriptor allowing SYSTEM, Administrators, and Interactive Users access.
    *
    * @return True if shared memory and sync event were successfully initialized
    */
    bool SetupSharedMemory();

    /**
    * @brief Returns the Win32 synchronization event handle used for shared memory signals.
    *
    * @return Synchronization event handle
    */
    HANDLE GetSyncEvent();

    /**
    * @brief Returns a pointer to the mapped DllBridge shared memory structure.
    *
    * @return Pointer to the shared memory data structure
    */
    DllBridge* GetSharedData();

    // ========================================================================
    // DLL Lifecycle & State Synchronization
    // ========================================================================

    /**
    * @brief Updates active service bitmasks in shared memory and loads or unloads Glamdring.
    * Automatically manages DLL deployment into AssaultCube based on whether hook or measurement services are
    * active.
    *
    * @param serviceMask Updated bitmask of active User Mode detection services
    */
    void UpdateDllState(ULONG serviceMask);

    // ========================================================================
    // Teardown & Resource Cleanup
    // ========================================================================

    /**
    * @brief Unloads Glamdring from the target game and releases shared memory handles.
    * Resets internal handles and deletes the temporary DLL file.
    */
    void Cleanup();
}
