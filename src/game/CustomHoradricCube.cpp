/*
 * Copyright (C) 2005-2026 MaNGOS <http://getmangos.com/>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include "CustomHoradricCube.h"

#include "CustomHardcore.h"
#include "CustomTitanShard.h"
#include "GossipDef.h"
#include "ItemDefines.h"
#include "Item.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Opcodes.h"
#include "Packets/Item.h"
#include "Player.h"
#include "SharedDefines.h"
#include "SpellMgr.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <algorithm>
#include <memory>
#include <sstream>

namespace CustomHoradricCube
{
    namespace
    {
        constexpr uint32 HORADRIC_CUBE_GOSSIP_SENDER = HORADRIC_CUBE_ITEM_ENTRY;
        constexpr uint32 SPELL_ENGINEERING_EVERLOOK_TRANSPORTER = 23442;
        constexpr uint32 SPELL_ENGINEERING_GADGETZAN_TRANSPORTER = 23453;
        constexpr uint32 SPELL_ELUNE_BLESSING = 26393;

        enum HoradricCubeAction : uint32
        {
            ACTION_HEARTH_HOME = 1,
            ACTION_OPEN_CITY_MENU = 2,
            ACTION_OPEN_INFO_MENU = 3,
            ACTION_CLOSE = 4,
            ACTION_BACK_TO_MAIN = 5,
            ACTION_INFO_LINE = 6,
            ACTION_OPEN_RUNE_WORD_VENDOR = 7,
            ACTION_OPEN_MISC_VENDOR = 8,
            ACTION_OPEN_RECIPE_MENU = 9,
            ACTION_RECIPE_EPIC_REROLL_TO_FIXED = 10,
            ACTION_RECIPE_EPIC_FIXED_TO_GUARANTEED = 11,
            ACTION_RECIPE_UNCOMMON_REROLL_TO_FIXED = 12,
            ACTION_RECIPE_UNCOMMON_FIXED_TO_GUARANTEED = 13,
            ACTION_RECIPE_RARE_REROLL_TO_FIXED = 14,
            ACTION_RECIPE_RARE_FIXED_TO_GUARANTEED = 15,
            ACTION_OPEN_HARDCORE_MENU = 16,
            ACTION_ENABLE_HARDCORE_CONFIRM = 17,
            ACTION_OPEN_TITAN_SHARD_MENU = 18,
            ACTION_TITAN_SHARD_INFO_LINE = 19,
            ACTION_HARDCORE_INFO_LINE = 20,
            ACTION_CITY_COOLDOWN_INFO_LINE = 21,

            ACTION_TELEPORT_ORGRIMMAR = 100,
            ACTION_TELEPORT_UNDERCITY = 101,
            ACTION_TELEPORT_THUNDER_BLUFF = 102,
            ACTION_TELEPORT_STORMWIND = 110,
            ACTION_TELEPORT_IRONFORGE = 111,
            ACTION_TELEPORT_DARNASSUS = 112,
        };

        struct HoradricTeleportDestination
        {
            uint32 action;
            uint32 spellEntry;
            Team team;
            char const* name;
            uint32 mapId;
            float x;
            float y;
            float z;
            float orientation;
        };

        struct HoradricVendorItem
        {
            uint32 itemEntry;
            uint32 shopType;
        };

        struct HoradricRecipe
        {
            uint32 action;
            char const* menuText;
            uint32 reagentItem;
            uint32 reagentCount;
            uint32 resultItem;
            uint32 resultCount;
        };

        HoradricVendorItem const* GetVendorItems(size_t& count)
        {
            static HoradricVendorItem const vendorItems[] =
            {
                { 42201, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42202, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42203, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42204, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42205, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42206, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42207, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42208, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42209, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42210, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42211, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42212, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42213, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42214, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42215, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42216, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42217, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42218, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42219, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42220, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42221, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42222, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42223, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42224, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42225, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42226, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42227, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42228, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42229, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42230, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42231, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42232, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42233, HORADRIC_CUBE_VENDOR_RUNE_WORDS },
                { 42101, HORADRIC_CUBE_VENDOR_MISC },
                { 42102, HORADRIC_CUBE_VENDOR_MISC },
                { 42103, HORADRIC_CUBE_VENDOR_MISC },
                { 42104, HORADRIC_CUBE_VENDOR_MISC },
                { 42105, HORADRIC_CUBE_VENDOR_MISC },
                { 42106, HORADRIC_CUBE_VENDOR_MISC },
                { 42107, HORADRIC_CUBE_VENDOR_MISC },
                { 42108, HORADRIC_CUBE_VENDOR_MISC },
                { 42109, HORADRIC_CUBE_VENDOR_MISC },
                { 42131, HORADRIC_CUBE_VENDOR_MISC },
                { 42132, HORADRIC_CUBE_VENDOR_MISC },
                { 42133, HORADRIC_CUBE_VENDOR_MISC },
                { 42134, HORADRIC_CUBE_VENDOR_MISC },
                { 42135, HORADRIC_CUBE_VENDOR_MISC },
                { 42136, HORADRIC_CUBE_VENDOR_MISC },
                { 42119, HORADRIC_CUBE_VENDOR_MISC },
                { 42113, HORADRIC_CUBE_VENDOR_MISC },
                { 42122, HORADRIC_CUBE_VENDOR_MISC },
                { 42123, HORADRIC_CUBE_VENDOR_MISC },
                { 42124, HORADRIC_CUBE_VENDOR_MISC },
                { 42144, HORADRIC_CUBE_VENDOR_MISC },
                { 42145, HORADRIC_CUBE_VENDOR_MISC },
                { 42146, HORADRIC_CUBE_VENDOR_MISC },
                { 42061, HORADRIC_CUBE_VENDOR_MISC },
                { 42062, HORADRIC_CUBE_VENDOR_MISC },
                { 42063, HORADRIC_CUBE_VENDOR_MISC },
                { 42064, HORADRIC_CUBE_VENDOR_MISC },
                { 42065, HORADRIC_CUBE_VENDOR_MISC },
                { 42066, HORADRIC_CUBE_VENDOR_MISC },
                { 42067, HORADRIC_CUBE_VENDOR_MISC },
                { 42068, HORADRIC_CUBE_VENDOR_MISC },
                // P1/P2：MF 指环、汲取血泉 + 已迁精品装备抽样。方块仅做预览目录，获取走掉落和后续商人系统。
                { 40164, HORADRIC_CUBE_VENDOR_MISC },
                { 40396, HORADRIC_CUBE_VENDOR_MISC },
                { 42001, HORADRIC_CUBE_VENDOR_MISC },
                { 40024, HORADRIC_CUBE_VENDOR_MISC },
                { 40025, HORADRIC_CUBE_VENDOR_MISC },
                { 40052, HORADRIC_CUBE_VENDOR_MISC },
                { 40053, HORADRIC_CUBE_VENDOR_MISC },
                { 40058, HORADRIC_CUBE_VENDOR_MISC },
                { 40059, HORADRIC_CUBE_VENDOR_MISC },
                { 40061, HORADRIC_CUBE_VENDOR_MISC },
                { 40809, HORADRIC_CUBE_VENDOR_MISC },
                { 40810, HORADRIC_CUBE_VENDOR_MISC },
                { 40067, HORADRIC_CUBE_VENDOR_MISC },
                { 40165, HORADRIC_CUBE_VENDOR_MISC },
                // P1 续：暗金护甲抽样
                { 40001, HORADRIC_CUBE_VENDOR_MISC },
                { 40002, HORADRIC_CUBE_VENDOR_MISC },
                { 40004, HORADRIC_CUBE_VENDOR_MISC },
                { 40005, HORADRIC_CUBE_VENDOR_MISC },
                { 40007, HORADRIC_CUBE_VENDOR_MISC },
                { 40008, HORADRIC_CUBE_VENDOR_MISC },
                { 40014, HORADRIC_CUBE_VENDOR_MISC },
                { 40015, HORADRIC_CUBE_VENDOR_MISC },
                { 40016, HORADRIC_CUBE_VENDOR_MISC },
                { 40042, HORADRIC_CUBE_VENDOR_MISC },
                { 40045, HORADRIC_CUBE_VENDOR_MISC },
                { 40117, HORADRIC_CUBE_VENDOR_MISC },
                { 40119, HORADRIC_CUBE_VENDOR_MISC },
                { 40120, HORADRIC_CUBE_VENDOR_MISC },
                // P1 再续：护甲+武器抽样 20 件
                { 40003, HORADRIC_CUBE_VENDOR_MISC },
                { 40366, HORADRIC_CUBE_VENDOR_MISC },
                { 40392, HORADRIC_CUBE_VENDOR_MISC },
                { 40010, HORADRIC_CUBE_VENDOR_MISC },
                { 40019, HORADRIC_CUBE_VENDOR_MISC },
                { 40320, HORADRIC_CUBE_VENDOR_MISC },
                { 40331, HORADRIC_CUBE_VENDOR_MISC },
                { 40365, HORADRIC_CUBE_VENDOR_MISC },
                { 40082, HORADRIC_CUBE_VENDOR_MISC },
                { 40142, HORADRIC_CUBE_VENDOR_MISC },
                { 40348, HORADRIC_CUBE_VENDOR_MISC },
                { 40056, HORADRIC_CUBE_VENDOR_MISC },
                { 40022, HORADRIC_CUBE_VENDOR_MISC },
                { 40156, HORADRIC_CUBE_VENDOR_MISC },
                { 40088, HORADRIC_CUBE_VENDOR_MISC },
                { 40261, HORADRIC_CUBE_VENDOR_MISC },
                { 40251, HORADRIC_CUBE_VENDOR_MISC },
                { 40204, HORADRIC_CUBE_VENDOR_MISC },
                { 40253, HORADRIC_CUBE_VENDOR_MISC },
                { 40263, HORADRIC_CUBE_VENDOR_MISC },
            };

            count = sizeof(vendorItems) / sizeof(vendorItems[0]);
            return vendorItems;
        }

        HoradricRecipe const* GetRecipes(size_t& count)
        {
            static HoradricRecipe const recipes[] =
            {
                { ACTION_RECIPE_UNCOMMON_REROLL_TO_FIXED, "3 个优秀重置符文 -> 1 个优秀固定重置符文", 42101, 3, 42102, 1 },
                { ACTION_RECIPE_UNCOMMON_FIXED_TO_GUARANTEED, "3 个优秀固定重置符文 -> 1 个优秀保底重置符文", 42102, 3, 42103, 1 },
                { ACTION_RECIPE_RARE_REROLL_TO_FIXED, "3 个精良重置符文 -> 1 个精良固定重置符文", 42104, 3, 42105, 1 },
                { ACTION_RECIPE_RARE_FIXED_TO_GUARANTEED, "3 个精良固定重置符文 -> 1 个精良保底重置符文", 42105, 3, 42106, 1 },
                { ACTION_RECIPE_EPIC_REROLL_TO_FIXED, "3 个史诗重置符文 -> 1 个史诗固定重置符文", 42107, 3, 42108, 1 },
                { ACTION_RECIPE_EPIC_FIXED_TO_GUARANTEED, "3 个史诗固定重置符文 -> 1 个史诗保底重置符文", 42108, 3, 42109, 1 },
            };

            count = sizeof(recipes) / sizeof(recipes[0]);
            return recipes;
        }

        bool ShopIncludes(uint32 selectedShopType, uint32 itemShopType)
        {
            return selectedShopType == HORADRIC_CUBE_VENDOR_ALL || selectedShopType == itemShopType;
        }

        bool IsItemVisibleToPlayer(Player const& player, ItemPrototype const& itemPrototype)
        {
            if (player.IsGameMaster())
                return true;

            if ((itemPrototype.AllowableClass & player.GetClassMask()) == 0 &&
                itemPrototype.Bonding == BIND_WHEN_PICKED_UP)
                return false;

            if ((itemPrototype.AllowableRace & player.GetRaceMask()) == 0)
                return false;

            return true;
        }

        bool IsHoradricCubeCarriedByPlayer(Player const& player, Item const* item)
        {
            if (!IsHoradricCubeItem(item))
                return false;

            uint16 const itemPos = item->GetPos();
            return Player::IsInventoryPos(itemPos) || Player::IsEquipmentPos(itemPos);
        }

        void SendBuyFailed(Player& player, ObjectGuid cubeGuid, uint32 itemEntry, BuyResult result)
        {
            auto packet = std::make_unique<WorldPackets::Item::BuyFailed>();
            packet->vendorGuid = cubeGuid;
            packet->itemEntry = itemEntry;
            packet->reason = result;
            player.GetSession()->SendPacket(std::move(packet));
        }

        bool FindVendorItem(Player const& player, uint32 itemEntry, uint32 selectedShopType,
                            ItemPrototype const*& itemPrototype, uint32& clientSlot)
        {
            itemPrototype = nullptr;
            clientSlot = 0;

            size_t vendorItemCount = 0;
            HoradricVendorItem const* vendorItems = GetVendorItems(vendorItemCount);

            uint32 visibleSlot = 0;
            for (size_t i = 0; i < vendorItemCount; ++i)
            {
                HoradricVendorItem const& vendorItem = vendorItems[i];
                if (!ShopIncludes(selectedShopType, vendorItem.shopType))
                    continue;

                ItemPrototype const* proto = sObjectMgr.GetItemPrototype(vendorItem.itemEntry);
                if (!proto || !IsItemVisibleToPlayer(player, *proto))
                    continue;

                ++visibleSlot;
                if (vendorItem.itemEntry != itemEntry)
                    continue;

                itemPrototype = proto;
                clientSlot = visibleSlot;
                return true;
            }

            return false;
        }

        uint32 GetShopTypeForItem(uint32 itemEntry)
        {
            size_t vendorItemCount = 0;
            HoradricVendorItem const* vendorItems = GetVendorItems(vendorItemCount);

            for (size_t i = 0; i < vendorItemCount; ++i)
            {
                if (vendorItems[i].itemEntry == itemEntry)
                    return vendorItems[i].shopType;
            }

            return HORADRIC_CUBE_VENDOR_ALL;
        }

        HoradricRecipe const* FindRecipe(uint32 action)
        {
            size_t recipeCount = 0;
            HoradricRecipe const* recipes = GetRecipes(recipeCount);

            for (size_t i = 0; i < recipeCount; ++i)
            {
                if (recipes[i].action == action)
                    return &recipes[i];
            }

            return nullptr;
        }

        HoradricTeleportDestination const* GetTeleportDestinations(size_t& count)
        {
            static HoradricTeleportDestination const destinations[] =
            {
                { ACTION_TELEPORT_ORGRIMMAR, HORADRIC_CUBE_TELEPORT_ORGRIMMAR_SPELL_ENTRY, HORDE, "奥格瑞玛", MAP_KALIMDOR, 1437.0f, -4421.0f, 25.24f, 1.65f },
                { ACTION_TELEPORT_UNDERCITY, HORADRIC_CUBE_TELEPORT_UNDERCITY_SPELL_ENTRY, HORDE, "幽暗城", MAP_EASTERN_KINGDOMS, 1822.0999f, 238.638855f, 60.694809f, 0.0f },
                { ACTION_TELEPORT_THUNDER_BLUFF, HORADRIC_CUBE_TELEPORT_THUNDER_BLUFF_SPELL_ENTRY, HORDE, "雷霆崖", MAP_KALIMDOR, -1272.703735f, 116.886490f, 131.016861f, 0.0f },
                { ACTION_TELEPORT_STORMWIND, HORADRIC_CUBE_TELEPORT_STORMWIND_SPELL_ENTRY, ALLIANCE, "暴风城", MAP_EASTERN_KINGDOMS, -8828.231445f, 627.927490f, 94.055664f, 0.0f },
                { ACTION_TELEPORT_IRONFORGE, HORADRIC_CUBE_TELEPORT_IRONFORGE_SPELL_ENTRY, ALLIANCE, "铁炉堡", MAP_EASTERN_KINGDOMS, -4917.0f, -955.0f, 502.0f, 0.0f },
                { ACTION_TELEPORT_DARNASSUS, HORADRIC_CUBE_TELEPORT_DARNASSUS_SPELL_ENTRY, ALLIANCE, "达纳苏斯", MAP_KALIMDOR, 9962.712891f, 2280.142822f, 1341.394409f, 0.0f },
            };

            count = sizeof(destinations) / sizeof(destinations[0]);
            return destinations;
        }

        HoradricTeleportDestination const* FindDestination(uint32 action)
        {
            size_t count = 0;
            HoradricTeleportDestination const* destinations = GetTeleportDestinations(count);

            for (size_t i = 0; i < count; ++i)
            {
                if (destinations[i].action == action)
                    return &destinations[i];
            }

            return nullptr;
        }

        HoradricTeleportDestination const* FindDestinationBySpell(uint32 spellEntry)
        {
            size_t count = 0;
            HoradricTeleportDestination const* destinations = GetTeleportDestinations(count);

            for (size_t i = 0; i < count; ++i)
            {
                if (destinations[i].spellEntry == spellEntry)
                    return &destinations[i];
            }

            return nullptr;
        }

        void SendCurrentMenu(Player& player, ObjectGuid cubeGuid)
        {
            player.PlayerTalkClass->SendGossipMenu(DEFAULT_GOSSIP_MESSAGE, cubeGuid);
        }

        void AddBackAndCloseItems(Player& player)
        {
            GossipMenu& menu = player.PlayerTalkClass->GetGossipMenu();
            menu.AddMenuItem(GOSSIP_ICON_CHAT, "返回上级", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_BACK_TO_MAIN);
            menu.AddMenuItem(GOSSIP_ICON_CHAT, "关闭方块", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_CLOSE);
        }

        std::string FormatCooldown(Milliseconds remaining)
        {
            uint64 totalSeconds = uint64((remaining.count() + 999) / 1000);
            uint64 const minutes = totalSeconds / 60;
            uint64 const seconds = totalSeconds % 60;

            std::ostringstream text;
            if (minutes)
                text << minutes << "分" << seconds << "秒";
            else
                text << seconds << "秒";
            return text.str();
        }

        Milliseconds GetCityTeleportCooldownRemaining(Player const& player)
        {
            size_t count = 0;
            HoradricTeleportDestination const* destinations = GetTeleportDestinations(count);

            Milliseconds remaining(0);
            for (size_t i = 0; i < count; ++i)
            {
                SpellEntry const* spellEntry = sSpellMgr.GetSpellEntry(destinations[i].spellEntry);
                remaining = std::max(remaining, player.GetSpellCooldownRemaining(spellEntry));
            }

            return remaining;
        }

        void OpenCityMenu(Player& player, ObjectGuid cubeGuid)
        {
            player.PlayerTalkClass->ClearMenus();
            GossipMenu& menu = player.PlayerTalkClass->GetGossipMenu();

            Milliseconds const remaining = GetCityTeleportCooldownRemaining(player);
            if (remaining.count() > 0)
            {
                std::string cooldownText = "主城传送冷却剩余：" + FormatCooldown(remaining);
                menu.AddMenuItem(GOSSIP_ICON_CHAT, cooldownText.c_str(), HORADRIC_CUBE_GOSSIP_SENDER, ACTION_CITY_COOLDOWN_INFO_LINE);
            }

            if (player.GetTeam() == HORDE)
            {
                menu.AddMenuItem(GOSSIP_ICON_TAXI, "奥格瑞玛", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_TELEPORT_ORGRIMMAR);
                menu.AddMenuItem(GOSSIP_ICON_TAXI, "幽暗城", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_TELEPORT_UNDERCITY);
                menu.AddMenuItem(GOSSIP_ICON_TAXI, "雷霆崖", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_TELEPORT_THUNDER_BLUFF);
            }
            else
            {
                menu.AddMenuItem(GOSSIP_ICON_TAXI, "暴风城", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_TELEPORT_STORMWIND);
                menu.AddMenuItem(GOSSIP_ICON_TAXI, "铁炉堡", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_TELEPORT_IRONFORGE);
                menu.AddMenuItem(GOSSIP_ICON_TAXI, "达纳苏斯", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_TELEPORT_DARNASSUS);
            }

            AddBackAndCloseItems(player);
            SendCurrentMenu(player, cubeGuid);
        }

        void OpenRecipeMenu(Player& player, ObjectGuid cubeGuid)
        {
            if (CustomHardcore::BlockIfFallen(player, CustomHardcore::ActionBlock::GENERIC))
                return;

            player.PlayerTalkClass->ClearMenus();
            GossipMenu& menu = player.PlayerTalkClass->GetGossipMenu();

            size_t recipeCount = 0;
            HoradricRecipe const* recipes = GetRecipes(recipeCount);

            for (size_t i = 0; i < recipeCount; ++i)
                menu.AddMenuItem(GOSSIP_ICON_INTERACT_1, recipes[i].menuText, HORADRIC_CUBE_GOSSIP_SENDER, recipes[i].action);

            menu.AddMenuItem(GOSSIP_ICON_CHAT, "说明：支持优秀/精良/史诗洗词条符文同品质升级。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_INFO_LINE);

            AddBackAndCloseItems(player);
            SendCurrentMenu(player, cubeGuid);
        }

        void OpenInfoMenu(Player& player, ObjectGuid cubeGuid)
        {
            player.PlayerTalkClass->ClearMenus();
            GossipMenu& menu = player.PlayerTalkClass->GetGossipMenu();

            menu.AddMenuItem(GOSSIP_ICON_CHAT, "方块为唯一物品：出生自带，丢失后登录自动补发。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_INFO_LINE);
            menu.AddMenuItem(GOSSIP_ICON_CHAT, "回城沿用炉石读条，冷却 15 分钟；主城传送也需要读条。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_INFO_LINE);
            menu.AddMenuItem(GOSSIP_ICON_CHAT, "已开放：暗黑词条、绿/蓝/紫洗词条、符文之语、MF/幸运。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_INFO_LINE);
            menu.AddMenuItem(GOSSIP_ICON_CHAT, "已开放：回城、主城传送、暗黑目录预览、合成、开箱袋。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_INFO_LINE);
            menu.AddMenuItem(GOSSIP_ICON_CHAT, "后续预留：换衣/功能符文、挑战符文、正式掉落经济。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_INFO_LINE);

            AddBackAndCloseItems(player);
            SendCurrentMenu(player, cubeGuid);
        }

        void OpenTitanShardMenu(Player& player, ObjectGuid cubeGuid)
        {
            player.PlayerTalkClass->ClearMenus();
            GossipMenu& menu = player.PlayerTalkClass->GetGossipMenu();

            std::ostringstream balanceText;
            balanceText << "当前泰坦碎片：" << CustomTitanShard::GetBalance(player);
            menu.AddMenuItem(GOSSIP_ICON_CHAT, balanceText.str().c_str(), HORADRIC_CUBE_GOSSIP_SENDER, ACTION_TITAN_SHARD_INFO_LINE);

            if (!CustomTitanShard::IsEnabled())
                menu.AddMenuItem(GOSSIP_ICON_CHAT, "泰坦碎片系统当前未开启。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_TITAN_SHARD_INFO_LINE);

            menu.AddMenuItem(GOSSIP_ICON_CHAT, "任务：完成任务时按任务等级获得泰坦碎片牌子，右键使用后存入余额。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_TITAN_SHARD_INFO_LINE);
            menu.AddMenuItem(GOSSIP_ICON_CHAT, "泰坦采矿：采矿时有概率获得泰坦碎片。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_TITAN_SHARD_INFO_LINE);
            menu.AddMenuItem(GOSSIP_ICON_CHAT, "泰坦采药：采药时有概率获得泰坦碎片。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_TITAN_SHARD_INFO_LINE);
            menu.AddMenuItem(GOSSIP_ICON_CHAT, "泰坦剥皮：剥皮时有概率获得泰坦碎片。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_TITAN_SHARD_INFO_LINE);
            menu.AddMenuItem(GOSSIP_ICON_CHAT, "泰坦钓鱼：钓鱼时按钓获物价值获得泰坦碎片。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_TITAN_SHARD_INFO_LINE);
            menu.AddMenuItem(GOSSIP_ICON_CHAT, "泰坦制作：制作物品时按产出物品等级获得泰坦碎片。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_TITAN_SHARD_INFO_LINE);
            menu.AddMenuItem(GOSSIP_ICON_CHAT, "泰坦附魔：成功附魔或分解时获得泰坦碎片。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_TITAN_SHARD_INFO_LINE);
            menu.AddMenuItem(GOSSIP_ICON_CHAT, "泰坦开箱：打开宝箱获得物品时有概率获得泰坦碎片。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_TITAN_SHARD_INFO_LINE);
            menu.AddMenuItem(GOSSIP_ICON_CHAT, "泰坦碎片可在指定专业供应商处购买专业材料。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_TITAN_SHARD_INFO_LINE);

            AddBackAndCloseItems(player);
            SendCurrentMenu(player, cubeGuid);
        }

        void OpenHardcoreMenu(Player& player, ObjectGuid cubeGuid)
        {
            player.PlayerTalkClass->ClearMenus();
            GossipMenu& menu = player.PlayerTalkClass->GetGossipMenu();

            if (CustomHardcore::IsFallen(player))
            {
                menu.AddMenuItem(GOSSIP_ICON_CHAT, "钢铁之魂：已阵亡。不可复活，只能做聊天和会长转让等善后。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_HARDCORE_INFO_LINE);
            }
            else if (CustomHardcore::IsActive(player))
            {
                menu.AddMenuItem(GOSSIP_ICON_CHAT, "钢铁之魂：已开启。开启后不能关闭，满级也不解除。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_HARDCORE_INFO_LINE);
            }
            else
            {
                menu.AddMenuItem(GOSSIP_ICON_CHAT, "钢铁之魂：一命到底，死亡后不能复活。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_HARDCORE_INFO_LINE);
                menu.AddMenuItem(GOSSIP_ICON_CHAT, "开启条件：1 级且未获得经验。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_HARDCORE_INFO_LINE);
                menu.AddMenuItem(GOSSIP_ICON_CHAT, "开启地点：伊拉贡，奥尔加隆的使者。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_HARDCORE_INFO_LINE);
            }

            menu.AddMenuItem(GOSSIP_ICON_CHAT, "方块只提供说明，不能开启一命模式。", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_HARDCORE_INFO_LINE);
            AddBackAndCloseItems(player);
            SendCurrentMenu(player, cubeGuid);
        }

        bool ExecuteRecipe(Player& player, ObjectGuid cubeGuid, HoradricRecipe const& recipe)
        {
            if (CustomHardcore::BlockIfFallen(player, CustomHardcore::ActionBlock::GENERIC))
                return true;

            if (!player.IsAlive())
                return true;

            if (player.GetItemCount(recipe.reagentItem, false) < recipe.reagentCount)
            {
                player.GetSession()->SendNotification("材料不足：需要 %u 个物品 %u。", recipe.reagentCount, recipe.reagentItem);
                OpenRecipeMenu(player, cubeGuid);
                return true;
            }

            if (!sObjectMgr.GetItemPrototype(recipe.reagentItem) || !sObjectMgr.GetItemPrototype(recipe.resultItem))
            {
                player.GetSession()->SendNotification("赫拉迪克方块配方数据缺失，请联系管理员。");
                OpenRecipeMenu(player, cubeGuid);
                return true;
            }

            ItemPosCountVec destination;
            InventoryResult const storeResult = player.CanStoreNewItem(NULL_BAG, NULL_SLOT, destination,
                                                                       recipe.resultItem, recipe.resultCount);
            if (storeResult != EQUIP_ERR_OK)
            {
                player.SendEquipError(storeResult, nullptr, nullptr, 0, recipe.resultItem);
                OpenRecipeMenu(player, cubeGuid);
                return true;
            }

            player.DestroyItemCount(recipe.reagentItem, recipe.reagentCount, true);

            Item* resultItem = player.StoreNewItem(destination, recipe.resultItem, true);
            if (!resultItem)
            {
                player.SendEquipError(EQUIP_ERR_ITEM_NOT_FOUND, nullptr, nullptr, 0, recipe.resultItem);
                return true;
            }

            player.SendNewItem(resultItem, recipe.resultCount, true, false, false);
            player.GetSession()->SendNotification("赫拉迪克方块合成成功。");
            sLog.Out(LOG_BASIC, LOG_LVL_DETAIL,
                     "Horadric cube recipe succeeded for player %s: %u x%u -> %u x%u.",
                     player.GetName(), recipe.reagentItem, recipe.reagentCount,
                     recipe.resultItem, recipe.resultCount);

            OpenRecipeMenu(player, cubeGuid);
            return true;
        }

        void CastHearthHome(Player& player, ObjectGuid cubeGuid)
        {
            if (CustomHardcore::BlockIfFallen(player, CustomHardcore::ActionBlock::TELEPORT))
                return;

            Item* cube = player.GetItemByGuid(cubeGuid);
            if (!IsHoradricCubeCarriedByPlayer(player, cube))
            {
                player.GetSession()->SendNotification("赫拉迪克方块菜单已过期，请重新右键打开。");
                return;
            }

            if (player.IsTaxiFlying())
            {
                player.GetSession()->SendNotification("飞行途中不能使用赫拉迪克方块回城。");
                return;
            }

            if (!CanUseHearthOrTeleportItem(player, HORADRIC_CUBE_HEARTH_SPELL_ENTRY))
                return;

            player.PlayerTalkClass->CloseGossip();

            SpellCastResult const result = player.CastSpell(&player, HORADRIC_CUBE_HEARTH_SPELL_ENTRY, false, cube);
            if (result == SPELL_CAST_OK)
                sLog.Out(LOG_BASIC, LOG_LVL_DETAIL,
                         "Horadric cube hearth cast started for player %s.",
                         player.GetName());
        }

        bool CheckCityTeleport(Player& player, HoradricTeleportDestination const& destination)
        {
            if (CustomHardcore::BlockIfFallen(player, CustomHardcore::ActionBlock::TELEPORT))
                return false;

            if (player.GetTeam() != destination.team)
            {
                player.GetSession()->SendNotification("这个传送点暂时只对对应阵营开放。");
                return false;
            }

            if (player.IsTaxiFlying())
            {
                player.GetSession()->SendNotification("飞行途中不能使用赫拉迪克方块传送。");
                return false;
            }

            if (!CanUseHearthOrTeleportItem(player, destination.spellEntry))
                return false;

            return true;
        }

        void StartCityTeleport(Player& player, ObjectGuid cubeGuid, HoradricTeleportDestination const& destination)
        {
            Item* cube = player.GetItemByGuid(cubeGuid);
            if (!IsHoradricCubeCarriedByPlayer(player, cube))
            {
                player.GetSession()->SendNotification("赫拉迪克方块菜单已过期，请重新右键打开。");
                return;
            }

            if (!CheckCityTeleport(player, destination))
                return;

            Milliseconds const remaining = GetCityTeleportCooldownRemaining(player);
            if (remaining.count() > 0)
            {
                player.GetSession()->SendNotification("主城传送冷却剩余：%s。", FormatCooldown(remaining).c_str());
                OpenCityMenu(player, cubeGuid);
                return;
            }

            player.PlayerTalkClass->CloseGossip();

            SpellCastResult const result = player.CastSpell(&player, destination.spellEntry, false, cube);
            if (result == SPELL_CAST_OK)
                sLog.Out(LOG_BASIC, LOG_LVL_DETAIL,
                         "Horadric cube city teleport cast started for player %s to %s.",
                         player.GetName(), destination.name);
        }

        bool CompleteCityTeleport(Player& player, HoradricTeleportDestination const& destination)
        {
            if (!CheckCityTeleport(player, destination))
                return true;

            if (player.TeleportTo(destination.mapId, destination.x, destination.y, destination.z,
                                  destination.orientation, TELE_TO_SPELL))
            {
                sLog.Out(LOG_BASIC, LOG_LVL_DETAIL,
                         "Horadric cube city teleport succeeded for player %s to %s.",
                         player.GetName(), destination.name);
            }
            else
            {
                player.GetSession()->SendNotification("赫拉迪克方块传送到 %s 失败。", destination.name);
                sLog.Out(LOG_BASIC, LOG_LVL_ERROR,
                         "Horadric cube city teleport failed for player %s to %s.",
                         player.GetName(), destination.name);
            }

            return true;
        }
    }

    bool IsHoradricCubeSpell(uint32 spellEntry)
    {
        return spellEntry == HORADRIC_CUBE_SPELL_ENTRY || FindDestinationBySpell(spellEntry) != nullptr;
    }

    bool IsHoradricCityTeleportSpell(uint32 spellEntry)
    {
        return FindDestinationBySpell(spellEntry) != nullptr;
    }

    bool IsHearthOrTeleportItemSpell(uint32 spellEntry)
    {
        return spellEntry == HORADRIC_CUBE_HEARTH_SPELL_ENTRY ||
               spellEntry == SPELL_ENGINEERING_EVERLOOK_TRANSPORTER ||
               spellEntry == SPELL_ENGINEERING_GADGETZAN_TRANSPORTER ||
               IsHoradricCityTeleportSpell(spellEntry);
    }

    bool IsHoradricCubeItem(Item const* item)
    {
        return item && item->GetEntry() == HORADRIC_CUBE_ITEM_ENTRY;
    }

    bool IsHoradricCubeGuid(Player const& player, ObjectGuid cubeGuid)
    {
        return cubeGuid.IsItem() && IsHoradricCubeCarriedByPlayer(player, player.GetItemByGuid(cubeGuid));
    }

    bool IsBlockedByImmuneTeleportAura(Player const& player)
    {
        if (player.HasFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_IMMUNE))
            return true;

        uint32 const blockedAuras[] =
        {
            642,   // 圣盾术
            1020,  // 圣盾术
            498,   // 圣佑术
            5573,  // 圣佑术
            1022,  // 保护祝福
            5599,  // 保护祝福
            10278, // 保护祝福
            SPELL_ELUNE_BLESSING,
        };

        for (uint32 auraId : blockedAuras)
            if (player.HasAura(auraId))
                return true;

        return false;
    }

    bool CanUseHearthOrTeleportItem(Player& player, uint32 spellEntry, bool notify)
    {
        if (!IsHearthOrTeleportItemSpell(spellEntry))
            return true;

        if (IsHoradricCityTeleportSpell(spellEntry) && player.IsInCombat())
        {
            if (notify)
                if (WorldSession* session = player.GetSession())
                    session->SendNotification("战斗中不能使用赫拉迪克方块主城传送。");
            return false;
        }

        if (IsBlockedByImmuneTeleportAura(player))
        {
            if (notify)
                if (WorldSession* session = player.GetSession())
                    session->SendNotification("免疫护盾期间不能使用炉石或传送道具。");
            return false;
        }

        return true;
    }

    void SendHearthCooldownIcon(Player& player)
    {
        SpellEntry const* hearthSpell = sSpellMgr.GetSpellEntry(HORADRIC_CUBE_HEARTH_SPELL_ENTRY);
        Milliseconds remaining = player.GetSpellCooldownRemaining(hearthSpell);
        if (remaining.count() <= 0 || remaining == Milliseconds::max())
            remaining = Milliseconds(15 * MINUTE * IN_MILLISECONDS);

        player.SendSpellCooldown(HORADRIC_CUBE_SPELL_ENTRY, remaining, player.GetObjectGuid());
    }

    bool HandleSpellEffect(Player& player, Item* cube, uint32 spellEntry)
    {
        if (!IsHoradricCubeCarriedByPlayer(player, cube))
            return false;

        if (spellEntry == HORADRIC_CUBE_SPELL_ENTRY)
        {
            OpenMenu(player, cube->GetObjectGuid());
            sLog.Out(LOG_BASIC, LOG_LVL_DETAIL,
                     "Horadric cube menu opened for player %s, item %u, spell %u.",
                     player.GetName(), cube->GetEntry(), spellEntry);
            return true;
        }

        if (HoradricTeleportDestination const* destination = FindDestinationBySpell(spellEntry))
            return CompleteCityTeleport(player, *destination);

        return false;
    }

    void EnsurePlayerHasCube(Player& player)
    {
        uint32 const legacyTotal = player.GetItemCount(HORADRIC_CUBE_LEGACY_ITEM_ENTRY, true);
        if (legacyTotal)
        {
            player.DestroyItemCount(HORADRIC_CUBE_LEGACY_ITEM_ENTRY, legacyTotal, true, false);
            sLog.Out(LOG_BASIC, LOG_LVL_DETAIL,
                     "Horadric cube migration: destroyed %u legacy cube(s) for player %s.",
                     legacyTotal, player.GetName());
        }

        // bank + inventory + equipment，与 MaxCount 检查口径一致
        uint32 const total = player.GetItemCount(HORADRIC_CUBE_ITEM_ENTRY, true);
        if (total > 1)
        {
            uint32 const extra = total - 1;
            player.DestroyItemCount(HORADRIC_CUBE_ITEM_ENTRY, extra, true, false);
            sLog.Out(LOG_BASIC, LOG_LVL_DETAIL,
                     "Horadric cube uniqueness: destroyed %u extra cube(s) for player %s.",
                     extra, player.GetName());
        }

        if (player.GetItemCount(HORADRIC_CUBE_ITEM_ENTRY, true) >= 1)
            return;

        if (!sObjectMgr.GetItemPrototype(HORADRIC_CUBE_ITEM_ENTRY))
        {
            sLog.Out(LOG_BASIC, LOG_LVL_ERROR,
                     "Horadric cube item %u missing from item_template; cannot grant to %s.",
                     HORADRIC_CUBE_ITEM_ENTRY, player.GetName());
            return;
        }

        ItemPosCountVec dest;
        InventoryResult const res = player.CanStoreNewItem(NULL_BAG, NULL_SLOT, dest,
                                                           HORADRIC_CUBE_ITEM_ENTRY, 1);
        if (res != EQUIP_ERR_OK)
        {
            // 背包满：邮寄 1 个（唯一，邮件里也不该多份）
            player.SendEquipError(res, nullptr, nullptr, 0, HORADRIC_CUBE_ITEM_ENTRY);
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                     "Horadric cube grant deferred for %s: cannot store (err %u).",
                     player.GetName(), uint32(res));
            return;
        }

        Item* cube = player.StoreNewItem(dest, HORADRIC_CUBE_ITEM_ENTRY, true);
        if (!cube)
        {
            sLog.Out(LOG_BASIC, LOG_LVL_ERROR,
                     "Horadric cube StoreNewItem failed for player %s.", player.GetName());
            return;
        }

        player.SendNewItem(cube, 1, true, false, false);
            player.GetSession()->SendNotification("已获得赫拉迪克方块（唯一）。右键打开暗黑功能菜单。");
        sLog.Out(LOG_BASIC, LOG_LVL_DETAIL,
                 "Horadric cube granted to player %s.", player.GetName());
    }

    void OpenMenu(Player& player, ObjectGuid cubeGuid)
    {
        player.PlayerTalkClass->ClearMenus();
        GossipMenu& menu = player.PlayerTalkClass->GetGossipMenu();

        menu.AddMenuItem(GOSSIP_ICON_CHAT, "返回炉石绑定点", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_HEARTH_HOME);
        menu.AddMenuItem(GOSSIP_ICON_TAXI, "主城传送", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_OPEN_CITY_MENU);
        menu.AddMenuItem(GOSSIP_ICON_VENDOR, "符文之语预览", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_OPEN_RUNE_WORD_VENDOR);
        menu.AddMenuItem(GOSSIP_ICON_VENDOR, "暗黑目录预览", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_OPEN_MISC_VENDOR);
        menu.AddMenuItem(GOSSIP_ICON_INTERACT_1, "合成/转换", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_OPEN_RECIPE_MENU);
        menu.AddMenuItem(GOSSIP_ICON_CHAT, "泰坦碎片", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_OPEN_TITAN_SHARD_MENU);
        menu.AddMenuItem(GOSSIP_ICON_CHAT, "一命模式说明", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_OPEN_HARDCORE_MENU);
        menu.AddMenuItem(GOSSIP_ICON_CHAT, "暗黑功能说明", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_OPEN_INFO_MENU);
        menu.AddMenuItem(GOSSIP_ICON_CHAT, "关闭方块", HORADRIC_CUBE_GOSSIP_SENDER, ACTION_CLOSE);

        SendCurrentMenu(player, cubeGuid);
    }

    bool HandleGossipSelect(Player& player, ObjectGuid cubeGuid, uint32 sender, uint32 action)
    {
        Item* item = player.GetItemByGuid(cubeGuid);
        if (!IsHoradricCubeCarriedByPlayer(player, item))
            return false;

        if (sender != HORADRIC_CUBE_GOSSIP_SENDER)
        {
            player.PlayerTalkClass->CloseGossip();
            player.GetSession()->SendNotification("赫拉迪克方块菜单已过期，请重新右键打开。");
            return true;
        }

        if (HoradricTeleportDestination const* destination = FindDestination(action))
        {
            StartCityTeleport(player, cubeGuid, *destination);
            return true;
        }

        if (HoradricRecipe const* recipe = FindRecipe(action))
            return ExecuteRecipe(player, cubeGuid, *recipe);

        switch (action)
        {
            case ACTION_HEARTH_HOME:
                CastHearthHome(player, cubeGuid);
                return true;
            case ACTION_OPEN_CITY_MENU:
            case ACTION_CITY_COOLDOWN_INFO_LINE:
                OpenCityMenu(player, cubeGuid);
                return true;
            case ACTION_OPEN_RUNE_WORD_VENDOR:
                SendVendorList(player, cubeGuid, HORADRIC_CUBE_VENDOR_RUNE_WORDS);
                return true;
            case ACTION_OPEN_MISC_VENDOR:
                SendVendorList(player, cubeGuid, HORADRIC_CUBE_VENDOR_MISC);
                return true;
            case ACTION_OPEN_RECIPE_MENU:
                OpenRecipeMenu(player, cubeGuid);
                return true;
            case ACTION_OPEN_TITAN_SHARD_MENU:
            case ACTION_TITAN_SHARD_INFO_LINE:
                OpenTitanShardMenu(player, cubeGuid);
                return true;
            case ACTION_OPEN_HARDCORE_MENU:
            case ACTION_HARDCORE_INFO_LINE:
                OpenHardcoreMenu(player, cubeGuid);
                return true;
            case ACTION_ENABLE_HARDCORE_CONFIRM:
                player.GetSession()->SendNotification("方块只提供一命模式说明，请前往伊拉贡处开启。");
                OpenHardcoreMenu(player, cubeGuid);
                return true;
            case ACTION_OPEN_INFO_MENU:
            case ACTION_INFO_LINE:
                OpenInfoMenu(player, cubeGuid);
                return true;
            case ACTION_BACK_TO_MAIN:
                OpenMenu(player, cubeGuid);
                return true;
            case ACTION_CLOSE:
                player.PlayerTalkClass->CloseGossip();
                return true;
            default:
                player.PlayerTalkClass->CloseGossip();
                player.GetSession()->SendNotification("未知的赫拉迪克方块选项，请重新右键打开。");
                return true;
        }
    }

    bool SendVendorList(Player& player, ObjectGuid cubeGuid, uint32 shopType)
    {
        if (!IsHoradricCubeGuid(player, cubeGuid))
            return false;

        if (CustomHardcore::BlockIfFallen(player, CustomHardcore::ActionBlock::VENDOR))
            return true;

        if (!player.IsAlive())
            return true;

        player.InterruptSpellsWithChannelFlags(AURA_INTERRUPT_INTERACTING_CANCELS);
        player.RemoveAurasWithInterruptFlags(AURA_INTERRUPT_INTERACTING_CANCELS);

        size_t vendorItemCount = 0;
        HoradricVendorItem const* vendorItems = GetVendorItems(vendorItemCount);

        WorldPacket data(SMSG_LIST_INVENTORY, 8 + 1 + vendorItemCount * 7 * 4);
        data << ObjectGuid(cubeGuid);

        size_t const countPos = data.wpos();
        data << uint8(0);

        uint8 visibleCount = 0;
        for (size_t i = 0; i < vendorItemCount; ++i)
        {
            HoradricVendorItem const& vendorItem = vendorItems[i];
            if (!ShopIncludes(shopType, vendorItem.shopType))
                continue;

            ItemPrototype const* proto = sObjectMgr.GetItemPrototype(vendorItem.itemEntry);
            if (!proto || !IsItemVisibleToPlayer(player, *proto))
                continue;

            proto->Discovered = true;
            ++visibleCount;

            data << uint32(visibleCount);
            data << uint32(vendorItem.itemEntry);
            data << uint32(proto->DisplayInfoID);
            data << uint32(0);
            data << uint32(proto->BuyPrice);
            data << uint32(proto->MaxDurability);
            data << uint32(proto->BuyCount);
        }

        if (visibleCount == 0)
        {
            data << uint8(0);
            player.GetSession()->SendPacket(&data);
            return true;
        }

        data.put<uint8>(countPos, visibleCount);
        player.GetSession()->SendPacket(&data);
        return true;
    }

    bool BuyVendorItem(Player& player, ObjectGuid cubeGuid, uint32 itemEntry, uint8 count, uint8 bag, uint8 slot)
    {
        if (!cubeGuid.IsItem())
            return false;

        (void)count;
        (void)bag;
        (void)slot;

        if (CustomHardcore::BlockIfFallen(player, CustomHardcore::ActionBlock::VENDOR))
            return true;

        if (!player.IsAlive())
            return true;

        if (!IsHoradricCubeGuid(player, cubeGuid))
        {
            SendBuyFailed(player, cubeGuid, itemEntry, BUY_ERR_DISTANCE_TOO_FAR);
            return true;
        }

        ItemPrototype const* proto = nullptr;
        uint32 clientSlot = 0;
        uint32 const shopType = GetShopTypeForItem(itemEntry);
        if (!FindVendorItem(player, itemEntry, shopType, proto, clientSlot) || !proto)
        {
            SendBuyFailed(player, cubeGuid, itemEntry, BUY_ERR_CANT_FIND_ITEM);
            return true;
        }

        (void)clientSlot;
        player.GetSession()->SendNotification("方块中的暗黑商品只供预览，不能购买。");
        SendBuyFailed(player, cubeGuid, itemEntry, BUY_ERR_CANT_FIND_ITEM);
        return true;
    }
}
