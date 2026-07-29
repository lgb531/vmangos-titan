/*
 * Copyright (C) 2005-2026 MaNGOS <http://getmangos.com/>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include "Chat.h"

#include "CustomItemAffixMgr.h"
#include "HonorMgr.h"
#include "Item.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SpellAuraDefines.h"
#include "World.h"

bool ChatHandler::HandleDiabloAffixCommand(char* args)
{
    char* itemArgument = ExtractKeyFromLink(&args, "Hitem");
    if (!itemArgument)
        return false;

    uint32 itemId = 0;
    if (!ExtractUInt32(&itemArgument, itemId))
        return false;

    uint32 count = 1;
    if (!ExtractOptUInt32(&args, count, 1))
        return false;

    if (!count || count > 20)
    {
        PSendSysMessage("暗黑词条调试命令每次只能生成 1 到 20 件物品。");
        SetSentErrorMessage(true);
        return true;
    }

    ItemPrototype const* itemPrototype = sObjectMgr.GetItemPrototype(itemId);
    if (!itemPrototype)
    {
        PSendSysMessage("物品 ID %u 不存在。", itemId);
        SetSentErrorMessage(true);
        return true;
    }

    if (!sCustomItemAffixMgr.IsEnabled())
    {
        PSendSysMessage("暗黑词条功能未启用，请先设置 DiabloAffix.Enable = 1 并重启世界服。");
        SetSentErrorMessage(true);
        return true;
    }

    if (!sCustomItemAffixMgr.CanGenerateFor(*itemPrototype))
    {
        PSendSysMessage("物品 %u 不满足暗黑词条条件，或当前没有可用词条池。", itemId);
        SetSentErrorMessage(true);
        return true;
    }

    Player* executor = m_session->GetPlayer();
    Player* target = GetSelectedPlayer();
    if (!target)
        target = executor;

    uint32 generatedCount = 0;
    for (; generatedCount < count; ++generatedCount)
    {
        ItemPosCountVec destination;
        InventoryResult const storeResult = target->CanStoreNewItem(NULL_BAG, NULL_SLOT, destination, itemId, 1);
        if (storeResult != EQUIP_ERR_OK || destination.empty())
        {
            PSendSysMessage("%s 的背包没有足够空间，已生成 %u/%u 件。",
                            GetNameLink(target).c_str(), generatedCount, count);
            break;
        }

        CustomItemAffixResult const affixResult = sCustomItemAffixMgr.GenerateAffixes(*itemPrototype);
        if (affixResult.affixes.empty())
        {
            PSendSysMessage("物品 %u 本次未选出有效词条，生成已停止。", itemId);
            break;
        }

        Item* newItem = Item::CreateItem(itemId, 1, target->GetObjectGuid());
        if (!newItem)
        {
            PSendSysMessage("物品 %u 的基础物品创建失败，生成已停止。", itemId);
            break;
        }

        // Item 默认槽位为 0，入包前会被 IsEquipped() 误判为已装备。
        // 显式标记为未分配槽位，StoreItem() 随后会写入真实背包槽位。
        newItem->SetSlot(NULL_SLOT);
        if (!sCustomItemAffixMgr.ApplyAffixes(*newItem, affixResult))
        {
            delete newItem;
            PSendSysMessage("物品 %u 的暗黑词条写入失败，生成已停止。", itemId);
            break;
        }

        Item* storedItem = target->StoreItem(destination, newItem, true);
        if (!storedItem)
        {
            PSendSysMessage("物品 %u 无法放入背包，生成已停止。", itemId);
            break;
        }

        if (target == executor)
            storedItem->SetBinding(false);

        executor->SendNewItem(storedItem, 1, false, true);
        if (target != executor)
            target->SendNewItem(storedItem, 1, true, false);

        PSendSysMessage("暗黑物品 %u：基础预算 %u，总预算 %u，词条 %u/%u。",
                        itemId, affixResult.rolledBudget, affixResult.totalBudget,
                        uint32(affixResult.affixes.size()), affixResult.requestedCount);
        for (CustomItemAffixEntry const& affix : affixResult.affixes)
        {
            PSendSysMessage("  槽位词条：附魔 %u，类别 %u，档位 %u，%s",
                            affix.enchantmentId, affix.category, affix.level, affix.description.c_str());
        }

        sLog.Out(LOG_BASIC, LOG_LVL_DETAIL,
                 "Diablo affix GM command created item %u for %s with %u/%u affixes (budget %u/%u).",
                 itemId, target->GetName(), uint32(affixResult.affixes.size()),
                 affixResult.requestedCount, affixResult.rolledBudget, affixResult.totalBudget);
    }

    if (generatedCount)
    {
        PSendSysMessage("已为 %s 生成 %u 件暗黑词条物品。", GetNameLink(target).c_str(), generatedCount);
        return true;
    }

    SetSentErrorMessage(true);
    return true;
}

bool ChatHandler::HandleDiabloEnchantCommand(char* args)
{
    uint32 equipmentSlot = 0;
    if (!ExtractUInt32(&args, equipmentSlot))
        return false;

    uint32 enchantmentId = 0;
    if (!ExtractUInt32(&args, enchantmentId))
        return false;

    uint32 propSlotIndex = 4;
    if (!ExtractOptUInt32(&args, propSlotIndex, 4))
        return false;

    if (equipmentSlot >= EQUIPMENT_SLOT_END)
    {
        PSendSysMessage("装备槽位 %u 无效，范围应为 0 到 %u。", equipmentSlot, uint32(EQUIPMENT_SLOT_END - 1));
        SetSentErrorMessage(true);
        return true;
    }

    if (propSlotIndex > 4)
    {
        PSendSysMessage("暗黑属性槽位 %u 无效，范围应为 0 到 3；省略时自动选择第一个空槽。", propSlotIndex);
        SetSentErrorMessage(true);
        return true;
    }

    std::string failureReason;
    if (!sCustomItemAffixMgr.IsSupportedEquipSpellEnchantment(enchantmentId, &failureReason))
    {
        PSendSysMessage("附魔 %u 不可作为暗黑技能附魔：%s", enchantmentId, failureReason.c_str());
        SetSentErrorMessage(true);
        return true;
    }

    Player* executor = m_session->GetPlayer();
    Player* target = GetSelectedPlayer();
    if (!target)
        target = executor;

    Item* item = target->GetItemByPos(INVENTORY_SLOT_BAG_0, uint8(equipmentSlot));
    if (!item)
    {
        PSendSysMessage("%s 的装备槽位 %u 没有物品。", GetNameLink(target).c_str(), equipmentSlot);
        SetSentErrorMessage(true);
        return true;
    }

    if (!item->GetProto() || !sCustomItemAffixMgr.CanGenerateFor(*item->GetProto()))
    {
        PSendSysMessage("物品 %u 不满足暗黑装备条件，不能写入暗黑技能附魔槽。", item->GetEntry());
        SetSentErrorMessage(true);
        return true;
    }

    if (sCustomItemAffixMgr.HasCustomEnchantmentSlot(*item, enchantmentId))
    {
        PSendSysMessage("物品 %u 已经拥有暗黑技能附魔 %u。", item->GetEntry(), enchantmentId);
        SetSentErrorMessage(true);
        return true;
    }

    if (propSlotIndex == 4)
    {
        EnchantmentSlot autoSlot = PROP_ENCHANTMENT_SLOT_0;
        if (!sCustomItemAffixMgr.FindFirstEmptyCustomEnchantmentSlot(*item, autoSlot, &propSlotIndex))
        {
            PSendSysMessage("物品 %u 的 4 个暗黑属性槽都已占用；如需替换，请显式指定槽位 0 到 3。", item->GetEntry());
            SetSentErrorMessage(true);
            return true;
        }
    }

    EnchantmentSlot const propSlot = EnchantmentSlot(PROP_ENCHANTMENT_SLOT_0 + propSlotIndex);
    uint32 const oldEnchantmentId = item->GetEnchantmentId(propSlot);

    target->ApplyEnchantment(item, propSlot, false);
    item->SetEnchantment(propSlot, enchantmentId, 0, 0, executor->GetObjectGuid());
    target->ApplyEnchantment(item, propSlot, true);
    item->SetState(ITEM_CHANGED, target);

    PSendSysMessage("已为 %s 的物品 %u（装备槽 %u）暗黑属性槽 %u 写入技能附魔 %u，原附魔为 %u。",
                    GetNameLink(target).c_str(), item->GetEntry(), equipmentSlot, propSlotIndex,
                    enchantmentId, oldEnchantmentId);

    if (target != executor)
        target->GetSession()->SendNotification("GM 已为你的物品 %u 写入暗黑技能附魔 %u。", item->GetEntry(), enchantmentId);

    sLog.Out(LOG_BASIC, LOG_LVL_DETAIL,
             "Diablo enchant GM command set enchantment %u on item %u slot %u prop slot %u for %s (old %u).",
             enchantmentId, item->GetEntry(), equipmentSlot, propSlotIndex, target->GetName(), oldEnchantmentId);
    return true;
}

bool ChatHandler::HandleDiabloMagicFindCommand(char* /*args*/)
{
    Player* target = GetSelectedPlayer();
    if (!target)
        target = m_session->GetPlayer();

    float const rawBonus = target->GetTotalAuraModifier(SPELL_AURA_DIABLO_MAGIC_FIND);
    float const effectiveBonus = rawBonus > 0.0f ? rawBonus : 0.0f;
    float const multiplier = 1.0f + effectiveBonus / 100.0f;

    PSendSysMessage("%s 当前 MF/掉落概率加成：%.0f%%，需要掷骰的非任务掉落倍率：%.2fx。",
                    GetNameLink(target).c_str(), effectiveBonus, multiplier);
    return true;
}

bool ChatHandler::HandleDiabloHonorCommand(char* args)
{
    Player* target = GetSelectedPlayer();
    if (!target)
        target = m_session->GetPlayer();

    // 无参数：查询
    if (!args || !*args)
    {
        PSendSysMessage("%s 荣誉 rank points：%.2f；本周 CP 记录条数：%u；泰坦荣誉开关：%s。",
                        GetNameLink(target).c_str(),
                        target->GetHonorMgr().GetRankPoints(),
                        uint32(target->GetHonorMgr().GetHonorCP().size()),
                        sWorld.getConfig(CONFIG_BOOL_DIABLO_TITAN_HONOR_ENABLE) ? "开" : "关");
        return true;
    }

    float amount = 0.0f;
    if (!ExtractFloat(&args, amount) || amount == 0.0f)
    {
        PSendSysMessage("用法：.diablo honor [+/-数量]  无参数则查询。");
        SetSentErrorMessage(true);
        return false;
    }

    if (amount > 0.0f)
    {
        if (!target->GetHonorMgr().Add(amount, BONUS, target))
        {
            PSendSysMessage("增加荣誉失败。");
            SetSentErrorMessage(true);
            return true;
        }
        PSendSysMessage("已给 %s 增加荣誉 +%.0f。", GetNameLink(target).c_str(), amount);
    }
    else
    {
        // 负值：直接扣 rank points（不写 CP 负记录，避免复杂）
        float const cur = target->GetHonorMgr().GetRankPoints();
        float const next = cur + amount; // amount 为负
        target->GetHonorMgr().SetRankPoints(next > 0.0f ? next : 0.0f);
        target->GetHonorMgr().Update();
        PSendSysMessage("已给 %s 调整荣誉 rank points：%.2f -> %.2f。",
                        GetNameLink(target).c_str(), cur, target->GetHonorMgr().GetRankPoints());
    }
    return true;
}
