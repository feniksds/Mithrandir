/**
* @file GlamdringLoader.cpp
* @brief Helper utility for DLL loading and unloading via CreateRemoteThread.
*
* Usage:
*   GlamdringLoader.exe load <PID> <DLL_PATH>
*   GlamdringLoader.exe unload  <PID> <DLL_NAME>
*/

#include <windows.h>
#include <string>
#include <tlhelp32.h>

enum ExitCode {
    SUCCESS = 0,                 // Operation completed successfully
    ERROR_INVALID_ARGUMENTS = 1, // Missing or unrecognized arguments
    ERROR_OPEN_PROCESS = 2,      // Failed to open target process handle
    ERROR_REMOTE_ALLOC = 3,      // Failed to allocate memory in target process
    ERROR_REMOTE_WRITE = 4,      // Failed to write DLL path into target memory
    ERROR_KERNEL32_RESOLVE = 5,  // Failed to resolve kernel32.dll or API address
    ERROR_REMOTE_THREAD = 6,     // Failed to execute remote thread
    ERROR_LOAD_FAILED = 7,       // LoadLibraryW returned NULL inside target process
    ERROR_MODULE_NOT_FOUND = 8   // Target module was not found during unload
};

int wmain(int argc, wchar_t* argv[]) {
    if (argc < 4) return ERROR_INVALID_ARGUMENTS;

    std::wstring mode = argv[1];       // "load" or "unload"
    DWORD        pid = _wtoi(argv[2]); // Target Process ID
    std::wstring target = argv[3];     //Full DLL path(load) or module name(unload)

    HANDLE hProcess = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid);
    if (!hProcess) return ERROR_OPEN_PROCESS;

    // ========================================================================
    // Mode 1: Load DLL
    // ========================================================================
    if (mode == L"load") {
        size_t pathSize = (target.length() + 1) * sizeof(wchar_t);

        // Allocate memory for the DLL path in the target process
        LPVOID pRemoteMem = VirtualAllocEx(hProcess, NULL, pathSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!pRemoteMem) {
            CloseHandle(hProcess);
			return ERROR_REMOTE_ALLOC;
        }

        // Write DLL path into target process memory
        if (!WriteProcessMemory(hProcess, pRemoteMem, target.c_str(), pathSize, NULL)) {
            VirtualFreeEx(hProcess, pRemoteMem, 0, MEM_RELEASE);
            CloseHandle(hProcess);
            return ERROR_REMOTE_WRITE;
        }


        // Resolve kernel32.dll and LoadLibraryW address safely
        HMODULE hKernel32 = GetModuleHandleW(L"kernel32.dll");
        if (!hKernel32) {
            VirtualFreeEx(hProcess, pRemoteMem, 0, MEM_RELEASE);
            CloseHandle(hProcess);
            return ERROR_KERNEL32_RESOLVE;
        }

        FARPROC pLoadLibrary = GetProcAddress(hKernel32, "LoadLibraryW");
        if (!pLoadLibrary) {
            VirtualFreeEx(hProcess, pRemoteMem, 0, MEM_RELEASE);
            CloseHandle(hProcess);
            return ERROR_KERNEL32_RESOLVE;
        }

        // Execute LoadLibraryW inside target process
        HANDLE hThread = CreateRemoteThread(hProcess, NULL, 0, (LPTHREAD_START_ROUTINE)pLoadLibrary, pRemoteMem, 0, NULL);
        if (!hThread) {
            VirtualFreeEx(hProcess, pRemoteMem, 0, MEM_RELEASE);
            CloseHandle(hProcess);
            return ERROR_REMOTE_THREAD;
        }

        WaitForSingleObject(hThread, INFINITE);
        DWORD remoteModuleHandle = 0;
        GetExitCodeThread(hThread, &remoteModuleHandle);

        // Cleanup remote resources and handles
        CloseHandle(hThread);
        VirtualFreeEx(hProcess, pRemoteMem, 0, MEM_RELEASE);
        CloseHandle(hProcess);

        // LoadLibrary returns NULL (0) on failure
        return (remoteModuleHandle == 0) ? ERROR_LOAD_FAILED : SUCCESS; 

    // ========================================================================
    // Mode 2: Unload DLL
    // ========================================================================
    }else if (mode == L"unload") {
        HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
        MODULEENTRY32W me = { sizeof(MODULEENTRY32W) };
        HMODULE hTargetModule = NULL;

        if (hSnap != INVALID_HANDLE_VALUE) {
            if (Module32FirstW(hSnap, &me)) {
                do {
                    if (_wcsicmp(me.szModule, target.c_str()) == 0) {
                        hTargetModule = me.hModule;
                        break;
                    }
                } while (Module32NextW(hSnap, &me));
            }
            CloseHandle(hSnap);
        }

        // Target module was not loaded in process
        if (!hTargetModule) {
            CloseHandle(hProcess);
            return ERROR_MODULE_NOT_FOUND;
        }

        // Resolve kernel32.dll and FreeLibrary address safely
        HMODULE hKernel32 = GetModuleHandleW(L"kernel32.dll");
        if (!hKernel32) {
            CloseHandle(hProcess);
            return ERROR_KERNEL32_RESOLVE;
        }

        FARPROC pFreeLibrary = GetProcAddress(hKernel32, "FreeLibrary");
        if (!pFreeLibrary) {
            CloseHandle(hProcess);
            return ERROR_KERNEL32_RESOLVE;
        }

        // Execute FreeLibrary inside target process via remote thread
        HANDLE hThread = CreateRemoteThread(hProcess, NULL, 0, (LPTHREAD_START_ROUTINE)pFreeLibrary,
            (LPVOID)hTargetModule, 0, NULL);
        if (!hThread) {
            CloseHandle(hProcess);
            return ERROR_REMOTE_THREAD;
        }


        WaitForSingleObject(hThread, INFINITE);
        CloseHandle(hThread);
        CloseHandle(hProcess);
        return SUCCESS;
    }
    CloseHandle(hProcess);
    return ERROR_INVALID_ARGUMENTS;
}