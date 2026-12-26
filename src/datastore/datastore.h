// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QString>

#include <expected>
#include <optional>

// The global key-value file: the OAuth token and the version that last used
// the data. The settings a session keeps per realm and league are
// LeagueSettings (#295).
class DataStore
{
public:
    // Its keys, none of whose new value derives from what was read (#458): a
    // sign-out must clear the token even when the token could not be read,
    // and a version that could not be read only costs one more backup.
    enum class ReplaceOnly { OAuthToken, Version };

    virtual ~DataStore() = default;
    // False when the value was not written.
    bool Set(ReplaceOnly key, const QString &value);
    // The stored value, or `default_value` when there is none OR the read
    // failed.
    QString Get(ReplaceOnly key, const QString &default_value = "");

protected:
    // A stored value, nothing when the key holds none, or why the read
    // failed.
    using ReadResult = std::expected<std::optional<QString>, QString>;
    // Neither is public, so no key outside ReplaceOnly is read or written
    // by name (#458).
    virtual ReadResult Read(const QString &key) = 0;
    // False when the value was not written.
    virtual bool Write(const QString &key, const QString &value) = 0;
};
