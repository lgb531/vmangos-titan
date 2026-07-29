/*
 * Copyright (C) 2005-2026 MaNGOS <http://getmangos.com/>
 */

#include "CustomTitanShard.h"

#include "Chat.h"
#include "CreatureDefines.h"
#include "Database/DatabaseEnv.h"
#include "Database/DBCStores.h"
#include "Item.h"
#include "ItemPrototype.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "QuestDef.h"
#include "SharedDefines.h"
#include "SpellMgr.h"
#include "Unit.h"
#include "Utilities/Random.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>
#include <unordered_map>

namespace CustomTitanShard
{
    namespace
    {
        constexpr char TITAN_SHARD_ADDON_PREFIX[] = "TITAN_SHARD";
        constexpr size_t MAX_ADDON_VENDOR_PAYLOAD_LENGTH = 220;

        using VendorShardItemsByVendor = std::unordered_map<uint32, VendorShardItemList>;
        VendorShardItemsByVendor s_vendorShardItems;
        std::unordered_map<uint64, uint32> s_vendorShardCosts;

        uint64 VendorItemKey(uint32 vendorEntry, uint32 itemEntry)
        {
            return (uint64(vendorEntry) << 32) | itemEntry;
        }

        void SendAddonPayload(Player& player, std::string const& payloadText)
        {
            WorldSession* session = player.GetSession();
            if (!session)
                return;

            std::ostringstream payload;
            payload << TITAN_SHARD_ADDON_PREFIX << '\t' << payloadText;

            WorldPacket data;
            ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, payload.str().c_str(), LANG_ADDON,
                                         player.GetChatTag(), player.GetObjectGuid(), player.GetName());
            session->SendPacket(&data);
        }

        uint32 ToShardAmount(float value, uint32 minAmount)
        {
            if (value < float(minAmount))
                value = float(minAmount);

            if (value <= 0.0f)
                return 0;

            if (value >= float(std::numeric_limits<uint32>::max()))
                return std::numeric_limits<uint32>::max();

            return uint32(std::ceil(value));
        }

        uint32 ClampContentLevel(uint32 level)
        {
            return std::max<uint32>(1, std::min<uint32>(level, 60));
        }

        uint32 SkillToContentLevel(uint32 skillValue)
        {
            if (!skillValue)
                return 1;

            return ClampContentLevel((skillValue + 4) / 5);
        }

        uint32 ItemContentLevel(ItemPrototype const* proto)
        {
            if (!proto)
                return 0;

            uint32 contentLevel = 0;
            if (proto->ItemLevel > 1)
                contentLevel = std::max<uint32>(contentLevel, proto->ItemLevel);

            if (proto->RequiredLevel)
                contentLevel = std::max<uint32>(contentLevel, proto->RequiredLevel);

            if (proto->RequiredSkillRank)
                contentLevel = std::max<uint32>(contentLevel, SkillToContentLevel(proto->RequiredSkillRank));

            return contentLevel ? ClampContentLevel(contentLevel) : 0;
        }

        uint32 ItemContentLevel(Item const* item)
        {
            return item ? ItemContentLevel(item->GetProto()) : 0;
        }

        uint32 ShardAmount(uint32 contentLevel, eConfigFloatValues perLevelConfig, eConfigUInt32Values minConfig)
        {
            float const perLevel = sWorld.getConfig(perLevelConfig);
            uint32 const minAmount = sWorld.getConfig(minConfig);
            return ToShardAmount(float(ClampContentLevel(contentLevel)) * perLevel, minAmount);
        }

        bool RollPercent(eConfigUInt32Values chanceConfig)
        {
            uint32 const chance = sWorld.getConfig(chanceConfig);
            return chance && urand(1, 100) <= chance;
        }

        bool IsCraftRewardSkill(uint32 skillId)
        {
            switch (skillId)
            {
                case SKILL_BLACKSMITHING:
                case SKILL_LEATHERWORKING:
                case SKILL_ALCHEMY:
                case SKILL_COOKING:
                case SKILL_TAILORING:
                case SKILL_ENGINEERING:
                case SKILL_FIRST_AID:
                case SKILL_ENCHANTING:
                case SKILL_MINING:
                    return true;
                default:
                    return false;
            }
        }

        bool FindSpellSkill(uint32 spellId, uint32& skillId, uint32& reqSkillValue, bool enchantOnly)
        {
            SkillLineAbilityMapBounds bounds = sSpellMgr.GetSkillLineAbilityMapBoundsBySpellId(spellId);

            for (SkillLineAbilityMap::const_iterator itr = bounds.first; itr != bounds.second; ++itr)
            {
                SkillLineAbilityEntry const* ability = itr->second;
                if (!ability || !ability->skillId)
                    continue;

                if (enchantOnly)
                {
                    if (ability->skillId != SKILL_ENCHANTING)
                        continue;
                }
                else if (!IsCraftRewardSkill(ability->skillId))
                    continue;

                skillId = ability->skillId;
                reqSkillValue = std::max<uint32>(ability->req_skill_value, ability->min_value);
                return true;
            }

            skillId = 0;
            reqSkillValue = 0;
            return false;
        }

        bool CanGainBonusSkill(Player& player, uint32 skillId)
        {
            uint32 const skillValue = player.GetSkillValuePure(skillId);
            if (!skillValue)
                return false;

            if (WorldSession* session = player.GetSession())
            {
                if (session->HasTrialRestrictions())
                {
                    if (SkillLineEntry const* skillInfo = sSkillLineStore.LookupEntry(skillId))
                    {
                        if (skillInfo->categoryId == SKILL_CATEGORY_PROFESSION && skillValue >= MAX_TRIAL_MAIN_PROFESSION_SKILL)
                            return false;

                        if (skillInfo->categoryId == SKILL_CATEGORY_SECONDARY && skillValue >= MAX_TRIAL_SECONDARY_PROFESSION_SKILL)
                            return false;
                    }
                }
            }

            return true;
        }

        bool TryBonusSkill(Player& player, uint32 skillId, uint32 step)
        {
            if (!CanGainBonusSkill(player, skillId))
                return false;

            return player.UpdateSkill(skillId, step ? step : 1);
        }

        uint32 QuestShardAmount(Quest const& quest, Player const& player)
        {
            uint32 level = quest.GetQuestLevel();
            if (!level)
                level = player.GetLevel();

            float const perLevel = sWorld.getConfig(CONFIG_FLOAT_DIABLO_TITAN_QUEST_HONOR_PER_LEVEL);
            uint32 const minAmount = sWorld.getConfig(CONFIG_UINT32_DIABLO_TITAN_QUEST_HONOR_MIN);
            return ToShardAmount(float(level) * perLevel, minAmount);
        }

        std::string FactionNameFor(Player const& player, FactionEntry const& factionEntry)
        {
            LocaleConstant locale = LOCALE_enUS;
            if (WorldSession const* session = player.GetSession())
                locale = session->GetSessionDbcLocale();

            if (locale < MAX_LOCALE && !factionEntry.name[locale].empty())
                return factionEntry.name[locale];

            if (!factionEntry.name[LOCALE_enUS].empty())
                return factionEntry.name[LOCALE_enUS];

            for (uint32 i = 0; i < MAX_LOCALE; ++i)
            {
                if (!factionEntry.name[i].empty())
                    return factionEntry.name[i];
            }

            std::ostringstream fallback;
            fallback << "阵营" << factionEntry.ID;
            return fallback.str();
        }

        uint32 GatherShardAmount(uint32 reqSkillValue)
        {
            uint32 const contentLevel = SkillToContentLevel(reqSkillValue);

            float const perLevel = sWorld.getConfig(CONFIG_FLOAT_DIABLO_TITAN_GATHER_HONOR_PER_LEVEL);
            uint32 const minAmount = sWorld.getConfig(CONFIG_UINT32_DIABLO_TITAN_GATHER_HONOR_MIN);
            return ToShardAmount(float(contentLevel) * perLevel, minAmount);
        }

        uint32 FishingContentLevel(Player const& player, Item const* item)
        {
            uint32 const itemLevel = ItemContentLevel(item);
            uint32 const skillLevel = SkillToContentLevel(player.GetSkillValuePure(SKILL_FISHING));

            if (itemLevel && skillLevel)
                return ClampContentLevel(std::min<uint32>(itemLevel, skillLevel));

            if (itemLevel)
                return ClampContentLevel(itemLevel);

            return ClampContentLevel(skillLevel ? skillLevel : player.GetLevel());
        }

        uint32 CraftContentLevel(Player& player, uint32 itemEntry, uint32 skillId, uint32 reqSkillValue)
        {
            uint32 contentLevel = ItemContentLevel(sObjectMgr.GetItemPrototype(itemEntry));
            if (contentLevel)
                return contentLevel;

            if (reqSkillValue)
                return SkillToContentLevel(reqSkillValue);

            return SkillToContentLevel(player.GetSkillValuePure(skillId));
        }

        uint32 EnchantContentLevel(Player& player, Item const* targetItem, uint32 reqSkillValue)
        {
            uint32 const targetLevel = ItemContentLevel(targetItem);
            uint32 const spellLevel = reqSkillValue ? SkillToContentLevel(reqSkillValue) : 0;

            if (targetLevel && spellLevel)
                return ClampContentLevel(std::min<uint32>(targetLevel, spellLevel));

            if (targetLevel)
                return targetLevel;

            if (spellLevel)
                return spellLevel;

            return SkillToContentLevel(player.GetSkillValuePure(SKILL_ENCHANTING));
        }

        uint32 ChestContentLevel(Item const* item, uint32 gameObjectLevel, uint32 reqSkillValue)
        {
            if (gameObjectLevel)
                return ClampContentLevel(gameObjectLevel);

            uint32 const itemLevel = ItemContentLevel(item);
            if (itemLevel)
                return itemLevel;

            return SkillToContentLevel(reqSkillValue);
        }

        bool IsAddonRequest(std::string const& message, std::string& payload)
        {
            std::string const prefix = TITAN_SHARD_ADDON_PREFIX;
            if (message.compare(0, prefix.size(), prefix) != 0)
                return false;

            if (message.size() == prefix.size())
            {
                payload.clear();
                return true;
            }

            char const separator = message[prefix.size()];
            if (separator != '\t' && separator != ' ')
                return false;

            payload = message.substr(prefix.size() + 1);
            return true;
        }
    }

    char const* AddonPrefix()
    {
        return TITAN_SHARD_ADDON_PREFIX;
    }

    bool IsEnabled()
    {
        return sWorld.getConfig(CONFIG_BOOL_DIABLO_TITAN_HONOR_ENABLE);
    }

    void LoadVendorItems()
    {
        s_vendorShardItems.clear();
        s_vendorShardCosts.clear();

        std::unique_ptr<QueryResult> tableExists(WorldDatabase.Query("SHOW TABLES LIKE 'titan_shard_vendor_item'"));
        if (!tableExists)
        {
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, ">> Loaded 0 Titan shard vendor items. Table `titan_shard_vendor_item` does not exist.");
            return;
        }

        std::unique_ptr<QueryResult> result(WorldDatabase.Query(
            "SELECT `vendor_entry`, `item_entry`, `shard_cost` "
            "FROM `titan_shard_vendor_item` "
            "WHERE `enabled` = 1 "
            "ORDER BY `vendor_entry`, `sort_order`, `item_entry`"));

        if (!result)
        {
            sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, ">> Loaded 0 Titan shard vendor items.");
            return;
        }

        uint32 count = 0;
        do
        {
            Field* fields = result->Fetch();

            uint32 const vendorEntry = fields[0].GetUInt32();
            uint32 const itemEntry = fields[1].GetUInt32();
            uint32 const shardCost = fields[2].GetUInt32();

            CreatureInfo const* creatureInfo = sObjectMgr.GetCreatureTemplate(vendorEntry);
            if (!creatureInfo)
            {
                sLog.Out(LOG_DBERROR, LOG_LVL_ERROR,
                         "Table `titan_shard_vendor_item` has nonexistent vendor_entry %u for item %u, ignoring.",
                         vendorEntry, itemEntry);
                continue;
            }

            if (!(creatureInfo->npc_flags & UNIT_NPC_FLAG_VENDOR))
            {
                sLog.Out(LOG_DBERROR, LOG_LVL_ERROR,
                         "Table `titan_shard_vendor_item` has vendor_entry %u without UNIT_NPC_FLAG_VENDOR, item %u ignored.",
                         vendorEntry, itemEntry);
                continue;
            }

            if (!sObjectMgr.GetItemPrototype(itemEntry))
            {
                sLog.Out(LOG_DBERROR, LOG_LVL_ERROR,
                         "Table `titan_shard_vendor_item` has nonexistent item_entry %u for vendor %u, ignoring.",
                         itemEntry, vendorEntry);
                continue;
            }

            if (!shardCost)
            {
                sLog.Out(LOG_DBERROR, LOG_LVL_ERROR,
                         "Table `titan_shard_vendor_item` has zero shard_cost for vendor %u item %u, ignoring.",
                         vendorEntry, itemEntry);
                continue;
            }

            uint64 const key = VendorItemKey(vendorEntry, itemEntry);
            if (s_vendorShardCosts.find(key) != s_vendorShardCosts.end())
            {
                sLog.Out(LOG_DBERROR, LOG_LVL_ERROR,
                         "Table `titan_shard_vendor_item` has duplicate vendor %u item %u, ignoring duplicate.",
                         vendorEntry, itemEntry);
                continue;
            }

            s_vendorShardItems[vendorEntry].push_back(VendorShardItem{ itemEntry, shardCost });
            s_vendorShardCosts[key] = shardCost;
            ++count;
        }
        while (result->NextRow());

        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL, ">> Loaded %u Titan shard vendor items.", count);
    }

    void Load(Player& player, std::unique_ptr<QueryResult> result)
    {
        uint32 amount = 0;
        if (result)
        {
            Field* fields = result->Fetch();
            amount = fields[0].GetUInt32();
        }

        player.SetTitanShards(amount);
    }

    void Save(Player const& player)
    {
        if (player.IsSavingDisabled())
            return;

        CharacterDatabase.PExecute("INSERT INTO `character_titan_shards` (`guid`, `amount`) VALUES (%u, %u) "
                                   "ON DUPLICATE KEY UPDATE `amount` = VALUES(`amount`)",
                                   player.GetGUIDLow(), player.GetTitanShards());
    }

    uint32 GetBalance(Player const& player)
    {
        return player.GetTitanShards();
    }

    bool Add(Player& player, uint32 amount, char const* reason, uint32 sourceId)
    {
        if (!amount)
            return false;

        uint32 const before = player.GetTitanShards();
        uint32 const maxAmount = std::numeric_limits<uint32>::max();
        uint32 const after = (maxAmount - before < amount) ? maxAmount : before + amount;

        player.SetTitanShards(after);
        SendAddonBalance(player);

        sLog.Out(LOG_BASIC, LOG_LVL_DETAIL,
                 "TitanShard add: player %s amount +%u balance %u -> %u reason %s source %u.",
                 player.GetName(), amount, before, after, reason ? reason : "", sourceId);
        return true;
    }

    bool Spend(Player& player, uint32 amount, char const* reason, uint32 sourceId)
    {
        if (!amount)
            return true;

        uint32 const before = player.GetTitanShards();
        if (before < amount)
            return false;

        uint32 const after = before - amount;
        player.SetTitanShards(after);
        SendAddonBalance(player);

        sLog.Out(LOG_BASIC, LOG_LVL_DETAIL,
                 "TitanShard spend: player %s amount -%u balance %u -> %u reason %s source %u.",
                 player.GetName(), amount, before, after, reason ? reason : "", sourceId);
        return true;
    }

    void SendAddonBalance(Player& player)
    {
        std::ostringstream payload;
        payload << "BALANCE " << player.GetTitanShards();
        SendAddonPayload(player, payload.str());
    }

    void SendAddonVendorItems(Player& player, uint32 vendorEntry)
    {
        std::ostringstream vendorPayload;
        vendorPayload << "VENDOR " << vendorEntry << ' ' << player.GetTitanShards();
        SendAddonPayload(player, vendorPayload.str());

        if (VendorShardItemList const* items = GetVendorItems(vendorEntry))
        {
            std::ostringstream headerStream;
            headerStream << "VITEMS " << vendorEntry << " SHARD";
            std::string const header = headerStream.str();

            std::string chunk = header;
            bool hasItemsInChunk = false;

            for (VendorShardItem const& item : *items)
            {
                std::ostringstream tokenStream;
                tokenStream << ' ' << item.itemEntry << ':' << item.shardCost;
                std::string const token = tokenStream.str();

                if (hasItemsInChunk && chunk.size() + token.size() > MAX_ADDON_VENDOR_PAYLOAD_LENGTH)
                {
                    SendAddonPayload(player, chunk);
                    chunk = header;
                    hasItemsInChunk = false;
                }

                chunk += token;
                hasItemsInChunk = true;
            }

            if (hasItemsInChunk)
                SendAddonPayload(player, chunk);
        }

        std::ostringstream endPayload;
        endPayload << "VEND " << vendorEntry;
        SendAddonPayload(player, endPayload.str());
    }

    void SendAddonQuestReward(Player& player, Quest const* quest)
    {
        if (!quest)
            return;

        uint32 const shardAmount = IsEnabled() ? QuestShardAmount(*quest, player) : 0;

        std::ostringstream rewardPayload;
        rewardPayload << "QREWARD " << quest->GetQuestId() << ' ' << shardAmount;
        SendAddonPayload(player, rewardPayload.str());

        for (int i = 0; i < QUEST_REPUTATIONS_COUNT; ++i)
        {
            uint32 const factionId = quest->RewRepFaction[i];
            if (!factionId || !quest->RewRepValue[i])
                continue;

            FactionEntry const* factionEntry = sObjectMgr.GetFactionEntry(factionId);
            if (!factionEntry)
                continue;

            int32 const rep = player.CalculateReputationGain(REPUTATION_SOURCE_QUEST, quest->RewRepValue[i],
                                                             factionId, player.GetQuestLevelForPlayer(quest));
            if (!rep)
                continue;

            std::ostringstream repPayload;
            repPayload << "QREP " << quest->GetQuestId() << ' ' << factionId << ' ' << rep << ' '
                       << FactionNameFor(player, *factionEntry);
            SendAddonPayload(player, repPayload.str());
        }
    }

    bool HandleAddonMessage(Player& player, std::string const& message)
    {
        std::string payload;
        if (!IsAddonRequest(message, payload))
            return false;

        std::istringstream input(payload);
        std::string command;
        input >> command;
        if (command == "PRICE")
        {
            uint32 vendorEntry = 0;
            uint32 itemEntry = 0;
            input >> vendorEntry >> itemEntry;

            uint32 shardCost = 0;
            GetVendorItemCost(vendorEntry, itemEntry, shardCost);

            std::ostringstream response;
            response << "PRICE " << vendorEntry << ' ' << itemEntry << ' ' << shardCost;
            SendAddonPayload(player, response.str());
            return true;
        }

        if (command == "VENDOR" || command == "VITEMS")
        {
            uint32 vendorEntry = 0;
            input >> vendorEntry;

            if (vendorEntry)
                SendAddonVendorItems(player, vendorEntry);
            else
                SendAddonBalance(player);

            return true;
        }

        if (command == "QINFO")
        {
            uint32 questId = 0;
            input >> questId;
            if (!questId)
                return true;

            Quest const* quest = sObjectMgr.GetQuestTemplate(questId);
            if (!quest)
                return true;

            QuestStatus const status = player.GetQuestStatus(questId);
            if (status != QUEST_STATUS_NONE || player.CanSeeStartQuest(quest))
                SendAddonQuestReward(player, quest);

            return true;
        }

        SendAddonBalance(player);
        return true;
    }

    VendorShardItemList const* GetVendorItems(uint32 vendorEntry)
    {
        auto itr = s_vendorShardItems.find(vendorEntry);
        if (itr == s_vendorShardItems.end())
            return nullptr;

        return &itr->second;
    }

    bool GetVendorItemCost(uint32 vendorEntry, uint32 itemEntry, uint32& shardCost)
    {
        auto itr = s_vendorShardCosts.find(VendorItemKey(vendorEntry, itemEntry));
        if (itr == s_vendorShardCosts.end())
        {
            shardCost = 0;
            return false;
        }

        shardCost = itr->second;
        return true;
    }

    void OnQuestRewarded(Player& player, Quest const* quest, WorldObject* questEnder)
    {
        if (!IsEnabled() || !quest)
            return;

        uint32 const amount = QuestShardAmount(*quest, player);
        if (!amount)
            return;

        uint32 sourceId = 0;
        if (questEnder && questEnder->GetTypeId() == TYPEID_UNIT)
            sourceId = static_cast<Unit*>(questEnder)->GetEntry();

        if (!Add(player, amount, "Quest", quest->GetQuestId()))
            return;

        if (WorldSession* session = player.GetSession())
            session->SendNotification("任务奖励泰坦碎片 +%u，当前 %u。", amount, player.GetTitanShards());

        sLog.Out(LOG_BASIC, LOG_LVL_DETAIL,
                 "TitanShard quest: player %s quest %u questLevel %u shard +%u source %u.",
                 player.GetName(), quest->GetQuestId(), quest->GetQuestLevel(), amount, sourceId);
    }

    void OnGatherSkill(Player& player, uint32 skillId, uint32 reqSkillValue)
    {
        if (!IsEnabled())
            return;

        if (skillId != SKILL_MINING && skillId != SKILL_HERBALISM && skillId != SKILL_SKINNING)
            return;

        if (!player.GetSkillValuePure(skillId))
            return;

        uint32 const chance = sWorld.getConfig(CONFIG_UINT32_DIABLO_TITAN_GATHER_CHANCE);
        if (!chance || urand(1, 100) > chance)
            return;

        uint32 const amount = GatherShardAmount(reqSkillValue);
        if (amount > 0)
        {
            if (Add(player, amount, "Gather", skillId))
            {
                if (WorldSession* session = player.GetSession())
                    session->SendNotification("采集获得泰坦碎片 +%u，当前 %u。", amount, player.GetTitanShards());
            }
        }

        if (sWorld.getConfig(CONFIG_BOOL_DIABLO_TITAN_GATHER_BONUS_SKILL))
        {
            uint32 const step = sWorld.getConfig(CONFIG_UINT32_SKILL_GAIN_GATHERING);
            TryBonusSkill(player, skillId, step);
        }

        sLog.Out(LOG_BASIC, LOG_LVL_DETAIL,
                 "TitanShard gather: player %s skill %u reqSkill %u shard +%u.",
                 player.GetName(), skillId, reqSkillValue, amount);
    }

    void OnFishingLoot(Player& player, Item const* item, uint32 count)
    {
        if (!IsEnabled() || !item)
            return;

        if (!player.GetSkillValuePure(SKILL_FISHING))
            return;

        if (!RollPercent(CONFIG_UINT32_TITAN_SHARD_FISHING_CHANCE))
            return;

        uint32 const contentLevel = FishingContentLevel(player, item);
        uint32 const amount = ShardAmount(contentLevel, CONFIG_FLOAT_TITAN_SHARD_FISHING_PER_LEVEL, CONFIG_UINT32_TITAN_SHARD_FISHING_MIN);
        if (amount > 0)
        {
            if (Add(player, amount, "Fishing", item->GetEntry()))
            {
                if (WorldSession* session = player.GetSession())
                    session->SendNotification("钓鱼获得泰坦碎片 +%u，当前 %u。", amount, player.GetTitanShards());
            }
        }

        if (sWorld.getConfig(CONFIG_BOOL_TITAN_SHARD_FISHING_BONUS_SKILL))
        {
            uint32 const step = sWorld.getConfig(CONFIG_UINT32_SKILL_GAIN_GATHERING);
            TryBonusSkill(player, SKILL_FISHING, step);
        }

        sLog.Out(LOG_BASIC, LOG_LVL_DETAIL,
                 "TitanShard fishing: player %s item %u count %u contentLevel %u shard +%u.",
                 player.GetName(), item->GetEntry(), count, contentLevel, amount);
    }

    void OnCraftItem(Player& player, uint32 itemEntry, uint32 count, uint32 spellId)
    {
        if (!IsEnabled() || !itemEntry)
            return;

        uint32 skillId = 0;
        uint32 reqSkillValue = 0;
        if (!FindSpellSkill(spellId, skillId, reqSkillValue, false))
            return;

        if (!player.GetSkillValuePure(skillId))
            return;

        if (!RollPercent(CONFIG_UINT32_TITAN_SHARD_CRAFT_CHANCE))
            return;

        uint32 const contentLevel = CraftContentLevel(player, itemEntry, skillId, reqSkillValue);
        uint32 const amount = ShardAmount(contentLevel, CONFIG_FLOAT_TITAN_SHARD_CRAFT_PER_LEVEL, CONFIG_UINT32_TITAN_SHARD_CRAFT_MIN);
        if (amount > 0)
        {
            if (Add(player, amount, "Craft", spellId))
            {
                if (WorldSession* session = player.GetSession())
                    session->SendNotification("制作获得泰坦碎片 +%u，当前 %u。", amount, player.GetTitanShards());
            }
        }

        if (sWorld.getConfig(CONFIG_BOOL_TITAN_SHARD_CRAFT_BONUS_SKILL))
        {
            uint32 const step = sWorld.getConfig(CONFIG_UINT32_SKILL_GAIN_CRAFTING);
            TryBonusSkill(player, skillId, step);
        }

        sLog.Out(LOG_BASIC, LOG_LVL_DETAIL,
                 "TitanShard craft: player %s spell %u skill %u item %u count %u contentLevel %u shard +%u.",
                 player.GetName(), spellId, skillId, itemEntry, count, contentLevel, amount);
    }

    void OnEnchant(Player& player, uint32 spellId, Item const* targetItem)
    {
        if (!IsEnabled())
            return;

        uint32 skillId = 0;
        uint32 reqSkillValue = 0;
        if (!FindSpellSkill(spellId, skillId, reqSkillValue, true))
            return;

        if (!player.GetSkillValuePure(skillId))
            return;

        if (!RollPercent(CONFIG_UINT32_TITAN_SHARD_ENCHANT_CHANCE))
            return;

        uint32 const contentLevel = EnchantContentLevel(player, targetItem, reqSkillValue);
        uint32 const amount = ShardAmount(contentLevel, CONFIG_FLOAT_TITAN_SHARD_ENCHANT_PER_LEVEL, CONFIG_UINT32_TITAN_SHARD_ENCHANT_MIN);
        if (amount > 0)
        {
            uint32 const sourceId = targetItem ? targetItem->GetEntry() : spellId;
            if (Add(player, amount, "Enchant", sourceId))
            {
                if (WorldSession* session = player.GetSession())
                    session->SendNotification("附魔获得泰坦碎片 +%u，当前 %u。", amount, player.GetTitanShards());
            }
        }

        if (sWorld.getConfig(CONFIG_BOOL_TITAN_SHARD_ENCHANT_BONUS_SKILL))
        {
            uint32 const step = sWorld.getConfig(CONFIG_UINT32_SKILL_GAIN_CRAFTING);
            TryBonusSkill(player, skillId, step);
        }

        sLog.Out(LOG_BASIC, LOG_LVL_DETAIL,
                 "TitanShard enchant: player %s spell %u target %u contentLevel %u shard +%u.",
                 player.GetName(), spellId, targetItem ? targetItem->GetEntry() : 0, contentLevel, amount);
    }

    void OnChestLoot(Player& player, Item const* item, uint32 gameObjectEntry, uint32 gameObjectLevel, uint32 bonusSkillId, uint32 reqSkillValue)
    {
        if (!IsEnabled() || !item)
            return;

        if (!RollPercent(CONFIG_UINT32_TITAN_SHARD_CHEST_CHANCE))
            return;

        uint32 const contentLevel = ChestContentLevel(item, gameObjectLevel, reqSkillValue);
        uint32 const amount = ShardAmount(contentLevel, CONFIG_FLOAT_TITAN_SHARD_CHEST_PER_LEVEL, CONFIG_UINT32_TITAN_SHARD_CHEST_MIN);
        if (amount > 0)
        {
            if (Add(player, amount, "Chest", gameObjectEntry))
            {
                if (WorldSession* session = player.GetSession())
                    session->SendNotification("宝箱获得泰坦碎片 +%u，当前 %u。", amount, player.GetTitanShards());
            }
        }

        if (bonusSkillId && sWorld.getConfig(CONFIG_BOOL_TITAN_SHARD_CHEST_BONUS_SKILL))
        {
            uint32 const step = sWorld.getConfig(CONFIG_UINT32_SKILL_GAIN_GATHERING);
            TryBonusSkill(player, bonusSkillId, step);
        }

        sLog.Out(LOG_BASIC, LOG_LVL_DETAIL,
                 "TitanShard chest: player %s go %u item %u contentLevel %u bonusSkill %u reqSkill %u shard +%u.",
                 player.GetName(), gameObjectEntry, item->GetEntry(), contentLevel, bonusSkillId, reqSkillValue, amount);
    }
}
