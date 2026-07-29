/*
 * Copyright (C) 2005-2026 MaNGOS <http://getmangos.com/>
 */

#include "CustomElegonMessenger.h"

#include "Creature.h"
#include "CustomHardcore.h"
#include "GossipDef.h"
#include "Player.h"
#include "WorldSession.h"

#include <string>

namespace CustomElegonMessenger
{
    namespace
    {
        constexpr uint32 ELEGON_GOSSIP_SENDER = ELEGON_MESSENGER_ENTRY;

        enum ElegonGossipAction : uint32
        {
            ACTION_OPEN_HARDCORE_MENU = 1,
            ACTION_ENABLE_HARDCORE_CONFIRM = 2,
            ACTION_HARDCORE_INFO_LINE = 3,
            ACTION_BACK_TO_MAIN = 4,
            ACTION_CLOSE = 5,
        };

        bool IsElegonMessenger(Creature const& creature)
        {
            return creature.GetEntry() == ELEGON_MESSENGER_ENTRY;
        }

        void SendMenu(Player& player, Creature& creature)
        {
            player.SendPreparedGossip(&creature);
        }

        void AddHardcoreEntry(Player& player)
        {
            GossipMenu& menu = player.PlayerTalkClass->GetGossipMenu();

            if (CustomHardcore::IsFallen(player))
            {
                menu.AddMenuItem(GOSSIP_ICON_CHAT, "钢铁之魂：已阵亡", ELEGON_GOSSIP_SENDER, ACTION_OPEN_HARDCORE_MENU);
                return;
            }

            if (CustomHardcore::IsActive(player))
            {
                menu.AddMenuItem(GOSSIP_ICON_CHAT, "钢铁之魂：已开启", ELEGON_GOSSIP_SENDER, ACTION_OPEN_HARDCORE_MENU);
                return;
            }

            std::string reason;
            if (CustomHardcore::CanEnable(player, &reason))
                menu.AddMenuItem(GOSSIP_ICON_CHAT, "接受钢铁之魂试炼（一命模式）", ELEGON_GOSSIP_SENDER, ACTION_OPEN_HARDCORE_MENU);
            else
                menu.AddMenuItem(GOSSIP_ICON_CHAT, "钢铁之魂试炼（当前不可开启）", ELEGON_GOSSIP_SENDER, ACTION_OPEN_HARDCORE_MENU);
        }

        void OpenMainMenu(Player& player, Creature& creature)
        {
            player.PrepareGossipMenu(&creature, creature.GetDefaultGossipMenuId());
            AddHardcoreEntry(player);
            SendMenu(player, creature);
        }

        void OpenHardcoreMenu(Player& player, Creature& creature)
        {
            player.PlayerTalkClass->ClearMenus();
            GossipMenu& menu = player.PlayerTalkClass->GetGossipMenu();

            if (CustomHardcore::IsFallen(player))
            {
                menu.AddMenuItem(GOSSIP_ICON_CHAT, "钢铁之魂：已阵亡。不可复活，只能做聊天和会长转让等善后。", ELEGON_GOSSIP_SENDER, ACTION_HARDCORE_INFO_LINE);
            }
            else if (CustomHardcore::IsActive(player))
            {
                menu.AddMenuItem(GOSSIP_ICON_CHAT, "钢铁之魂：已开启。开启后不能关闭，满级也不解除。", ELEGON_GOSSIP_SENDER, ACTION_HARDCORE_INFO_LINE);
            }
            else
            {
                std::string reason;
                if (CustomHardcore::CanEnable(player, &reason))
                {
                    menu.AddMenuItem(GOSSIP_ICON_CHAT, "钢铁之魂试炼：一命到底，死亡后不能复活。", ELEGON_GOSSIP_SENDER, ACTION_HARDCORE_INFO_LINE);
                    menu.AddMenuItem(GOSSIP_ICON_CHAT, "开启条件：1 级且未获得经验。", ELEGON_GOSSIP_SENDER, ACTION_HARDCORE_INFO_LINE);
                    menu.AddMenuItem(GOSSIP_ICON_CHAT, "确认开启钢铁之魂（一命模式）", ELEGON_GOSSIP_SENDER, ACTION_ENABLE_HARDCORE_CONFIRM);
                }
                else
                {
                    std::string text = "当前不能开启钢铁之魂：" + reason;
                    menu.AddMenuItem(GOSSIP_ICON_CHAT, text.c_str(), ELEGON_GOSSIP_SENDER, ACTION_HARDCORE_INFO_LINE);
                }
            }

            menu.AddMenuItem(GOSSIP_ICON_CHAT, "返回", ELEGON_GOSSIP_SENDER, ACTION_BACK_TO_MAIN);
            menu.AddMenuItem(GOSSIP_ICON_CHAT, "再见", ELEGON_GOSSIP_SENDER, ACTION_CLOSE);
            player.PlayerTalkClass->SendGossipMenu(DEFAULT_GOSSIP_MESSAGE, creature.GetObjectGuid());
        }
    }

    bool HandleGossipHello(Player& player, Creature& creature)
    {
        if (!IsElegonMessenger(creature))
            return false;

        OpenMainMenu(player, creature);
        return true;
    }

    bool HandleGossipSelect(Player& player, Creature& creature, uint32 sender, uint32 action)
    {
        if (!IsElegonMessenger(creature) || sender != ELEGON_GOSSIP_SENDER)
            return false;

        switch (action)
        {
            case ACTION_OPEN_HARDCORE_MENU:
            case ACTION_HARDCORE_INFO_LINE:
                OpenHardcoreMenu(player, creature);
                return true;
            case ACTION_ENABLE_HARDCORE_CONFIRM:
                CustomHardcore::Enable(player);
                OpenHardcoreMenu(player, creature);
                return true;
            case ACTION_BACK_TO_MAIN:
                OpenMainMenu(player, creature);
                return true;
            case ACTION_CLOSE:
                player.PlayerTalkClass->CloseGossip();
                return true;
            default:
                player.PlayerTalkClass->CloseGossip();
                if (WorldSession* session = player.GetSession())
                    session->SendNotification("未知的伊拉贡选项，请重新对话。");
                return true;
        }
    }
}
