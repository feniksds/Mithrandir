// Bridge between MithrandirClient and Glamdring DLL 
// for shared memory and event synchronization.

#pragma once
#include <windows.h>

// ============================================================================
// IPC Object Identifiers
// Named primitives shared between MithrandirClient and Glamdring DLL
// ============================================================================
#define SHM_NAME L"Local\\GlamdringSharedMem"
#define SYNC_EVENT_NAME L"Local\\GlamdringSyncEvent"

// ============================================================================
// Feature Masks (Set by MithrandirClient in DllBridge::activeMask)
// ============================================================================
#define MASK_DLL_MOUSE_HOOK      (1 << 3) // Enables WH_MOUSE / WH_GETMESSAGE hook monitoring
#define MASK_DLL_WNDPROC_HOOK    (1 << 4) // Enables SubclassedWndProc message interception 
#define MASK_DLL_RAW_INPUT       (1 << 5) // Instructs hooks to register and process WM_INPUT
#define MASK_DLL_LATENCY_MEASURE (1 << 6) // Activates high-precision QPC latency sample recording

#ifndef MAX_MEASURE_SAMPLES
#define MAX_MEASURE_SAMPLES 50000
#endif

// ============================================================================
// Shared Data Structures
// ============================================================================

#ifndef _INPUT_TYPE_DEFINED
#define _INPUT_TYPE_DEFINED
enum InputType {
    INPUT_TYPE_MOVE = 0,
    INPUT_TYPE_CLICK = 1
};
#endif

// High-resolution user-mode input sample for latency benchmarking
struct UmMeasureItem {
    ULONGLONG tick; // High-resolution timestamp from QueryPerformanceCounter (QPC)
    ULONG isClick;  // 1 = left click down, 0 = movement
};

// Shared memory bridge between MithrandirClient and Glamdring DLL
struct DllBridge {
    // Legacy input counters (Windows messages / WH_MOUSE)
    volatile ULONG hookClickCount; // Clicks intercepted via WH_MOUSE hook
    volatile ULONG hookMoveCount;  // Movements intercepted via WH_MOUSE hook
    volatile ULONG wndClickCount;  // Clicks intercepted via SubclassedWndProc  
    volatile ULONG wndMoveCount;   // Movements intercepted via SubclassedWndProc

    // Raw input counters (WM_INPUT)
    volatile ULONG rawHookClickCount; // Raw clicks intercepted via WH_GETMESSAGE hook
    volatile ULONG rawHookMoveCount;  // Raw movements intercepted via WH_GETMESSAGE hook
	volatile ULONG rawWndClickCount;  // Raw clicks intercepted via SubclassedWndProc
	volatile ULONG rawWndMoveCount;   // Raw movements intercepted via SubclassedWndProc

    // Configuration and process identification
    volatile ULONG activeMask;
    DWORD targetPid;

    // Latency measurement session
	ULONG isMeasuring;   // 1 = session active, 0 = idle (ULONG avoids alignment padding)
	ULONG measureCount;  // Number of valid samples currently recorded in userItems
	UmMeasureItem userItems[MAX_MEASURE_SAMPLES];
};