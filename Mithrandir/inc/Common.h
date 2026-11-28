/**
* @file Common.h
* @brief Common definitions, kernel debugging macros, and global driver state for Mithrandir.
*/

#pragma once
#include <ntddk.h>
#include <wdf.h>
#include <devpkey.h>
#include <stdarg.h>
#include "../../Shared/MellonIOCTL.h"

// ============================================================================
// Kernel Debug Output Macros
// ============================================================================
#if DBG
/**
* @brief Outputs formatted debug messages to the kernel debugger (WinDbg).
* Uses DPFLTR_IHVDRIVER_ID to allow filtering via Kd_IHVDRIVER_MASK.
*/
inline void debug_print(const char* format, ...) {
    va_list args;
    va_start(args, format);
    vDbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, format, args);
    va_end(args);
}
#else
inline void debug_print(const char* format, ...) {
    UNREFERENCED_PARAMETER(format);
}
#endif

// ============================================================================
// Global Driver State
// ============================================================================

/**
* @brief Global driver context holding dispatch queues and active service bitmasks.
*/
typedef struct _GLOBAL_DATA {
    WDFQUEUE DefaultQueue;       // Parallel queue handling standard IOCTLs
    WDFQUEUE NotificationQueue;  // Manual queue holding inverted calls (IOCTL_MITHRANDIR_WAIT_FOR_EVENT)
    ULONG ActiveServices;        // Active feature bitmask (e.g. MISMATCH_DETECTOR, SELF_DEFENSE) 
} GLOBAL_DATA, * PGLOBAL_DATA;

extern PGLOBAL_DATA g_pData;