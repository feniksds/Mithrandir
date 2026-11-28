/**
* @file Device.h
* @brief Mouse filter driver device context, callbacks, and dispatch routine definitions.
*
* WinDbg Configuration:
*   To view vDbgPrintEx messages in WinDbg, enable the IHV driver mask:
*   kd> ed nt!Kd_IHVDRIVER_MASK 0xFFFFFFFF
*/

#pragma once
#include "Common.h"
#include <wdmsec.h>
#include <ntddmou.h> 
#include <wdmguid.h>

// ============================================================================
// Mouclass Hook Definitions
// ============================================================================

// Mouse class service callback routine type (Mouclass!MouseClassServiceCallback)
typedef VOID(*PSERVICE_CALLBACK_ROUTINE)(PDEVICE_OBJECT, PMOUSE_INPUT_DATA, PMOUSE_INPUT_DATA, PULONG);

// Connection data structure used by IOCTL_INTERNAL_MOUSE_CONNECT
typedef struct _CONNECT_DATA {
    PDEVICE_OBJECT ClassDeviceObject;
    PVOID ClassService;
} CONNECT_DATA, * PCONNECT_DATA;

#define IOCTL_INTERNAL_MOUSE_CONNECT CTL_CODE(FILE_DEVICE_MOUSE, 0x0080, METHOD_NEITHER, FILE_ANY_ACCESS)

// ============================================================================
// Device Context
// ============================================================================

/**
* @brief Device context for the mouse filter device, containing callback state,
*        hardware input counters, and the latency measurement buffer.
*/
typedef struct _DEVICE_CONTEXT {
    // Original Mouclass service callback to forward mouse packets to the OS
    PSERVICE_CALLBACK_ROUTINE OriginalMouseCallback;

    // Physical hardware counters queried by client for mismatch detection
    ULONG TotalPhysicalClicks;
    ULONG TotalPhysicalMoves;

    // Latency measurement session data
    BOOLEAN IsMeasuring;
    ULONG MeasureCount;
	KERNEL_MEASURE_ITEM MeasureItems[MAX_MEASURE_SAMPLES]; // Recorded kernel latency samples
} DEVICE_CONTEXT, * PDEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DEVICE_CONTEXT, GetDeviceContext)
extern PDEVICE_CONTEXT g_pDeviceContext;

// ============================================================================
// Mouclass Hook Callback 
// ============================================================================

/**
* @brief Intercepts physical mouse input packets directly from the hardware stack.
* Chained into Mouclass to count hardware clicks and moves for mismatch detection.
*
* @param pDeviceObject: Target device object
* @param pStart: Pointer to first mouse packet in the input data buffer
* @param pEnd: Pointer past the last mouse packet
* @param pConsumed: Pointer returning the number of consumed packets
*/
VOID MithrandirMouseCallbackHook(PDEVICE_OBJECT pDeviceObject, PMOUSE_INPUT_DATA pStart,
    PMOUSE_INPUT_DATA pEnd, PULONG pConsumed);

// ============================================================================
// PnP Filter Lifecycle Routines 
// ============================================================================

/**
* @brief Evaluates new device instances and attaches the filter driver to physical mice.
*
* @param Driver WDF driver object handle
* @param DeviceInit Pointer to framework device initialization structure
* @return NTSTATUS STATUS_SUCCESS or error code
*/
NTSTATUS MithrandirDeviceAdd(WDFDRIVER Driver, PWDFDEVICE_INIT DeviceInit);

// ============================================================================
// Hardware Bus Verification Helpers 
// ============================================================================

/**
* @brief Validates whether the device bus corresponds to a physical mouse (USB or physical HID).
*
* @param DeviceInit: Pointer to framework device initialization structure
* @return True if device is physical USB or confirmed physical HID
*/
bool ShouldAttachFilter(PWDFDEVICE_INIT DeviceInit);

/**
* @brief Inspects parent device ID prefixes to verify HID devices originate from USB or ACPI.
*
* @param DeviceInit: Pointer to framework device initialization structure
* @return True if parent bus is USB or ACPI, false if unknown or virtual
*/
bool IsParentPhysical(PWDFDEVICE_INIT DeviceInit);

// ============================================================================
// IOCTL & Queue Dispatch Routines (implemented in Queue.cpp)
// ============================================================================

/**
* @brief Dispatches User Mode IOCTL requests sent to the control device object.
*
* @param Queue: WDF queue handling the request
* @param Request: WDF request object
* @param OutputBufferLength: Output buffer length in bytes
* @param InputBufferLength: Input buffer length in bytes
* @param IoControlCode: IOCTL control code to execute
*/
VOID MithrandirEvtIoDeviceControl(WDFQUEUE Queue, WDFREQUEST Request, 
    size_t OutputBufferLength, size_t InputBufferLength, ULONG IoControlCode);

/**
* @brief Intercepts internal mouse connect IOCTLs to inject our input callback into Mouclass.
*
* @param Queue: WDF queue handling the internal request
* @param Request: WDF request object containing IOCTL_INTERNAL_MOUSE_CONNECT
* @param OutputBufferLength: Output buffer length in bytes
* @param InputBufferLength: Input buffer length in bytes
* @param IoControlCode: Internal IOCTL control code
*/
VOID MithrandirEvtIoInternalDeviceControl(WDFQUEUE Queue, WDFREQUEST Request, 
    size_t OutputBufferLength, size_t InputBufferLength, ULONG IoControlCode);
