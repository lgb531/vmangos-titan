/*
 * Copyright (C) 2005-2026 MaNGOS <http://getmangos.com/>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include "CustomItemAffixMgr.h"

#include "Database/DatabaseEnv.h"
#include "DBCEnums.h"
#include "DBCStores.h"
#include "Item.h"
#include "ItemPrototype.h"
#include "Log.h"
#include "ProgressBar.h"
#include "SharedDefines.h"
#include "SpellAuraDefines.h"
#include "SpellMgr.h"
#include "Utilities/Random.h"
#include "World.h"

#include <algorithm>
#include <memory>
#include <utility>

namespace
{
    constexpr uint32 MAX_DIABLO_AFFIX_LEVEL = 1000;
    constexpr uint32 MAX_STANDARD_ROLLED_BUDGET = 300;
    constexpr uint32 MAX_SELECTION_ATTEMPTS = 3;

    bool IsSupportedDiabloAffixAura(uint32 aura)
    {
        if (aura < SPELL_AURA_DIABLO_ARMOR_MASTERY)
            return true;

        // 旧 V15 193/194 分别是护甲掌握和双武器掌握，本轮不启用。
        // 195 是 MF/幸运掉落概率，本轮接入 LootMgr 做最小可验证实现。
        return aura == SPELL_AURA_DIABLO_MAGIC_FIND;
    }

    bool HasUnsupportedAura(SpellEntry const& spellEntry)
    {
        for (uint32 aura : spellEntry.EffectApplyAuraName)
        {
            if (aura >= TOTAL_AURAS || !IsSupportedDiabloAffixAura(aura))
                return true;
        }

        return false;
    }

    uint32 GetAffixListWeight(std::vector<CustomItemAffixEntry> const& affixes)
    {
        uint32 totalWeight = 0;
        for (CustomItemAffixEntry const& affix : affixes)
            totalWeight += affix.weight;
        return totalWeight;
    }
}

CustomItemAffixMgr& CustomItemAffixMgr::Instance()
{
    static CustomItemAffixMgr instance;
    return instance;
}

bool CustomItemAffixMgr::IsEnabled() const
{
    return sWorld.getConfig(CONFIG_BOOL_DIABLO_AFFIX_ENABLE);
}

void CustomItemAffixMgr::LoadFromDB()
{
    m_affixesByCategory.clear();
    m_affixesById.clear();
    m_loadedEntryCount = 0;

    if (!IsEnabled())
    {
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, ">> Diablo item affixes are disabled by configuration.");
        return;
    }

    std::unique_ptr<QueryResult> result = WorldDatabase.Query(
        "SELECT ench, level, category, weight, info FROM ll_item_enchantment_template ORDER BY category, level, ench");

    if (!result)
    {
        sLog.Out(LOG_DBERROR, LOG_LVL_MINIMAL,
                 ">> Loaded 0 Diablo item affixes. DB table `ll_item_enchantment_template` is empty or missing.");
        return;
    }

    uint32 invalidDataCount = 0;
    uint32 missingDbcCount = 0;
    uint32 invalidEnchantmentCount = 0;
    uint32 missingSpellCount = 0;
    uint32 unsupportedAuraCount = 0;
    uint32 outOfRangeCount = 0;
    BarGoLink bar(result->GetRowCount());

    do
    {
        Field* fields = result->Fetch();
        bar.step();

        CustomItemAffixEntry affix;
        affix.enchantmentId = fields[0].GetUInt32();
        affix.level = fields[1].GetUInt32();
        affix.category = fields[2].GetUInt32();
        affix.weight = fields[3].GetUInt32();
        affix.description = fields[4].GetCppString();

        if (!affix.enchantmentId || !affix.level || !affix.category || !affix.weight)
        {
            ++invalidDataCount;
            continue;
        }

        // 1000 以上档位仍保留在数据库中，留给后续特殊物品或符文系统使用。
        if (affix.level > MAX_DIABLO_AFFIX_LEVEL)
        {
            ++outOfRangeCount;
            continue;
        }

        SpellItemEnchantmentEntry const* enchantment = sSpellItemEnchantmentStore.LookupEntry(affix.enchantmentId);
        if (!enchantment)
        {
            ++missingDbcCount;
            continue;
        }

        bool hasEquipSpell = false;
        bool invalidEnchantment = false;
        bool missingSpell = false;
        bool unsupportedAura = false;

        for (uint32 effectIndex = 0; effectIndex < 3; ++effectIndex)
        {
            if (enchantment->type[effectIndex] == ITEM_ENCHANTMENT_TYPE_NONE)
                continue;

            if (enchantment->type[effectIndex] != ITEM_ENCHANTMENT_TYPE_EQUIP_SPELL ||
                !enchantment->spellid[effectIndex])
            {
                invalidEnchantment = true;
                break;
            }

            hasEquipSpell = true;
            SpellEntry const* spellEntry = sSpellMgr.GetSpellEntry(enchantment->spellid[effectIndex]);
            if (!spellEntry)
            {
                missingSpell = true;
                break;
            }

            if (HasUnsupportedAura(*spellEntry))
            {
                unsupportedAura = true;
                break;
            }
        }

        if (!hasEquipSpell || invalidEnchantment)
        {
            ++invalidEnchantmentCount;
            continue;
        }
        if (missingSpell)
        {
            ++missingSpellCount;
            continue;
        }
        if (unsupportedAura)
        {
            ++unsupportedAuraCount;
            continue;
        }

        m_affixesById.emplace(affix.enchantmentId, affix);
        m_affixesByCategory[affix.category][affix.level].push_back(std::move(affix));
        ++m_loadedEntryCount;
    }
    while (result->NextRow());

    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, "");
    sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
             ">> Loaded %u Diablo item affixes in %u categories (excluded: invalid data %u, missing DBC %u, "
             "invalid enchantment %u, missing spell %u, unsupported aura %u, level above %u %u).",
             m_loadedEntryCount, GetLoadedCategoryCount(), invalidDataCount, missingDbcCount,
             invalidEnchantmentCount, missingSpellCount, unsupportedAuraCount,
             MAX_DIABLO_AFFIX_LEVEL, outOfRangeCount);
}

bool CustomItemAffixMgr::CanGenerateFor(ItemPrototype const& itemPrototype) const
{
    if (!IsEnabled() || m_affixesByCategory.empty())
        return false;

    if (itemPrototype.Class != ITEM_CLASS_WEAPON && itemPrototype.Class != ITEM_CLASS_ARMOR)
        return false;

    if (itemPrototype.Quality < ITEM_QUALITY_NORMAL || itemPrototype.Quality > ITEM_QUALITY_LEGENDARY)
        return false;

    return itemPrototype.InventoryType != INVTYPE_NON_EQUIP && itemPrototype.GetMaxStackSize() == 1;
}

CustomItemAffixMgr::CategoryWeights CustomItemAffixMgr::BuildCategoryWeights(ItemPrototype const& itemPrototype) const
{
    CategoryWeights weights;
    auto setWeight = [&weights](uint32 category, uint32 weight)
    {
        if (weight)
            weights[category] = weight;
        else
            weights.erase(category);
    };

    // V15 的所有装备类型都保留耐力和特殊功能两类基础概率。
    setWeight(1, 100);
    setWeight(16, 5);

    if (itemPrototype.Class == ITEM_CLASS_ARMOR)
    {
        auto setGeneralArmorWeights = [&setWeight]()
        {
            setWeight(2, 100);
            setWeight(3, 100);
            setWeight(4, 100);
            setWeight(5, 75);
            setWeight(6, 60);
            setWeight(7, 30);
            setWeight(8, 20);
            setWeight(9, 60);
            setWeight(10, 20);
            setWeight(11, 60);
            setWeight(12, 20);
            setWeight(13, 20);
        };

        if (itemPrototype.SubClass >= ITEM_SUBCLASS_ARMOR_LEATHER &&
            itemPrototype.SubClass <= ITEM_SUBCLASS_ARMOR_PLATE)
        {
            setWeight(2, itemPrototype.SubClass * 25);
            setWeight(3, 100 - itemPrototype.SubClass * 25);
            setWeight(4, 50);
            setWeight(5, 50);
            setWeight(6, 60);
            setWeight(7, uint32(30.0 - double(itemPrototype.SubClass) * 7.5));
            setWeight(8, 20);
            setWeight(9, 5);
            setWeight(10, 2);
            setWeight(11, 5);
            setWeight(12, 20);
            setWeight(13, 20);
        }
        else if (itemPrototype.SubClass == ITEM_SUBCLASS_ARMOR_CLOTH)
        {
            bool const isClothArmorSlot = itemPrototype.InventoryType == INVTYPE_HEAD ||
                                          (itemPrototype.InventoryType >= INVTYPE_SHOULDERS &&
                                           itemPrototype.InventoryType <= INVTYPE_HANDS);
            if (isClothArmorSlot)
            {
                setWeight(2, 15);
                setWeight(3, 15);
                setWeight(4, 100);
                setWeight(5, 75);
                setWeight(6, 5);
                setWeight(7, 5);
                setWeight(8, 2);
                setWeight(9, 60);
                setWeight(10, 20);
                setWeight(11, 60);
                setWeight(12, 5);
                setWeight(13, 30);
            }
            else if (itemPrototype.InventoryType == INVTYPE_CLOAK)
            {
                setGeneralArmorWeights();
                setWeight(14, 5);
            }
        }
        else if (itemPrototype.SubClass == ITEM_SUBCLASS_ARMOR_MISC)
        {
            if (itemPrototype.InventoryType == INVTYPE_NECK ||
                itemPrototype.InventoryType == INVTYPE_FINGER ||
                itemPrototype.InventoryType == INVTYPE_TRINKET)
            {
                setGeneralArmorWeights();
                setWeight(14, 5);
            }
            else if (itemPrototype.InventoryType == INVTYPE_HOLDABLE)
            {
                setWeight(2, 15);
                setWeight(3, 15);
                setWeight(4, 100);
                setWeight(5, 75);
                setWeight(6, 5);
                setWeight(7, 5);
                setWeight(8, 2);
                setWeight(9, 60);
                setWeight(10, 20);
                setWeight(11, 60);
                setWeight(12, 10);
                setWeight(13, 10);
            }
        }
        else if (itemPrototype.SubClass == ITEM_SUBCLASS_ARMOR_SHIELD)
        {
            setGeneralArmorWeights();
            setWeight(12, 300);
            setWeight(13, 200);
        }
    }
    else if (itemPrototype.Class == ITEM_CLASS_WEAPON)
    {
        setWeight(14, 5);

        auto setPhysicalWeaponWeights = [&setWeight]()
        {
            setWeight(2, 100);
            setWeight(3, 100);
            setWeight(4, 25);
            setWeight(5, 15);
            setWeight(6, 60);
            setWeight(7, 30);
            setWeight(8, 20);
            setWeight(9, 5);
            setWeight(10, 2);
            setWeight(11, 5);
            setWeight(12, 30);
            setWeight(13, 10);
        };

        auto setMixedWeaponWeights = [&setWeight]()
        {
            setWeight(2, 100);
            setWeight(3, 100);
            setWeight(4, 100);
            setWeight(5, 75);
            setWeight(6, 60);
            setWeight(7, 30);
            setWeight(8, 20);
            setWeight(9, 60);
            setWeight(10, 20);
            setWeight(11, 60);
            setWeight(12, 20);
            setWeight(13, 20);
        };

        auto setCasterWeaponWeights = [&setWeight]()
        {
            setWeight(2, 15);
            setWeight(3, 15);
            setWeight(4, 100);
            setWeight(5, 75);
            setWeight(6, 5);
            setWeight(7, 5);
            setWeight(8, 2);
            setWeight(9, 60);
            setWeight(10, 20);
            setWeight(11, 60);
            setWeight(12, 10);
            setWeight(13, 30);
        };

        switch (itemPrototype.SubClass)
        {
            case ITEM_SUBCLASS_WEAPON_AXE:
            case ITEM_SUBCLASS_WEAPON_AXE2:
            case ITEM_SUBCLASS_WEAPON_BOW:
            case ITEM_SUBCLASS_WEAPON_GUN:
            case ITEM_SUBCLASS_WEAPON_MACE2:
            case ITEM_SUBCLASS_WEAPON_POLEARM:
            case ITEM_SUBCLASS_WEAPON_SWORD2:
            case ITEM_SUBCLASS_WEAPON_EXOTIC:
            case ITEM_SUBCLASS_WEAPON_EXOTIC2:
            case ITEM_SUBCLASS_WEAPON_FIST:
            case ITEM_SUBCLASS_WEAPON_MISC:
            case ITEM_SUBCLASS_WEAPON_THROWN:
            case ITEM_SUBCLASS_WEAPON_SPEAR:
            case ITEM_SUBCLASS_WEAPON_CROSSBOW:
                setPhysicalWeaponWeights();
                break;
            case ITEM_SUBCLASS_WEAPON_MACE:
            case ITEM_SUBCLASS_WEAPON_SWORD:
            case ITEM_SUBCLASS_WEAPON_DAGGER:
                setMixedWeaponWeights();
                break;
            case ITEM_SUBCLASS_WEAPON_STAFF:
            case ITEM_SUBCLASS_WEAPON_WAND:
                setCasterWeaponWeights();
                break;
            default:
                break;
        }
    }

    return weights;
}

uint32 CustomItemAffixMgr::SelectWeightedCategory(CategoryWeights const& categoryWeights,
                                                   std::unordered_set<uint32> const& usedCategories) const
{
    uint32 totalWeight = 0;
    for (auto const& categoryWeight : categoryWeights)
    {
        if (usedCategories.find(categoryWeight.first) == usedCategories.end())
            totalWeight += categoryWeight.second;
    }

    if (!totalWeight)
        return 0;

    uint32 const roll = urand(0, totalWeight - 1);
    uint32 cumulativeWeight = 0;
    for (auto const& categoryWeight : categoryWeights)
    {
        if (usedCategories.find(categoryWeight.first) != usedCategories.end())
            continue;

        cumulativeWeight += categoryWeight.second;
        if (roll < cumulativeWeight)
            return categoryWeight.first;
    }

    return 0;
}

CustomItemAffixEntry const* CustomItemAffixMgr::SelectWeightedAffix(AffixList const& affixes) const
{
    uint32 const totalWeight = GetAffixListWeight(affixes);
    if (!totalWeight)
        return nullptr;

    uint32 const roll = urand(0, totalWeight - 1);
    uint32 cumulativeWeight = 0;
    for (CustomItemAffixEntry const& affix : affixes)
    {
        cumulativeWeight += affix.weight;
        if (roll < cumulativeWeight)
            return &affix;
    }

    return nullptr;
}

CustomItemAffixEntry const* CustomItemAffixMgr::SelectAffixFromCategory(uint32 category, uint32 level) const
{
    auto const categoryItr = m_affixesByCategory.find(category);
    if (categoryItr == m_affixesByCategory.end())
        return nullptr;

    LevelStore const& levels = categoryItr->second;
    auto const exactItr = levels.find(level);
    if (exactItr != levels.end())
        return SelectWeightedAffix(exactItr->second);

    // 精确档缺失时，按 V15 规则只收集最近三个实际存在的低档。
    std::vector<AffixList const*> fallbackPools;
    uint32 totalWeight = 0;
    auto itr = levels.lower_bound(level);
    while (itr != levels.begin() && fallbackPools.size() < 3)
    {
        --itr;
        fallbackPools.push_back(&itr->second);
        totalWeight += GetAffixListWeight(itr->second);
    }

    if (!totalWeight)
        return nullptr;

    uint32 const roll = urand(0, totalWeight - 1);
    uint32 cumulativeWeight = 0;
    for (AffixList const* pool : fallbackPools)
    {
        cumulativeWeight += GetAffixListWeight(*pool);
        if (roll < cumulativeWeight)
            return SelectWeightedAffix(*pool);
    }

    return nullptr;
}

CustomItemAffixEntry const* CustomItemAffixMgr::SelectAffix(
    uint32 level, CategoryWeights const& categoryWeights,
    std::unordered_set<uint32> const& usedCategories) const
{
    if (!level || level > MAX_DIABLO_AFFIX_LEVEL)
        return nullptr;

    for (uint32 attempt = 0; attempt < MAX_SELECTION_ATTEMPTS; ++attempt)
    {
        uint32 const category = SelectWeightedCategory(categoryWeights, usedCategories);
        if (!category)
            return nullptr;

        if (CustomItemAffixEntry const* affix = SelectAffixFromCategory(category, level))
            return affix;
    }

    return nullptr;
}

uint32 CustomItemAffixMgr::GetConfiguredAffixCount(uint32 quality) const
{
    switch (quality)
    {
        case ITEM_QUALITY_NORMAL:
            return sWorld.getConfig(CONFIG_UINT32_DIABLO_AFFIX_NORMAL_COUNT);
        case ITEM_QUALITY_UNCOMMON:
        {
            uint32 const maxCount = sWorld.getConfig(CONFIG_UINT32_DIABLO_AFFIX_UNCOMMON_MAX_COUNT);
            return maxCount ? urand(1, maxCount) : 0;
        }
        case ITEM_QUALITY_RARE:
        {
            uint32 const maxCount = sWorld.getConfig(CONFIG_UINT32_DIABLO_AFFIX_RARE_MAX_COUNT);
            return maxCount ? urand(std::min<uint32>(2, maxCount), maxCount) : 0;
        }
        case ITEM_QUALITY_EPIC:
            return sWorld.getConfig(CONFIG_UINT32_DIABLO_AFFIX_EPIC_COUNT);
        case ITEM_QUALITY_LEGENDARY:
            return sWorld.getConfig(CONFIG_UINT32_DIABLO_AFFIX_LEGENDARY_COUNT);
        default:
            return 0;
    }
}

uint32 CustomItemAffixMgr::GetBaseBudget(ItemPrototype const& itemPrototype) const
{
    float multiplier = 0.0f;
    switch (itemPrototype.Quality)
    {
        case ITEM_QUALITY_NORMAL:    multiplier = 1.5f; break;
        case ITEM_QUALITY_UNCOMMON:  multiplier = 1.4f; break;
        case ITEM_QUALITY_RARE:      multiplier = 0.9f; break;
        case ITEM_QUALITY_EPIC:      multiplier = 1.1f; break;
        case ITEM_QUALITY_LEGENDARY: multiplier = 1.0f; break;
        default: return 0;
    }

    if (itemPrototype.Class == ITEM_CLASS_WEAPON)
    {
        switch (itemPrototype.SubClass)
        {
            case ITEM_SUBCLASS_WEAPON_AXE2:
            case ITEM_SUBCLASS_WEAPON_MACE2:
            case ITEM_SUBCLASS_WEAPON_POLEARM:
            case ITEM_SUBCLASS_WEAPON_SWORD2:
            case ITEM_SUBCLASS_WEAPON_STAFF:
            case ITEM_SUBCLASS_WEAPON_EXOTIC2:
            case ITEM_SUBCLASS_WEAPON_SPEAR:
                multiplier *= 1.5f;
                break;
            default:
                break;
        }

        if (itemPrototype.InventoryType == INVTYPE_WEAPONOFFHAND)
            multiplier *= 0.75f;
    }

    if (itemPrototype.Quality <= ITEM_QUALITY_RARE && itemPrototype.ItemLevel < 40)
        multiplier *= float(79 - itemPrototype.ItemLevel) / 45.0f;

    return uint32(float(itemPrototype.ItemLevel) * multiplier);
}

uint32 CustomItemAffixMgr::RollBudget(ItemPrototype const& itemPrototype) const
{
    uint32 const baseBudget = GetBaseBudget(itemPrototype);
    if (!baseBudget)
        return 0;

    uint32 const exceptionalRoll = urand(0, 10000);
    float upperMultiplier = 1.0f;
    if (exceptionalRoll <= 99)
        upperMultiplier = 2.0f;
    else if (exceptionalRoll < 500)
        upperMultiplier = 1.5f;

    float minimumRatio = 0.0f;
    switch (itemPrototype.Quality)
    {
        case ITEM_QUALITY_UNCOMMON:  minimumRatio = 0.01f; break;
        case ITEM_QUALITY_RARE:      minimumRatio = 0.25f; break;
        case ITEM_QUALITY_EPIC:      minimumRatio = 0.40f; break;
        case ITEM_QUALITY_LEGENDARY: minimumRatio = 0.10f; break;
        default: break;
    }

    uint32 const upperBudget = std::max<uint32>(1, uint32(float(baseBudget) * upperMultiplier));
    uint32 const minimumBudget = uint32(float(baseBudget) * minimumRatio);
    uint32 const rolledBudget = std::max(urand(1, upperBudget), minimumBudget);
    return std::min(rolledBudget, MAX_STANDARD_ROLLED_BUDGET);
}

uint32 CustomItemAffixMgr::ScaleBudget(uint32 rolledBudget, uint32 quality, uint32 affixCount) const
{
    float multiplier = 0.0f;
    switch (quality)
    {
        case ITEM_QUALITY_NORMAL:
            multiplier = 1.0f;
            break;
        case ITEM_QUALITY_UNCOMMON:
            multiplier = affixCount <= 1 ? 1.5f : 2.0f;
            break;
        case ITEM_QUALITY_RARE:
            multiplier = affixCount <= 2 ? 3.0f : (affixCount == 3 ? 3.5f : 4.0f);
            break;
        case ITEM_QUALITY_EPIC:
            multiplier = 3.0f;
            break;
        case ITEM_QUALITY_LEGENDARY:
            multiplier = 4.0f;
            break;
        default:
            return 0;
    }

    return uint32(float(rolledBudget) * multiplier);
}

CustomItemAffixResult CustomItemAffixMgr::GenerateAffixes(ItemPrototype const& itemPrototype) const
{
    if (!CanGenerateFor(itemPrototype))
        return {};

    uint32 const requestedCount = GetConfiguredAffixCount(itemPrototype.Quality);
    return GenerateAffixes(itemPrototype, RollBudget(itemPrototype), requestedCount);
}

CustomItemAffixResult CustomItemAffixMgr::GenerateAffixes(
    ItemPrototype const& itemPrototype, uint32 rolledBudget, uint32 requestedCount) const
{
    CustomItemAffixResult result;
    if (!CanGenerateFor(itemPrototype) || !rolledBudget || !requestedCount || requestedCount > 4)
        return result;

    result.requestedCount = requestedCount;
    result.rolledBudget = std::min(rolledBudget, MAX_STANDARD_ROLLED_BUDGET);
    result.totalBudget = ScaleBudget(result.rolledBudget, itemPrototype.Quality, result.requestedCount);
    if (!result.totalBudget)
        return result;

    // V15 默认配置能保证总预算不少于词条数；这里同时保护管理员的自定义配置。
    result.totalBudget = std::max(result.totalBudget, result.requestedCount);

    CategoryWeights const categoryWeights = BuildCategoryWeights(itemPrototype);
    std::unordered_set<uint32> usedCategories;
    uint32 remainingBudget = result.totalBudget;

    for (uint32 index = 0; index < result.requestedCount; ++index)
    {
        uint32 const remainingAffixes = result.requestedCount - index;
        uint32 affixBudget = remainingBudget;
        if (remainingAffixes > 1)
        {
            uint32 const maxBudget = remainingBudget - remainingAffixes + 1;
            affixBudget = urand(1, maxBudget);
        }
        remainingBudget -= affixBudget;

        CustomItemAffixEntry const* affix = SelectAffix(affixBudget, categoryWeights, usedCategories);
        if (!affix)
            continue;

        result.affixes.push_back(*affix);
        usedCategories.insert(affix->category);
    }

    return result;
}

bool CustomItemAffixMgr::ApplyAffixes(Item& item, CustomItemAffixResult const& result) const
{
    if (!item.GetProto() || !CanGenerateFor(*item.GetProto()) || item.IsEquipped() || !result.rolledBudget ||
        result.affixes.empty() || result.affixes.size() > 4)
        return false;

    for (uint32 slotIndex = 0; slotIndex < 4; ++slotIndex)
    {
        uint32 enchantmentId = 0;
        if (slotIndex < result.affixes.size())
            enchantmentId = result.affixes[slotIndex].enchantmentId;

        item.SetEnchantment(EnchantmentSlot(PROP_ENCHANTMENT_SLOT_0 + slotIndex), enchantmentId, 0, 0);
    }

    // 与旧 V15 一致：基础预算作为物品实例元数据保存，实际词条仍位于附魔槽 3-6。
    // 不能调用 SetItemRandomProperties()，该函数会按原版 DBC 随机属性覆盖词条槽。
    item.SetInt32Value(ITEM_FIELD_RANDOM_PROPERTIES_ID, int32(result.rolledBudget));
    item.SetState(ITEM_CHANGED, item.GetOwner());

    return true;
}

bool CustomItemAffixMgr::IsSupportedEquipSpellEnchantment(uint32 enchantmentId, std::string* failureReason) const
{
    auto fail = [failureReason](char const* reason) -> bool
    {
        if (failureReason)
            *failureReason = reason;
        return false;
    };

    if (!enchantmentId)
        return fail("附魔 ID 不能为空。");

    SpellItemEnchantmentEntry const* enchantment = sSpellItemEnchantmentStore.LookupEntry(enchantmentId);
    if (!enchantment)
        return fail("客户端和服务端 DBC 中不存在这个附魔 ID。");

    bool hasEquipSpell = false;
    for (uint32 effectIndex = 0; effectIndex < 3; ++effectIndex)
    {
        if (enchantment->type[effectIndex] == ITEM_ENCHANTMENT_TYPE_NONE)
            continue;

        if (enchantment->type[effectIndex] != ITEM_ENCHANTMENT_TYPE_EQUIP_SPELL ||
            !enchantment->spellid[effectIndex])
            return fail("该附魔不是纯装备法术附魔，不能写入暗黑技能附魔槽。");

        hasEquipSpell = true;
        SpellEntry const* spellEntry = sSpellMgr.GetSpellEntry(enchantment->spellid[effectIndex]);
        if (!spellEntry)
            return fail("该附魔引用的 spell_template 缺失。");

        if (HasUnsupportedAura(*spellEntry))
            return fail("该附魔引用了当前核心不支持的 aura。");
    }

    if (!hasEquipSpell)
        return fail("该附魔没有装备法术效果。");

    if (failureReason)
        failureReason->clear();
    return true;
}

bool CustomItemAffixMgr::HasCustomEnchantmentSlot(Item const& item, uint32 enchantmentId)
{
    if (!enchantmentId)
        return false;

    for (uint32 slotIndex = 0; slotIndex < 4; ++slotIndex)
    {
        if (item.GetEnchantmentId(EnchantmentSlot(PROP_ENCHANTMENT_SLOT_0 + slotIndex)) == enchantmentId)
            return true;
    }

    return false;
}

bool CustomItemAffixMgr::FindFirstEmptyCustomEnchantmentSlot(Item const& item, EnchantmentSlot& slot,
                                                            uint32* slotIndex)
{
    for (uint32 index = 0; index < 4; ++index)
    {
        EnchantmentSlot const candidate = EnchantmentSlot(PROP_ENCHANTMENT_SLOT_0 + index);
        if (!item.GetEnchantmentId(candidate))
        {
            slot = candidate;
            if (slotIndex)
                *slotIndex = index;
            return true;
        }
    }

    return false;
}

bool CustomItemAffixMgr::TryGetRerollMode(uint32 spellId, uint32 castItemId, uint32 miscValue,
                                          CustomItemAffixRerollMode& mode)
{
    struct RerollBinding
    {
        uint32 miscValue;
        uint32 spellId;
        uint32 itemId;
        CustomItemAffixRerollMode mode;
    };

    static RerollBinding const bindings[] =
    {
        { 1, 51001, 42101, CustomItemAffixRerollMode::UNCOMMON_RANDOM },
        { 2, 51002, 42102, CustomItemAffixRerollMode::UNCOMMON_FIXED },
        { 3, 51003, 42103, CustomItemAffixRerollMode::UNCOMMON_GUARANTEED },
        { 4, 51004, 42104, CustomItemAffixRerollMode::RARE_RANDOM },
        { 5, 51005, 42105, CustomItemAffixRerollMode::RARE_FIXED },
        { 6, 51006, 42106, CustomItemAffixRerollMode::RARE_GUARANTEED },
        { 7, 51007, 42107, CustomItemAffixRerollMode::RANDOM },
        { 8, 51008, 42108, CustomItemAffixRerollMode::FIXED },
        { 9, 51009, 42109, CustomItemAffixRerollMode::GUARANTEED },
    };

    for (RerollBinding const& binding : bindings)
    {
        if (miscValue != binding.miscValue)
            continue;
        if (spellId != binding.spellId || castItemId != binding.itemId)
            return false;
        mode = binding.mode;
        return true;
    }

    return false;
}

namespace
{
    bool IsRandomRerollMode(CustomItemAffixRerollMode mode)
    {
        return mode == CustomItemAffixRerollMode::UNCOMMON_RANDOM ||
               mode == CustomItemAffixRerollMode::RARE_RANDOM ||
               mode == CustomItemAffixRerollMode::RANDOM;
    }

    bool IsFixedRerollMode(CustomItemAffixRerollMode mode)
    {
        return mode == CustomItemAffixRerollMode::UNCOMMON_FIXED ||
               mode == CustomItemAffixRerollMode::RARE_FIXED ||
               mode == CustomItemAffixRerollMode::FIXED;
    }

    bool IsGuaranteedRerollMode(CustomItemAffixRerollMode mode)
    {
        return mode == CustomItemAffixRerollMode::UNCOMMON_GUARANTEED ||
               mode == CustomItemAffixRerollMode::RARE_GUARANTEED ||
               mode == CustomItemAffixRerollMode::GUARANTEED;
    }

    bool DoesRerollModeMatchQuality(CustomItemAffixRerollMode mode, uint32 quality)
    {
        switch (mode)
        {
            case CustomItemAffixRerollMode::UNCOMMON_RANDOM:
            case CustomItemAffixRerollMode::UNCOMMON_FIXED:
            case CustomItemAffixRerollMode::UNCOMMON_GUARANTEED:
                return quality == ITEM_QUALITY_UNCOMMON;
            case CustomItemAffixRerollMode::RARE_RANDOM:
            case CustomItemAffixRerollMode::RARE_FIXED:
            case CustomItemAffixRerollMode::RARE_GUARANTEED:
                return quality == ITEM_QUALITY_RARE;
            case CustomItemAffixRerollMode::RANDOM:
                // 史诗普通重置兼容传说；固定/保底仅史诗。
                return quality == ITEM_QUALITY_EPIC || quality == ITEM_QUALITY_LEGENDARY;
            case CustomItemAffixRerollMode::FIXED:
            case CustomItemAffixRerollMode::GUARANTEED:
                return quality == ITEM_QUALITY_EPIC;
            default:
                return false;
        }
    }
}

bool CustomItemAffixMgr::HasCustomAffixes(Item const& item) const
{
    for (uint32 slotIndex = 0; slotIndex < 4; ++slotIndex)
    {
        uint32 const enchantmentId = item.GetEnchantmentId(
            EnchantmentSlot(PROP_ENCHANTMENT_SLOT_0 + slotIndex));
        if (enchantmentId && m_affixesById.find(enchantmentId) != m_affixesById.end())
            return true;
    }

    return false;
}

uint32 CustomItemAffixMgr::GetItemRolledBudget(Item const& item) const
{
    if (!item.GetProto() || !HasCustomAffixes(item))
        return 0;

    int32 const storedBudget = item.GetItemRandomPropertyId();
    if (storedBudget > 0 && storedBudget <= int32(MAX_STANDARD_ROLLED_BUDGET))
        return uint32(storedBudget);

    // 兼容本功能上线前已经生成但 random_property_id 为 0 的暗黑物品。
    uint32 totalAffixLevel = 0;
    for (uint32 slotIndex = 0; slotIndex < 4; ++slotIndex)
    {
        uint32 const enchantmentId = item.GetEnchantmentId(
            EnchantmentSlot(PROP_ENCHANTMENT_SLOT_0 + slotIndex));
        auto const affixItr = m_affixesById.find(enchantmentId);
        if (affixItr != m_affixesById.end())
            totalAffixLevel += affixItr->second.level;
    }

    if (!totalAffixLevel)
        return 0;

    // 历史物品反推：用 ScaleBudget 的近似反比。史诗/传说仍用整数 scale；
    // 优秀/精良用常见词条数对应的倍率，避免固定/保底模式预算为 0。
    uint32 const requestedCount = GetConfiguredAffixCount(item.GetProto()->Quality);
    float scale = 1.0f;
    switch (item.GetProto()->Quality)
    {
        case ITEM_QUALITY_UNCOMMON:
            scale = requestedCount <= 1 ? 1.5f : 2.0f;
            break;
        case ITEM_QUALITY_RARE:
            scale = requestedCount <= 2 ? 3.0f : (requestedCount == 3 ? 3.5f : 4.0f);
            break;
        case ITEM_QUALITY_EPIC:
            scale = 3.0f;
            break;
        case ITEM_QUALITY_LEGENDARY:
            scale = 4.0f;
            break;
        default:
            break;
    }

    if (scale < 1.0f)
        scale = 1.0f;

    return std::min(uint32((float(totalAffixLevel) + scale - 1.0f) / scale), MAX_STANDARD_ROLLED_BUDGET);
}

bool CustomItemAffixMgr::CanReroll(Item const& item, CustomItemAffixRerollMode mode) const
{
    ItemPrototype const* itemPrototype = item.GetProto();
    if (!itemPrototype || !CanGenerateFor(*itemPrototype) || item.IsEquipped() || !HasCustomAffixes(item))
        return false;

    if (!DoesRerollModeMatchQuality(mode, itemPrototype->Quality))
        return false;

    // 固定/保底需要可读出原预算；随机模式允许预算为 0 的历史物品直接重 roll。
    if (!IsRandomRerollMode(mode) && !GetItemRolledBudget(item))
        return false;

    uint32 const requestedCount = GetConfiguredAffixCount(itemPrototype->Quality);
    return requestedCount > 0 && requestedCount <= 4;
}

bool CustomItemAffixMgr::RerollAffixes(Item& item, CustomItemAffixRerollMode mode,
                                       CustomItemAffixResult* appliedResult) const
{
    if (!CanReroll(item, mode))
        return false;

    ItemPrototype const& itemPrototype = *item.GetProto();
    uint32 const oldBudget = GetItemRolledBudget(item);
    uint32 rolledBudget = RollBudget(itemPrototype);

    if (IsFixedRerollMode(mode))
        rolledBudget = oldBudget;
    else if (IsGuaranteedRerollMode(mode))
    {
        uint32 const newlyRolledBudget = rolledBudget;
        rolledBudget = std::max(oldBudget, newlyRolledBudget);
        if (newlyRolledBudget <= oldBudget && rolledBudget < MAX_STANDARD_ROLLED_BUDGET && urand(0, 1))
            ++rolledBudget;
    }

    uint32 const requestedCount = GetConfiguredAffixCount(itemPrototype.Quality);
    CustomItemAffixResult result = GenerateAffixes(itemPrototype, rolledBudget, requestedCount);
    if (result.affixes.size() != result.requestedCount || !ApplyAffixes(item, result))
        return false;

    if (appliedResult)
        *appliedResult = std::move(result);
    return true;
}

bool CustomItemAffixMgr::CanAddAffix(Item const& item) const
{
    ItemPrototype const* itemPrototype = item.GetProto();
    if (!itemPrototype || !CanGenerateFor(*itemPrototype) || item.IsEquipped())
        return false;

    EnchantmentSlot emptySlot = PROP_ENCHANTMENT_SLOT_0;
    return FindFirstEmptyCustomEnchantmentSlot(item, emptySlot);
}

bool CustomItemAffixMgr::AddAffix(Item& item, CustomItemAffixResult* appliedResult) const
{
    if (!CanAddAffix(item))
        return false;

    ItemPrototype const& itemPrototype = *item.GetProto();
    EnchantmentSlot targetSlot = PROP_ENCHANTMENT_SLOT_0;
    uint32 targetSlotIndex = 0;
    if (!FindFirstEmptyCustomEnchantmentSlot(item, targetSlot, &targetSlotIndex))
        return false;

    std::unordered_set<uint32> usedCategories;
    uint32 existingAffixCount = 0;
    for (uint32 slotIndex = 0; slotIndex < 4; ++slotIndex)
    {
        uint32 const enchantmentId = item.GetEnchantmentId(
            EnchantmentSlot(PROP_ENCHANTMENT_SLOT_0 + slotIndex));
        if (!enchantmentId)
            continue;

        ++existingAffixCount;
        auto const affixItr = m_affixesById.find(enchantmentId);
        if (affixItr != m_affixesById.end())
            usedCategories.insert(affixItr->second.category);
    }

    if (existingAffixCount >= 4)
        return false;

    uint32 const configuredCount = std::max<uint32>(1, GetConfiguredAffixCount(itemPrototype.Quality));
    uint32 const targetAffixCount = std::min<uint32>(4, std::max(configuredCount, existingAffixCount + 1));
    uint32 const rolledBudget = RollBudget(itemPrototype);
    uint32 const totalBudget = ScaleBudget(rolledBudget, itemPrototype.Quality, targetAffixCount);
    if (!rolledBudget || !totalBudget)
        return false;

    uint32 const affixBudget = std::max<uint32>(1, totalBudget / targetAffixCount);
    CategoryWeights const categoryWeights = BuildCategoryWeights(itemPrototype);
    CustomItemAffixEntry const* affix = SelectAffix(affixBudget, categoryWeights, usedCategories);
    if (!affix)
    {
        usedCategories.clear();
        affix = SelectAffix(affixBudget, categoryWeights, usedCategories);
    }
    if (!affix)
        return false;

    item.SetEnchantment(targetSlot, affix->enchantmentId, 0, 0);
    uint32 const previousBudget = GetItemRolledBudget(item);
    item.SetInt32Value(ITEM_FIELD_RANDOM_PROPERTIES_ID, int32(std::max(previousBudget, rolledBudget)));
    item.SetState(ITEM_CHANGED, item.GetOwner());

    if (appliedResult)
    {
        appliedResult->rolledBudget = rolledBudget;
        appliedResult->totalBudget = totalBudget;
        appliedResult->requestedCount = targetAffixCount;
        appliedResult->affixes.clear();
        appliedResult->affixes.push_back(*affix);
    }

    return true;
}
