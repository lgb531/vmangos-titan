/*
 * Copyright (C) 2005-2026 MaNGOS <http://getmangos.com/>
 */

#include "CustomHappyHours.h"

#include "ObjectAccessor.h"
#include "Player.h"
#include "SpellMgr.h"
#include "World.h"

#include <vector>

namespace CustomHappyHours
{
    bool IsEnabled()
    {
        return sWorld.getConfig(CONFIG_BOOL_HAPPY_HOURS_ENABLE);
    }

    bool HasBonus(Player const& player)
    {
        return IsEnabled() && player.HasAura(HAPPY_HOURS_SPELL_ID);
    }

    void RefreshAura(Player& player, bool forceReapply)
    {
        if (!IsEnabled())
        {
            if (player.HasAura(HAPPY_HOURS_SPELL_ID))
                player.RemoveAurasDueToSpell(HAPPY_HOURS_SPELL_ID);
            return;
        }

        if (!sSpellMgr.GetSpellEntry(HAPPY_HOURS_SPELL_ID))
            return;

        if (forceReapply && player.HasAura(HAPPY_HOURS_SPELL_ID))
            player.RemoveAurasDueToSpell(HAPPY_HOURS_SPELL_ID);

        if (!player.HasAura(HAPPY_HOURS_SPELL_ID))
            player.AddAura(HAPPY_HOURS_SPELL_ID, ADD_AURA_POSITIVE | ADD_AURA_PERMANENT, &player);
    }

    void RefreshAllPlayers(bool forceReapply)
    {
        std::vector<Player*> players;

        {
            HashMapHolder<Player>::ReadGuard guard(HashMapHolder<Player>::GetLock());
            HashMapHolder<Player>::MapType& allPlayers = sObjectAccessor.GetPlayers();
            players.reserve(allPlayers.size());

            for (const auto& itr : allPlayers)
                if (itr.second)
                    players.push_back(itr.second);
        }

        for (Player* player : players)
            RefreshAura(*player, forceReapply);
    }
}
