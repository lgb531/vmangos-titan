/*
 * Copyright (C) 2005-2026 MaNGOS <http://getmangos.com/>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef _CUSTOM_RUNE_WORD_MGR_H
#define _CUSTOM_RUNE_WORD_MGR_H

#include "Common.h"
#include "ItemDefines.h"

#include <array>
#include <string>
#include <unordered_map>
#include <vector>

class Item;
class Player;

struct CustomRuneWordApplication
{
    uint32 runeWordEntry = 0;
    uint32 originalItemId = 0;
    uint32 resultItemId = 0;
    std::vector<uint32> enchantmentIds;
    std::vector<uint32> slotIndexes;
};

class CustomRuneWordMgr
{
    public:
        static CustomRuneWordMgr& Instance();

        void LoadFromDB();

        bool IsEnabled() const;
        bool CanApply(Item const& item, uint32 runeWordEntry, std::string* failureReason = nullptr) const;
        bool Apply(Item& item, uint32 runeWordEntry, Player& player,
                   CustomRuneWordApplication* application = nullptr) const;

        uint32 GetLoadedEntryCount() const { return m_loadedEntryCount; }
        uint32 GetLoadedPoolOptionCount() const { return m_loadedPoolOptionCount; }

    private:
        struct RuneWordTemplate
        {
            uint32 entry = 0;
            uint32 resultItemId = 0;
            uint32 itemMinLevel = 0;
            uint32 itemClass = 0;
            uint32 subclassMask = 0;
            uint32 inventoryMask = 0;
            std::array<int32, 3> enchantRefs = {};
        };

        struct RuneWordEnchantOption
        {
            uint32 enchantmentId = 0;
            uint32 weight = 0;
        };

        using EnchantPool = std::vector<RuneWordEnchantOption>;

        CustomRuneWordMgr() = default;

        bool ValidateTarget(Item const& item, RuneWordTemplate const& runeWord,
                            std::string* failureReason) const;
        bool BuildApplication(Item const& item, RuneWordTemplate const& runeWord,
                              CustomRuneWordApplication& application,
                              std::string* failureReason) const;
        bool SelectPoolEnchantment(EnchantPool const& pool, Item const& item,
                                   std::vector<uint32> const& alreadySelected,
                                   uint32& enchantmentId, bool ignoreExistingItemEnchantments) const;
        bool IsSupportedRuneWordEnchantment(uint32 enchantmentId,
                                            std::string* failureReason = nullptr) const;

        std::unordered_map<uint32, RuneWordTemplate> m_runeWords;
        std::unordered_map<uint32, EnchantPool> m_enchantPools;
        uint32 m_loadedEntryCount = 0;
        uint32 m_loadedPoolOptionCount = 0;
};

#define sCustomRuneWordMgr CustomRuneWordMgr::Instance()

#endif
