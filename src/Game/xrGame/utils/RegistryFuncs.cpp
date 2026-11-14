#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1257
#include "RegistryFuncs.h"
#include "ui/multiplayer/player_name_modifyer.h"

#if defined(XR_PLATFORM_POSIX)
#include <sys/types.h>
#include <pwd.h>
#include <unistd.h>
#endif

// net181: раньше - из xrGameSpy/xrGameSpy_MainDefs.h
#define REGISTRY_PATH "Software\\GSC Game World\\STALKER-COP\\"
#define REGISTRY_VALUE_USERNAME "InstallUserName"

#define REGISTRY_BASE HKEY_LOCAL_MACHINE

bool ReadRegistryValue(LPCSTR rKeyName, DWORD rKeyType, void* value)
{
#ifdef XR_PLATFORM_WINDOWS
    HKEY hKey = 0;
    long res = RegOpenKeyEx(REGISTRY_BASE, REGISTRY_PATH, 0, KEY_READ, &hKey);

    if (res != ERROR_SUCCESS)
    {
        Msg("! Unable to find %s in registry", REGISTRY_PATH);
        return false;
    }

    if (!hKey)
    {
        Msg("! Unable to find %s entry in registry", REGISTRY_PATH);
        return false;
    }

    string64 rBuf;
    DWORD KeyValueSize = 0;
    switch (rKeyType)
    {
    case REG_DWORD: { KeyValueSize = 4;
    }
    break;
    case REG_SZ: { KeyValueSize = 64;
    }
    break;
    default:
    {
        Msg("! Unknown registry data type.");
        return false;
    }
    break;
    };

    res = RegQueryValueEx(hKey, rKeyName, NULL, &rKeyType, (LPBYTE)rBuf, &KeyValueSize);
    if (hKey != 0)
        RegCloseKey(hKey);

    if (res != ERROR_SUCCESS)
    {
        Msg("! Unable to find %s entry in registry", rKeyName);
        return false;
    }

    memcpy(value, rBuf, KeyValueSize);
    return true;
#else
    return true;
#endif
};

bool WriteRegistryValue(LPCSTR rKeyName, DWORD rKeyType, const void* value)
{
#ifdef XR_PLATFORM_WINDOWS
    HKEY hKey = nullptr;

    long res = RegOpenKeyEx(REGISTRY_BASE, REGISTRY_PATH, 0, KEY_WRITE, &hKey);

    if (res != ERROR_SUCCESS)
    {
        Msg("! Unable to find %s in registry", REGISTRY_PATH);
        return false;
    }

    if (!hKey)
    {
        Msg("! Unable to find %s entry in registry", REGISTRY_PATH);
        return false;
    }

    u32 KeyValueSize = 0;
    switch (rKeyType)
    {
    case REG_DWORD: { KeyValueSize = 4;
    }
    break;
    case REG_SZ: { KeyValueSize = 64;
    }
    break;
    default:
    {
        Msg("! Unknown registry data type.");
        RegCloseKey(hKey);
        return false;
    }
    break;
    };

    res = RegSetValueEx(hKey, rKeyName, NULL, rKeyType, (LPBYTE)value, KeyValueSize);

    RegCloseKey(hKey);
    return true;
#else
    return true;
#endif
};

bool ReadRegistry_StrValue(LPCSTR rKeyName, char* value)
{
#ifdef XR_PLATFORM_WINDOWS
    return ReadRegistryValue(rKeyName, REG_SZ, value);
#else
    return true;
#endif
}
void WriteRegistry_StrValue(LPCSTR rKeyName, const char* value)
{
#ifdef XR_PLATFORM_WINDOWS
    WriteRegistryValue(rKeyName, REG_SZ, value);
#endif
}
void ReadRegistry_DWValue(LPCSTR rKeyName, DWORD& value)
{
#ifdef XR_PLATFORM_WINDOWS
    ReadRegistryValue(rKeyName, REG_DWORD, &value);
#endif
}
void WriteRegistry_DWValue(LPCSTR rKeyName, const DWORD& value)
{
#ifdef XR_PLATFORM_WINDOWS
    WriteRegistryValue(rKeyName, REG_DWORD, &value);
#endif
}
u32 ReadRegistry_BinaryValue(LPCSTR rKeyName, u8* buffer_dest, u32 const buffer_size)
{
#ifdef XR_PLATFORM_WINDOWS
    HKEY hKey = 0;
    long res = RegOpenKeyEx(REGISTRY_BASE, REGISTRY_PATH, 0, KEY_READ, &hKey);

    if (res != ERROR_SUCCESS)
    {
        Msg("! Unable to find %s in registry", REGISTRY_PATH);
        return 0;
    }
    if (!hKey)
    {
        Msg("! Unable to find %s entry in registry", REGISTRY_PATH);
        return 0;
    }

    DWORD value_type = REG_BINARY;
    DWORD tmp_buffer_size = buffer_size;

    res = RegQueryValueEx(hKey, rKeyName, NULL, &value_type, buffer_dest, &tmp_buffer_size);

    if (res != ERROR_SUCCESS)
    {
        Msg("! Unable to find %s entry in registry", rKeyName);
        return 0;
    }

    return static_cast<u32>(tmp_buffer_size);
#else
    return u32(0);
#endif
}

void WriteRegistry_BinaryValue(LPCSTR rKeyName, u8 const* buffer_src, u32 const buffer_size)
{
#ifdef XR_PLATFORM_WINDOWS
    HKEY hKey;

    long res = RegOpenKeyEx(REGISTRY_BASE, REGISTRY_PATH, 0, KEY_WRITE, &hKey);

    if (res != ERROR_SUCCESS)
    {
        Msg("! Unable to find %s in registry", REGISTRY_PATH);
        return;
    }

    if (!hKey)
    {
        Msg("! Unable to find %s entry in registry", REGISTRY_PATH);
        return;
    }

    res = RegSetValueEx(hKey, rKeyName, NULL, REG_BINARY, buffer_src, buffer_size);

    RegCloseKey(hKey);
#endif
}

XRGAMEPLAY_API void GetPlayerName_FromRegistry(char* name, u32 const name_size)
{
    string256 new_name{};

#if defined(XR_PLATFORM_WINDOWS)
    if (!ReadRegistry_StrValue(REGISTRY_VALUE_USERNAME, name))
        name[0] = 0;
#elif defined(XR_PLATFORM_POSIX)
    name[0] = 0;
    uid_t uid = geteuid();
    struct passwd* pw = getpwuid(uid);
    if (pw)
    {
        xr_strcpy(name, name_size, pw->pw_gecos);
        char* pos = strchr(name, ','); // pw_gecos return string
        if (NULL != pos)
            *pos = 0;
        if (0 == name[0])
            xr_strcpy(name, name_size, pw->pw_name);
    }
#else
#   error Select or add implementation for your platform
#endif

    if (!name[0])
    {
        Msg("! Player name registry key (%s) not found !", REGISTRY_VALUE_USERNAME);
        return;
    }

    if (xr_strlen(name) > player_name_max_length)
        name[player_name_max_length] = 0;

    modify_player_name(name, new_name);
    strncpy_s(name, name_size, new_name, player_name_max_length);
}

XRGAMEPLAY_API void WritePlayerName_ToRegistry(pstr name)
{
    if (xr_strlen(name) > player_name_max_length)
        name[player_name_max_length] = 0;
    WriteRegistry_StrValue(REGISTRY_VALUE_USERNAME, name);
}
