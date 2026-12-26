// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QDir>
#include <QSqlDatabase>
#include <QString>

// The global file in the data folder: the OAuth token and the version that
// last used the data. The settings a session keeps per realm and league are
// LeagueSettings (#295).
//
// The application runs without it: a file that cannot be opened, read or
// written is said in the log, reads as empty and stores nothing. Main thread
// only.
class GlobalStore
{
public:
    // The file in `data_dir`. Every version has used its name: under another
    // one the user's login is not found.
    static QString path(const QDir &data_dir);

    // Opens the file, and makes it and the folder when they are missing.
    explicit GlobalStore(const QDir &data_dir);
    ~GlobalStore();
    GlobalStore(const GlobalStore &) = delete;
    GlobalStore &operator=(const GlobalStore &) = delete;

    // The login, as the JSON OAuthManager writes; empty when there is none.
    QString token() { return read("oauth_token"); }
    void setToken(const QString &token) { write("oauth_token", token); }

    // Empty when none was recorded.
    QString version() { return read("version"); }
    void setVersion(const QString &version) { write("version", version); }

private:
    QString read(const QString &key);
    void write(const QString &key, const QString &value);

    QSqlDatabase m_db;
};
