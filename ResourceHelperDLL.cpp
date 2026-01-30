#include <Windows.h>
#include <cstring>

#include "resource_manager.h"
#include "resource.h"
#include "ResourceIPC.hpp"

using namespace fx;
using namespace ResourceIPC;

static HANDLE gMapping = nullptr;
static ResourceData* gData = nullptr;
static HANDLE gThread = nullptr;
static bool gRunning = false;

static bool InitMapping()
{
    if (gMapping)
        return true;

    gMapping = CreateFileMappingW(
        INVALID_HANDLE_VALUE,
        nullptr,
        PAGE_READWRITE,
        0,
        sizeof(ResourceData),
        MappingName
    );

    if (!gMapping)
        return false;

    gData = static_cast<ResourceData*>(
        MapViewOfFile(gMapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(ResourceData))
    );

    if (!gData)
    {
        CloseHandle(gMapping);
        gMapping = nullptr;
        return false;
    }

    gData->Version = 1;
    gData->Count = 0;
    return true;
}

static void FillResourcesOnce()
{
    if (!gData)
        return;

    ResourceManagerImpl* manager = ResourceManager::getCurrentIl(true);
    if (!manager)
    {
        gData->Count = 0;
        return;
    }

    auto resources = manager->getAllResources();

    gData->Version = 1;
    gData->Count = 0;

    for (auto& r : resources)
    {
        if (gData->Count >= MaxResources)
            break;

        ResourceImpl* impl = r->get_impl();
        if (!impl)
            continue;

        ResourceEntry& out = gData->Entries[gData->Count];

        std::memset(out.Name, 0, sizeof(out.Name));
        std::memset(out.Path, 0, sizeof(out.Path));

        std::strncpy(out.Name, impl->m_name.c_str(), MaxNameLen - 1);
        std::strncpy(out.Path, impl->m_rootPath.c_str(), MaxPathLen - 1);

        out.State = static_cast<int>(impl->m_state);

        gData->Count++;
    }
}

static DWORD WINAPI ResourceThread(LPVOID)
{
    if (!InitMapping())
        return 0;

    gRunning = true;

    while (gRunning)
    {
        FillResourcesOnce();
        Sleep(1000);
    }

    return 0;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(hModule);

        gThread = CreateThread(nullptr, 0, ResourceThread, nullptr, 0, nullptr);
    }
    else if (reason == DLL_PROCESS_DETACH)
    {
        gRunning = false;

        if (gThread)
        {
            WaitForSingleObject(gThread, 2000);
            CloseHandle(gThread);
            gThread = nullptr;
        }

        if (gData)
        {
            UnmapViewOfFile(gData);
            gData = nullptr;
        }

        if (gMapping)
        {
            CloseHandle(gMapping);
            gMapping = nullptr;
        }
    }

    return TRUE;
}

