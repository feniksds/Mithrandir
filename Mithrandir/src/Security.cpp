/**
* @file Security.cpp
* @brief Process tracking and handle access right stripping routines for client self defense.
* Note: Requires /INTEGRITYCHECK linker option in Visual Studio for ObRegisterCallbacks
*/

#include "../inc/Security.h"

// ============================================================================
// Global Security State
// ============================================================================

ULONG g_ProtectedProcessId = 0;
PVOID g_hObRegistration = NULL;

// Bitmask of handle access rights stripped to protect MithrandirClient from tampering
constexpr ACCESS_MASK STRIPPED_PROCESS_RIGHTS = (
    PROCESS_VM_READ | PROCESS_VM_WRITE |PROCESS_VM_OPERATION |
    PROCESS_SUSPEND_RESUME |PROCESS_TERMINATE |PROCESS_CREATE_THREAD |
    PROCESS_DUP_HANDLE | PROCESS_SET_INFORMATION
);

// ============================================================================
// Process Lifecycle Tracking
// ============================================================================

VOID MithrandirProcessNotifyRoutine(PEPROCESS pProcess, HANDLE hProcessId, PPS_CREATE_NOTIFY_INFO pCreateInfo) {
    UNREFERENCED_PARAMETER(pProcess);

    // Process creation event
    if (pCreateInfo != NULL) {
        if (pCreateInfo->ImageFileName != NULL && pCreateInfo->ImageFileName->Buffer != NULL) {

            // Case-sensitive search to match exact client executable name
            if (wcsstr(pCreateInfo->ImageFileName->Buffer, L"Mithrandir Client.exe") != NULL) {
                g_ProtectedProcessId = HandleToULong(hProcessId);
                debug_print("Mithrandir: [SECURITY] Client process identified with PID %lu.\n",
                    g_ProtectedProcessId);
            }
        }

    // Process termination event
    }else {
        if (g_ProtectedProcessId == HandleToULong(hProcessId) && g_ProtectedProcessId != 0) {
            debug_print("Mithrandir: [SECURITY] Client process terminated. Resetting protected PID.\n");
            g_ProtectedProcessId = 0;
        }
    }
}

// ============================================================================
// Handle Access Right Stripping
// ============================================================================

OB_PREOP_CALLBACK_STATUS MithrandirPreProcessCallback(PVOID pRegistrationContext, POB_PRE_OPERATION_INFORMATION pOperationInformation) {
    UNREFERENCED_PARAMETER(pRegistrationContext);

    // Bypass check if self defense is inactive or no client process is running
    if (!(g_pData->ActiveServices & SELF_DEFENSE) || g_ProtectedProcessId == 0) {
        return OB_PREOP_SUCCESS;
    }

    // Only process operations targeting process objects
    if (pOperationInformation->ObjectType != *PsProcessType){ 
        return OB_PREOP_SUCCESS;
    }

    // Do not interfere with internal operating system kernel handles
    if (pOperationInformation->KernelHandle == 1) {
        return OB_PREOP_SUCCESS;
    }

    ULONG targetPid = HandleToULong(PsGetProcessId((PEPROCESS)pOperationInformation->Object));
    ULONG currentPid = HandleToULong(PsGetCurrentProcessId());

    // Target process is MithrandirClient
    if (targetPid == g_ProtectedProcessId) {

        // Allow client to open handles to itself without restrictions
        if (currentPid == targetPid) { 
            return OB_PREOP_SUCCESS;
        }

        // Strip dangerous rights from both handle creation and handle duplication attempts
        if (pOperationInformation->Operation == OB_OPERATION_HANDLE_CREATE) {
            pOperationInformation->Parameters->CreateHandleInformation.DesiredAccess &= 
                ~STRIPPED_PROCESS_RIGHTS;
        }else {
            pOperationInformation->Parameters->DuplicateHandleInformation.DesiredAccess &=
                ~STRIPPED_PROCESS_RIGHTS;
        }
    }
    return OB_PREOP_SUCCESS;
}

// ============================================================================
// Callback Registration Routines
// ============================================================================

NTSTATUS RegisterSecurityCallbacks() {

    // 1. Register process creation and termination notify routine
    NTSTATUS status = PsSetCreateProcessNotifyRoutineEx(MithrandirProcessNotifyRoutine, FALSE);
    if (!NT_SUCCESS(status)) {
        debug_print("Mithrandir: Failed to register process notify routine. Status=0x%08X\n", status);
        return status;
    }

    // 2. Register handle pre-operation callbacks for process access stripping
    OB_OPERATION_REGISTRATION opReg = { PsProcessType, OB_OPERATION_HANDLE_CREATE | OB_OPERATION_HANDLE_DUPLICATE, MithrandirPreProcessCallback, NULL };
    OB_CALLBACK_REGISTRATION cbReg = { OB_FLT_REGISTRATION_VERSION, 1, RTL_CONSTANT_STRING(L"31000.0000"), NULL, &opReg };

    status = ObRegisterCallbacks(&cbReg, &g_hObRegistration);
    if (!NT_SUCCESS(status)) {
        debug_print("Mithrandir: Failed to register handle callbacks. Status=0x%08X\n", status);
        // Clean up process notify routine if handle callback registration fails
        PsSetCreateProcessNotifyRoutineEx(MithrandirProcessNotifyRoutine, TRUE);
    }

    return status;
}

VOID UnregisterSecurityCallbacks() {
    if (g_hObRegistration != NULL) {
        ObUnRegisterCallbacks(g_hObRegistration);
        g_hObRegistration = NULL;
    }
    PsSetCreateProcessNotifyRoutineEx(MithrandirProcessNotifyRoutine, TRUE);
}