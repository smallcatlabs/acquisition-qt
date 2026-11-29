// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "datastore/datastore.h"

namespace {

    QString KeyName(DataStore::ReplaceOnly key)
    {
        switch (key) {
        case DataStore::ReplaceOnly::OAuthToken:
            return "oauth_token";
        case DataStore::ReplaceOnly::Version:
            return "version";
        }
        Q_UNREACHABLE_RETURN(QString());
    }

} // namespace

bool DataStore::Set(ReplaceOnly key, const QString &value)
{
    return Write(KeyName(key), value);
}

QString DataStore::Get(ReplaceOnly key, const QString &default_value)
{
    const auto value = Read(KeyName(key));
    return (value && value->has_value()) ? **value : default_value;
}
