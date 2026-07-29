/*
 * Copyright (C) 2005-2026 MaNGOS <http://getmangos.com/>
 *
 * 硬核模式：1 级 0 经验开启，一命死亡，阵亡后仅保留有限善后能力。
 */

#ifndef _CUSTOM_HARDCORE_H
#define _CUSTOM_HARDCORE_H

#include "Common.h"

class Player;
class Unit;
class SpellEntry;

namespace CustomHardcore
{
    constexpr uint32 HARDCORE_STATUS_AURA_SPELL_ID = 52000;

    enum class ActionBlock : uint8
    {
        GENERIC,
        RESURRECT,
        BATTLEGROUND_QUEUE,
        QUEUE,
        TELEPORT,
        SUMMON,
        TRADE,
        MAIL,
        AUCTION,
        BANK,
        VENDOR,
        DESTROY_ITEM,
        LOOT,
        GUILD_MANAGEMENT,
        CHAT,
    };

    bool IsActive(Player const& player);
    bool IsActiveGuid(uint32 lowGuid);
    bool IsFallen(Player const& player);
    bool IsFallenGuid(uint32 lowGuid);

    void LoadState(Player& player);
    void UnloadState(Player const& player);
    void DeleteState(uint32 lowGuid);
    void RefreshStatusAura(Player& player, bool forceReapply = false);

    bool CanEnable(Player const& player, std::string* reason = nullptr);
    bool Enable(Player& player);

    void EnsureFallenState(Player& player);
    bool BlockIfFallen(Player& player, ActionBlock action);
    bool CanSendChat(Player const& player, uint32 chatType);

    void SetPendingEnvironmentalDeath(Player& player, uint32 environmentalDamageType);
    void ClearPendingEnvironmentalDeath(Player& player);
    void MarkFallen(Player& player, Unit const* killer, SpellEntry const* spellProto);
    void OnLevelChanged(Player& player);
}

#endif
