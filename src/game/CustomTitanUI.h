/*
 * Copyright (C) 2005-2026 MaNGOS <http://getmangos.com/>
 *
 * TTRL 客户端平台 addon RPC 入口。
 */

#ifndef _CUSTOM_TITAN_UI_H
#define _CUSTOM_TITAN_UI_H

#include "Common.h"

#include <string>

class Player;
class Spell;
class Unit;

namespace CustomTitanUI
{
    char const* AddonPrefix();
    char const* ChannelName();
    bool IsRpcChannel(std::string const& channelName);
    void SendHello(Player& player);
    void SendShopPrices(Player& player, uint32 vendorEntry);
    void SendTargetCastStatus(Player& player);
    void NotifyTargetCastStart(Unit& caster, Spell const& spell, uint32 durationOverride = 0);
    void NotifyTargetCastStop(Unit& caster, uint32 spellId);
    bool HandleAddonMessage(Player& player, std::string const& message);
}

#endif
