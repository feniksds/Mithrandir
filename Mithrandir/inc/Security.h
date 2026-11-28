/**
* @file Security.h
* @brief pProcess self-defense definitions and handle access right stripping.
*
* NOTE: Requires /INTEGRITYCHECK linker option in Visual Studio.
*/

#pragma once
#include "Common.h"

// ============================================================================
// pProcess Access Rights
// Stripped in MithrandirPreProcessCallback to protect MithrandirClient
// ============================================================================

#ifndef PROCESS_TERMINATE
#define PROCESS_TERMINATE         (0x0001)  // Stripped to prevent killing the client 
#endif
#ifndef PROCESS_CREATE_THREAD
#define PROCESS_CREATE_THREAD     (0x0002)  // Stripped to block CreateRemoteThread (DLL injection)
#endif
#ifndef PROCESS_VM_OPERATION
#define PROCESS_VM_OPERATION      (0x0008)  // Stripped to block VirtualAllocEx / VirtualProtectEx
#endif
#ifndef PROCESS_VM_READ
#define PROCESS_VM_READ           (0x0010)  // Stripped to block ReadProcessMemory
#endif
#ifndef PROCESS_VM_WRITE
#define PROCESS_VM_WRITE          (0x0020)  // Stripped to block WriteProcessMemory
#endif
#ifndef PROCESS_DUP_HANDLE
#define PROCESS_DUP_HANDLE        (0x0040)  // Stripped to block handle hijacking
#endif
#ifndef PROCESS_SET_INFORMATION
#define PROCESS_SET_INFORMATION   (0x0200)  // Stripped to block priority manipulation
#endif
#ifndef PROCESS_SUSPEND_RESUME
#define PROCESS_SUSPEND_RESUME    (0x0800)  // Stripped to block NtSuspendProcess (freezing)
#endif

// ============================================================================
// Global Security State
// ============================================================================

// PID of the active Mithrandir Client process
extern ULONG g_ProtectedProcessId;

// ============================================================================
// Process Lifecycle Tracking 
// ============================================================================


/**
* @brief Detects when Mithrandir Client starts or exits to update the protected process ID.
*
* @param pProcess: Pointer to the EPROCESS object being created or terminated
* @param hProcessId: Process ID handle
* @param pCreateInfo: Process creation information, or NULL if process is terminating
*/
VOID MithrandirProcessNotifyRoutine(PEPROCESS pProcess, HANDLE hProcessId, PPS_CREATE_NOTIFY_INFO pCreateInfo);

// ============================================================================
// Handle Access Right Stripping 
// ============================================================================

/**
* @brief Strips dangerous handle access rights when unauthorized processes open Mithrandir Client.
*
* @param pRegistrationContext: Registration context supplied during ObRegisterCallbacks
* @param pOperationInformation: Operation information holding target process and requested rights
* @return OB_PREOP_CALLBACK_STATUS: OB_PREOP_SUCCESS when succesfull
*/
OB_PREOP_CALLBACK_STATUS MithrandirPreProcessCallback(PVOID pRegistrationContext, POB_PRE_OPERATION_INFORMATION pOperationInformation);

// ============================================================================
// Callback Registration & Teardown 
// ============================================================================

/**
* @brief Registers process notification and handle pre-operation filtering callbacks.
*
* @return NTSTATUS STATUS_SUCCESS or error code if callback registration failed
*/
NTSTATUS RegisterSecurityCallbacks();

/**
* @brief Unregisters security callbacks in reverse order of registration during driver unload.
*/
VOID UnregisterSecurityCallbacks();