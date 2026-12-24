// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

// The strict read (#246): a reply read into the wire types with the JSON
// library told to refuse a key no type names. The application reads a reply
// tolerantly (util/json_readers.h), so a key the game sends that the types
// do not name is dropped without a word; read strictly, it is an error that
// names the key.
//
// It is defined once, in strictread.cpp. A reader for the whole of
// poe::StashTab and poe::Character is the most expensive thing a file of
// this directory can ask of the compiler, and tst_payloads, the audit
// (corpusaudit.cpp), the item fixture (testfixtures.cpp) and tst_wiretypes
// each asked for one. This header names nothing of the JSON library, so a file that
// includes it compiles none of it (tests/CMakeLists.txt, "The test support
// libraries"; the glaze_boundary test).

#include <cstddef>
#include <optional>
#include <string>

namespace poe {
    struct Item;
    struct LeagueAccount;
} // namespace poe

namespace strictread {

    // What a reply is read as.
    enum class Reply {
        // poe::StashTab: the `stash` object of the API's reply, as a user
        // store holds it.
        Stash,
        // poe::Character, of either game: the `character` object.
        Character,
        // poe::CharacterListWrapper: the API's list of characters, whole.
        CharacterList,
        // The website's list of an account's stash tabs, whole, with the
        // items of its first tab (#630). The application's own type names
        // only what the shop uses (#703), so this one has a type of its
        // own, in strictread.cpp.
        WebsiteStashIndex,
    };

    // Why a text was refused.
    struct Refusal
    {
        // It holds a key no type names. False for any other reason: the
        // text is no JSON, or a value has a shape its type does not take.
        bool unknown_key;
        // Where in the text the read stopped, in bytes from its start. For a
        // key no type names, that is in or just after the key.
        size_t at;
        // The library's message, which shows the place in the text.
        std::string message;
    };

    // Nothing when `json` reads as `reply` and every key in it is one a
    // type names.
    std::optional<Refusal> refusal(Reply reply, const std::string &json);

    // The same for one item as the API sends it, which is read into `item`.
    // A key the text leaves out leaves its member as it was: hand in a
    // value-initialized one (`poe::Item item{};`).
    std::optional<Refusal> refusal(const std::string &json, poe::Item &item);

    // And for a league account, which holds items (its mercenaries'). The
    // application reads none, so there is no reader of its own to ask.
    std::optional<Refusal> refusal(const std::string &json, poe::LeagueAccount &account);

} // namespace strictread
