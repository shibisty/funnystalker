#include "StdAfx.h"
#include "Engine/xrEngine/XR_IOConsole.h"
#include "Engine/xrEngine/xr_ioc_cmd.h"
#include "UIOptConCom.h"
#include "Core/xrCore/xrCore.h"
#include "utils/RegistryFuncs.h"

class CCC_UserName : public CCC_String
{
public:
    CCC_UserName(LPCSTR N, pstr V, int _size) : CCC_String(N, V, _size) { bEmptyArgsHandled = false; };
    virtual void Execute(LPCSTR arguments)
    {
        string512 str;
        xr_strcpy(str, arguments);

        if (xr_strlen(str) > player_name_max_length)
            str[player_name_max_length] = 0;

        CCC_String::Execute(str);

        WritePlayerName_ToRegistry(value);
    }
    virtual void Save(IWriter* F){};
};

void CUIOptConCom::Init()
{
    ReadPlayerNameFromRegistry();
    CMD3(CCC_UserName, "mm_net_player_name", m_playerName, 64);
};

void CUIOptConCom::ReadPlayerNameFromRegistry() { GetPlayerName_FromRegistry(m_playerName, sizeof(m_playerName)); };
void CUIOptConCom::WritePlayerNameToRegistry() { WritePlayerName_ToRegistry(m_playerName); };
