/*
 * Copyright (C) 2005-2026 MaNGOS <http://getmangos.com/>
 *
 * 伊拉贡：泰坦碎片引导任务与钢铁之魂试炼入口。
 */

#ifndef _CUSTOM_ELEGON_MESSENGER_H
#define _CUSTOM_ELEGON_MESSENGER_H

#include "Common.h"

class Creature;
class Player;

namespace CustomElegonMessenger
{
    constexpr uint32 ELEGON_MESSENGER_ENTRY = 60000;

    bool HandleGossipHello(Player& player, Creature& creature);
    bool HandleGossipSelect(Player& player, Creature& creature, uint32 sender, uint32 action);
}

#endif
