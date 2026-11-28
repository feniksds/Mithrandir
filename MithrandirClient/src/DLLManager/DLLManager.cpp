/**
* @file DllManager.cpp
* @brief Implementation of Glamdring DLL loading and shared memory communication.
*/

#include "DllManager.h"
#include <sddl.h>
#include <fstream>
#include <tlhelp32.h>
#include "../UserControl/UserControl.h" 
#include "../../resource.h"

namespace DllManager {

    // ========================================================================
    // Global State & IPC Handles
    // ========================================================================
    HANDLE     g_hMapFile    = NULL;
    DllBridge* g_pSharedData = nullptr;
    HANDLE     g_hSyncEvent  = NULL;
    bool       g_isDllLoaded = false;

    // ========================================================================
    // Internal Helper Functions
    // ========================================================================

    /**
    * @brief Returns the absolute path where Glamdring.dll is dropped in the temp folder.
    *
    * @return std::wstring Full path to Glamdring.dll in the Windows temp directory
    */
    std::wstring GetGlamdringPath() {
        wchar_t glamdringPath[MAX_PATH];
        GetTempPathW(MAX_PATH, glamdringPath);
        return std::wstring(glamdringPath) + L"Glamdring.dll";
    }

    /**
    * @brief Returns the absolute path where GlamdringLoader.exe is dropped in the temp folder.
    *
    * @return std::wstring Full path to GlamdringLoader.exe in the Windows temp directory
    */
    std::wstring GetLoaderPath() {
        wchar_t loaderPath[MAX_PATH];
        GetTempPathW(MAX_PATH, loaderPath);
        return std::wstring(loaderPath) + L"GlamdringLoader.exe";
    }

    /**
    * @brief Extracts an embedded binary resource to a destination file on disk.
    *
    * @param resourceId: Resource identifier (e.g. IDR_DLL_GLAMDRING)
    * @param outputPath: Target file path on disk
    * @return True if resource was successfully found and written
    */
    bool DropResource(int resourceId, const std::wstring& outputPath) {
        HRSRC hResource = FindResourceW(NULL, MAKEINTRESOURCEW(resourceId), RT_RCDATA);
        if (!hResource) return false;

        HGLOBAL hData = LoadResource(NULL, hResource);
        DWORD size = SizeofResource(NULL, hResource);
        if (!hData || size == 0) return false;

        void* pData = LockResource(hData);
        if (!pData) return false;

        std::ofstream file(outputPath, std::ios::binary);
        if (!file.is_open()) return false;

        file.write(reinterpret_cast<const char*>(pData), size);
        return true;
    }

    /**
    * @brief Extracts and executes GlamdringLoader.exe with the specified arguments.
    * Waits for loader process completion, inspects the exit code, and cleans up the executable.
    *
    * @param arguments: Command line arguments passed to the loader (e.g. load/unload PID DLL_PATH)
    * @return True if loader executed successfully with exit code 0
    */
    bool RunLoader(const std::wstring& arguments) {
        std::wstring loaderPath = GetLoaderPath();

        if (!DropResource(IDR_EXE_GLAMDRINGLOADER, loaderPath)) {
            UserControl::threadLog("[USER] ERROR: Failed to extract loader from resources\n");
            return false;
        }

        std::wstring commandLine = L"\"" + loaderPath + L"\" " + arguments;

        STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
        StartupInfo.dwFlags = STARTF_USESHOWWINDOW;
        StartupInfo.wShowWindow = SW_HIDE; 

        PROCESS_INFORMATION ProcessInformation = { 0 };

        BOOL processCreated = CreateProcessW(
            NULL, &commandLine[0], NULL, NULL, FALSE,
            CREATE_NO_WINDOW, NULL, NULL, &StartupInfo, &ProcessInformation
        );

        // Abort immediately and remove extracted binary if process creation failed
        if (!processCreated) {
            DeleteFileW(loaderPath.c_str());
            UserControl::threadLog("[USER] ERROR: Failed to start loader process\n");
            return false;
        }

        // Wait up to 5 seconds for loader execution to finish
        WaitForSingleObject(ProcessInformation.hProcess, 5000);

        DWORD exitCode = 1;
        GetExitCodeProcess(ProcessInformation.hProcess, &exitCode);

        CloseHandle(ProcessInformation.hProcess);
        CloseHandle(ProcessInformation.hThread);

        // Remove temporary loader executable from disk
        DeleteFileW(loaderPath.c_str()); 
        return (exitCode == 0);
        
    }

    /**
    * @brief Searches active processes to find the PID of AssaultCube (ac_client.exe).
    *
    * @return PID of ac_client.exe, or 0 if not currently running
    */
    DWORD GetAssaultCubePID() {
        DWORD targetPid = 0;
        HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (hSnapshot == INVALID_HANDLE_VALUE) return 0;

        PROCESSENTRY32W ProcessEntry = { 0 };
        ProcessEntry.dwSize = sizeof(PROCESSENTRY32W);

        if (Process32FirstW(hSnapshot, &ProcessEntry)) {
            do {
                if (_wcsicmp(ProcessEntry.szExeFile, L"ac_client.exe") == 0) {
                    targetPid = ProcessEntry.th32ProcessID;
                    break;
                }
            } while (Process32NextW(hSnapshot, &ProcessEntry));
        }

        CloseHandle(hSnapshot);
        return targetPid;
    }

    // ========================================================================
    // Shared Memory & IPC Management
    // ========================================================================

    bool SetupSharedMemory() {
        SECURITY_ATTRIBUTES SecurityAttributes = { sizeof(SecurityAttributes), NULL, FALSE };
        ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;IU)",
            SDDL_REVISION_1,
            &SecurityAttributes.lpSecurityDescriptor,
            NULL
        );

        g_hMapFile = CreateFileMappingW(
            INVALID_HANDLE_VALUE,
            &SecurityAttributes,
            PAGE_READWRITE,
            0,
            sizeof(DllBridge),
            SHM_NAME
        );

        g_hSyncEvent = CreateEventW(&SecurityAttributes, FALSE, FALSE, SYNC_EVENT_NAME);

        LocalFree(SecurityAttributes.lpSecurityDescriptor);

        // Clean up partially allocated handles if either creation failed
        if (!g_hMapFile || !g_hSyncEvent) {
            if (g_hMapFile) { CloseHandle(g_hMapFile);   g_hMapFile = NULL; }
            if (g_hSyncEvent) { CloseHandle(g_hSyncEvent); g_hSyncEvent = NULL; }
            return false;
        }

        g_pSharedData = static_cast<DllBridge*>(MapViewOfFile(g_hMapFile, FILE_MAP_ALL_ACCESS, 0, 0,
            sizeof(DllBridge)));

        // Clean up handles if mapping the shared memory view failed
        if (!g_pSharedData) {
            CloseHandle(g_hMapFile);
            CloseHandle(g_hSyncEvent);
            g_hMapFile = NULL;
            g_hSyncEvent = NULL;
            return false;
        }

        // Initialize shared memory buffer to zero
        ZeroMemory(g_pSharedData, sizeof(DllBridge));
        return true;
    }

    HANDLE GetSyncEvent() {
        return g_hSyncEvent;
    }

    DllBridge* GetSharedData() {
        return g_pSharedData;
    }

    // ========================================================================
    // DLL Lifecycle & State Synchronization
    // ========================================================================

    void UpdateDllState(ULONG serviceMask) {
        if (!g_pSharedData) return;

        g_pSharedData->activeMask = serviceMask;
        bool needsDll = (serviceMask & (UserControl::DLL_MOUSE_HOOK | UserControl::DLL_WNDPROC | 
                         UserControl::DLL_LATENCY_MEASURE)) != 0;

        // Load Glamdring when a DLL service is activated and not yet loaded
        if (needsDll && !g_isDllLoaded) {
            std::wstring dllPath = GetGlamdringPath();

            if (!DropResource(IDR_DLL_GLAMDRING, dllPath)) {
                UserControl::threadLog("[USER] ERROR: Failed to extract Glamdring.dll from resources\n");
                return;
            }

            DWORD pid = GetAssaultCubePID();
            if (!pid) {
                DeleteFileW(dllPath.c_str());
                UserControl::threadLog("[USER] ERROR: AssaultCube process not found\n");
                return;
            }

            std::wstring args = L"load " + std::to_wstring(pid) + L" \"" + dllPath + L"\"";
            if (RunLoader(args)) {
                g_isDllLoaded = true;
                UserControl::threadLog("[USER] Glamdring loaded successfully\n");
            }else {
                DeleteFileW(dllPath.c_str());
                UserControl::threadLog("[USER] ERROR: Failed to load Glamdring into game\n");
            }
            

        // Unload Glamdring when all DLL services are deactivated and DLL is currently loaded
        }else if (!needsDll && g_isDllLoaded) {
            DWORD pid = GetAssaultCubePID();
            if (pid) {
                std::wstring args = L"unload " + std::to_wstring(pid) + L" \"Glamdring.dll\"";
                RunLoader(args);
            }

            g_isDllLoaded = false;
            DeleteFileW(GetGlamdringPath().c_str());
            UserControl::threadLog("[USER] Glamdring unloaded from game\n");
        }
    }

    // ========================================================================
    // Teardown & Resource Cleanup
    // ========================================================================

    void Cleanup() {
        if (g_isDllLoaded) {
            DWORD pid = GetAssaultCubePID();
            if (pid) {
                std::wstring args = L"unload " + std::to_wstring(pid) + L" \"Glamdring.dll\"";
                RunLoader(args);
            }
        }

        if (g_pSharedData) {
            UnmapViewOfFile(g_pSharedData);
            g_pSharedData = nullptr;
        }
        if (g_hMapFile) {
            CloseHandle(g_hMapFile);
            g_hMapFile = NULL;
        }
        if (g_hSyncEvent) {
            CloseHandle(g_hSyncEvent);
            g_hSyncEvent = NULL;
        }

        g_isDllLoaded = false;
        DeleteFileW(GetGlamdringPath().c_str());
    }
}