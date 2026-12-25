/*
 * This file is part of the CMaNGOS Project. See AUTHORS file for Copyright information
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#include "AuctionHouseBot.h"
#include "BattleGround/BattleGroundMgr.h"
#include "Common.h"
#include "Globals/ObjectMgr.h"
#include "Log/Log.h"
#include "Policies/Singleton.h"
#include "Util/ProgressBar.h"
#include "Server/DBCEnums.h"
#include "SystemConfig.h"
#include "World/World.h"

#include <limits>

extern LootStore LootTemplates_Reference;

// Format is YYYYMMDDRR where RR is the change in the conf file
// for that day.
#define AUCTIONHOUSEBOT_CONF_VERSION    2021011201

INSTANTIATE_SINGLETON_1(AuctionHouseBot);

AuctionHouseBot::AuctionHouseBot() : m_configFileName(_AUCTIONHOUSEBOT_CONFIG), m_houseAction(-1)
{
}

AuctionHouseBot::~AuctionHouseBot()
{
}

void AuctionHouseBot::Initialize()
{
    if (!m_ahBotCfg.SetSource(m_configFileName, "Mangosd_"))
    {
        // set buy/sell chance to 0, this prevents Update() from accessing uninitialized variables
        m_chanceBuy = 0;
        m_chanceSell = 0;
        sLog.outString("AHBot is disabled. Unable to open configuration file(%s).", m_configFileName.c_str());
        return;
    }
    sLog.outString("AHBot using configuration file %s", m_ahBotCfg.GetFilename().c_str());

    m_chanceSell = GetMinMaxConfig("AuctionHouseBot.Chance.Sell", 0, 100, 10);
    m_chanceBuy = GetMinMaxConfig("AuctionHouseBot.Chance.Buy", 0, 100, 10);
    m_maxItemCount = GetMinMaxConfig("AuctionHouseBot.Items.MaxPerItem", 0, 1000000, 0);

    sLog.outString("AHBot selling items: %s", m_chanceSell > 0 ? "Enabled" : "Disabled");
    sLog.outString("AHBot buying items: %s", m_chanceBuy > 0 ? "Enabled" : "Disabled");

    if (m_chanceSell > 0 || m_chanceBuy > 0)
    {
        // creature loot
        ParseLootConfig("AuctionHouseBot.Loot.Creature.Normal", m_creatureLootNormalConfig);
        ParseLootConfig("AuctionHouseBot.Loot.Creature.Elite", m_creatureLootEliteConfig);
        ParseLootConfig("AuctionHouseBot.Loot.Creature.RareElite", m_creatureLootRareEliteConfig);
        ParseLootConfig("AuctionHouseBot.Loot.Creature.WorldBoss", m_creatureLootWorldBossConfig);
        ParseLootConfig("AuctionHouseBot.Loot.Creature.Rare", m_creatureLootRareConfig);
        FillUintVectorFromQuery("SELECT entry FROM creature_template WHERE `rank` = 0 AND entry IN (SELECT entry FROM creature_loot_template)", m_creatureLootNormalTemplates);
        FillUintVectorFromQuery("SELECT entry FROM creature_template WHERE `rank` = 1 AND entry IN (SELECT entry FROM creature_loot_template)", m_creatureLootEliteTemplates);
        FillUintVectorFromQuery("SELECT entry FROM creature_template WHERE `rank` = 2 AND entry IN (SELECT entry FROM creature_loot_template)", m_creatureLootRareEliteTemplates);
        FillUintVectorFromQuery("SELECT entry FROM creature_template WHERE `rank` = 3 AND entry IN (SELECT entry FROM creature_loot_template)", m_creatureLootWorldBossTemplates);
        FillUintVectorFromQuery("SELECT entry FROM creature_template WHERE `rank` = 4 AND entry IN (SELECT entry FROM creature_loot_template)", m_creatureLootRareTemplates);

        // disenchant loot
        ParseLootConfig("AuctionHouseBot.Loot.Disenchant", m_disenchantLootConfig);
        FillUintVectorFromQuery("SELECT DISTINCT entry FROM disenchant_loot_template", m_disenchantLootTemplates);

        // fishing loot
        ParseLootConfig("AuctionHouseBot.Loot.Fishing", m_fishingLootConfig);
        FillUintVectorFromQuery("SELECT DISTINCT entry FROM fishing_loot_template", m_fishingLootTemplates);

        // gameobject loot
        ParseLootConfig("AuctionHouseBot.Loot.Gameobject", m_gameobjectLootConfig);
        FillUintVectorFromQuery("SELECT DISTINCT entry FROM gameobject_loot_template WHERE entry IN (SELECT data1 FROM gameobject_template WHERE entry IN (SELECT id FROM gameobject WHERE spawntimesecsmax > 0))", m_gameobjectLootTemplates);

        // skinning loot
        ParseLootConfig("AuctionHouseBot.Loot.Skinning", m_skinningLootConfig);
        FillUintVectorFromQuery("SELECT DISTINCT entry FROM skinning_loot_template", m_skinningLootTemplates);

        // profession items (different than the loot above, but use similar config)
        ParseLootConfig("AuctionHouseBot.Items.Profession", m_professionItemsConfig);
        FillUintVectorFromQuery("SELECT entry FROM item_template WHERE entry IN (SELECT EffectItemType1 FROM spell_template WHERE attributes & 32 AND attributes & 65536)", m_professionItems);

        // item level constraints (sets RequiredLevel and ItemLevel caps for items listed on the AH)
        ParseLevelConstraints();

        // vendor items (used to prevent items being bought from vendor and sold at ah for profit)
        std::vector<uint32> tmpVector;
        FillUintVectorFromQuery("SELECT item FROM npc_vendor", tmpVector);
        std::copy(tmpVector.begin(), tmpVector.end(), std::inserter(m_vendorItems, m_vendorItems.end()));

        // item value
        ParseItemValueConfig("AuctionHouseBot.Value.Poor", m_itemValue[ITEM_QUALITY_POOR]);
        ParseItemValueConfig("AuctionHouseBot.Value.Normal", m_itemValue[ITEM_QUALITY_NORMAL]);
        ParseItemValueConfig("AuctionHouseBot.Value.Uncommon", m_itemValue[ITEM_QUALITY_UNCOMMON]);
        ParseItemValueConfig("AuctionHouseBot.Value.Rare", m_itemValue[ITEM_QUALITY_RARE]);
        ParseItemValueConfig("AuctionHouseBot.Value.Epic", m_itemValue[ITEM_QUALITY_EPIC]);
        ParseItemValueConfig("AuctionHouseBot.Value.Legendary", m_itemValue[ITEM_QUALITY_LEGENDARY]);
        ParseItemValueConfig("AuctionHouseBot.Value.Artifact", m_itemValue[ITEM_QUALITY_ARTIFACT]);

        // item value for items sold by vendors
        m_vendorValue = m_ahBotCfg.GetBoolDefault("AuctionHouseBot.Value.Vendor", true);

        // Selling fallback for items without NPC buy or sell prices (copper per item level).
        m_sellUnpricedItems = m_ahBotCfg.GetBoolDefault("AuctionHouseBot.Sell.UnpricedItems", true);
        m_fallbackItemValue = GetMinMaxConfig("AuctionHouseBot.Value.Fallback", 0, 1000000, 100);

        // item value variance
        m_valueVariance = GetMinMaxConfig("AuctionHouseBot.Value.Variance", 0, 100, 10);

        // auction min/max bid
        m_auctionBidMin = GetMinMaxConfig("AuctionHouseBot.Bid.Min", 0, 100, 75);
        m_auctionBidMax = GetMinMaxConfig("AuctionHouseBot.Bid.Max", 0, 100, 90);
        if (m_auctionBidMin > m_auctionBidMax)
        {
            sLog.outError("AHBot error: AuctionHouseBot.Bid.Min must be less or equal to AuctionHouseBot.Bid.Max. Setting Bid.Min equal to Bid.Max.");
            m_auctionBidMin = m_auctionBidMax;
        }

        // auction min/max time
        m_auctionTimeMin = GetMinMaxConfig("AuctionHouseBot.Time.Min", 1, 72, 2);
        m_auctionTimeMax = GetMinMaxConfig("AuctionHouseBot.Time.Max", 1, 72, 24);
        if (m_auctionTimeMin > m_auctionTimeMax)
        {
            sLog.outError("AHBot error: AuctionHouseBot.Time.Min must be less or equal to AuctionHouseBot.Time.Max. Setting Time.Min equal to Time.Max.");
            m_auctionTimeMin = m_auctionTimeMax;
        }

        // buy item value
        m_buyValue = GetMinMaxConfig("AuctionHouseBot.Buy.Value", 0, 200, 90);

        // overridden items
        m_itemData.clear();
        auto queryResult = CharacterDatabase.PQuery("SELECT item, value, add_chance, min_amount, max_amount FROM ahbot_items");
        if (queryResult)
        {
            do
            {
                Field* fields = queryResult->Fetch();
                uint32 itemId = fields[0].GetUInt32();
                AuctionHouseBotItemData itemData;
                itemData.Value = fields[1].GetUInt32();
                itemData.AddChance = fields[2].GetUInt32();
                itemData.MinAmount = fields[3].GetUInt32();
                itemData.MaxAmount = fields[4].GetUInt32();
                m_itemData[itemId] = itemData;
            }
            while (queryResult->NextRow());
        }
    }
}

namespace
{
bool CanListItem(ItemPrototype const& item)
{
    return (item.Bonding == NO_BIND || item.Bonding == BIND_WHEN_EQUIPPED || item.Bonding == BIND_WHEN_USE) &&
        !(item.Flags & ITEM_FLAG_CONJURED) && !item.Duration && item.GetMaxStackSize() > 0;
}
}

void AuctionHouseBot::RefreshDropStock()
{
    m_lootLoadVersion = LootStore::GetLoadVersion();
    std::unordered_map<uint32, float> chances;
    for (LootStore const* store : { &LootTemplates_Creature, &LootTemplates_Disenchant, &LootTemplates_Fishing,
        &LootTemplates_Gameobject, &LootTemplates_Item, &LootTemplates_Mail, &LootTemplates_Pickpocketing, &LootTemplates_Skinning })
        store->CollectDropChances(chances);
    LootTemplates_Reference.CollectDropChances(chances, &sBattleGroundMgr.GetUsedRefLootIds());

    m_dropStock.clear();
    for (auto const& [itemId, chance] : chances)
        if (ItemPrototype const* item = ObjectMgr::GetItemPrototype(itemId); item && CanListItem(*item))
            m_dropStock.emplace(itemId, 1 + uint32(chance / 25.0f));

    sLog.outString("AHBot drop stock: %zu tradeable loot items", m_dropStock.size());
}

uint32 AuctionHouseBot::ListItems(AuctionHouseObject& house, AuctionHouseEntry const* houseEntry, ItemPrototype const& prototype,
    uint32 count, uint32 unitPrice, uint32& listingBudget)
{
    uint32 listed = 0;
    while (listed < count && listingBudget)
    {
        uint32 const stack = std::min(count - listed, prototype.GetMaxStackSize());
        Item* item = Item::CreateItem(prototype.ItemId, stack);
        if (!item)
            break;

        uint32 const buyout = uint32(std::min<uint64>(uint64(unitPrice) * stack, MAX_MONEY_AMOUNT));
        uint32 const bid = uint32(uint64(buyout) * urand(m_auctionBidMin, m_auctionBidMax) / 100);
        house.AddAuction(houseEntry, item, urand(m_auctionTimeMin, m_auctionTimeMax) * HOUR, bid, buyout);
        listed += stack;
        --listingBudget;
    }
    return listed;
}

void AuctionHouseBot::RestockDrops(AuctionHouseObject& house, AuctionHouseEntry const* houseEntry, std::unordered_map<uint32, uint64>& listedItemCounts)
{
    // Bound writes per tick and cover missing items before adding extra stock.
    uint32 listingBudget = 256;
    for (bool missingOnly : { true, false })
    {
        for (auto const& [itemId, stock] : m_dropStock)
        {
            if (!listingBudget)
                return;

            uint64& listed = listedItemCounts[itemId];
            uint32 target = missingOnly ? 1 : stock;
            if (m_maxItemCount)
                target = std::min(target, m_maxItemCount);
            if (listed >= target)
                continue;

            ItemPrototype const* prototype = ObjectMgr::GetItemPrototype(itemId);
            if (!prototype || !CanListItem(*prototype))
                continue;
            auto data = m_itemData.find(itemId);
            if (data != m_itemData.end() && !data->second.Value)
                continue; // An explicit per-item administrator blacklist.
            uint32 const value = data == m_itemData.end() ? CalculateBuyoutPrice(prototype, true, true) : data->second.Value;
            uint32 const unitPrice = std::max(1u, ValueWithVariance(value));
            listed += ListItems(house, houseEntry, *prototype, target - uint32(listed), unitPrice, listingBudget);
        }
    }
}

void AuctionHouseBot::Update(bool restockDrops)
{
    if (++m_houseAction >= MAX_AUCTION_HOUSE_TYPE * 2)
        m_houseAction = 0;

    AuctionHouseType houseType = AuctionHouseType(m_houseAction % MAX_AUCTION_HOUSE_TYPE);
    AuctionHouseEntry const* houseEntry = sAuctionHouseStore.LookupEntry(houseType == AUCTION_HOUSE_ALLIANCE ? 1 : (houseType == AUCTION_HOUSE_HORDE ? 6 : 7));
    AuctionHouseObject* auctionHouse = sAuctionMgr.GetAuctionsMap(houseEntry);
    if (m_houseAction < MAX_AUCTION_HOUSE_TYPE && m_chanceSell > 0)
    {
        bool const randomSale = urand(0, 99) < m_chanceSell;
        if (!randomSale && !restockDrops)
            return;

        if (restockDrops && m_lootLoadVersion != LootStore::GetLoadVersion())
            RefreshDropStock();

        // Count actual units from every seller in this market, excluding expired auctions.
        std::unordered_map<uint32, uint64> listedItemCounts;
        if (restockDrops || m_maxItemCount > 0)
        {
            time_t const now = sWorld.GetGameTime();
            for (auto const& auctionEntry : auctionHouse->GetAuctions())
            {
                AuctionEntry const* auction = auctionEntry.second;
                if (auction->expireTime > now)
                    listedItemCounts[auction->itemTemplate] += auction->itemCount;
            }
        }

        if (restockDrops)
            RestockDrops(*auctionHouse, houseEntry, listedItemCounts);
        if (!randomSale)
            return;

        // Lazy-refresh dynamic level
        if (m_useDynamicMaxLevel)
        {
            uint32 now = time(nullptr);
            if (now - m_lastLevelUpdateTime >= m_levelRefreshInterval)
            {
                UpdateDynamicMaxLevel();
                CalculateItemLevelCap();
                m_lastLevelUpdateTime = now;
            }
        }
        // Sell items
        std::unordered_map<uint32, uint32> itemMap;

        AddLootToItemMap(&LootTemplates_Creature, m_creatureLootNormalConfig, m_creatureLootNormalTemplates, itemMap);       // normal creature loot
        AddLootToItemMap(&LootTemplates_Creature, m_creatureLootEliteConfig, m_creatureLootEliteTemplates, itemMap);         // elite creature loot
        AddLootToItemMap(&LootTemplates_Creature, m_creatureLootRareEliteConfig, m_creatureLootRareEliteTemplates, itemMap); // rare elite creature loot
        AddLootToItemMap(&LootTemplates_Creature, m_creatureLootWorldBossConfig, m_creatureLootWorldBossTemplates, itemMap); // world boss creature loot
        AddLootToItemMap(&LootTemplates_Creature, m_creatureLootRareConfig, m_creatureLootRareTemplates, itemMap);           // rare creature loot

        AddLootToItemMap(&LootTemplates_Disenchant, m_disenchantLootConfig, m_disenchantLootTemplates, itemMap);             // disenchant loot
        AddLootToItemMap(&LootTemplates_Fishing, m_fishingLootConfig, m_fishingLootTemplates, itemMap);                      // fishing loot
        AddLootToItemMap(&LootTemplates_Gameobject, m_gameobjectLootConfig, m_gameobjectLootTemplates, itemMap);             // gameobject loot
        AddLootToItemMap(&LootTemplates_Skinning, m_skinningLootConfig, m_skinningLootTemplates, itemMap);                   // skinning loot

        // profession items are a bit different (not looted)
        if (m_professionItemsConfig[1] > 0 && m_professionItemsConfig[3] > 0 && m_professionItems.size() > 0)
        {
            int32 maxTemplates = m_professionItemsConfig[0] < 0 ? urand(0, m_professionItemsConfig[1] - m_professionItemsConfig[0]) + m_professionItemsConfig[0] : urand(m_professionItemsConfig[0], m_professionItemsConfig[1]);
            if (maxTemplates > 0)
            {
                for (int32 templateCounter = 0; templateCounter < maxTemplates; ++templateCounter)
                {
                    uint32 item = m_professionItems[urand(0, m_professionItems.size() - 1)];
                    ItemPrototype const* prototype = ObjectMgr::GetItemPrototype(item);
		    if (prototype &&
			(prototype->RequiredLevel > m_maxRequiredLevel ||
			 prototype->ItemLevel > m_maxItemLevel))
		        continue; // skip items too high level
                    if (!prototype || prototype->Quality == 0 || urand(0, (convertEnumToFlag(prototype->Quality)) - 1) > 0)
                        continue; // make it decreasingly likely that crafted items of higher quality is added to the auction house (white: 100%, green: 50%, blue: 25%, purple: 12.5%, ...)
                    uint32 count = (uint32) round((uint64)prototype->GetMaxStackSize() * urand(m_professionItemsConfig[2], m_professionItemsConfig[3]) / 100.0);
                    if (count <= 0)
                        count = 1;
                    itemMap[item] += count;
                }
            }
        }

        // remove items we've overridden (AddChance > 0) and add using given AddChance and stack size
        for (auto& itemData : m_itemData)
        {
            if (itemData.second.AddChance > 0) // replace normal loot sources with custom chance of adding item
                itemMap[itemData.first] = urand(0, 99) < itemData.second.AddChance ? urand(itemData.second.MinAmount, itemData.second.MaxAmount) : 0;
        }

        for (auto& itemEntry : itemMap)
        {
            ItemPrototype const* prototype = ObjectMgr::GetItemPrototype(itemEntry.first);
            if (!prototype || !CanListItem(*prototype))
                continue;
            auto iterator = m_itemData.find(prototype->ItemId);
            if (iterator != m_itemData.end() && iterator->second.Value == 0)
                continue; // item is blacklisted
            if (iterator == m_itemData.end() || iterator->second.AddChance == 0)
            {
                if (prototype->Flags & ITEM_FLAG_HAS_LOOT)
                    continue; // nor items containing loot
                if (m_itemValue[prototype->Quality][prototype->Class] == 0)
                    continue; // item class is filtered out
            }

            // Apply the same stock cap to loot, crafted items and explicit item overrides.
            uint32 itemCount = itemEntry.second;
            if (m_maxItemCount > 0)
            {
                uint64 const listedCount = listedItemCounts[itemEntry.first];
                if (listedCount >= m_maxItemCount)
                    continue;
                itemCount = std::min(itemCount, uint32(m_maxItemCount - listedCount));
            }

            uint32 itemValue = ValueWithVariance(iterator != m_itemData.end() ? iterator->second.Value : CalculateBuyoutPrice(prototype, true));
            if (itemValue == 0)
                continue; // Do not create items that cannot be priced.
            uint32 listingBudget = std::numeric_limits<uint32>::max();
            ListItems(*auctionHouse, houseEntry, *prototype, itemCount, itemValue, listingBudget);
        }
    } else if (m_houseAction >= MAX_AUCTION_HOUSE_TYPE && urand(0, 99) < m_chanceBuy)
    {
        // Buy items
        AuctionHouseObject::AuctionEntryMapBounds bounds = auctionHouse->GetAuctionsBounds();
        std::vector<AuctionEntry*> buyoutAuctions;
        for (AuctionHouseObject::AuctionEntryMap::const_iterator itr = bounds.first; itr != bounds.second; ++itr)
        {
            AuctionEntry* auction = itr->second;
            if (auction->owner == 0 && auction->bid == 0)
                continue; // ignore bidding/buying auctions that were created by ahbot and not bidded on by player
            Item* item = sAuctionMgr.GetAItem(auction->itemGuidLow);
            if (!item)
                continue; // shouldn't happen, but apparently it does(?)
            auto prototype = item->GetProto();
            if (!prototype)
                continue; // shouldn't happen
            auto iterator = m_itemData.find(prototype->ItemId);
            if (iterator != m_itemData.end() && iterator->second.Value == 0)
                continue; // item is blacklisted

            uint32 buyItemCheck = ValueWithVariance(iterator != m_itemData.end() ? iterator->second.Value : CalculateBuyoutPrice(prototype));
            buyItemCheck *= item->GetCount();
            uint32 bidPrice = auction->bid + auction->GetAuctionOutBid();
            if (auction->startbid > bidPrice)
                bidPrice = auction->startbid;
            if (auction->buyout > 0 && buyItemCheck > auction->buyout)
                buyoutAuctions.push_back(auction); // can't buyout item here as that modifies the AuctionEntryMap, invalidating the iterator
            else if (buyItemCheck > bidPrice)
                auction->UpdateBid(bidPrice);
        }
        for (auto auction : buyoutAuctions)
            auction->UpdateBid(auction->buyout);
    }
}

bool AuctionHouseBot::ReloadAllConfig()
{
    Initialize();
    return true;
}

void AuctionHouseBot::Rebuild(bool all)
{
    sLog.outString("AHBot: Rebuilding auction house items");
    for (uint32 i = 0; i < MAX_AUCTION_HOUSE_TYPE; ++i)
    {
        AuctionHouseObject::AuctionEntryMapBounds bounds = sAuctionMgr.GetAuctionsMap(AuctionHouseType(i))->GetAuctionsBounds();
        for (AuctionHouseObject::AuctionEntryMap::const_iterator itr = bounds.first; itr != bounds.second; ++itr)
        {
            AuctionEntry* entry = itr->second;
            if (!entry->owner)
            {
                // ahbot auction
                if (all || entry->bid == 0) // expire auction if no bid or forced
                    entry->expireTime = sWorld.GetGameTime();
            }
        }
    }
    // refill auction house with items, simulating typical max amount of items available after some time
    uint32 updateCounter = ((m_auctionTimeMax - m_auctionTimeMin) / 2 + m_auctionTimeMin) * 90;
    for (uint32 i = 0; i < updateCounter; ++i)
    {
        if (m_houseAction >= MAX_AUCTION_HOUSE_TYPE - 1)
            m_houseAction = -1; // this prevents AHBot from buying items when refilling
        Update(false);
    }
}

void AuctionHouseBot::PrepareStatusInfos(AuctionHouseBotStatusInfo& statusInfo) const
{
    for (uint32 i = 0; i < MAX_AUCTION_HOUSE_TYPE; ++i)
    {
        statusInfo[i].ItemsCount = 0;

        for (unsigned int& j : statusInfo[i].QualityInfo)
            j = 0;

        AuctionHouseObject::AuctionEntryMapBounds bounds = sAuctionMgr.GetAuctionsMap(AuctionHouseType(i))->GetAuctionsBounds();
        for (AuctionHouseObject::AuctionEntryMap::const_iterator itr = bounds.first; itr != bounds.second; ++itr)
        {
            AuctionEntry* entry = itr->second;
            if (Item* item = sAuctionMgr.GetAItem(entry->itemGuidLow))
            {
                ItemPrototype const* prototype = item->GetProto();
                if (!entry->owner)
                {
                    // count only ahbot auctions
                    if (prototype->Quality < MAX_ITEM_QUALITY)
                        ++statusInfo[i].QualityInfo[prototype->Quality];

                    ++statusInfo[i].ItemsCount;
                }
            }
        }
    }
}

void AuctionHouseBot::SetItemData(uint32 item, AuctionHouseBotItemData& itemData, bool reset)
{
    static SqlStatementID delItem;
    SqlStatement stmt = CharacterDatabase.CreateStatement(delItem, "DELETE FROM ahbot_items WHERE item = ?");
    stmt.PExecute(item);

    if (reset)
    {
        m_itemData.erase(item);
        return;
    }
    ItemPrototype const* prototype = ObjectMgr::GetItemPrototype(item);
    if (!prototype)
        return;

    if (itemData.AddChance > 100)
        itemData.AddChance = 100;

    if (itemData.MinAmount == 0)
        itemData.MinAmount = prototype->GetMaxStackSize();
    if (itemData.MaxAmount == 0)
        itemData.MaxAmount = prototype->GetMaxStackSize();
    if (itemData.MaxAmount < itemData.MinAmount)
        itemData.MaxAmount = itemData.MinAmount;

    m_itemData[item] = itemData;

    static SqlStatementID addItem;
    stmt = CharacterDatabase.CreateStatement(addItem, "INSERT INTO ahbot_items (item, value, add_chance, min_amount, max_amount) VALUES (?, ?, ?, ?, ?)");
    stmt.addUInt32(item);
    stmt.addUInt32(itemData.Value);
    stmt.addUInt32(itemData.AddChance);
    stmt.addUInt32(itemData.MinAmount);
    stmt.addUInt32(itemData.MaxAmount);
    stmt.Execute();
}

AuctionHouseBotItemData AuctionHouseBot::GetItemData(uint32 item)
{
    auto iterator = m_itemData.find(item);
    if (iterator != m_itemData.end())
        return iterator->second;

    // item data not overridden, set MinAmount/MaxAmount to 0 (those values can normally never be 0) as a means to alert requester that item data is not overridden
    AuctionHouseBotItemData itemData;
    ItemPrototype const* prototype = ObjectMgr::GetItemPrototype(item);
    itemData.Value = prototype ? CalculateBuyoutPrice(prototype, true) : 0;
    return itemData;
}

uint32 AuctionHouseBot::GetMinMaxConfig(const char* config, uint32 minValue, uint32 maxValue, uint32 defaultValue)
{
    uint32 field = m_ahBotCfg.GetIntDefault(config, defaultValue);
    if (field < minValue)
    {
        sLog.outError("AHBot error: %s must be between %u and %u. Setting value to %u.", config, minValue, maxValue, defaultValue);
        field = defaultValue;
    } else if (field > maxValue)
    {
        sLog.outError("AHBot error: %s must be between %u and %u. Setting value to %u.", config, minValue, maxValue, defaultValue);
        field = defaultValue;
    }
    return field;
}

void AuctionHouseBot::ParseLootConfig(char const* fieldname, std::vector<int32>& lootConfig)
{
    std::stringstream includeStream(m_ahBotCfg.GetStringDefault(fieldname));
    std::string temp;
    lootConfig.clear();
    while (getline(includeStream, temp, ','))
        lootConfig.push_back(atoi(temp.c_str()));
    if (lootConfig.size() > 4)
        sLog.outError("AHBot error: Too many values specified for field %s (%lu), 4 values required. Additional values ignored.", fieldname, lootConfig.size());
    else if (lootConfig.size() < 4)
    {
        sLog.outError("AHBot error: Too few values specified for field %s (%lu), 4 values required. Setting 0 for remaining values.", fieldname, lootConfig.size());
        while (lootConfig.size() < 4)
            lootConfig.push_back(0);
    }
    for (uint32 index = 1; index < 4; ++index)
    {
        if (lootConfig[index] < 0)
        {
            sLog.outError("AHBot error: %s value (%d) for field %s should not be a negative number, setting value to 0.", (index == 1 ? "Second" : (index == 2 ? "Third" : "Fourth")), lootConfig[1], fieldname);
            lootConfig[index] = 0;
        }
    }
    if (lootConfig[0] > lootConfig[1])
    {
        sLog.outError("AHBot error: First value (%d) must be less than or equal to second value (%d) for field %s. Setting first value to second value.", lootConfig[0], lootConfig[1], fieldname);
        lootConfig[0] = lootConfig[1];
    }
    if (lootConfig[2] > lootConfig[3])
    {
        sLog.outError("AHBot error: Third value (%d) must be less than or equal to fourth value (%d) for field %s. Setting third value to fourth value.", lootConfig[2], lootConfig[3], fieldname);
        lootConfig[2] = lootConfig[3];
    }
}

void AuctionHouseBot::FillUintVectorFromQuery(char const* query, std::vector<uint32>& lootTemplates)
{
    lootTemplates.clear();
    if (auto queryResult = WorldDatabase.PQuery("%s", query))
    {
        BarGoLink bar(queryResult->GetRowCount());
        do
        {
            bar.step();
            Field* fields = queryResult->Fetch();
            uint32 entry = fields[0].GetUInt32();
            if (!entry)
                continue;
            lootTemplates.push_back(fields[0].GetUInt32());
        } while (queryResult->NextRow());
    }
}

void AuctionHouseBot::ParseLevelConstraints()
{
    // Get settings from config
    m_useDynamicMaxLevel = m_ahBotCfg.GetBoolDefault("AuctionHouseBot.Level.DynamicMaxRequired", false);
    m_ignoreGm = m_ahBotCfg.GetBoolDefault("AuctionHouseBot.Level.IgnoreGmAccounts", false);
    m_levelRefreshInterval = m_ahBotCfg.GetIntDefault("AuctionHouseBot.Level.DynamicRefreshInterval", 10) * MINUTE;
    m_lastLevelUpdateTime = time(nullptr);
    m_maxRequiredLevel = GetMinMaxConfig("AuctionHouseBot.Level.MaxRequired", 1, STRONG_MAX_LEVEL, DEFAULT_MAX_LEVEL);

    if (m_useDynamicMaxLevel)
    {
	UpdateDynamicMaxLevel();
    }
    else
    {
	sLog.outString("AHBot Static max required level set to %u", m_maxRequiredLevel);
    }

    CalculateItemLevelCap();

    m_lastLevelUpdateTime = time(nullptr); // So we don't instantly recalc after startup
}

void AuctionHouseBot::UpdateDynamicMaxLevel()
{
    // Attempt to query all online characters ordered by level
    if (auto result = CharacterDatabase.PQuery("SELECT account, level FROM characters WHERE online = 1 ORDER BY level DESC"))
    {
	// Always grab the first result as fallback (highest overall)
	Field* firstRow = result->Fetch();
	uint32 firstAcct = firstRow[0].GetUInt32();
	uint32 fallbackLevel = firstRow[1].GetUInt32();
	m_maxRequiredLevel = fallbackLevel;

	if (m_ignoreGm)
	{
	    std::set<uint32> gmAccounts;
	    // Collect GM accounts
	    if (auto gmResult = LoginDatabase.PQuery("SELECT id FROM account WHERE gmlevel > 0"))
	    {
		do
		{
		    Field* field = gmResult->Fetch();
		    gmAccounts.insert(field[0].GetUInt32());
		} while (gmResult->NextRow());
	    }

            // Look for highest non-GM character
	    if (gmAccounts.count(firstAcct) == 0)
	    {
		sLog.outString("AHBot Dynamic max required level (excluding GMs) set to %u", fallbackLevel);
	    }
	    else
	    {
		bool foundNonGm = false;
		while (result->NextRow())
		{
		    Field* row = result->Fetch();
		    uint32 accId = row[0].GetUInt32();
		    uint32 level = row[1].GetUInt32();

		    if (gmAccounts.count(accId) == 0)
		    {
			m_maxRequiredLevel = level;
			foundNonGm = true;
			sLog.outString("AHBot Dynamic max required level (excluding GMs) set to %u", m_maxRequiredLevel);
			break;
		    }
		}

		if (!foundNonGm)
		{
		    sLog.outString("AHBot Notice: No non-GM players online. Fallback max required level (including GMs) set to %u", fallbackLevel);
		}
	    }
	}
	else
	{
	    sLog.outString("AHBot Dynamic max required level set to %u", m_maxRequiredLevel);
	}
    }
    else
    {
	sLog.outError("AHBot Error: No online characters found. Retaining static max required level %u", m_maxRequiredLevel);
    }
}

void AuctionHouseBot::CalculateItemLevelCap()
{
    if (m_maxRequiredLevel >= DEFAULT_MAX_LEVEL)
    {
        m_maxItemLevel = STRONG_MAX_LEVEL;
        sLog.outString("AHBot ItemLevel cap removed (set to %u) because max required level is >= %u.", STRONG_MAX_LEVEL, DEFAULT_MAX_LEVEL);
    }
    else
    {
        m_maxItemLevel = m_maxRequiredLevel + 5; // Typical item level is required level + 5
    }
}


void AuctionHouseBot::ParseItemValueConfig(char const* fieldname, std::vector<uint32>& itemValues)
{
    std::stringstream includeStream(m_ahBotCfg.GetStringDefault(fieldname));
    std::string temp;
    for (uint32 index = 0; getline(includeStream, temp, ','); ++index)
    {
        if (index < itemValues.size())
            itemValues[index] = atoi(temp.c_str());
    }
}

void AuctionHouseBot::AddLootToItemMap(LootStore* store, std::vector<int32>& lootConfig, std::vector<uint32>& lootTemplates, std::unordered_map<uint32, uint32>& itemMap)
{
    if (lootConfig[1] <= 0 || lootConfig[3] <= 0 || lootTemplates.empty())
        return;
    int32 maxTemplates = lootConfig[0] < 0 ? urand(0, lootConfig[1] - lootConfig[0]) + lootConfig[0] : urand(lootConfig[0], lootConfig[1]);
    if (maxTemplates <= 0)
        return;
    for (int32 templateCounter = 0; templateCounter < maxTemplates; ++templateCounter)
    {
        uint32 lootTemplate = urand(0, lootTemplates.size() - 1);
        LootTemplate const* lootTable = store->GetLootFor(lootTemplates[lootTemplate]);
        if (!lootTable)
            continue;
        std::unique_ptr<Loot> loot = std::make_unique<Loot>(LOOT_DEBUG);
        for (uint32 repeat = urand(lootConfig[2], lootConfig[3]); repeat > 0; --repeat)
            lootTable->Process(*loot, nullptr, store->IsRatesAllowed());

        LootItem* lootItem;
        for (uint32 slot = 0; (lootItem = loot->GetLootItemInSlot(slot)); ++slot)
	{
	    ItemPrototype const* prototype = sItemStorage.LookupEntry<ItemPrototype>(lootItem->itemId);
	    if (prototype && 
		(prototype->RequiredLevel > m_maxRequiredLevel ||
		 prototype->ItemLevel > m_maxItemLevel))
	        continue;

	    itemMap[lootItem->itemId] += lootItem->count;
	}
    }
}

uint32 AuctionHouseBot::CalculateBuyoutPrice(ItemPrototype const* prototype, bool allowFallback, bool stockRequired)
{
    uint64 buyoutPrice = prototype->BuyPrice;
    // test whether we have a buy price or if buy price greatly exceed sell price (causes item to be valued too high, notably arrows/shells do this)
    // if using sell price then price must be multiplied by 4 if white or gray item, 5 if green or better to match expected buy price
    if (buyoutPrice == 0 || (prototype->SellPrice > 0 && buyoutPrice / prototype->SellPrice > 5))
        buyoutPrice = uint64(prototype->SellPrice) * (prototype->Quality <= ITEM_QUALITY_NORMAL ? 4 : 5);

    // Only sell unpriced items at the fallback value; do not use it as a buying budget.
    bool const useFallback = allowFallback && buyoutPrice == 0 &&
        (stockRequired || (m_sellUnpricedItems && m_fallbackItemValue > 0));
    if (useFallback)
        buyoutPrice = uint64(std::max({uint32(1), prototype->ItemLevel, prototype->RequiredLevel})) * std::max(1u, m_fallbackItemValue);

    // Bound the base value before applying a potentially large configured percentage.
    buyoutPrice = std::min<uint64>(buyoutPrice, MAX_MONEY_AMOUNT);
    // multiply buyoutPrice with item quality price percentage
    // if item is sold by a vendor and vendor value is forced, then multiply by 100 (setting vendor price)
    uint32 valuePercentage = m_vendorValue && m_vendorItems.find(prototype->ItemId) != m_vendorItems.end() ? 100 : m_itemValue[prototype->Quality][prototype->Class];
    if (stockRequired && valuePercentage == 0)
        valuePercentage = 100; // Quality/class filters apply to random sales, not drop coverage.
    buyoutPrice = buyoutPrice * valuePercentage / 100;
    if (stockRequired || (useFallback && valuePercentage > 0))
        buyoutPrice = std::max<uint64>(1, buyoutPrice);
    return uint32(std::min<uint64>(buyoutPrice, MAX_MONEY_AMOUNT));
}

uint32 AuctionHouseBot::ValueWithVariance(uint32 itemValue)
{
    int32 const variance = int32(urand(0, m_valueVariance * 2 + 1)) - int32(m_valueVariance);
    int64 const value = int64(itemValue) + int64(variance) * (itemValue / 100);
    return uint32(std::clamp<int64>(value, 0, MAX_MONEY_AMOUNT));
}
