#include "Resources.h"
#include "Memory.h"
#include <iostream>
#include <fstream>
#include <string>
#include <regex>
#include <mutex>
#include <windows.h>
#include <vector>

#include "Fivem-External/Cheat/FivemSDK/Fivem.hpp"
#include "Fivem-External/FrameWork/Utilities/Memory.hpp"
#include "ResourceIPC.hpp"

static int HexCharToNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    return -1;
}

static std::vector<std::uint8_t> PatternToBytes(const char* pattern) {
    std::vector<std::uint8_t> bytes;
    const char* current = pattern;

    while (*current) {
        if (*current == ' ') {
            ++current;
            continue;
        }

        if (*current == '?') {
            bytes.push_back(0x00);
            if (*(current + 1) == '?') {
                ++current;
            }
            ++current;
            continue;
        }

        int hi = HexCharToNibble(*current);
        int lo = HexCharToNibble(*(current + 1));
        if (hi < 0 || lo < 0) {
            break;
        }

        std::uint8_t value = static_cast<std::uint8_t>((hi << 4) | lo);
        bytes.push_back(value);
        current += 2;
    }

    return bytes;
}

static uintptr_t FindPatternInResourceModule(const char* pattern) {
    using Cheat::g_Fivem;
    using namespace FrameWork;

    DWORD pid = g_Fivem.GetPid();
    if (!pid || !pattern) {
        return 0;
    }

    uintptr_t moduleBase = Memory::GetModuleBaseByName(pid, L"citizen-resources-core.dll");
    uintptr_t moduleSize = Memory::GetModuleBaseSizeByName(pid, L"citizen-resources-core.dll");
    if (!moduleBase || !moduleSize) {
        return 0;
    }

    auto signature = PatternToBytes(pattern);
    if (signature.empty()) {
        return 0;
    }

    return Memory::FindSignature(signature, moduleBase, moduleSize);
}

static std::string ReadRemoteString(uintptr_t address) {
    if (!address) {
        return std::string();
    }

    return FrameWork::Memory::ReadProcessMemoryString(address);
}

uint64_t ResourceHandle = 0;
uintptr_t Resources::BaseAddr, Resources::ResourceListEntry, Resources::ResourceScanAddress;
int Resources::chosenResource = -1;
typedef uint64_t(*TerminateResource_t)(uintptr_t pResourcePointer);
TerminateResource_t TerminateResource = nullptr;

bool offsetsInitialized = false;
bool terminationOffsetsInitialized = false;
bool startOffsetsInitialized = false;
typedef uint64_t(*StartResource_t)(uintptr_t pResourcePointer);
StartResource_t StartResource = nullptr;

static bool gHelperInjected = false;

static std::wstring GetHelperDllPath()
{
    wchar_t exePath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);

    std::wstring path(exePath);
    size_t pos = path.find_last_of(L"\\/");
    if (pos != std::wstring::npos)
        path.resize(pos + 1);

    path += L"FivemResourceHelper.dll";
    return path;
}

static bool InjectHelperIntoGame()
{
    if (gHelperInjected)
        return true;

    DWORD pid = Cheat::g_Fivem.GetPid();
    if (!pid)
        return false;

    HANDLE hProc = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid);
    if (!hProc)
        return false;

    std::wstring dllPath = GetHelperDllPath();
    size_t bytesLen = (dllPath.size() + 1) * sizeof(wchar_t);

    LPVOID remoteMem = VirtualAllocEx(hProc, nullptr, bytesLen, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remoteMem)
    {
        CloseHandle(hProc);
        return false;
    }

    SIZE_T written = 0;
    if (!WriteProcessMemory(hProc, remoteMem, dllPath.c_str(), bytesLen, &written))
    {
        VirtualFreeEx(hProc, remoteMem, 0, MEM_RELEASE);
        CloseHandle(hProc);
        return false;
    }

    HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    FARPROC loadLib = GetProcAddress(kernel32, "LoadLibraryW");
    if (!loadLib)
    {
        VirtualFreeEx(hProc, remoteMem, 0, MEM_RELEASE);
        CloseHandle(hProc);
        return false;
    }

    HANDLE hThread = CreateRemoteThread(hProc, nullptr, 0,
        reinterpret_cast<LPTHREAD_START_ROUTINE>(loadLib),
        remoteMem, 0, nullptr);

    if (!hThread)
    {
        VirtualFreeEx(hProc, remoteMem, 0, MEM_RELEASE);
        CloseHandle(hProc);
        return false;
    }

    WaitForSingleObject(hThread, 5000);

    VirtualFreeEx(hProc, remoteMem, 0, MEM_RELEASE);
    CloseHandle(hThread);
    CloseHandle(hProc);

    gHelperInjected = true;
    return true;
}

void Resources::terminate(uintptr_t ResourcePointer) {
    if (!ResourcePointer) {
        return;
    }

    if (Cheat::g_Fivem.GetPid() != GetCurrentProcessId()) {
        return;
    }

    if (!terminationOffsetsInitialized) {
        BaseAddr = 0;
        TerminateResource = reinterpret_cast<TerminateResource_t>(
            FindPatternInResourceModule("48 83 EC ? C7 81"));
        if (TerminateResource) {
            terminationOffsetsInitialized = true;
        }
    }

    if (!TerminateResource) {
        return;
    }

    HANDLE threadHandle = CreateRemoteThread(GetCurrentProcess(), NULL, 0,
        (LPTHREAD_START_ROUTINE)TerminateResource,
        (LPVOID)ResourcePointer, 0, NULL);
    if (threadHandle != NULL) {
        CloseHandle(threadHandle);
    }
}
void Resources::start(uintptr_t ResourcePointer) {
    if (!ResourcePointer) {
        return;
    }

    if (Cheat::g_Fivem.GetPid() != GetCurrentProcessId()) {
        return;
    }

    if (!startOffsetsInitialized) {
        BaseAddr = 0;
        StartResource = reinterpret_cast<StartResource_t>(
            FindPatternInResourceModule("48 83 EC ? C7 81"));
        startOffsetsInitialized = (StartResource != nullptr);
    }

    if (!StartResource) {
        return;
    }

    HANDLE threadHandle = CreateRemoteThread(GetCurrentProcess(), NULL, 0,
        (LPTHREAD_START_ROUTINE)StartResource,
        (LPVOID)ResourcePointer, 0, NULL);
    if (threadHandle != NULL) {
        CloseHandle(threadHandle);
    }
}

void Resources::refresh() {
    if (!InjectHelperIntoGame()) {
        ResourceList.clear();
        return;
    }

    HANDLE hMap = OpenFileMappingW(FILE_MAP_READ, FALSE, ResourceIPC::MappingName);
    if (!hMap) {
        ResourceList.clear();
        return;
    }

    auto data = static_cast<ResourceIPC::ResourceData*>(
        MapViewOfFile(hMap, FILE_MAP_READ, 0, 0, sizeof(ResourceIPC::ResourceData))
    );

    if (!data) {
        CloseHandle(hMap);
        ResourceList.clear();
        return;
    }

    ResourceList.clear();

    uint32_t count = data->Count;
    if (count > ResourceIPC::MaxResources)
        count = ResourceIPC::MaxResources;

    for (uint32_t i = 0; i < count; ++i) {
        const auto& src = data->Entries[i];

        resourceStruct entry;
        entry.Pointer = 0;
        entry.Path = src.Path;
        entry.Name = src.Name;
        entry.State = static_cast<eResourceState>(src.State);

        ResourceList.push_back(entry);
    }

    UnmapViewOfFile(data);
    CloseHandle(hMap);
}
