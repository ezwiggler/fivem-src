#pragma once

#include <cstdint>

namespace ResourceIPC
{
    static const wchar_t* MappingName = L"Global\\FivemResourceMap";
    static const uint32_t MaxResources = 256;
    static const uint32_t MaxNameLen = 64;
    static const uint32_t MaxPathLen = 128;

    struct ResourceEntry
    {
        char Name[MaxNameLen];
        char Path[MaxPathLen];
        int State;
    };

    struct ResourceData
    {
        uint32_t Version;
        uint32_t Count;
        ResourceEntry Entries[MaxResources];
    };
}

