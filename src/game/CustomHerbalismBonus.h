/*
 * Copyright (C) 2005-2026 MaNGOS <http://getmangos.com/>
 *
 * 采药伴生产物。
 */

#ifndef _CUSTOM_HERBALISM_BONUS_H
#define _CUSTOM_HERBALISM_BONUS_H

#include "Common.h"

class Item;
class Player;

namespace CustomHerbalismBonus
{
    void LoadFromDB();
    void OnHerbalismLoot(Player& player, Item const* sourceItem);
}

#endif
