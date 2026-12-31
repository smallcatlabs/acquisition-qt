// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "textpool.h"

void TextPool::share(std::initializer_list<QString *> texts)
{
    const std::scoped_lock lock(m_mutex);
    for (QString *text : texts) {
        if (text->isEmpty()) {
            continue;
        }
        auto held = m_texts.constFind(*text);
        if (held == m_texts.cend()) {
            // A text put together from others has spare room, which would
            // be kept for good.
            text->squeeze();
            held = m_texts.insert(*text);
        }
        *text = *held;
    }
}
