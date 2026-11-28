/**
* @file Device.cpp
* @brief Mouse filter device lifecycle, PnP attachment, and hardware input interception.
*/

#include <initguid.h>
#include "../inc/Device.h"

// ============================================================================
// Global Filter Context
// ============================================================================

DEVICE_CONTEXT g_DeviceContext = { 0 };
PDEVICE_CONTEXT g_pDeviceContext = &g_DeviceContext;

// ============================================================================
// Mouclass Hook Callback
// ============================================================================

VOID MithrandirMouseCallbackHook(PDEVICE_OBJECT pDeviceObject, PMOUSE_INPUT_DATA pStart, PMOUSE_INPUT_DATA pEnd, PULONG pConsumed) {
    if (g_pDeviceContext != nullptr) {
        BOOLEAN isMeasuring = g_pDeviceContext->IsMeasuring;
        BOOLEAN bDetectMismatch = (g_pData && (g_pData->ActiveServices & MISMATCH_DETECTOR));

        if (isMeasuring || bDetectMismatch) {
            for (PMOUSE_INPUT_DATA pPacket = pStart; pPacket < pEnd; ++pPacket) {
                bool isClick = (pPacket->ButtonFlags & MOUSE_LEFT_BUTTON_DOWN) != 0;
                bool isMove = (pPacket->LastX != 0 || pPacket->LastY != 0);
               
                // Record high-resolution timestamp for latency benchmarking session
                if (isMeasuring && (isClick || isMove)) {
                    if (g_pDeviceContext->MeasureCount < MAX_MEASURE_SAMPLES) {
                        KERNEL_MEASURE_ITEM& item = g_pDeviceContext->MeasureItems[g_pDeviceContext->MeasureCount++];
                        item.Tick = KeQueryPerformanceCounter(NULL).QuadPart;
                        item.IsClick = isClick ? INPUT_TYPE_CLICK : INPUT_TYPE_MOVE;
                    }
                }

                // Increment atomic hardware counters for mismatch detection
                if (bDetectMismatch) {
                    if (isClick) {
                        InterlockedIncrement((LONG volatile*)&g_pDeviceContext->TotalPhysicalClicks);
                    }
                    if (isMove) {
                        InterlockedIncrement((LONG volatile*)&g_pDeviceContext->TotalPhysicalMoves);
                    }
                }
            }
        }

        // Forward packets to the original Mouclass callback routine
        if (g_pDeviceContext->OriginalMouseCallback) {
            g_pDeviceContext->OriginalMouseCallback(pDeviceObject, pStart, pEnd, pConsumed);
        }
    }
}

// ============================================================================
// PnP Filter Installation Routine
// ============================================================================

NTSTATUS MithrandirDeviceAdd(WDFDRIVER Driver, PWDFDEVICE_INIT DeviceInit) {
    UNREFERENCED_PARAMETER(Driver);
    debug_print("Mithrandir: [PNP] DeviceAdd received for new device instance.\n");

    // Verify physical hardware bus type; ignore synthetic or virtual devices
    if (!ShouldAttachFilter(DeviceInit)) { 
        debug_print("Mithrandir: [PNP] Filter NOT attached to this device.\n");
        return STATUS_SUCCESS;
    }

    // Configure device init as an upper filter driver
    WdfFdoInitSetFilter(DeviceInit);

    WDFDEVICE device;
    NTSTATUS status = WdfDeviceCreate(&DeviceInit, WDF_NO_OBJECT_ATTRIBUTES, &device);
    if (!NT_SUCCESS(status)) {
        debug_print("Mithrandir: [PNP] Failed to create filter device. Status=0x%08X\n", status);
        return status;
    }

    // Parallel queue to intercept internal IOCTLs (IOCTL_INTERNAL_MOUSE_CONNECT)
    WDF_IO_QUEUE_CONFIG queueConfig;
    WDF_IO_QUEUE_CONFIG_INIT(&queueConfig, WdfIoQueueDispatchParallel);
    queueConfig.PowerManaged = WdfFalse;
    queueConfig.EvtIoInternalDeviceControl = MithrandirEvtIoInternalDeviceControl;

    WDFQUEUE queue;
    status = WdfIoQueueCreate(device, &queueConfig, WDF_NO_OBJECT_ATTRIBUTES, &queue);
    if (!NT_SUCCESS(status)) {
        debug_print("Mithrandir: [PNP] Failed to create filter queue. Status=0x%08X\n", status);
        return status;
    }

    status = WdfDeviceConfigureRequestDispatching(device, queue, WdfRequestTypeDeviceControlInternal);
    if (!NT_SUCCESS(status)) {
        debug_print("Mithrandir: [PNP] Failed to configure request dispatching. Status=0x%08X\n", status);
        return status;
    }

    debug_print("Mithrandir: [PNP] Mouse filter attached and internal dispatch configured.\n");
    return STATUS_SUCCESS;
}

// ============================================================================
// Hardware Verification Helpers
// ============================================================================

bool ShouldAttachFilter(PWDFDEVICE_INIT pDeviceInit) {
    GUID busTypeGuid;
    ULONG resultLength;

    NTSTATUS queryStatus = WdfFdoInitQueryProperty(
        pDeviceInit,
        DevicePropertyBusTypeGuid,
        sizeof(GUID),
        &busTypeGuid,
        &resultLength
    );

    if (!NT_SUCCESS(queryStatus)) {
        debug_print("Mithrandir: [PNP] Failed to query BusTypeGuid. Status=0x%08X\n", queryStatus);
        return false;
    }

    if (IsEqualGUID(busTypeGuid, GUID_BUS_TYPE_USB)) {
        debug_print("Mithrandir: [PNP] USB bus confirmed. Attaching filter.\n");
        return true;
    }

    if (IsEqualGUID(busTypeGuid, GUID_BUS_TYPE_HID)) {
        return IsParentPhysical(pDeviceInit);
    }

    debug_print("Mithrandir: [PNP] Unsupported bus type. Filter bypassed.\n");
    return false;
}

bool IsParentPhysical(PWDFDEVICE_INIT pDeviceInit) {
    WDFMEMORY hParentMemory = NULL;
    DEVPROPTYPE propertyType;
    WDF_DEVICE_PROPERTY_DATA propertyData;

    // Initialize property query for the parent device instance ID
    WDF_DEVICE_PROPERTY_DATA_INIT(&propertyData, &DEVPKEY_Device_Parent);

    // Query parent device ID from the PnP manager into a non-paged memory buffer
    NTSTATUS parentStatus = WdfFdoInitAllocAndQueryPropertyEx(
        pDeviceInit,
        &propertyData,
        NonPagedPoolNx,
        WDF_NO_OBJECT_ATTRIBUTES,
        &hParentMemory,
        &propertyType
    );

    // Fail closed if parent device properties cannot be retrieved
    if (!NT_SUCCESS(parentStatus)) {
        debug_print("Mithrandir: [PNP] Failed to query parent device property. Status=0x%08X\n", parentStatus);
        return false;  
    }

    bool bIsSafe = false;
    size_t bufferSize;
    PWCHAR pParentId = (PWCHAR)WdfMemoryGetBuffer(hParentMemory, &bufferSize);

    if (pParentId != NULL) {
        debug_print("Mithrandir: [PNP] Parent Device ID: %ws\n", pParentId);

        UNICODE_STRING parentString, usbPrefix, acpiPrefix;
        RtlInitUnicodeString(&parentString, pParentId);
        RtlInitUnicodeString(&usbPrefix, L"USB");
        RtlInitUnicodeString(&acpiPrefix, L"ACPI");

        // Verify if the parent bus matches physical USB or motherboard ACPI
        if (RtlPrefixUnicodeString(&usbPrefix, &parentString, TRUE)) {
            bIsSafe = true;
            debug_print("Mithrandir: [PNP] Parent bus verified as USB.\n");
        }else if (RtlPrefixUnicodeString(&acpiPrefix, &parentString, TRUE)) {
            bIsSafe = true;
            debug_print("Mithrandir: [PNP] Parent bus verified as ACPI.\n");
        }else {
            debug_print("Mithrandir: [PNP] Parent bus is neither USB nor ACPI. Bypassing.\n");
        }
    }

    // Release allocated memory buffer back to framework
    WdfObjectDelete(hParentMemory); 
    return bIsSafe;
}