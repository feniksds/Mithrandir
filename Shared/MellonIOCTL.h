// IOCTL codes used for communication between the Mithrandir Driver and the Mithrandir client. 
// Mellon is elvish for friend in lotr and used as a password to access a secret tunnel. 
#pragma once

#ifdef _KERNEL_MODE
// KM header
#include <ntddk.h>
#else
//UM headers
#include <windows.h>
#include <winioctl.h>
#endif

// ============================================================================
// IOCTL Codes 
// ============================================================================
// Updates active driver features (MISMATCH_DETECTOR, SELF_DEFENSE)
#define IOCTL_MITHRANDIR_UPDATE_CONFIG  CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)

// Inverted call: holds pending IRP until a cheat detection event occurs in kernel
#define IOCTL_MITHRANDIR_WAIT_FOR_EVENT CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)

// Queries physical mouse click (1) or movement (0) counters from filter driver
#define IOCTL_MITHRANDIR_CHECK_INPUT CTL_CODE(FILE_DEVICE_UNKNOWN, 0x802, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)

// Begins latency benchmark session: resets count and enables KeQueryPerformanceCounter logging
#define IOCTL_MITHRANDIR_START_MEASURE CTL_CODE(FILE_DEVICE_UNKNOWN, 0x803, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)

// Ends measurement session and transfers recorded kernel sample buffer  to Mithrandir Client
#define IOCTL_MITHRANDIR_GET_MEASURE_DATA CTL_CODE(FILE_DEVICE_UNKNOWN, 0x804, METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)

// Shared buffer capacity
#ifndef MAX_MEASURE_SAMPLES
#define MAX_MEASURE_SAMPLES 50000
#endif

// ============================================================================
// Kernel Service Bitmasks (Configured via IOCTL_MITHRANDIR_UPDATE_CONFIG)
// ============================================================================
#define MISMATCH_DETECTOR (1 << 0)  // Activates hardware mouse counting in filter driver hook
#define SELF_DEFENSE      (1 << 1)  // Activates ObRegisterCallbacks to strip handle access rights

// ============================================================================
// Data Contracts
// ============================================================================

#ifndef _INPUT_TYPE_DEFINED
#define _INPUT_TYPE_DEFINED
enum InputType {
    INPUT_TYPE_MOVE = 0,
    INPUT_TYPE_CLICK = 1
};
#endif

// User Mode -> Kernel Mode configuration
struct DriverConfiguration {
	ULONG activeFeatures; // Active service bitmask (e.g. MISMATCH_DETECTOR | SELF_DEFENSE)
};

// Kernel Mode -> User Mode asynchronous alert
struct DetectionEvent {
    ULONG featureID;      // ID of the security module triggering the alert
    char message[256];    // Diagnostic message (e.g. "[KERNEL] Synthetic Input Detected!")
};

// Single hardware mouse event captured by the kernel filter driver
typedef struct _KERNEL_MEASURE_ITEM {
    ULONGLONG Tick; // Timestamp from KeQueryPerformanceCounter
    ULONG IsClick;  // 1 = physical left click down, 0 = physical movement
	ULONG Reserved; // Padding for alignment
} KERNEL_MEASURE_ITEM, *PKERNEL_MEASURE_ITEM;

// Bulk transfer buffer returned by IOCTL_MITHRANDIR_GET_MEASURE_DATA
typedef struct _MEASURE_DATA {
    ULONG Count;    // Total number of valid samples recorded
	ULONG Reserved; // Padding for alignment
    KERNEL_MEASURE_ITEM Items[MAX_MEASURE_SAMPLES]; 
} MEASURE_DATA, * PMEASURE_DATA;