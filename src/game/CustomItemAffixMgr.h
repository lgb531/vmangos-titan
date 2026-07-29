/*
 * Copyright (C) 2005-2026 MaNGOS <http://getmangos.com/>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef _CUSTOM_ITEM_AFFIX_MGR_H
#define _CUSTOM_ITEM_AFFIX_MGR_H

#include "Common.h"
#include "ItemDefines.h"

#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Item;
struct ItemPrototype;

struct CustomItemAffixEntry
{
    uint32 enchantmentId = 0;
    uint32 level = 0;
    uint32 category = 0;
    uint32 weight = 0;
    std::string description;
};

struct CustomItemAffixResult
{
    uint32 rolledBudget = 0;
    uint32 totalBudget = 0;
    uint32 requestedCount = 0;
    std::vector<CustomItemAffixEntry> affixes;
};

// EffectMiscValue 与旧 V15 一致：1-3 优秀、4-6 精良、7-9 史诗。
enum class CustomItemAffixRerollMode : uint8
{
    UNCOMMON_RANDOM = 1,
    UNCOMMON_FIXED = 2,
    UNCOMMON_GUARANTEED = 3,
    RARE_RANDOM = 4,
    RARE_FIXED = 5,
    RARE_GUARANTEED = 6,
    RANDOM = 7,       // 史诗随机（兼容旧命名）
    FIXED = 8,        // 史诗固定
    GUARANTEED = 9,   // 史诗保底
};

class CustomItemAffixMgr
{
    public:
        static CustomItemAffixMgr& Instance();

        void LoadFromDB();

        bool IsEnabled() const;
        bool CanGenerateFor(ItemPrototype const& itemPrototype) const;
        CustomItemAffixResult GenerateAffixes(ItemPrototype const& itemPrototype) const;
        bool ApplyAffixes(Item& item, CustomItemAffixResult const& result) const;

        static bool TryGetRerollMode(uint32 spellId, uint32 castItemId, uint32 miscValue,
                                     CustomItemAffixRerollMode& mode);
        bool CanReroll(Item const& item, CustomItemAffixRerollMode mode) const;
        bool RerollAffixes(Item& item, CustomItemAffixRerollMode mode,
                           CustomItemAffixResult* appliedResult = nullptr) const;
        bool CanAddAffix(Item const& item) const;
        bool AddAffix(Item& item, CustomItemAffixResult* appliedResult = nullptr) const;
        uint32 GetItemRolledBudget(Item const& item) const;
        static bool HasCustomEnchantmentSlot(Item const& item, uint32 enchantmentId);
        static bool FindFirstEmptyCustomEnchantmentSlot(Item const& item, EnchantmentSlot& slot,
                                                        uint32* slotIndex = nullptr);
        bool IsSupportedEquipSpellEnchantment(uint32 enchantmentId, std::string* failureReason = nullptr) const;

        uint32 GetLoadedEntryCount() const { return m_loadedEntryCount; }
        uint32 GetLoadedCategoryCount() const { return uint32(m_affixesByCategory.size()); }

    private:
        using AffixList = std::vector<CustomItemAffixEntry>;
        using LevelStore = std::map<uint32, AffixList>;
        using CategoryStore = std::map<uint32, LevelStore>;
        using CategoryWeights = std::map<uint32, uint32>;

        CustomItemAffixMgr() = default;

        CategoryWeights BuildCategoryWeights(ItemPrototype const& itemPrototype) const;
        CustomItemAffixEntry const* SelectAffix(uint32 level, CategoryWeights const& categoryWeights,
                                                std::unordered_set<uint32> const& usedCategories) const;
        CustomItemAffixEntry const* SelectAffixFromCategory(uint32 category, uint32 level) const;
        CustomItemAffixEntry const* SelectWeightedAffix(AffixList const& affixes) const;
        uint32 SelectWeightedCategory(CategoryWeights const& categoryWeights,
                                      std::unordered_set<uint32> const& usedCategories) const;

        uint32 GetConfiguredAffixCount(uint32 quality) const;
        uint32 GetBaseBudget(ItemPrototype const& itemPrototype) const;
        uint32 RollBudget(ItemPrototype const& itemPrototype) const;
        uint32 ScaleBudget(uint32 rolledBudget, uint32 quality, uint32 affixCount) const;
        CustomItemAffixResult GenerateAffixes(ItemPrototype const& itemPrototype, uint32 rolledBudget,
                                              uint32 requestedCount) const;
        bool HasCustomAffixes(Item const& item) const;

        CategoryStore m_affixesByCategory;
        std::unordered_map<uint32, CustomItemAffixEntry> m_affixesById;
        uint32 m_loadedEntryCount = 0;
};

#define sCustomItemAffixMgr CustomItemAffixMgr::Instance()

#endif
