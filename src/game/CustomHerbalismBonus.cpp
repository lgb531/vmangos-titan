/*
 * Copyright (C) 2005-2026 MaNGOS <http://getmangos.com/>
 *
 * 采药伴生产物。
 */

#include "CustomHerbalismBonus.h"

#include "Database/DatabaseEnv.h"
#include "Item.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "WorldSession.h"
#include "Utilities/Random.h"

#include <unordered_map>
#include <vector>

namespace CustomHerbalismBonus
{
    namespace
    {
        struct BonusLoot
        {
            uint32 bonusItem = 0;
            float chance = 0.0f;
            uint32 minCount = 1;
            uint32 maxCount = 1;
        };

        using BonusLootList = std::vector<BonusLoot>;
        std::unordered_map<uint32, BonusLootList> s_bonusLootBySource;
    }

    void LoadFromDB()
    {
        s_bonusLootBySource.clear();

        std::unique_ptr<QueryResult> tableExists(WorldDatabase.Query("SHOW TABLES LIKE 'herbalism_bonus_loot'"));
        if (!tableExists)
        {
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, ">> Loaded 0 herbalism bonus loot entries. Table `herbalism_bonus_loot` does not exist.");
            return;
        }

        std::unique_ptr<QueryResult> result(WorldDatabase.Query(
            "SELECT `source_item`, `bonus_item`, `chance`, `min_count`, `max_count` "
            "FROM `herbalism_bonus_loot` "
            "WHERE `enabled` = 1 "
            "ORDER BY `source_item`, `bonus_item`"));

        if (!result)
        {
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, ">> Loaded 0 herbalism bonus loot entries.");
            return;
        }

        uint32 count = 0;
        do
        {
            Field* fields = result->Fetch();

            uint32 const sourceItem = fields[0].GetUInt32();
            uint32 const bonusItem = fields[1].GetUInt32();
            float chance = fields[2].GetFloat();
            uint32 minCount = fields[3].GetUInt32();
            uint32 maxCount = fields[4].GetUInt32();

            if (!sObjectMgr.GetItemPrototype(sourceItem))
            {
                sLog.Out(LOG_DBERROR, LOG_LVL_ERROR,
                         "Table `herbalism_bonus_loot` has nonexistent source_item %u for bonus_item %u, ignoring.",
                         sourceItem, bonusItem);
                continue;
            }

            if (!sObjectMgr.GetItemPrototype(bonusItem))
            {
                sLog.Out(LOG_DBERROR, LOG_LVL_ERROR,
                         "Table `herbalism_bonus_loot` has nonexistent bonus_item %u for source_item %u, ignoring.",
                         bonusItem, sourceItem);
                continue;
            }

            if (chance <= 0.0f)
            {
                sLog.Out(LOG_DBERROR, LOG_LVL_ERROR,
                         "Table `herbalism_bonus_loot` has non-positive chance %.2f for source_item %u bonus_item %u, ignoring.",
                         chance, sourceItem, bonusItem);
                continue;
            }

            if (chance > 100.0f)
                chance = 100.0f;

            if (!minCount)
                minCount = 1;

            if (maxCount < minCount)
                maxCount = minCount;

            s_bonusLootBySource[sourceItem].push_back(BonusLoot{ bonusItem, chance, minCount, maxCount });
            ++count;
        }
        while (result->NextRow());

        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, ">> Loaded %u herbalism bonus loot entries.", count);
    }

    void OnHerbalismLoot(Player& player, Item const* sourceItem)
    {
        if (!sourceItem)
            return;

        auto itr = s_bonusLootBySource.find(sourceItem->GetEntry());
        if (itr == s_bonusLootBySource.end())
            return;

        for (BonusLoot const& bonus : itr->second)
        {
            if (!roll_chance_f(bonus.chance))
                continue;

            uint32 const count = bonus.minCount == bonus.maxCount ? bonus.minCount : urand(bonus.minCount, bonus.maxCount);

            ItemPosCountVec dest;
            InventoryResult result = player.CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, bonus.bonusItem, count);
            if (result != EQUIP_ERR_OK)
            {
                player.SendEquipError(result, nullptr, nullptr, 0, bonus.bonusItem);
                continue;
            }

            Item* bonusItem = player.StoreNewItem(dest, bonus.bonusItem, true);
            if (!bonusItem)
            {
                player.SendEquipError(EQUIP_ERR_ITEM_NOT_FOUND, nullptr, nullptr, 0, bonus.bonusItem);
                continue;
            }

            player.SendNewItem(bonusItem, count, true, false, false);
            player.OnReceivedItem(bonusItem);

            if (WorldSession* session = player.GetSession())
                session->SendNotification("采药伴生获得物品 %u x%u。", bonus.bonusItem, count);

            sLog.Out(LOG_BASIC, LOG_LVL_DETAIL,
                     "Herbalism bonus loot: player %s source %u bonus %u x%u.",
                     player.GetName(), sourceItem->GetEntry(), bonus.bonusItem, count);
        }
    }
}
