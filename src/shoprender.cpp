// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "shoprender.h"

#include <algorithm>
#include <tuple>
#include <type_traits>

#include "util/text.h"

namespace {

    constexpr int kMaxCharactersInPost = 50000;
    constexpr int kSpoilerOverhead = 19; // "[spoiler][/spoiler]" length

    // Buyout grouping order for shop generation: items sharing one buyout
    // render under one spoiler.
    bool buyoutLess(const Buyout &a, const Buyout &b)
    {
        if (a.type != b.type) {
            return a.type < b.type;
        } else if (a.currency != b.currency) {
            return a.currency < b.currency;
        } else if (a.value != b.value) {
            return a.value < b.value;
        } else {
            return false;
        }
    }

    QString spoilerBuyout(const Buyout &bo)
    {
        QString out = "";
        // The prefix ends with a space of its own (" ~b/o "), so none is
        // added before the number: T22's title is " ~price 321 divine".
        out += "[spoiler=\"" + bo.buyoutTypeAsPrefix();
        if (bo.isPriced()) {
            out += bo.amountAsText() + " " + bo.currencyAsWord();
        }
        out += "\"]";
        return out;
    }

} // namespace

RenderedShop renderShop(const ShopRenderInput &input)
{
    RenderedShop shop;
    QString data = "";

    // Sorted so items sharing a buyout render together. A stash item whose
    // tab the index does not list cannot be linked; it is left out here,
    // before the price groups are formed, so a price none of whose items
    // can be linked writes no spoiler.
    struct Postable
    {
        const ShopRenderItem *item;
        QString link;
    };
    std::vector<Postable> postable;
    postable.reserve(input.items.size());
    for (const auto &item : input.items) {
        const ItemLocation &loc = item.location;
        if (loc.type() == ItemLocationType::CHARACTER) {
            postable.push_back({&item, loc.getForumCode(input.realm, input.league, 0)});
        } else if (const auto index = input.tab_index.find(loc.id());
                   index != input.tab_index.end()) {
            postable.push_back({&item, loc.getForumCode(input.realm, input.league, index->second)});
        } else {
            shop.unlinked.push_back(item);
        }
    }
    // Within a price, items follow their name, their id and then their
    // link, never the order they were captured in: mid-refresh that order
    // is the published copy's, which is unspecified (M2 D6), and an order
    // that changed with it would change the post and its hash. Name and id
    // are the refreshed item list's own order (Item::operator<); two items
    // equal in all three render the same text, so the order is total on
    // what the post holds.
    std::sort(postable.begin(), postable.end(), [](const Postable &a, const Postable &b) {
        if (buyoutLess(a.item->price.buyout(), b.item->price.buyout())) {
            return true;
        }
        if (buyoutLess(b.item->price.buyout(), a.item->price.buyout())) {
            return false;
        }
        return std::tie(a.item->pretty_name, a.item->id, a.link)
               < std::tie(b.item->pretty_name, b.item->id, b.link);
    });

    // The items each page holds, which a template without "[items]" lists
    // none of.
    std::vector<ListedItem> listed;
    if (!postable.empty()) {
        Buyout current_bo = postable[0].item->price.buyout();
        data += spoilerBuyout(current_bo);
        for (const auto &[item, item_string] : postable) {
            const Buyout &bo = item->price.buyout();
            if (bo.type != current_bo.type || bo.currency != current_bo.currency
                || bo.value != current_bo.value) {
                current_bo = bo;
                data += "[/spoiler]";
                data += spoilerBuyout(current_bo);
            }
            const size_t n = data.size() + item_string.size() + input.shop_template.size()
                             + kSpoilerOverhead + QStringLiteral("[/spoiler]").size();
            if (n > kMaxCharactersInPost) {
                data += "[/spoiler]";
                shop.pages.push_back(data);
                data = spoilerBuyout(current_bo);
                data += item_string;
            } else {
                data += item_string;
            }
            listed.push_back({*item, shop.pages.size()});
        }
        // The last price spoiler is closed like every other (T22).
        data += "[/spoiler]";
        shop.pages.push_back(data);
    }

    if (input.shop_template.contains(kShopTemplateItems)) {
        shop.listed = std::move(listed);
    }
    for (auto &page : shop.pages) {
        page = QString(input.shop_template)
                   .replace(kShopTemplateItems, "[spoiler]" + page + "[/spoiler]");
    }

    shop.hash = Util::md5(shop.pages.join(";"));
    return shop;
}

// AGENTS.md, "Pricing and shop": a price set in the game is never posted.
static_assert(!std::is_constructible_v<PostablePrice, Buyout>
                  && !std::is_convertible_v<Buyout, PostablePrice>
                  && !std::is_default_constructible_v<PostablePrice>,
              "Only EffectivePrice::postable makes a PostablePrice");
static_assert(std::is_constructible_v<ShopRenderItem, QString, ItemLocation, PostablePrice, QString>,
              "The control of the next line: an item is made from its four fields");
static_assert(!std::is_constructible_v<ShopRenderItem, QString, ItemLocation, Buyout, QString>,
              "The shop renderer takes no price that has not passed EffectivePrice::postable");
