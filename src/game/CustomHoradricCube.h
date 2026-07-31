/*
 * Copyright (C) 2005-2026 MaNGOS <http://getmangos.com/>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef _CUSTOM_HORADRIC_CUBE_H
#define _CUSTOM_HORADRIC_CUBE_H

#include "Common.h"
#include "ObjectGuid.h"

class Item;
class Player;

namespace CustomHoradricCube
{
    constexpr uint32 HORADRIC_CUBE_ITEM_ENTRY = 6948;
    constexpr uint32 HORADRIC_CUBE_LEGACY_ITEM_ENTRY = 42500;
    constexpr uint32 HORADRIC_CUBE_SPELL_ENTRY = 50081;
    constexpr uint32 HORADRIC_CUBE_TELEPORT_ORGRIMMAR_SPELL_ENTRY = 50082;
    constexpr uint32 HORADRIC_CUBE_TELEPORT_UNDERCITY_SPELL_ENTRY = 50083;
    constexpr uint32 HORADRIC_CUBE_TELEPORT_THUNDER_BLUFF_SPELL_ENTRY = 50084;
    constexpr uint32 HORADRIC_CUBE_TELEPORT_STORMWIND_SPELL_ENTRY = 50085;
    constexpr uint32 HORADRIC_CUBE_TELEPORT_IRONFORGE_SPELL_ENTRY = 50086;
    constexpr uint32 HORADRIC_CUBE_TELEPORT_DARNASSUS_SPELL_ENTRY = 50087;
    constexpr uint32 HORADRIC_CUBE_HEARTH_SPELL_ENTRY = 8690;
    constexpr uint32 HORADRIC_CUBE_VENDOR_ALL = 0;
    constexpr uint32 HORADRIC_CUBE_VENDOR_RUNE_WORDS = 1;
    constexpr uint32 HORADRIC_CUBE_VENDOR_MISC = 2;

    bool IsHoradricCubeSpell(uint32 spellEntry);
    bool IsHoradricCityTeleportSpell(uint32 spellEntry);
    bool IsHearthOrTeleportItemSpell(uint32 spellEntry);
    bool IsHoradricCubeItem(Item const* item);
    bool IsHoradricCubeGuid(Player const& player, ObjectGuid cubeGuid);
    bool IsBlockedByImmuneTeleportAura(Player const& player);
    bool CanUseHearthOrTeleportItem(Player& player, uint32 spellEntry, bool notify = true);
    void SendHearthCooldownIcon(Player& player);
    bool HandleSpellEffect(Player& player, Item* cube, uint32 spellEntry);
    // 登录/创建后调用：没有则补 1 个，多于 1 个则销毁多余（唯一）。
    void EnsurePlayerHasCube(Player& player);
    void OpenMenu(Player& player, ObjectGuid cubeGuid);
    bool HandleGossipSelect(Player& player, ObjectGuid cubeGuid, uint32 sender, uint32 action);
    bool SendVendorList(Player& player, ObjectGuid cubeGuid, uint32 shopType = HORADRIC_CUBE_VENDOR_ALL);
    bool BuyVendorItem(Player& player, ObjectGuid cubeGuid, uint32 itemEntry, uint8 count, uint8 bag, uint8 slot);
}

#endif
