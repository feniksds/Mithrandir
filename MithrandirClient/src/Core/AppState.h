/**
* @file AppState.h
* @brief Central application state, service definitions, and runtime configuration model.
*/

#pragma once
#include <string>
#include <vector>

/**
* @brief Execution boundary and enforcement layer of a detection service.
*/
enum class Mode {
    KERNEL, // Operates exclusively within the Kernel filter driver
    USER,   // Operates exclusively within the User Mode client or injected DLL
    HYBRID  // Coordinates between User Mode telemetry and Kernel-level verification
};

/**
* @brief Unique identifiers for all available anti-cheat detection and monitoring services.
*/
enum class ServiceID {
    LLMH_FLAG_DETECTION,             // WH_MOUSE_LL synthetic input flag inspection
    LLMH_MISMATCH_DETECTOR,          // Low-level mouse hook vs physical hardware counter comparison
	ANTI_CHEAT_CLIENT_PROTECTION,    // Kernel driver process self-defense and handle right stripping
    MH_MISMATCH_DETECTOR,            // Loaded WH_MOUSE hook vs physical hardware counter comparison
    WNDPROC_MISMATCH_DETECTOR,       // Subclassed WndProc vs physical hardware counter comparison
    RAW_INPUT,                       // Enables WM_INPUT raw input capture for hooks and subclassing
	LATENCY_MEASURE,                 // QPC timestamp recording session for input latency benchmarking
};

/**
* @brief Represents a single configurable anti-cheat detection feature.
*/
struct Service {
    std::string name;      // Display name shown in the UI
    Mode type;             // Execution mode (KERNEL, USER, or HYBRID)
    ServiceID id;          // Unique service identifier
    bool active = false;   // Current toggle state (enabled/disabled)
};

/**
* @brief Master state container holding global application toggles and service configurations.
*/
struct AppState {
    bool isAntiCheatActive = false;                       // Master switch enabling anti-cheat operations
    std::string antiCheatLabel = "Mithrandir Anti-Cheat"; // UI title and master checkbox label
    
    std::vector<Service> services = {
        { "LLMH Flag Detection (User)",            Mode::USER,   ServiceID::LLMH_FLAG_DETECTION,          false},
        { "LLMH Mismatch Detection (Kernel)",      Mode::HYBRID, ServiceID::LLMH_MISMATCH_DETECTOR,       false},
        { "Anti-Cheat Client Protection (Kernel)", Mode::KERNEL, ServiceID::ANTI_CHEAT_CLIENT_PROTECTION, false},
        { "MH Mismatch Detection (Kernel)",        Mode::HYBRID, ServiceID::MH_MISMATCH_DETECTOR,         false},   
        { "WndProc Mismatch Detection (Kernel)",   Mode::HYBRID, ServiceID::WNDPROC_MISMATCH_DETECTOR,    false},
		{ "Raw Input" ,                            Mode::USER,   ServiceID::RAW_INPUT,                    false},
		{ "Latency Measurement" ,                  Mode::HYBRID, ServiceID::LATENCY_MEASURE,              false},
    };
};