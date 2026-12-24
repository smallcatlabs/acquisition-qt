// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QByteArray>

#include <optional>

namespace Util {

    // The bytes a gzip file holds (RFC 1952, RFC 1951), or nothing when
    // `gzip` is not exactly one whole, undamaged member. It is for the search
    // in a trade site link, which is a few hundred bytes: more than 64 KiB in,
    // or 32 KiB out, is refused. What is made of a search, such as the list of
    // what was not imported, is small because the search is.
    std::optional<QByteArray> Gunzip(const QByteArray &gzip);

    // The bytes, of which there is at least one, as a gzip file.
    QByteArray Gzip(const QByteArray &bytes);

} // namespace Util
