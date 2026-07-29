/*
 * Copyright (C) 2005-2026 MaNGOS <http://getmangos.com/>
 *
 * 泰坦碎片独立余额系统。
 */

#ifndef _CUSTOM_TITAN_SHARD_H
#define _CUSTOM_TITAN_SHARD_H

#include "Common.h"

#include <memory>
#include <string>
#include <vector>

class Player;
class Item;
class Quest;
class QueryResult;
class WorldObject;

namespace CustomTitanShard
{
    struct VendorShardItem
    {
        uint32 itemEntry = 0;
        uint32 shardCost = 0;
    };

    using VendorShardItemList = std::vector<VendorShardItem>;

    char const* AddonPrefix();

    bool IsEnabled();
    void LoadVendorItems();

    void Load(Player& player, std::unique_ptr<QueryResult> result);
    void Save(Player const& player);

    uint32 GetBalance(Player const& player);
    bool Add(Player& player, uint32 amount, char const* reason, uint32 sourceId = 0);
    bool Spend(Player& player, uint32 amount, char const* reason, uint32 sourceId = 0);

    void SendAddonBalance(Player& player);
    void SendAddonVendorItems(Player& player, uint32 vendorEntry);
    void SendAddonQuestReward(Player& player, Quest const* quest);
    bool HandleAddonMessage(Player& player, std::string const& message);

    VendorShardItemList const* GetVendorItems(uint32 vendorEntry);
    bool GetVendorItemCost(uint32 vendorEntry, uint32 itemEntry, uint32& shardCost);

    // 任务交完后调用：按任务等级给泰坦碎片。
    void OnQuestRewarded(Player& player, Quest const* quest, WorldObject* questEnder);

    // 采集涨点路径调用（采矿/采药/剥皮）：
    // reqSkillValue = 节点/尸体要求技能等级（红线），用作「内容等级」缩放碎片。
    void OnGatherSkill(Player& player, uint32 skillId, uint32 reqSkillValue);

    // 钓鱼成功获得物品后调用：按钓获物等级结算，钓鱼技能等级作兜底。
    void OnFishingLoot(Player& player, Item const* item, uint32 count);

    // 制作成功获得物品后调用：按产出物品等级或配方技能要求结算。
    void OnCraftItem(Player& player, uint32 itemEntry, uint32 count, uint32 spellId);

    // 附魔/分解成功后调用：按附魔 spell、目标装备等级或附魔技能等级结算。
    void OnEnchant(Player& player, uint32 spellId, Item const* targetItem);

    // 开宝箱成功获得物品后调用：按箱子等级或获得物品等级结算。
    void OnChestLoot(Player& player, Item const* item, uint32 gameObjectEntry, uint32 gameObjectLevel, uint32 bonusSkillId, uint32 reqSkillValue);
}

#endif
