#include "StdAfx.h"
#include "player_account.h"

void player_account::net_Import(NET_Packet& P) { P.r_stringZ(m_player_name); }

void player_account::skip_Import(NET_Packet& P)
{
    shared_str tmp;
    P.r_stringZ(tmp);
}

void player_account::net_Export(NET_Packet& P) { P.w_stringZ(m_player_name); }

void player_account::set_player_name(char const* new_name) { m_player_name = new_name; }
