// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QDir>
#include <QMutex>
#include <QSet>
#include <QSqlDatabase>

#include "datastore/datastore.h"

class SqliteDataStore : public DataStore
{
public:
    explicit SqliteDataStore(const QString &filename);
    ~SqliteDataStore();
    // The global file in the data folder. Every version has used this name
    // (the MD5 of "|"): under another one the user's login is not found.
    static QString path(const QDir &data_dir);

protected:
    ReadResult Read(const QString &key) override;
    bool Write(const QString &key, const QString &value) override;

private:
    void CreateTable(const QString &username, const QString &fields);

    QString m_filename;

    QString getThreadLocalConnectionName() const;
    QSqlDatabase getThreadLocalDatabase();
    mutable QMutex m_mutex;
    mutable QSet<QString> m_connection_names;
};
