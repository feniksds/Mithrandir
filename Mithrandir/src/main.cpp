/**
* @file main.cpp
* @brief Driver entry point, control device creation, and queue initialization.
*/

#include "../inc/Device.h"
#include "../inc/Security.h"

// ============================================================================
// Global Driver State
// ============================================================================
GLOBAL_DATA g_Data = { 0 };
PGLOBAL_DATA g_pData = &g_Data;

// ============================================================================
// Driver Routines
// ============================================================================

/**
* @brief Driver unload routine that cleans up registered security routines and resources.
*
* @param Driver Handle to the WDF driver object.
*/
VOID MithrandirEvtDriverUnload(WDFDRIVER Driver) {
    UNREFERENCED_PARAMETER(Driver);
    UnregisterSecurityCallbacks();
}

/**
* @brief Driver entry point routine that initializes KMDF, security hooks, and the control device.
*
* @param DriverObject Pointer to the system-allocated driver object.
* @param RegistryPath Registry path for driver service configuration.
* @return NTSTATUS STATUS_SUCCESS or an appropriate NTSTATUS error code.
*/
extern "C" NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath) {
    
    // 1. Initialize KMDF Driver Framework
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, MithrandirDeviceAdd);
    config.EvtDriverUnload = MithrandirEvtDriverUnload;
    NTSTATUS status = WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
    if (!NT_SUCCESS(status)) return status;

    // 2. Register Process and Handle Security Callbacks
    NTSTATUS secStatus = RegisterSecurityCallbacks();
    if (!NT_SUCCESS(secStatus)) {
		debug_print("Mithrandir: Failed to register security callbacks. Status=%08X\n", secStatus);
    }

    // 3. Create Control Device Object (CDO) for User-Mode Communication
    
    // Restrict device access strictly to SYSTEM (SY) and Administrators (BA)
    DECLARE_CONST_UNICODE_STRING(sddlString, L"D:P(A;;GA;;;SY)(A;;GA;;;BA)");
    PWDFDEVICE_INIT controlInit = WdfControlDeviceInitAllocate(WdfGetDriver(), &sddlString);
    if (controlInit == NULL) {
        UnregisterSecurityCallbacks();
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    DECLARE_CONST_UNICODE_STRING(deviceName, L"\\Device\\Mithrandir");
    DECLARE_CONST_UNICODE_STRING(symbolicName, L"\\DosDevices\\Mithrandir");
    WdfDeviceInitAssignName(controlInit, &deviceName);

    // Create sideband control device for user-mode communication
    WDFDEVICE controlDevice;
    status = WdfDeviceCreate(&controlInit, WDF_NO_OBJECT_ATTRIBUTES, &controlDevice);
    if (!NT_SUCCESS(status)) {
        UnregisterSecurityCallbacks();
        return status;
    }

    // Expose symbolic link so user-mode applications can open "\\\\.\\Mithrandir" via CreateFile
    status = WdfDeviceCreateSymbolicLink(controlDevice, &symbolicName);
    if (!NT_SUCCESS(status)) {
        UnregisterSecurityCallbacks();
        return status;
    }

    // 4. State Initialization & Queue Configuration
    if (g_pDeviceContext != NULL && g_pData != NULL) {
        // Reset feature masks and physical mouse counters to default baseline
        g_pData->ActiveServices = 0;
        g_pDeviceContext->TotalPhysicalClicks = 0;
        g_pDeviceContext->TotalPhysicalMoves = 0;
        g_pDeviceContext->OriginalMouseCallback = NULL;

        // Default parallel queue for concurrent IOCTL processing
        WDF_IO_QUEUE_CONFIG defaultQueueConfig;
        WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&defaultQueueConfig, WdfIoQueueDispatchParallel);
        defaultQueueConfig.EvtIoDeviceControl = MithrandirEvtIoDeviceControl;
        status = WdfIoQueueCreate(controlDevice, &defaultQueueConfig, WDF_NO_OBJECT_ATTRIBUTES, &g_pData->DefaultQueue);
        if (!NT_SUCCESS(status)) {
            debug_print("Mithrandir: Failed to create default IOCTL queue. Status=0x%08X\n", status);
            UnregisterSecurityCallbacks();
            return status;
        }

        // Manual queue holding inverted calls (IOCTL_MITHRANDIR_WAIT_FOR_EVENT)
        WDF_IO_QUEUE_CONFIG manualQueueConfig;
        WDF_IO_QUEUE_CONFIG_INIT(&manualQueueConfig, WdfIoQueueDispatchManual);

        status = WdfIoQueueCreate(controlDevice, &manualQueueConfig, WDF_NO_OBJECT_ATTRIBUTES, &g_pData->NotificationQueue);
        if (!NT_SUCCESS(status)) {
            UnregisterSecurityCallbacks();
            return status;
        }

    }else {
        debug_print("Mithrandir: Driver context pointers are uninitialized.\n");
        UnregisterSecurityCallbacks();
        return STATUS_UNSUCCESSFUL;
    }

    // Mark control device initialization as complete to begin accepting I/O requests
    WdfControlFinishInitializing(controlDevice);
	debug_print("Mithrandir: DriverEntry successfully executed. Control device and queues configured.\n");
    return STATUS_SUCCESS;
}