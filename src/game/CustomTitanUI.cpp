/*
 * Copyright (C) 2005-2026 MaNGOS <http://getmangos.com/>
 */

#include "CustomTitanUI.h"

#include "Chat.h"
#include "CustomTitanShard.h"
#include "ItemPrototype.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"
#include "Spell.h"
#include "SpellEntry.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <cctype>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace CustomTitanUI
{
    namespace
    {
        constexpr char TITAN_ADDON_PREFIX[] = "TITAN";
        constexpr char TITAN_RPC_CHANNEL_NAME[] = "TTRL_RPC";
        constexpr size_t MAX_ADDON_PAYLOAD_LENGTH = 220;

        void SendAddonPayload(Player& player, std::string const& payloadText)
        {
            WorldSession* session = player.GetSession();
            if (!session)
                return;

            std::ostringstream payload;
            payload << TITAN_ADDON_PREFIX << '\t' << payloadText;

            WorldPacket data;
            ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, payload.str().c_str(), LANG_ADDON,
                                         player.GetChatTag(), player.GetObjectGuid(), player.GetName());
            session->SendPacket(&data);
        }

        bool IsKnownCommand(std::string const& command)
        {
            return command == "HELLO" || command == "VV" || command == "MAP" || command == "CURRENCY" || command == "SHOP" || command == "TARGETCAST";
        }

        std::string EncodeToken(std::string const& text)
        {
            std::string out;
            out.reserve(text.size());

            static char const hex[] = "0123456789ABCDEF";
            for (unsigned char c : text)
            {
                if (c <= ' ' || c == '%')
                {
                    out += '%';
                    out += hex[(c >> 4) & 0x0F];
                    out += hex[c & 0x0F];
                }
                else
                {
                    out += char(c);
                }
            }

            return out;
        }

        bool IsTargetCastSpellVisible(Spell const* spell)
        {
            if (!spell || spell->getState() == SPELL_STATE_FINISHED)
                return false;

            if (spell->IsTriggered() || spell->IsAutoRepeat() || spell->m_spellInfo->IsNextMeleeSwingSpell())
                return false;

            if (spell->getState() == SPELL_STATE_CASTING && spell->IsChanneled())
                return spell->GetCastedTime() > 0;

            return spell->GetCastTime() > 0 && spell->GetCastedTime() > 0;
        }

        Spell const* GetVisibleTargetCast(Unit const& caster)
        {
            if (Spell const* spell = caster.GetCurrentSpell(CURRENT_GENERIC_SPELL))
                if (IsTargetCastSpellVisible(spell))
                    return spell;

            if (Spell const* spell = caster.GetCurrentSpell(CURRENT_CHANNELED_SPELL))
                if (IsTargetCastSpellVisible(spell))
                    return spell;

            return nullptr;
        }

        uint32 GetTargetCastDuration(Unit& caster, Spell const& spell, uint32 durationOverride)
        {
            if (durationOverride)
                return durationOverride;

            if (spell.getState() == SPELL_STATE_CASTING && spell.IsChanneled())
            {
                int32 duration = spell.m_spellInfo->CalculateDuration(&caster);
                return duration > 0 ? uint32(duration) : spell.GetCastedTime();
            }

            return spell.GetCastTime();
        }

        std::string GetLocalizedSpellName(SpellEntry const& spellInfo, LocaleConstant locale)
        {
            if (locale < MAX_LOCALE && !spellInfo.SpellName[locale].empty())
                return spellInfo.SpellName[locale];

            if (!spellInfo.SpellName[LOCALE_zhCN].empty())
                return spellInfo.SpellName[LOCALE_zhCN];

            return spellInfo.SpellName[LOCALE_enUS];
        }

        std::string BuildTargetCastStartPayload(Unit& caster, Spell const& spell, uint32 durationOverride, LocaleConstant locale)
        {
            uint32 duration = GetTargetCastDuration(caster, spell, durationOverride);
            uint32 remaining = spell.GetCastedTime();

            if (!duration && remaining)
                duration = remaining;
            if (!duration)
                return std::string();
            if (remaining > duration)
                remaining = duration;

            std::string spellName = GetLocalizedSpellName(*spell.m_spellInfo, locale);
            if (spellName.empty())
            {
                std::ostringstream fallback;
                fallback << "法术 " << spell.m_spellInfo->Id;
                spellName = fallback.str();
            }

            std::ostringstream payload;
            payload << "TARGETCAST START"
                    << ' ' << spell.m_spellInfo->Id
                    << ' ' << duration
                    << ' ' << remaining
                    << ' ' << (spell.getState() == SPELL_STATE_CASTING && spell.IsChanneled() ? 1 : 0)
                    << ' ' << EncodeToken(spellName);
            return payload.str();
        }

        void SendSelectedTargetWatchers(Unit& caster, std::string const& payload)
        {
            if (payload.empty() || !caster.IsInWorld())
                return;

            Map* map = caster.GetMap();
            if (!map)
                return;

            ObjectGuid const& casterGuid = caster.GetObjectGuid();
            Map::PlayerList const& players = map->GetPlayers();
            for (auto itr = players.getFirst(); itr != nullptr; itr = itr->next())
            {
                Player* player = itr->getSource();
                if (!player || !player->GetSession())
                    continue;
                if (player->GetSelectionGuid() != casterGuid)
                    continue;
                if (!caster.IsWithinDistInMap(player, map->GetVisibilityDistance(), false))
                    continue;

                SendAddonPayload(*player, payload);
            }
        }

        void SendSelectedTargetCastWatchers(Unit& caster, Spell const& spell, uint32 durationOverride)
        {
            if (!caster.IsInWorld())
                return;

            Map* map = caster.GetMap();
            if (!map)
                return;

            ObjectGuid const& casterGuid = caster.GetObjectGuid();
            Map::PlayerList const& players = map->GetPlayers();
            for (auto itr = players.getFirst(); itr != nullptr; itr = itr->next())
            {
                Player* player = itr->getSource();
                if (!player || !player->GetSession())
                    continue;
                if (player->GetSelectionGuid() != casterGuid)
                    continue;
                if (!caster.IsWithinDistInMap(player, map->GetVisibilityDistance(), false))
                    continue;

                std::string payload = BuildTargetCastStartPayload(caster, spell, durationOverride, player->GetSession()->GetSessionDbcLocale());
                if (!payload.empty())
                    SendAddonPayload(*player, payload);
            }
        }

        bool IsAddonRequest(std::string const& message, std::string& payload)
        {
            std::string const prefix = TITAN_ADDON_PREFIX;
            if (message.compare(0, prefix.size(), prefix) == 0)
            {
                if (message.size() == prefix.size())
                {
                    payload.clear();
                    return true;
                }

                char const separator = message[prefix.size()];
                if (separator == '\t' || separator == ' ')
                {
                    payload = message.substr(prefix.size() + 1);
                    return true;
                }
            }

            std::istringstream input(message);
            std::string command;
            input >> command;
            if (!IsKnownCommand(command))
                return false;

            payload = message;
            return true;
        }

        bool EqualsIgnoreCase(std::string const& left, char const* right)
        {
            if (!right)
                return left.empty();

            size_t const rightLength = std::char_traits<char>::length(right);
            if (left.size() != rightLength)
                return false;

            for (size_t i = 0; i < left.size(); ++i)
            {
                unsigned char const l = static_cast<unsigned char>(left[i]);
                unsigned char const r = static_cast<unsigned char>(right[i]);
                if (std::tolower(l) != std::tolower(r))
                    return false;
            }

            return true;
        }

        void SendHelloPayload(Player& player)
        {
            SendAddonPayload(player, "HELLO OK 1 TTRL_SERVER 2026073001");
            std::ostringstream currency;
            currency << "CURRENCY SHARD " << CustomTitanShard::GetBalance(player);
            SendAddonPayload(player, currency.str());
        }

        void SendCurrency(Player& player)
        {
            std::ostringstream payload;
            payload << "CURRENCY SHARD " << CustomTitanShard::GetBalance(player);
            SendAddonPayload(player, payload.str());
        }

        void SendShopPricesPayload(Player& player, uint32 vendorEntry)
        {
            SendCurrency(player);

            std::ostringstream clearPayload;
            clearPayload << "SHOP " << vendorEntry << " CLEAR";
            SendAddonPayload(player, clearPayload.str());

            if (CustomTitanShard::VendorShardItemList const* items = CustomTitanShard::GetVendorItems(vendorEntry))
            {
                std::ostringstream headerStream;
                headerStream << "SHOP " << vendorEntry << " ITEMS";
                std::string const header = headerStream.str();

                std::string chunk = header;
                bool hasItemsInChunk = false;

                for (CustomTitanShard::VendorShardItem const& item : *items)
                {
                    std::ostringstream tokenStream;
                    tokenStream << ' ' << item.itemEntry << ':' << item.shardCost;
                    std::string const token = tokenStream.str();

                    if (hasItemsInChunk && chunk.size() + token.size() > MAX_ADDON_PAYLOAD_LENGTH)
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
            endPayload << "SHOP " << vendorEntry << " END";
            SendAddonPayload(player, endPayload.str());
        }

        void SendMapPosition(Player& player)
        {
            std::ostringstream payload;
            payload << std::fixed << std::setprecision(3);
            payload << "MAP POS"
                    << " " << player.GetMapId()
                    << " " << player.GetInstanceId()
                    << " " << player.GetZoneId()
                    << " " << player.GetAreaId()
                    << " " << player.GetPositionX()
                    << " " << player.GetPositionY()
                    << " " << player.GetPositionZ()
                    << " " << player.GetOrientation();
            SendAddonPayload(player, payload.str());
        }

        void SendTargetCastPayload(Player& player)
        {
            Unit* target = player.GetSelectionGuid() ? ObjectAccessor::GetUnit(player, player.GetSelectionGuid()) : nullptr;
            if (!target)
            {
                SendAddonPayload(player, "TARGETCAST NONE");
                return;
            }

            Spell const* spell = GetVisibleTargetCast(*target);
            if (!spell)
            {
                SendAddonPayload(player, "TARGETCAST NONE");
                return;
            }

            std::string payload = BuildTargetCastStartPayload(*target, *spell, 0, player.GetSession()->GetSessionDbcLocale());
            SendAddonPayload(player, payload.empty() ? "TARGETCAST NONE" : payload);
        }

        void SendVendorValues(Player& player, std::istream& input)
        {
            std::vector<uint32> itemIds;
            uint32 itemId = 0;
            while (input >> itemId)
                itemIds.push_back(itemId);

            std::string chunk = "VV VALUES";
            bool hasItemsInChunk = false;

            for (uint32 id : itemIds)
            {
                ItemPrototype const* proto = sObjectMgr.GetItemPrototype(id);
                int32 price = proto ? int32(proto->SellPrice) : -1;

                std::ostringstream tokenStream;
                tokenStream << ' ' << id << ':' << price;
                std::string const token = tokenStream.str();

                if (hasItemsInChunk && chunk.size() + token.size() > MAX_ADDON_PAYLOAD_LENGTH)
                {
                    SendAddonPayload(player, chunk);
                    chunk = "VV VALUES";
                    hasItemsInChunk = false;
                }

                chunk += token;
                hasItemsInChunk = true;
            }

            if (hasItemsInChunk)
                SendAddonPayload(player, chunk);

            SendAddonPayload(player, "VV END");
        }
    }

    char const* AddonPrefix()
    {
        return TITAN_ADDON_PREFIX;
    }

    char const* ChannelName()
    {
        return TITAN_RPC_CHANNEL_NAME;
    }

    bool IsRpcChannel(std::string const& channelName)
    {
        return EqualsIgnoreCase(channelName, TITAN_RPC_CHANNEL_NAME);
    }

    void SendHello(Player& player)
    {
        SendHelloPayload(player);
    }

    void SendShopPrices(Player& player, uint32 vendorEntry)
    {
        SendShopPricesPayload(player, vendorEntry);
    }

    void SendTargetCastStatus(Player& player)
    {
        SendTargetCastPayload(player);
    }

    void NotifyTargetCastStart(Unit& caster, Spell const& spell, uint32 durationOverride)
    {
        if (!IsTargetCastSpellVisible(&spell))
            return;

        SendSelectedTargetCastWatchers(caster, spell, durationOverride);
    }

    void NotifyTargetCastStop(Unit& caster, uint32 spellId)
    {
        if (!spellId)
            return;

        std::ostringstream payload;
        payload << "TARGETCAST STOP " << spellId;
        SendSelectedTargetWatchers(caster, payload.str());
    }

    bool HandleAddonMessage(Player& player, std::string const& message)
    {
        std::string payload;
        if (!IsAddonRequest(message, payload))
            return false;

        std::istringstream input(payload);
        std::string command;
        input >> command;

        if (!IsKnownCommand(command))
            return false;

        if (command == "HELLO" || command.empty())
        {
            SendHelloPayload(player);
            return true;
        }

        if (command == "CURRENCY")
        {
            SendCurrency(player);
            return true;
        }

        if (command == "SHOP")
        {
            uint32 vendorEntry = 0;
            input >> vendorEntry;
            if (vendorEntry)
                SendShopPricesPayload(player, vendorEntry);
            return true;
        }

        if (command == "MAP")
        {
            std::string subcommand;
            input >> subcommand;
            if (subcommand == "POS" || subcommand == "WHERE" || subcommand.empty())
                SendMapPosition(player);
            return true;
        }

        if (command == "TARGETCAST")
        {
            std::string subcommand;
            input >> subcommand;
            if (subcommand == "QUERY" || subcommand.empty())
                SendTargetCastPayload(player);
            return true;
        }

        if (command == "VV")
        {
            std::string subcommand;
            input >> subcommand;
            if (subcommand == "REQ")
                SendVendorValues(player, input);
            return true;
        }

        return true;
    }
}
