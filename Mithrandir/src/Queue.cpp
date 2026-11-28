/**
* @file Queue.cpp
* @brief IOCTL dispatch routines and internal device control handling for Mithrandir.
*/

#include "../inc/Device.h"
#include "../inc/Security.h"

// External callback hook implemented in Device.cpp, chained into Mouclass during IOCTL_INTERNAL_MOUSE_CONNECT
extern VOID MithrandirMouseCallbackHook(PDEVICE_OBJECT pDeviceObject, PMOUSE_INPUT_DATA pStart, PMOUSE_INPUT_DATA pEnd, PULONG pConsumed);

// ============================================================================
// Device I/O Control Routines
// ============================================================================

VOID MithrandirEvtIoDeviceControl(WDFQUEUE Queue, WDFREQUEST Request, size_t OutputBufferLength, size_t InputBufferLength, ULONG IoControlCode) {
    UNREFERENCED_PARAMETER(Queue);
    NTSTATUS status = STATUS_INVALID_DEVICE_REQUEST;
	
    // Block kernel-mode callers to prevent rogue drivers from tampering with detection features
    if (WdfRequestGetRequestorMode(Request) != UserMode) {
        WdfRequestComplete(Request, STATUS_ACCESS_DENIED);
        return;
    }

    ULONG callerPid = HandleToULong(PsGetCurrentProcessId());

    // Restrict IOCTL access strictly to the authenticated Mithrandir Client process
    if (callerPid != g_ProtectedProcessId || g_ProtectedProcessId == 0) {
        debug_print("Mithrandir: [SECURITY] Unauthorized IOCTL attempt blocked from PID %lu.\n", callerPid);
        WdfRequestComplete(Request, STATUS_ACCESS_DENIED);
        return;
    }


    switch (IoControlCode) {

    // Case 1: Update active driver security features and detection bitmasks
    case IOCTL_MITHRANDIR_UPDATE_CONFIG: {
        if (InputBufferLength >= sizeof(DriverConfiguration)) {
            DriverConfiguration* pConfig = nullptr;
            status = WdfRequestRetrieveInputBuffer(Request, sizeof(DriverConfiguration), (PVOID*)&pConfig, NULL);

            if (NT_SUCCESS(status) && g_pData != nullptr) {
                // Apply updated service mask (e.g. MISMATCH_DETECTOR or SELF_DEFENSE)
                g_pData->ActiveServices = pConfig->activeFeatures;
            }

        }else {
            status = STATUS_BUFFER_TOO_SMALL; 
        }

        WdfRequestComplete(Request, status);
        break;
    }
    
    // Case 2: Query physical hardware mouse click or movement counters
    case IOCTL_MITHRANDIR_CHECK_INPUT: {
        if (InputBufferLength >= sizeof(ULONG) && OutputBufferLength >= sizeof(ULONG)) {
            PULONG pCheckType = nullptr;
            PULONG pOutCounter = nullptr;

            status = WdfRequestRetrieveInputBuffer(Request, sizeof(ULONG), (PVOID*)&pCheckType, NULL);
            if (!NT_SUCCESS(status)) {
                WdfRequestComplete(Request, status);
                break;
            }

            status = WdfRequestRetrieveOutputBuffer(Request, sizeof(ULONG), (PVOID*)&pOutCounter, NULL);
            if (!NT_SUCCESS(status)) {
                WdfRequestComplete(Request, status);
                break;
            }

            // Read hardware counter atomically based on requested type
            if (g_pDeviceContext != nullptr) {
                if (*pCheckType == INPUT_TYPE_CLICK) {
                    *pOutCounter = (ULONG)InterlockedCompareExchange(
                        (LONG volatile*)&g_pDeviceContext->TotalPhysicalClicks, 0, 0);
                }
                else {
                    *pOutCounter = (ULONG)InterlockedCompareExchange(
                        (LONG volatile*)&g_pDeviceContext->TotalPhysicalMoves, 0, 0);
                }

                WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, sizeof(ULONG));
                return;

            }else {
                status = STATUS_UNSUCCESSFUL;
            }
            

        }else { 
            status = STATUS_BUFFER_TOO_SMALL; 
        }

		debug_print("Mithrandir: Check Input IOCTL error. Status=%08X\n", status);
        WdfRequestComplete(Request, status);
        break;
    }
    
    // Case 3: Park inverted call request in manual queue until detection occurs
    case IOCTL_MITHRANDIR_WAIT_FOR_EVENT: {
        if (OutputBufferLength >= sizeof(DetectionEvent)) {
            // Forward request to notification queue without completing it
            status = WdfRequestForwardToIoQueue(Request, g_pData->NotificationQueue);
            if (!NT_SUCCESS(status)) {
                WdfRequestComplete(Request, status); 
            }

        }else {
            WdfRequestComplete(Request, STATUS_BUFFER_TOO_SMALL); 
        }

        break;
    }
    
    // Case 4: Start latency measurement session and reset sample counter
    case IOCTL_MITHRANDIR_START_MEASURE: {
        if (g_pDeviceContext != nullptr) {
            g_pDeviceContext->IsMeasuring = TRUE;
            g_pDeviceContext->MeasureCount = 0;
            status = STATUS_SUCCESS;
        }else { 
            status = STATUS_UNSUCCESSFUL; 
        }

        WdfRequestComplete(Request, status);
        break;
	}
    
    // Case 5: End latency session and copy recorded kernel samples to client
    case IOCTL_MITHRANDIR_GET_MEASURE_DATA: {
        if (g_pDeviceContext == nullptr) {
            WdfRequestComplete(Request, STATUS_UNSUCCESSFUL);
            break;
        }
        
        // Disable recording while reading sample buffer
        g_pDeviceContext->IsMeasuring = FALSE;

        if (OutputBufferLength >= sizeof(MEASURE_DATA)) {
            PMEASURE_DATA pOutData = nullptr;
            status = WdfRequestRetrieveOutputBuffer(Request, sizeof(MEASURE_DATA), (PVOID*)&pOutData, NULL);

            if (NT_SUCCESS(status)) {
                // Clamp copied items to buffer capacity to prevent memory overrun
                ULONG samplesToCopy = min(g_pDeviceContext->MeasureCount, (ULONG)MAX_MEASURE_SAMPLES);
                pOutData->Count = samplesToCopy;
                RtlCopyMemory(pOutData->Items, g_pDeviceContext->MeasureItems,
                    sizeof(KERNEL_MEASURE_ITEM) * samplesToCopy);
                g_pDeviceContext->MeasureCount = 0;

                WdfRequestCompleteWithInformation(Request, STATUS_SUCCESS, sizeof(MEASURE_DATA));
                return; 
            }
        }else {
            status = STATUS_BUFFER_TOO_SMALL;
        }
        WdfRequestComplete(Request, status);
        break;
    }
    
    // Default: Reject unsupported or unrecognized IOCTL codes
    default:
        WdfRequestComplete(Request, status);
        break;
    }
}

// ============================================================================
// Internal Device Control Routines
// ============================================================================

VOID MithrandirEvtIoInternalDeviceControl(WDFQUEUE Queue, WDFREQUEST Request, size_t OutputBufferLength, size_t InputBufferLength, ULONG IoControlCode) {
    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);

    // Intercept mouse class connect request to chain our hook callback
    if (IoControlCode == IOCTL_INTERNAL_MOUSE_CONNECT) {
        PIRP pIrp = WdfRequestWdmGetIrp(Request);
        PIO_STACK_LOCATION pStack = IoGetCurrentIrpStackLocation(pIrp);
        PCONNECT_DATA pConnectData = (PCONNECT_DATA)pStack->Parameters.DeviceIoControl.Type3InputBuffer;

        if (pConnectData && g_pDeviceContext) {
            // Save original Mouclass service callback to forward packets later
            if (g_pDeviceContext->OriginalMouseCallback == NULL) {
                g_pDeviceContext->OriginalMouseCallback = (PSERVICE_CALLBACK_ROUTINE)pConnectData->ClassService;
            }

            // Replace class service with our mouse callback hook
            pConnectData->ClassService = (PVOID)MithrandirMouseCallbackHook;
            debug_print("Mithrandir: PnP mouse hook successfully chained into Mouse stack.\n");
        }
    }

    // Forward request down the driver stack using send and forget
    WdfRequestFormatRequestUsingCurrentType(Request);
    WDF_REQUEST_SEND_OPTIONS options;
    WDF_REQUEST_SEND_OPTIONS_INIT(&options, WDF_REQUEST_SEND_OPTION_SEND_AND_FORGET);

    WDFIOTARGET hIoTarget = WdfDeviceGetIoTarget(WdfIoQueueGetDevice(Queue));
    if (WdfRequestSend(Request, hIoTarget, &options) == FALSE) {
        WdfRequestComplete(Request, WdfRequestGetStatus(Request));
    }
}