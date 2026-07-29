/*
 * Copyright (C) 2005-2026 MaNGOS <http://getmangos.com/>
 *
 * 欢乐时光：可配置的全服玩家经验、声望加成状态。
 */

#ifndef _CUSTOM_HAPPY_HOURS_H
#define _CUSTOM_HAPPY_HOURS_H

#include "Common.h"

class Player;

namespace CustomHappyHours
{
    constexpr uint32 HAPPY_HOURS_SPELL_ID = 52001;

    bool IsEnabled();
    bool HasBonus(Player const& player);
    void RefreshAura(Player& player, bool forceReapply = false);
    void RefreshAllPlayers(bool forceReapply = false);
}

#endif
