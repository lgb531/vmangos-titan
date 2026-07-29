/*
 * Copyright (C) 2005-2026 MaNGOS <http://getmangos.com/>
 */

#include "CustomHardcore.h"

#include "Chat.h"
#include "Creature.h"
#include "Database/DatabaseEnv.h"
#include "Guild/Guild.h"
#include "Log.h"
#include "Maps/Map.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"
#include "SpellEntry.h"
#include "SpellMgr.h"
#include "Unit.h"
#include "World.h"
#include "WorldSession.h"

#include <ctime>
#include <sstream>
#include <string>
#include <unordered_map>

namespace CustomHardcore
{
    namespace
    {
        struct HardcoreState
        {
            bool loaded = false;
            bool active = false;
            bool fallen = false;
            bool maxLevelAnnounced = false;
        };

        std::unordered_map<uint32, HardcoreState> s_states;
        std::unordered_map<uint32, std::string> s_pendingEnvironmentalDeaths;

        HardcoreState LoadStateFromDB(uint32 lowGuid)
        {
            HardcoreState state;
            state.loaded = true;

            std::unique_ptr<QueryResult> result = CharacterDatabase.PQuery(
                "SELECT `active`, `fallen`, `max_level_announced` "
                "FROM `character_hardcore` WHERE `guid` = '%u'", lowGuid);
            if (!result)
                return state;

            Field* fields = result->Fetch();
            state.active = fields[0].GetBool();
            state.fallen = fields[1].GetBool();
            state.maxLevelAnnounced = fields[2].GetBool();
            return state;
        }

        HardcoreState& GetState(uint32 lowGuid)
        {
            auto itr = s_states.find(lowGuid);
            if (itr != s_states.end())
                return itr->second;

            return s_states.emplace(lowGuid, LoadStateFromDB(lowGuid)).first->second;
        }

        std::string DeathTypeForEnvironmentalDamage(uint32 environmentalDamageType)
        {
            switch (environmentalDamageType)
            {
                case DAMAGE_DROWNING:
                    return "drowning";
                case DAMAGE_FALL:
                    return "fall";
                case DAMAGE_LAVA:
                case DAMAGE_FIRE:
                    return "lava";
                case DAMAGE_FALL_TO_VOID:
                case DAMAGE_EXHAUSTED:
                    return "void";
                default:
                    return "unknown";
            }
        }

        char const* BlockMessage(ActionBlock action)
        {
            switch (action)
            {
                case ActionBlock::RESURRECT:
                    return "一命模式角色无法复活";
                case ActionBlock::BATTLEGROUND_QUEUE:
                    return "硬核角色不能排战场。";
                case ActionBlock::QUEUE:
                    return "硬核阵亡后不能使用排队功能。";
                case ActionBlock::TELEPORT:
                    return "硬核阵亡后不能使用传送。";
                case ActionBlock::SUMMON:
                    return "硬核阵亡后不能接受召唤。";
                case ActionBlock::TRADE:
                    return "硬核阵亡后不能交易。";
                case ActionBlock::MAIL:
                    return "硬核阵亡后不能使用邮件转移资产。";
                case ActionBlock::AUCTION:
                    return "硬核阵亡后不能使用拍卖行。";
                case ActionBlock::BANK:
                    return "硬核阵亡后不能使用银行转移资产。";
                case ActionBlock::VENDOR:
                    return "硬核阵亡后不能使用商店。";
                case ActionBlock::DESTROY_ITEM:
                    return "硬核阵亡后不能丢弃或销毁物品。";
                case ActionBlock::LOOT:
                    return "硬核阵亡后不能拾取。";
                case ActionBlock::GUILD_MANAGEMENT:
                    return "硬核阵亡后只允许转让公会会长。";
                case ActionBlock::CHAT:
                    return "硬核阵亡后只能使用公会、小队/团队聊天和私聊。";
                case ActionBlock::GENERIC:
                default:
                    return "硬核阵亡后不能继续进行该操作。";
            }
        }

        int32 GetHardcoreLocaleIndex()
        {
            int32 const zhCNIndex = sObjectMgr.GetIndexForLocale(LOCALE_zhCN);
            if (zhCNIndex >= 0)
                return zhCNIndex;

            return sObjectMgr.GetIndexForLocale(sWorld.GetDefaultDbcLocale());
        }

        void ClearResurrectionClientState(Player& player)
        {
            player.ClearResurrectRequestData();
#if SUPPORTED_CLIENT_BUILD >= CLIENT_BUILD_1_6_1
            player.SetUInt32Value(PLAYER_SELF_RES_SPELL, 0);
#else
            player.SetResurrectionSpellId(0);
            player.RemoveFlag(PLAYER_FLAGS, PLAYER_FLAGS_CAN_SELF_RESURRECT);
#endif
            player.ApplyModByteFlag(PLAYER_FIELD_BYTES, PLAYER_FIELD_BYTES_OFFSET_FLAGS, PLAYER_FIELD_BYTE_RELEASE_TIMER, false);
        }

        std::string GetAreaName(Player const& player)
        {
            uint32 zoneId = 0;
            uint32 areaId = 0;
            player.GetZoneAndAreaId(zoneId, areaId);

            uint32 const displayAreaId = areaId ? areaId : zoneId;
            AreaEntry const* areaEntry = AreaEntry::GetById(displayAreaId);
            if (!areaEntry && zoneId)
                areaEntry = AreaEntry::GetById(zoneId);

            if (!areaEntry)
                return "未知区域";

            std::string areaName = areaEntry->Name;
            sObjectMgr.GetAreaLocaleString(areaEntry->Id, GetHardcoreLocaleIndex(), &areaName);
            return areaName.empty() ? "未知区域" : areaName;
        }

        std::string GetKillerName(Unit const* killer, Player const& victim)
        {
            if (!killer || killer == &victim)
                return "";

            if (Player const* killerPlayer = killer->GetCharmerOrOwnerPlayerOrPlayerItself())
            {
                if (killerPlayer != &victim)
                    return killerPlayer->GetName();
            }

            if (Creature const* creature = killer->ToCreature())
            {
                std::string creatureName = creature->GetName();
                int32 const locIdx = GetHardcoreLocaleIndex();
                if (locIdx >= 0)
                    if (CreatureLocale const* creatureLocale = sObjectMgr.GetCreatureLocale(creature->GetEntry()))
                        if (creatureLocale->Name.size() > static_cast<size_t>(locIdx) && !creatureLocale->Name[locIdx].empty())
                            creatureName = creatureLocale->Name[locIdx];

                return creatureName;
            }

            return killer->GetName();
        }

        uint64 GetKillerGuid(Unit const* killer, Player const& victim)
        {
            if (!killer || killer == &victim)
                return 0;

            if (Player const* killerPlayer = killer->GetCharmerOrOwnerPlayerOrPlayerItself())
            {
                if (killerPlayer != &victim)
                    return killerPlayer->GetObjectGuid().GetRawValue();
            }

            return killer->GetObjectGuid().GetRawValue();
        }

        uint32 GetKillerEntry(Unit const* killer)
        {
            if (!killer)
                return 0;

            if (Creature const* creature = killer->ToCreature())
                return creature->GetEntry();

            return 0;
        }

        std::string DeathTypeFor(Unit const* killer, Player const& victim, std::string const& pendingDeathType)
        {
            if (!pendingDeathType.empty())
                return pendingDeathType;

            if (!killer || killer == &victim)
                return "unknown";

            if (Player const* killerPlayer = killer->GetCharmerOrOwnerPlayerOrPlayerItself())
                if (killerPlayer != &victim)
                    return "player";

            if (killer->ToCreature())
                return "creature";

            return "unknown";
        }

        std::string BuildDeathBroadcast(Player const& victim, Unit const* killer, std::string const& deathType)
        {
            std::ostringstream text;
            std::string const areaName = GetAreaName(victim);

            text << "[" << victim.GetName() << "] ";

            if (deathType == "fall")
                text << "坠落身亡";
            else if (deathType == "drowning")
                text << "溺水身亡";
            else if (deathType == "lava")
                text << "死于岩浆";
            else if (deathType == "void")
                text << "坠入虚空";
            else
            {
                std::string const killerName = GetKillerName(killer, victim);
                if (!killerName.empty())
                    text << "被" << killerName << "消灭了";
                else
                    text << "死亡了";
            }

            text << "，地点位于" << areaName << "，该玩家的等级为" << uint32(victim.GetLevel()) << "级";
            return text.str();
        }

        void SendFallenLoginNotice(Player& player)
        {
            if (WorldSession* session = player.GetSession())
                session->SendNotification("该硬核角色已经阵亡：不可复活，只能进行聊天和会长转让等善后操作。");
        }

        void SendFallenDeathNotice(Player& player)
        {
            if (WorldSession* session = player.GetSession())
            {
                session->SendNotification("你已永久陨落：专家模式角色无法复活，该角色的冒险到此结束。");
                session->SendAreaTriggerMessage("你已永久陨落");
            }
        }
    }

    bool IsActive(Player const& player)
    {
        return GetState(player.GetGUIDLow()).active;
    }

    bool IsActiveGuid(uint32 lowGuid)
    {
        if (!lowGuid)
            return false;

        return GetState(lowGuid).active;
    }

    bool IsFallen(Player const& player)
    {
        HardcoreState const& state = GetState(player.GetGUIDLow());
        return state.active && state.fallen;
    }

    bool IsFallenGuid(uint32 lowGuid)
    {
        if (!lowGuid)
            return false;

        HardcoreState const& state = GetState(lowGuid);
        return state.active && state.fallen;
    }

    void LoadState(Player& player)
    {
        s_states[player.GetGUIDLow()] = LoadStateFromDB(player.GetGUIDLow());
    }

    void UnloadState(Player const& player)
    {
        s_pendingEnvironmentalDeaths.erase(player.GetGUIDLow());
    }

    void DeleteState(uint32 lowGuid)
    {
        if (!lowGuid)
            return;

        CharacterDatabase.PExecute("DELETE FROM `character_hardcore` WHERE `guid` = '%u'", lowGuid);
        s_states.erase(lowGuid);
        s_pendingEnvironmentalDeaths.erase(lowGuid);
    }

    void RefreshStatusAura(Player& player, bool forceReapply)
    {
        if (!IsActive(player))
        {
            if (player.HasAura(HARDCORE_STATUS_AURA_SPELL_ID))
                player.RemoveAurasDueToSpell(HARDCORE_STATUS_AURA_SPELL_ID);
            return;
        }

        if (!sSpellMgr.GetSpellEntry(HARDCORE_STATUS_AURA_SPELL_ID))
            return;

        if (forceReapply && player.HasAura(HARDCORE_STATUS_AURA_SPELL_ID))
            player.RemoveAurasDueToSpell(HARDCORE_STATUS_AURA_SPELL_ID);

        if (!player.HasAura(HARDCORE_STATUS_AURA_SPELL_ID))
            player.AddAura(HARDCORE_STATUS_AURA_SPELL_ID, ADD_AURA_POSITIVE | ADD_AURA_PERMANENT, &player);
    }

    bool CanEnable(Player const& player, std::string* reason)
    {
        HardcoreState const& state = GetState(player.GetGUIDLow());
        if (state.active)
        {
            if (reason)
                *reason = state.fallen ? "该角色已经是阵亡硬核角色。" : "该角色已经开启硬核模式。";
            return false;
        }

        if (!player.IsAlive())
        {
            if (reason)
                *reason = "只有存活角色可以开启硬核模式。";
            return false;
        }

        if (player.GetLevel() != 1)
        {
            if (reason)
                *reason = "只有 1 级角色可以开启硬核模式。";
            return false;
        }

        if (player.GetUInt32Value(PLAYER_XP) != 0)
        {
            if (reason)
                *reason = "只有经验为 0 的角色可以开启硬核模式。";
            return false;
        }

        if (player.InBattleGround() || player.InBattleGroundQueue())
        {
            if (reason)
                *reason = "处于战场或战场队列时不能开启硬核模式。";
            return false;
        }

        return true;
    }

    bool Enable(Player& player)
    {
        std::string reason;
        if (!CanEnable(player, &reason))
        {
            if (WorldSession* session = player.GetSession())
                session->SendNotification("%s", reason.c_str());
            return false;
        }

        uint64 const now = uint64(time(nullptr));
        CharacterDatabase.PExecute(
            "INSERT INTO `character_hardcore` "
            "(`guid`, `active`, `fallen`, `max_level_announced`, `enabled_at`) "
            "VALUES ('%u', 1, 0, 0, '" UI64FMTD "') "
            "ON DUPLICATE KEY UPDATE `active` = 1, `fallen` = 0, `enabled_at` = VALUES(`enabled_at`)",
            player.GetGUIDLow(), now);

        HardcoreState& state = GetState(player.GetGUIDLow());
        state.loaded = true;
        state.active = true;
        state.fallen = false;
        state.maxLevelAnnounced = false;
        RefreshStatusAura(player);

        if (WorldSession* session = player.GetSession())
            session->SendNotification("硬核模式已开启。开启后不能关闭，死亡后不能复活。");

        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                 "Hardcore enabled for player %s (%u).", player.GetName(), player.GetGUIDLow());
        return true;
    }

    void EnsureFallenState(Player& player)
    {
        if (!IsFallen(player))
            return;

        ClearResurrectionClientState(player);
        player.SetHealth(1);
        player.SetRooted(false);
        player.ApplyGhostForm();
        player.SetDeathState(DEAD);
        RefreshStatusAura(player);
    }

    bool BlockIfFallen(Player& player, ActionBlock action)
    {
        if (!IsFallen(player))
            return false;

        if (WorldSession* session = player.GetSession())
            session->SendNotification("%s", BlockMessage(action));
        return true;
    }

    bool CanSendChat(Player const& player, uint32 chatType)
    {
        if (!IsFallen(player))
            return true;

        switch (chatType)
        {
            case CHAT_MSG_WHISPER:
            case CHAT_MSG_PARTY:
            case CHAT_MSG_GUILD:
            case CHAT_MSG_RAID:
#if SUPPORTED_CLIENT_BUILD > CLIENT_BUILD_1_10_2
            case CHAT_MSG_RAID_LEADER:
            case CHAT_MSG_RAID_WARNING:
#endif
                return true;
            default:
                return false;
        }
    }

    void SetPendingEnvironmentalDeath(Player& player, uint32 environmentalDamageType)
    {
        if (!IsActive(player) || IsFallen(player))
            return;

        s_pendingEnvironmentalDeaths[player.GetGUIDLow()] = DeathTypeForEnvironmentalDamage(environmentalDamageType);
    }

    void ClearPendingEnvironmentalDeath(Player& player)
    {
        s_pendingEnvironmentalDeaths.erase(player.GetGUIDLow());
    }

    void MarkFallen(Player& player, Unit const* killer, SpellEntry const* spellProto)
    {
        HardcoreState& state = GetState(player.GetGUIDLow());
        if (!state.active || state.fallen)
            return;

        std::string pendingDeathType;
        auto pendingItr = s_pendingEnvironmentalDeaths.find(player.GetGUIDLow());
        if (pendingItr != s_pendingEnvironmentalDeaths.end())
            pendingDeathType = pendingItr->second;

        std::string const deathType = DeathTypeFor(killer, player, pendingDeathType);
        std::string const broadcast = BuildDeathBroadcast(player, killer, deathType);
        uint32 zoneId = 0;
        uint32 areaId = 0;
        player.GetZoneAndAreaId(zoneId, areaId);

        uint64 const now = uint64(time(nullptr));
        uint64 const killerGuid = GetKillerGuid(killer, player);
        uint32 const killerEntry = GetKillerEntry(killer);
        uint32 const spellId = spellProto ? spellProto->Id : 0;

        CharacterDatabase.PExecute(
            "UPDATE `character_hardcore` SET "
            "`fallen` = 1, `fallen_at` = '" UI64FMTD "', `fallen_level` = '%u', "
            "`fallen_map` = '%u', `fallen_zone` = '%u', `fallen_x` = '%f', `fallen_y` = '%f', `fallen_z` = '%f', "
            "`killer_guid` = '" UI64FMTD "', `killer_entry` = '%u', `spell_id` = '%u', `death_type` = '%s' "
            "WHERE `guid` = '%u' AND `active` = 1 AND `fallen` = 0",
            now, uint32(player.GetLevel()), player.GetMapId(), areaId ? areaId : zoneId,
            player.GetPositionX(), player.GetPositionY(), player.GetPositionZ(),
            killerGuid, killerEntry, spellId, deathType.c_str(), player.GetGUIDLow());

        state.fallen = true;
        s_pendingEnvironmentalDeaths.erase(player.GetGUIDLow());
        ClearResurrectionClientState(player);
        RefreshStatusAura(player);
        SendFallenDeathNotice(player);

        sWorld.SendGlobalText(broadcast.c_str(), nullptr);
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                 "Hardcore fallen: player %s (%u) level %u death_type %s.",
                 player.GetName(), player.GetGUIDLow(), uint32(player.GetLevel()), deathType.c_str());
    }

    void OnLevelChanged(Player& player)
    {
        HardcoreState& state = GetState(player.GetGUIDLow());
        if (!state.active || state.fallen || state.maxLevelAnnounced)
            return;

        uint32 const maxLevel = sWorld.getConfig(CONFIG_UINT32_MAX_PLAYER_LEVEL);
        if (player.GetLevel() < maxLevel)
            return;

        CharacterDatabase.PExecute(
            "UPDATE `character_hardcore` SET `max_level_announced` = 1 "
            "WHERE `guid` = '%u' AND `active` = 1 AND `fallen` = 0 AND `max_level_announced` = 0",
            player.GetGUIDLow());

        state.maxLevelAnnounced = true;

        std::ostringstream text;
        text << "[" << player.GetName() << "] 达到了" << maxLevel << "级";
        sWorld.SendGlobalText(text.str().c_str(), nullptr);
        sLog.Out(LOG_BASIC, LOG_LVL_MINIMAL,
                 "Hardcore max level announced for player %s (%u).",
                 player.GetName(), player.GetGUIDLow());
    }
}
