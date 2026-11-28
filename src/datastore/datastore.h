// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QHash>
#include <QString>

#include <expected>
#include <initializer_list>
#include <optional>
#include <vector>

// For now we just serialize/deserialize 'value' inside CurrencyManager
// Later we might need more logic if GGG adds more currency types and we want to be backwards compatible
struct CurrencyUpdate
{
    long long timestamp{0};
    QString value;
};

class DataStore
{
public:
    // The keys whose new value never derives from what was read (#458): a
    // sign-out must clear the token even when the token could not be read,
    // and a hash or version that could not be read only costs one more post
    // or one more backup. Every other key is read and written through
    // StoredSettings.
    enum class ReplaceOnly { OAuthToken, ShopHash, Version };

    virtual ~DataStore() {};
    // False when the value was not written.
    bool Set(ReplaceOnly key, const QString &value);
    // The stored value, or `default_value` when there is none OR the read
    // failed.
    QString Get(ReplaceOnly key, const QString &default_value = "");
    // False when the update was not written.
    virtual bool InsertCurrencyUpdate(const CurrencyUpdate &update) = 0;
    virtual std::vector<CurrencyUpdate> GetAllCurrency() = 0;

protected:
    // A stored value, nothing when the key holds none, or why the read
    // failed.
    using ReadResult = std::expected<std::optional<QString>, QString>;
    // A failed read is not an empty store (#295). Neither is public, so a
    // key that is written back as it was read is reached only through
    // StoredSettings, which writes nothing after a failed read (#458).
    virtual ReadResult Read(const QString &key) = 0;
    // False when the value was not written.
    virtual bool Write(const QString &key, const QString &value) = 0;

private:
    friend class StoredSettings;
};

// The keys a caller reads and writes back as they were read (#458), such as
// the shop's threads and template. They are read together at construction,
// and when any read fails none of them is written this session, so what
// could not be read is never saved over. A key whose new value does not
// derive from what was read is one of DataStore::ReplaceOnly instead.
class StoredSettings
{
public:
    StoredSettings(DataStore &store, std::initializer_list<QString> keys);
    // True when every key was read.
    bool Loaded() const { return !m_error; }
    // Why the first read that failed did, empty when every read succeeded.
    QString error() const { return m_error.value_or(QString()); }
    // The value as it was read at construction, empty when the key held
    // none or was not read.
    QString value(const QString &key) const
    {
        Q_ASSERT(m_values.contains(key));
        return m_values.value(key);
    }
    // Writes nothing and returns false when not loaded; otherwise the
    // store's result. A key that is not one of these is a programming error.
    bool Set(const QString &key, const QString &value);

private:
    DataStore &m_store;
    QHash<QString, QString> m_values;
    std::optional<QString> m_error;
};
