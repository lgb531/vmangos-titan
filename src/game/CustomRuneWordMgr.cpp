/*
 * Copyright (C) 2005-2026 MaNGOS <http://getmangos.com/>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include "CustomRuneWordMgr.h"

#include "CustomItemAffixMgr.h"
#include "Database/DatabaseEnv.h"
#include "Item.h"
#include "ItemPrototype.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "ProgressBar.h"
#include "SharedDefines.h"
#include "Utilities/Random.h"
#include "World.h"

#include <algorithm>
#include <memory>
#include <utility>

namespace
{
    constexpr uint32 MAX_RUNE_WORD_ENCHANTMENTS = 3;
    constexpr uint32 MAX_CUSTOM_PROP_SLOTS = 4;

    bool ContainsEnchantment(std::vector<uint32> const& enchantments, uint32 enchantmentId)
    {
        return std::find(enchantments.begin(), enchantments.end(), enchantmentId) != enchantments.end();
    }

    void ClearRuneWordReplacementEnchantments(Item& item, Player& player)
    {
        for (uint32 slotIndex = PERM_ENCHANTMENT_SLOT; slotIndex < MAX_ENCHANTMENT_SLOT; ++slotIndex)
        {
            EnchantmentSlot const slot = EnchantmentSlot(slotIndex);
            if (!item.GetEnchantmentId(slot))
                continue;

            player.ApplyEnchantment(&item, slot, false);
            item.SetEnchantment(slot, 0, 0, 0);
        }

        if (item.GetItemRandomPropertyId())
            item.SetInt32Value(ITEM_FIELD_RANDOM_PROPERTIES_ID, 0);
    }

    void ResetItemTemplateFields(Item& item, ItemPrototype const& itemPrototype)
    {
        item.SetUInt32Value(ITEM_FIELD_MAXDURABILITY, itemPrototype.MaxDurability);
        item.SetUInt32Value(ITEM_FIELD_DURABILITY, itemPrototype.MaxDurability);
        item.SetUInt32Value(ITEM_FIELD_DURATION, itemPrototype.Duration);
        item.SetCount(1);
    }

    void TryApplyGeneratedReplacementAffixes(Item& item, Player& player,
                                             CustomRuneWordApplication& application)
    {
        if (!application.resultItemId || !application.enchantmentIds.empty())
            return;

        ItemPrototype const* itemPrototype = item.GetProto();
        if (!itemPrototype || !sCustomItemAffixMgr.IsEnabled() ||
            !sCustomItemAffixMgr.CanGenerateFor(*itemPrototype))
        {
            sLog.Out(LOG_BASIC, LOG_LVL_ERROR,
                     "Diablo rune word %u result item %u cannot roll generated affixes.",
                     application.runeWordEntry, application.resultItemId);
            return;
        }

        CustomItemAffixResult const affixResult = sCustomItemAffixMgr.GenerateAffixes(*itemPrototype);
        if (affixResult.affixes.empty())
        {
            sLog.Out(LOG_BASIC, LOG_LVL_ERROR,
                     "Diablo rune word %u result item %u generated no affixes.",
                     application.runeWordEntry, application.resultItemId);
            return;
        }

        if (!sCustomItemAffixMgr.ApplyAffixes(item, affixResult))
        {
            sLog.Out(LOG_BASIC, LOG_LVL_ERROR,
                     "Diablo rune word %u result item %u failed to apply generated affixes.",
                     application.runeWordEntry, application.resultItemId);
            return;
        }

        for (uint32 slotIndex = 0; slotIndex < affixResult.affixes.size(); ++slotIndex)
        {
            application.enchantmentIds.push_back(affixResult.affixes[slotIndex].enchantmentId);
            application.slotIndexes.push_back(slotIndex);
        }

        sLog.Out(LOG_BASIC, LOG_LVL_DETAIL,
                 "Diablo rune word %u result item %u generated %u/%u affixes (budget %u/%u) for player %s.",
                 application.runeWordEntry, application.resultItemId, uint32(affixResult.affixes.size()),
                 affixResult.requestedCount, affixResult.rolledBudget, affixResult.totalBudget,
                 player.GetName());
    }
}

CustomRuneWordMgr& CustomRuneWordMgr::Instance()
{
    static CustomRuneWordMgr instance;
    return instance;
}

bool CustomRuneWordMgr::IsEnabled() const
{
    return sWorld.getConfig(CONFIG_BOOL_DIABLO_AFFIX_ENABLE);
}

void CustomRuneWordMgr::LoadFromDB()
{
    m_runeWords.clear();
    m_enchantPools.clear();
    m_loadedEntryCount = 0;
    m_loadedPoolOptionCount = 0;

    if (!IsEnabled())
    {
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, ">> Diablo rune words are disabled by configuration.");
        return;
    }

    std::unique_ptr<QueryResult> poolResult = WorldDatabase.Query(
        "SELECT `entry`, `ench`, `weight` FROM `ll_rune_word_ench` ORDER BY `entry`, `ench`");

    uint32 invalidPoolDataCount = 0;
    uint32 unsupportedPoolEnchantCount = 0;

    if (poolResult)
    {
        BarGoLink bar(poolResult->GetRowCount());
        do
        {
            Field* fields = poolResult->Fetch();
            bar.step();

            uint32 const poolEntry = fields[0].GetUInt32();
            uint32 const enchantmentId = fields[1].GetUInt32();
            uint32 const weight = fields[2].GetUInt32();

            if (!poolEntry || !enchantmentId || !weight)
            {
                ++invalidPoolDataCount;
                continue;
            }

            if (!IsSupportedRuneWordEnchantment(enchantmentId))
            {
                ++unsupportedPoolEnchantCount;
                continue;
            }

            m_enchantPools[poolEntry].push_back({enchantmentId, weight});
            ++m_loadedPoolOptionCount;
        }
        while (poolResult->NextRow());
    }

    std::unique_ptr<QueryResult> runeWordResult = WorldDatabase.Query(
        "SELECT `entry`, `itemId`, `itemMinLevel`, `class`, `subclassMask`, `inventoryMask`, "
        "`ench1`, `ench2`, `ench3` FROM `ll_rune_word` ORDER BY `entry`");

    if (!runeWordResult)
    {
        sLog.Out(LOG_DBERROR, LOG_LVL_MINIMAL,
                 ">> Loaded 0 Diablo rune words. DB table `ll_rune_word` is empty or missing.");
        return;
    }

    uint32 invalidRuneWordDataCount = 0;
    uint32 missingResultItemCount = 0;
    uint32 unsupportedEnchantCount = 0;
    uint32 missingPoolCount = 0;
    BarGoLink bar(runeWordResult->GetRowCount());

    do
    {
        Field* fields = runeWordResult->Fetch();
        bar.step();

        RuneWordTemplate runeWord;
        runeWord.entry = fields[0].GetUInt32();
        runeWord.resultItemId = fields[1].GetUInt32();
        runeWord.itemMinLevel = fields[2].GetUInt32();
        runeWord.itemClass = fields[3].GetUInt32();
        runeWord.subclassMask = fields[4].GetUInt32();
        runeWord.inventoryMask = fields[5].GetUInt32();
        runeWord.enchantRefs = {fields[6].GetInt32(), fields[7].GetInt32(), fields[8].GetInt32()};

        if (!runeWord.entry || !runeWord.itemClass || !runeWord.inventoryMask)
        {
            ++invalidRuneWordDataCount;
            continue;
        }

        if (runeWord.resultItemId)
        {
            ItemPrototype const* resultItemPrototype = sObjectMgr.GetItemPrototype(runeWord.resultItemId);
            if (!resultItemPrototype)
            {
                ++missingResultItemCount;
                continue;
            }

            resultItemPrototype->Discovered = true;
        }

        bool unsupportedEnchant = false;
        bool missingPool = false;
        for (int32 enchantRef : runeWord.enchantRefs)
        {
            if (!enchantRef)
                continue;

            if (enchantRef > 0)
            {
                if (!IsSupportedRuneWordEnchantment(uint32(enchantRef)))
                {
                    unsupportedEnchant = true;
                    break;
                }
                continue;
            }

            uint32 const poolEntry = uint32(-enchantRef);
            auto poolItr = m_enchantPools.find(poolEntry);
            if (poolItr == m_enchantPools.end() || poolItr->second.empty())
            {
                missingPool = true;
                break;
            }
        }

        if (unsupportedEnchant)
        {
            ++unsupportedEnchantCount;
            continue;
        }
        if (missingPool)
        {
            ++missingPoolCount;
            continue;
        }

        m_runeWords.emplace(runeWord.entry, runeWord);
        ++m_loadedEntryCount;
    }
    while (runeWordResult->NextRow());

    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "");
    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
             ">> Loaded %u Diablo rune words and %u rune word enchant options "
             "(excluded: invalid pool data %u, unsupported pool enchant %u, invalid rune word %u, "
             "missing result item %u, unsupported fixed enchant %u, missing pool %u).",
             m_loadedEntryCount, m_loadedPoolOptionCount, invalidPoolDataCount, unsupportedPoolEnchantCount,
             invalidRuneWordDataCount, missingResultItemCount, unsupportedEnchantCount, missingPoolCount);
}

bool CustomRuneWordMgr::IsSupportedRuneWordEnchantment(uint32 enchantmentId, std::string* failureReason) const
{
    return sCustomItemAffixMgr.IsSupportedEquipSpellEnchantment(enchantmentId, failureReason);
}

bool CustomRuneWordMgr::ValidateTarget(Item const& item, RuneWordTemplate const& runeWord,
                                       std::string* failureReason) const
{
    auto fail = [failureReason](char const* reason) -> bool
    {
        if (failureReason)
            *failureReason = reason;
        return false;
    };

    ItemPrototype const* itemPrototype = item.GetProto();
    if (!itemPrototype)
        return fail("目标物品模板不存在。");

    if (itemPrototype->GetMaxStackSize() != 1 || itemPrototype->InventoryType == INVTYPE_NON_EQUIP)
        return fail("目标必须是一件可装备物品。");

    if (itemPrototype->Quality != ITEM_QUALITY_NORMAL)
        return fail("符文之语当前只允许写入普通品质（白色）装备。");

    if (runeWord.resultItemId)
    {
        ItemPrototype const* resultItemPrototype = sObjectMgr.GetItemPrototype(runeWord.resultItemId);
        if (!resultItemPrototype)
            return fail("符文之语结果物品模板不存在。");

        if (resultItemPrototype->GetMaxStackSize() != 1 ||
            resultItemPrototype->InventoryType == INVTYPE_NON_EQUIP)
            return fail("符文之语结果必须是一件可装备物品。");

        if (item.IsEquipped())
            return fail("替换型符文之语当前只支持背包中的目标物品，请先脱下装备。");

        if (item.IsInTrade())
            return fail("交易中的物品不能用于符文之语替换。");
    }

    if (runeWord.itemMinLevel && itemPrototype->ItemLevel < runeWord.itemMinLevel)
        return fail("目标物品等级低于符文之语要求。");

    if (runeWord.itemClass && itemPrototype->Class != runeWord.itemClass)
        return fail("目标物品类型不符合符文之语要求。");

    if (runeWord.subclassMask)
    {
        if (itemPrototype->SubClass >= 32 || !(runeWord.subclassMask & (uint32(1) << itemPrototype->SubClass)))
            return fail("目标物品子类型不符合符文之语要求。");
    }

    if (runeWord.inventoryMask)
    {
        if (itemPrototype->InventoryType >= 32 || !(runeWord.inventoryMask & (uint32(1) << itemPrototype->InventoryType)))
            return fail("目标装备栏位不符合符文之语要求。");
    }

    return true;
}

bool CustomRuneWordMgr::SelectPoolEnchantment(EnchantPool const& pool, Item const& item,
                                              std::vector<uint32> const& alreadySelected,
                                              uint32& enchantmentId, bool ignoreExistingItemEnchantments) const
{
    uint32 totalWeight = 0;
    for (RuneWordEnchantOption const& option : pool)
    {
        if ((!ignoreExistingItemEnchantments &&
             sCustomItemAffixMgr.HasCustomEnchantmentSlot(item, option.enchantmentId)) ||
            ContainsEnchantment(alreadySelected, option.enchantmentId))
            continue;

        totalWeight += option.weight;
    }

    if (!totalWeight)
        return false;

    uint32 roll = urand(1, totalWeight);
    for (RuneWordEnchantOption const& option : pool)
    {
        if ((!ignoreExistingItemEnchantments &&
             sCustomItemAffixMgr.HasCustomEnchantmentSlot(item, option.enchantmentId)) ||
            ContainsEnchantment(alreadySelected, option.enchantmentId))
            continue;

        if (roll <= option.weight)
        {
            enchantmentId = option.enchantmentId;
            return true;
        }
        roll -= option.weight;
    }

    return false;
}

bool CustomRuneWordMgr::BuildApplication(Item const& item, RuneWordTemplate const& runeWord,
                                         CustomRuneWordApplication& application,
                                         std::string* failureReason) const
{
    auto fail = [failureReason](char const* reason) -> bool
    {
        if (failureReason)
            *failureReason = reason;
        return false;
    };

    if (!ValidateTarget(item, runeWord, failureReason))
        return false;

    application.runeWordEntry = runeWord.entry;
    application.originalItemId = item.GetEntry();
    application.resultItemId = runeWord.resultItemId;
    application.enchantmentIds.clear();
    application.slotIndexes.clear();
    bool const replaceItemTemplate = runeWord.resultItemId != 0;

    for (int32 enchantRef : runeWord.enchantRefs)
    {
        if (!enchantRef)
            continue;

        uint32 enchantmentId = 0;
        if (enchantRef > 0)
            enchantmentId = uint32(enchantRef);
        else
        {
            uint32 const poolEntry = uint32(-enchantRef);
            auto poolItr = m_enchantPools.find(poolEntry);
            if (poolItr == m_enchantPools.end() ||
                !SelectPoolEnchantment(poolItr->second, item, application.enchantmentIds, enchantmentId,
                                       replaceItemTemplate))
                return fail("符文之语随机附魔池没有可用附魔。");
        }

        if (!IsSupportedRuneWordEnchantment(enchantmentId))
            return fail("符文之语引用了当前核心不支持的附魔。");

        if ((!replaceItemTemplate && sCustomItemAffixMgr.HasCustomEnchantmentSlot(item, enchantmentId)) ||
            ContainsEnchantment(application.enchantmentIds, enchantmentId))
            return fail("目标物品已经拥有符文之语将要写入的附魔。");

        application.enchantmentIds.push_back(enchantmentId);
    }

    if ((!replaceItemTemplate && application.enchantmentIds.empty()) ||
        application.enchantmentIds.size() > MAX_RUNE_WORD_ENCHANTMENTS)
        return fail("符文之语没有可写入的附魔。");

    uint32 freeSlotCount = replaceItemTemplate ? MAX_CUSTOM_PROP_SLOTS : 0;
    if (!replaceItemTemplate)
    {
        for (uint32 slotIndex = 0; slotIndex < MAX_CUSTOM_PROP_SLOTS; ++slotIndex)
        {
            if (!item.GetEnchantmentId(EnchantmentSlot(PROP_ENCHANTMENT_SLOT_0 + slotIndex)))
                ++freeSlotCount;
        }
    }

    if (freeSlotCount < application.enchantmentIds.size())
        return fail("目标物品没有足够的空暗黑属性槽。");

    if (failureReason)
        failureReason->clear();
    return true;
}

bool CustomRuneWordMgr::CanApply(Item const& item, uint32 runeWordEntry, std::string* failureReason) const
{
    auto fail = [failureReason](char const* reason) -> bool
    {
        if (failureReason)
            *failureReason = reason;
        return false;
    };

    if (!IsEnabled())
        return fail("暗黑词条功能未启用。");

    auto runeWordItr = m_runeWords.find(runeWordEntry);
    if (runeWordItr == m_runeWords.end())
        return fail("符文之语配置不存在或未加载。");

    CustomRuneWordApplication application;
    return BuildApplication(item, runeWordItr->second, application, failureReason);
}

bool CustomRuneWordMgr::Apply(Item& item, uint32 runeWordEntry, Player& player,
                              CustomRuneWordApplication* application) const
{
    auto runeWordItr = m_runeWords.find(runeWordEntry);
    if (runeWordItr == m_runeWords.end())
        return false;

    CustomRuneWordApplication preparedApplication;
    std::string failureReason;
    if (!BuildApplication(item, runeWordItr->second, preparedApplication, &failureReason))
        return false;

    if (runeWordItr->second.resultItemId)
    {
        ItemPrototype const* resultItemPrototype = sObjectMgr.GetItemPrototype(runeWordItr->second.resultItemId);
        if (!resultItemPrototype)
            return false;

        resultItemPrototype->Discovered = true;
        ClearRuneWordReplacementEnchantments(item, player);
        if (!item.ChangeEntry(resultItemPrototype))
            return false;

        ClearRuneWordReplacementEnchantments(item, player);
        ResetItemTemplateFields(item, *resultItemPrototype);
    }

    uint32 nextSlotIndex = 0;
    for (uint32 enchantmentId : preparedApplication.enchantmentIds)
    {
        while (nextSlotIndex < MAX_CUSTOM_PROP_SLOTS &&
               item.GetEnchantmentId(EnchantmentSlot(PROP_ENCHANTMENT_SLOT_0 + nextSlotIndex)))
            ++nextSlotIndex;

        if (nextSlotIndex >= MAX_CUSTOM_PROP_SLOTS)
            return false;

        EnchantmentSlot const propSlot = EnchantmentSlot(PROP_ENCHANTMENT_SLOT_0 + nextSlotIndex);
        player.ApplyEnchantment(&item, propSlot, false);
        item.SetEnchantment(propSlot, enchantmentId, 0, 0, player.GetObjectGuid());
        player.ApplyEnchantment(&item, propSlot, true);
        preparedApplication.slotIndexes.push_back(nextSlotIndex);
        ++nextSlotIndex;
    }

    TryApplyGeneratedReplacementAffixes(item, player, preparedApplication);

    item.SetState(ITEM_CHANGED, &player);

    if (application)
        *application = std::move(preparedApplication);
    return true;
}
