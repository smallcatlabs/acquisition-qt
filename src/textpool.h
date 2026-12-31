// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QSet>
#include <QString>

#include <initializer_list>
#include <mutex>

// The texts that many items have in common, each distinct one held once
// (#1003): a base type, an icon's address. An item keeps an ordinary QString,
// whose characters are the pool's, so no reader knows of the pool, and a text
// lives for as long as anything has it, whether or not the pool does.
//
// A text belongs here when it repeats from item to item. One that is an
// item's own, its id or its note, does not: the pool does not shrink, and
// would keep it after the item has gone.
//
// Any thread may call share(). The start-up load builds its items on a
// thread of its own, and a refresh on the main thread.
class TextPool
{
public:
    TextPool() = default;
    TextPool(const TextPool &) = delete;
    TextPool &operator=(const TextPool &) = delete;

    // Exchanges each text for the pool's copy of it, which is made where
    // there is none.
    void share(std::initializer_list<QString *> texts);

private:
    std::mutex m_mutex;
    QSet<QString> m_texts;
};
