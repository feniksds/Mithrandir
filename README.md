# Mithrandir: Hardware-Telemetry Input Validation & Anti-Cheat Framework

[![Platform](https://img.shields.io/badge/Platform-Windows%2011%20x64-0078D4.svg)]()
[![Language](https://img.shields.io/badge/Language-C%2B%2B20-00599C.svg)]()
[![Mithrandir](https://img.shields.io/badge/Mithrandir-PnP%20Upper%20Filter%20Driver-crimson.svg)]()
[![Mithrandir Client](https://img.shields.io/badge/Mithrandir%20Client-User%20Mode%20Client-blueviolet.svg)]()
[![Glamdring](https://img.shields.io/badge/Glamdring-Telemetry%20DLL-darkgreen.svg)]()
[![Glamdring Loader](https://img.shields.io/badge/Glamdring%20Loader-Process%20DLL%20Loader-orange.svg)]()

## Summary

This project was developed for a Master's Thesis investigating whether software-generated mouse input can be detected by counting and comparing input packets between Kernel Mode and User Mode on Windows 11.

Video game cheats have increasingly transitioned from memory manipulation to synthetic input generation, such as automated aimbots and triggerbots. Conventional User Mode defenses (like `WH_MOUSE_LL` hooks or API detours) are easily circumvented when artificial mouse packets are simulated through low-level APIs (`SendInput`, `mouse_event`) or virtual hardware devices.

Although initially conceived to benchmark a broad spectrum of anti-cheat mechanisms (such as handle stripping, thread scanning, and memory integrity), the research narrowed its focus to input validation. The core objective became distinguishing genuine physical hardware input from emulated software events.

To validate this methodology, a custom Plug and Play (PnP) Mouse Upper Filter Driver (`Mithrandir.sys`) was made using the Kernel Mode Driver Framework (KMDF), attaching inside the mouse stack between `mouclass` and `mouhid` to intercept physical mouse input IRPs.

*AssaultCube* served as the test game for evaluation, alongside a dedicated test cheat named *Balrog* (detailed further below) to simulate synthetic input attacks. Testing examined whether packet counting reliably detects synthetic input without introducing latency or impacting game performance. In production code, the detection logic would reside in a secondary Kernel Mode system driver. For this thesis, that secondary driver was omitted to focus strictly on proving the detection method itself. With coordination running in `MithrandirClient`, `Mithrandir.sys` provides built-in process self-defense to prevent tampering. While required in this setup, hardening the User Mode client against memory inspection and termination is a fundamental security practice in any anti-cheat architecture.

## Architecture Overview

The project is split into several software components, with codenames inspired by Tolkien lore:

* **`Mithrandir.sys` (Kernel Mode Filter Driver):** Named after Gandalf the Grey (*"The Grey Pilgrim"*), serving as an invisible guardian that quietly monitors physical mouse input in the driver stack without interfering with legitimate user activity.
* **`MithrandirClient.exe` (User Mode Client):** A 64-bit client featuring an ImGui interface to manage service transitions, evaluate counter deltas and host telemetry monitors. In production code the client would run headlessly rather than offering a configurable GUI.
* **`Glamdring.dll` (Target Process Telemetry Module - 32-bit):** Named after Gandalf's sword (*"Foe-hammer"*), which shines blue when enemies (Orcs) are near. It is responsible for in-game User Mode telemetry, capturing mouse messages to help expose synthetic input during delta verification.
* **`GlamdringLoader.exe` (Process DLL Loader - 32-bit):** A standalone 32-bit CLI tool that loads `Glamdring.dll` into *AssaultCube*. Since the target game is 32-bit and in-process telemetry was introduced later in development, this separate utility avoids cross-architecture loading issues from the 64-bit client.

### Inter-Component Communication

* **`MellonIOCTL` (`MellonIOCTL.h`):** Named after the Elvish word for *"Friend"* (the secret password to Moria). Defines the IOCTL codes allowing `MithrandirClient.exe` to communicate with `Mithrandir.sys`.
* **`DLLBridge` (`GlamdringSharedMem.h`):** The Win32 shared memory and named synchronization event bridge between `MithrandirClient.exe` and `Glamdring.dll`. It provides live exchange of mouse event counters and active configuration masks.

```
                          +-------------------------------------------------------------------------+
                          |                          Physical Mouse Device                          |
                          +-------------------------------------------------------------------------+
                                                               |
                                                               | Physical Mouse Input (IRPs)
                                                               v
                          +-------------------------------------------------------------------------+
                          |            Mithrandir.sys (KMDF Mouse Upper Filter - 64-bit)            |
                          |   - MithrandirMouseCallbackHook (Mouclass Hook)                         |
                          |   - Atomic Physical Clicks & Movement Counters                          |
                          |   - High-Resolution Kernel QPC Timestamp Recording                      |
                          |   - Client Process Handle Stripping (Self-Defense)                      |
                          +-------------------------------------------------------------------------+
                                    |                                     ^
  IOCTL_MITHRANDIR_CHECK_INPUT      |                                     | IOCTL_MITHRANDIR_UPDATE_CONFIG
  IOCTL_MITHRANDIR_GET_MEASURE_DATA |       (Mellon IOCTL Interface)      | IOCTL_MITHRANDIR_START_MEASURE
                                    v                                     |
                          +-------------------------------------------------------------------------+
                          |                    MithrandirClient.exe (User Mode - 64-bit)            |
                          |   - ImGui GUI                                                           |
                          |   - Driver Monitor Thread                                               |
                          |   - User Monitor Thread                                                 |
                          |   - Low-Level Mouse Hook (WH_MOUSE_LL)                                  |
                          |   - Hardware Mismatch Verification Logic                                |
                          |   - Latency Measurement Manager & Desktop CSV Export                    |
                          |   - Timed Scanners (Inactive, retained for demonstration)               |
                          |   - DLL Manager (Spawns loader to load DLL into game)                   |
                          +-------------------------------------------------------------------------+
                                                               ^
                                                               | DLLBridge (Shared Memory & Sync Event)
                                                               v
                          +-------------------------------------------------------------------------+
                          |                Glamdring.dll (Loaded in Game Process - 32-bit)          |
                          |   - Loaded into AssaultCube                                             |
                          |   - Window Procedure Hook (WndProc Subclassing)                         |
                          |   - Mouse Hook (Message Loop Hook)                                      |
                          |   - Supports both Legacy Messages and Raw Input (WM_INPUT)              |
                          |   - MinHook Detour on SetCursorPos (Compensates Game Cursor Resets)     |
                          |   - High-Resolution User Mode QPC Latency Logging                       |
                          +-------------------------------------------------------------------------+
                                                               ^
                                                               | Loaded via CreateRemoteThread
                                                               |
                          +-------------------------------------------------------------------------+
                          |                 GlamdringLoader.exe (DLL Loader - 32-bit)               |
                          |   - Spawned by MithrandirClient DLLManager                              |
                          |   - Loads Glamdring.dll into AssaultCube                                |
                          +-------------------------------------------------------------------------+
```

### Repository Structure

```
Mithrandir/
├── Mithrandir/                     # KMDF Mouse Upper Filter Driver (Kernel Mode - 64-bit)
│   ├── inc/
│   │   ├── Common.h                # Driver-wide includes and debug macros
│   │   ├── Device.h                # Device context and Mouclass hook definitions
│   │   └── Security.h              # Client handle stripping (Self-Defense)
│   └── src/
│       ├── main.cpp                # DriverEntry, Unload routine, and control device setup
│       ├── Device.cpp              # Filter attachment, physical filtering, and Mouclass hook
│       ├── Queue.cpp               # IOCTL dispatch routines and inverted call notification queue
│       └── Security.cpp            # Process tracking and handle access right stripping
│
├── MithrandirClient/               # User Mode Client & Management Interface (64-bit)
│   ├── src/
│   │   ├── Core/
│   │   │   ├── AppState.h          # Central application state
│   │   │   └── main.cpp            # Application entry point, message pump, and render loop
│   │   ├── Dispatcher/             # Forwards configuration changes to appropriate components
│   │   ├── DriverControl/          # IOCTL communication with the kernel driver
│   │   ├── UserControl/            # Low-Level Mouse Hook and User Mode monitor thread
│   │   ├── DLLManager/             # Spawns GlamdringLoader to load Glamdring.dll into AssaultCube
│   │   ├── MeasurementManager/     # Latency measurement session and QPC timestamp collection
│   │   ├── Graphics/               # DirectX 11 rendering and backend for ImGui
│   │   └── UI/                     # ImGui interface layout and frame rendering execution
│   └── imgui/                      # Dear ImGui library
│
├── Glamdring/                      # Telemetry DLL loaded into AssaultCube (32-bit)
│   ├── dllmain.cpp                 # Mouse hook, Window Procedure subclassing, and IPC loop
│   └── minhook/                    # API hooking library (x86)
│
├── GlamdringLoader/                # Loads Glamdring.dll into AssaultCube (32-bit)
│   └── GlamdringLoader.cpp         # Uses target PID to load Glamdring.dll via CreateRemoteThread
│
└── Shared/                         # Communication protocols and shared data structures
    ├── MellonIOCTL.h               # Shared IOCTL codes and definitions
    └── GlamdringSharedMem.h        # Shared definitions and memory layout (DLLBridge)
```

### Cheat Scanning Routines

Early prototype iterations explored traditional anti-cheat mechanisms by running periodic handle and memory scanning routines. Following the research pivot to hardware-level input validation, these routines were deactivated. The underlying infrastructure in `UserControl.cpp`, which uses Windows threadpool timers (`SetThreadpoolTimer`) to drive routines like `scanHandles`, remains in the codebase to demonstrate asynchronous task execution. When inactive, these routines consume zero CPU cycles, though in production software any unused code would be stripped entirely to minimize the attack surface.

## Tooling

The project was built and evaluated using the following setup:

* **Target Environment:** Windows 11 x64 Virtual Machine running on VMware Workstation Pro 17
* **Development IDE & Toolset:** Visual Studio 2022 (v143 toolset)
  * Desktop Development with C++
  * Windows 11 SDK (10.0.22621.0 or later)
  * Windows Driver Kit (WDK)
* **Driver Testing:** Windows Test Signing was enabled on the VM to load the unsigned Kernel Mode filter driver.

## Detection Methodology

To evaluate different approaches to synthetic input detection, Mithrandir implements six distinct detection methods. These are divided into two fundamentally different paradigms:
* **Heuristic Flag Inspection:** A traditional User Mode check implemented via a Low-Level Mouse Hook (`WH_MOUSE_LL`) in `MithrandirClient.exe`. It inspects the `flags` of `MSLLHOOKSTRUCT` for OS injection indicators (`LLMHF_INJECTED`, `LLMHF_LOWER_IL_INJECTED`) without querying hardware counters.
* **Mismatch Detection:** The primary focus of this thesis. Implemented across five variants, this method counts input packets in Kernel- and User Mode,to compare them.

These variants never operate concurrently. In production code, only a single variant would be used. However, all of them were implemented in this research tool to evaluate and compare their performance.

### Legacy Input vs. Raw Input

Windows games can choose how they receive mouse input. While both types travel through the Raw Input Thread (RIT), the RIT processes incoming HID reports differently:
* **Legacy Input:** By default, the RIT processes incoming HID reports, applies Windows cursor ballistics, and dispatches standard messages (`WM_LBUTTONDOWN`, `WM_MOUSEMOVE`) to the application queue. Because cheats can generate these messages through User Mode APIs (`SendInput`, `mouse_event`), legacy input is easily synthesized.
* **Raw Input (`WM_INPUT`):** When an application registers to receive raw input, the RIT places unmodified HID reports directly into a `RAWINPUT` structure and delivers them via `WM_INPUT` without applying cursor ballistics or acceleration.

### Mismatch Detection Methods

The mismatch detection logic compares the number of received User Mode messages against the physical IRPs that passed through the driver. Both sides track clicks and movements separately.

The Kernel Mode code is identical across all five variants, but they differ in their interception point or the evaluated input type (Legacy or Raw Input):

* **1. Low-Level Mouse Hook:**
  * **Interception Point:** Intercepts input from the Raw Input Thread (RIT) before messages reach the game's message queue, installed globally by the client (`MithrandirClient.exe`) via `WH_MOUSE_LL`.
  * **Legacy Input Variant:** Low-Level Mouse Hook Mismatch (`LLMH Mismatch`)

* **2. Mouse Hook:**
  * **Interception Point:** Intercepts input on the message loop of the game's main window thread via `Glamdring.dll`.
  * **Legacy Input Variant:** Legacy Input Mouse Hook (`LIMH`)
  * **Raw Input Variant:** Raw Input Mouse Hook (`RIMH`)

* **3. Window Procedure Subclassing (`WndProc`):**
  * **Interception Point:** Intercepts input at the game's window procedure via `Glamdring.dll` using window subclassing.
  * **Legacy Input Variant:** Legacy Input Window Procedure (`LIWP`)
  * **Raw Input Variant:** Raw Input Window Procedure (`RIWP`)

### In-Game Cursor Centering Compensation

First-person shooter game engines (such as SDL in *AssaultCube*) continuously re-center the mouse cursor to the middle of the screen via `SetCursorPos` to enable 360-degree camera rotation. In Windows, programmatic calls to `SetCursorPos` automatically synthesize legacy mouse movement messages in the application queue. To prevent these engine-generated messages from falsely inflating User Mode movement telemetry, `Glamdring.dll` detours `SetCursorPos` in-process via MinHook. Whenever the game centers the cursor, expected centering movements are tracked and discounted at the in-process Mouse Hook (`LIMH`) and Window Procedure (`LIWP`), ensuring that only genuine user movements increment the telemetry counters.

### Mismatch Verification Logic

Input verification is initiated from User Mode whenever an active interception method captures input. Because clicks occur infrequently, the User Monitor dispatches an IOCTL to the driver on every observed click for verification. Mouse movements, in contrast, are throttled to once every 15 ms to prevent I/O latency from high polling rates (500–1000 Hz). The underlying counters still increment on every individual movement packet, ensuring that each periodic check evaluates the accumulated delta without packet loss.

These counters are maintained in both Kernel Mode (`Mithrandir.sys`) and User Mode (`MithrandirClient.exe` / `Glamdring.dll`) as 32-bit unsigned monotonic values (`ULONG`). Because 32-bit counters can record over 4.29 billion events before overflowing (requiring nearly 50 days of continuous, uninterrupted 1000 Hz mouse movement), they can run indefinitely during normal execution. Furthermore, standard two's-complement modular subtraction ensures that even if an integer wrap-around occurs, the calculated relative difference between the counters remains consistent.

Once the driver returns the IRP count, the logic calculates the raw difference between the two readings:

$$\text{CrudeDiff} = Count_{\text{User Mode}} - Count_{\text{Kernel Mode}}$$

However, a cumulative difference already exists from earlier packets that passed through. To isolate only the *new* difference that occurred during the current evaluation window, a persistent baseline offset (`Offset`) is subtracted:

$$\Delta = \text{CrudeDiff} - \text{Offset}$$

This resulting $\Delta$ reveals whether the game's input stream matches physical hardware activity:
* **If $\Delta > 0$:** More input packets arrived in the game than traveled through the driver, indicating synthetic input injection (such as an aimbot or triggerbot).
* **If $\Delta \le 0$:** The inputs correspond to legitimate physical mouse activity (or Kernel Mode is momentarily leading User Mode due to processing order).

The $\Delta$ is then added to the offset, updating the baseline so that subsequent checks can accurately calculate the next difference.

This strict logic applies directly to mouse clicks: single clicks are discrete, low-frequency events evaluated with zero tolerance ($\Delta > 0$ flags a cheat, and any $\Delta < 0$ immediately recalibrates to zero). 

For mouse movements, however, evaluating $\Delta$ strictly as zero or non-zero is impractical. High-frequency movements stream rapidly, causing the operating system to introduce thread scheduling jitter, message coalescing, and message queue dispatch delays. Evaluating movements with strict zero thresholds would lead to false positives and desynchronization. To achieve reliable detection, Mithrandir introduces method-specific jitter tolerances and negative drift floors for mouse movements.

#### Movement Jitter Tolerances

High-frequency mouse movements naturally experience slight queue dispatch jitter and Windows message coalescing. To prevent false positives from these normal timing variations, each movement detection method is assigned a positive jitter tolerance. 

Small micro-variations within this tolerance threshold are absorbed without triggering alerts. Only when $\Delta$ exceeds this threshold is a synthetic movement injection confirmed.

#### Negative Floors and Anti-Buffering

Due to processing order in the OS, physical mouse IRPs are intercepted in Kernel Mode as they pass through the driver stack, slightly before the Windows Raw Input Thread (RIT) and application message queues deliver the corresponding messages to User Mode. During fast mouse movements, the Kernel Mode counter momentarily leads User Mode, causing $\Delta$ to temporarily dip negative ($\Delta < 0$).

If this negative delta were left unmanaged, it would establish an "input deficit" or credit buffer. An injected cheat (such as an aimbot) could exploit this deficit to inject synthetic packets undetected until the negative credit is exhausted. To eliminate this exploit, Mithrandir defines a negative drift floor. Whenever $\Delta$ drops below this threshold, the offset is adjusted to clamp the delta back to zero, immediately extinguishing any accumulated cheat credit.

The following table shows the values used for each detection method:

| Input Type | Interception Method | Jitter Tolerance ($\Delta >$) | Negative Drift Floor ($\Delta <$) |
| :--- | :--- | :--- | :--- |
| **Left Click** | All Methods (`LLMH`, `LIMH`, `RIMH`, `LIWP`, `RIWP`) | `0` | `0` |
| **Movement** | Legacy Input (`LLMH`, `LIMH`, `LIWP`) | `3` | `-5` |
| **Movement** | Raw Input Window Procedure (`RIWP`) | `4` | `-50` |
| **Movement** | Raw Input Mouse Hook (`RIMH`) | `7` | `-50` |

## Security Mechanisms

### Driver Self-Defense

The kernel filter driver implements multiple layers of protection to secure its control interface and device attachment lifecycle:
* **Security Descriptor Access Control:** The control device object (`\Device\Mithrandir`) enforces a Security Descriptor that restricts device handle creation and IOCTL communication exclusively to `SYSTEM` and `Administrators`. Unprivileged User Mode applications are denied access by the OS.
* **Caller PID Validation:** When processing IOCTL dispatch requests, the driver blocks any calls originating from Kernel Mode to prevent interference from rogue drivers. Furthermore, it validates the caller's Process ID against the active client PID, returning an access denied error to any unauthorized process trying to communicate with the driver.
* **Physical Hardware Stack Verification:** During PnP initialization (`DeviceAdd`), the driver verifies the hardware bus type and queries parent device properties. It attaches filter device objects exclusively to stacks rooted in physical USB or motherboard ACPI buses, ensuring that virtual or software-emulated mouse adapters are ignored.
* **Kernel Integrity Check:** The driver binary is compiled with the `/INTEGRITYCHECK` linker flag, a technical prerequisite enforced by the Windows kernel to permit the registration of kernel object callbacks.

### Client Protection

Because analytical correlation, telemetry aggregation, and IOCTL dispatching reside in the User Mode client (`MithrandirClient.exe`), the client is a primary target and must be actively defended against tampering:
* **Process Identification via Image Name:** The driver monitors process lifecycles via process creation routines (`PsSetCreateProcessNotifyRoutineEx`). In an academic virtual machine setup without commercial code-signing certificates, cryptographic signature verification was not feasible. Consequently, the driver identifies the client process by matching its executable name (`Mithrandir Client.exe`) to store its Process ID. In a commercial production environment, this would strictly be enforced through cryptographic image signatures and Protected Process Light (PPL).
* **Handle Access Right Stripping:** The driver registers kernel object callbacks (`ObRegisterCallbacks`) targeting process objects. Whenever an external application attempts to open or duplicate a handle to the client process, the driver intercepts the request and strips dangerous access permissions. This prevents unauthorized tools or cheats from reading or writing client memory, injecting remote threads, suspending execution, or terminating the process.

This protection is applied strictly to the anti-cheat client and not to the target game (*AssaultCube*). Native input-injection cheats do not exist for AssaultCube, as existing cheats rely entirely on memory manipulation. Because the project was already well advanced around AssaultCube, the existing environment was retained and evaluated using a custom test cheat (*Balrog*). Balrog operates as a modified memory cheat that inspects game memory to locate targets, but emulates an input cheat by injecting synthetic mouse packets directly into the Windows input stream. Leaving the game process unprotected was necessary to allow this evaluation setup to function.

## Latency Benchmarking

To evaluate the latency overhead introduced by input validation, a dedicated measurement tool was built into the project to gather empirical test results, which would be stripped in production code. The tool records high-resolution `QueryPerformanceCounter` timestamps for each passing mouse packet across both layers: in the driver as packets traverse the kernel filter, and in User Mode (within either `Glamdring.dll` or the client, depending on the active detection method). The captured timestamps from both sides are stored as separate datasets within a single CSV file, allowing external post-processing tools to correlate corresponding packets and calculate the latency.

## Balrog

Balrog was developed as an evaluation cheat to test and validate Mithrandir. Because no pixelbots exist for *AssaultCube*, and switching target games was infeasible with development already well advanced, an existing external cheat by [BobBuilder / Raphael](https://github.com/bobbuilder123/AssaultCubeExternalBobBuilder) was adapted to emulate one.

The tool reads enemy positions from game memory and translates them into 2D screen coordinates. These coordinates are then used to calculate aiming trajectories and trigger firing actions, which are injected into the Windows input stream using two distinct methods:
* **Win32 API (`SendInput`):** Injects synthetic legacy input (mouse movements and clicks) through standard operating system calls to evaluate the legacy input detection methods.
* **User Mode Driver ([FakerInput](https://github.com/Ryochan7/FakerInput)):** Injects synthetic HID reports processed by the Raw Input Thread (RIT) to generate raw input for evaluating the raw input detection methods.

For the source code and further documentation, refer to the [Balrog Repository](https://github.com/feniksds/Balrog).
