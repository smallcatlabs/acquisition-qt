// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "strictread.h"

#include <QString>

#include <vector>

#include "poe/types/character.h"
#include "poe/types/item.h"
#include "poe/types/leagueaccount.h"
#include "poe/types/stashtab.h"
#include "util/json_glaze.h"

// The whole of the website's tab list as it was sent on December 22, 2026.
// The application's own type names only what the shop uses (#703), so a strict
// read needs this one. Of the parts that depend on the first tab's type, it
// names those a quad tab has. Not in an anonymous namespace: the JSON library
// could not reflect the types there (BUILD.md, "Adding a test").
namespace website_reply {

    struct Colour
    {
        unsigned r;
        unsigned g;
        unsigned b;
    };

    struct Tab
    {
        QString n;
        unsigned i;
        QString id;
        QString type;
        bool selected;
        Colour colour;
        QString srcL;
        QString srcC;
        QString srcR;
    };

    struct StashIndex
    {
        unsigned numTabs;
        std::vector<Tab> tabs;
        bool quadLayout;
        std::vector<poe::Item> items;
    };

} // namespace website_reply

namespace {

    // Every strict read of the tests is this function, with these options
    // and a text of this type: the library makes a reader for each set of
    // options it is given, and the one for poe::Item is made here once.
    template<typename Wire>
    std::optional<strictread::Refusal> read(const std::string &json, Wire &value)
    {
        static constexpr glz::opts strict{.error_on_unknown_keys = true};
        const glz::error_ctx error = glz::read<strict>(value, json);
        if (!error) {
            return std::nullopt;
        }
        return strictread::Refusal{
            .unknown_key = (error.ec == glz::error_code::unknown_key),
            .at = error.count,
            .message = glz::format_error(error, json),
        };
    }

    template<typename Wire>
    std::optional<strictread::Refusal> readAs(const std::string &json)
    {
        Wire value{};
        return read(json, value);
    }

} // namespace

std::optional<strictread::Refusal> strictread::refusal(Reply reply, const std::string &json)
{
    switch (reply) {
    case Reply::Stash:
        return readAs<poe::StashTab>(json);
    case Reply::Character:
        return readAs<poe::Character>(json);
    case Reply::CharacterList:
        return readAs<poe::CharacterListWrapper>(json);
    case Reply::WebsiteStashIndex:
        return readAs<website_reply::StashIndex>(json);
    }
    return Refusal{.unknown_key = false, .at = 0, .message = "no such kind of reply"};
}

std::optional<strictread::Refusal> strictread::refusal(const std::string &json, poe::Item &item)
{
    return read(json, item);
}

std::optional<strictread::Refusal> strictread::refusal(const std::string &json,
                                                       poe::LeagueAccount &account)
{
    return read(json, account);
}
