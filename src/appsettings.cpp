// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "appsettings.h"

#include "poe/realm.h"

namespace {

    // The realms with a league list share `league`, as earlier versions
    // wrote it. The key of any other realm ends in the realm.
    const QString kSharedLeague = QStringLiteral("league");

    QString leagueKey(const QString &of_realm)
    {
        return poe::realmServes(of_realm, poe::RealmService::LeagueList)
                   ? kSharedLeague
                   : kSharedLeague + '_' + of_realm;
    }

} // namespace

AppSettings::AppSettings(const QDir &data_dir)
    : m_file{.ini{data_dir.filePath("settings.ini"), QSettings::IniFormat}}
{}

bool AppSettings::save()
{
    m_file.ini.sync();
    return m_file.ini.status() == QSettings::NoError;
}

bool AppSettings::names(const QString &key) const
{
    // The members gave their keys as they were built. A league's is made
    // when it is asked for (league()): the shared one, or the one of the
    // realm the key ends in, if that is a realm.
    const QString of_realm = key.section('_', 1);
    return m_file.keys.contains(key) || (key == kSharedLeague)
           || (poe::gameOfRealm(of_realm).has_value() && key == leagueKey(of_realm));
}

Setting<QString> AppSettings::league(const QString &of_realm)
{
    return {m_file, leagueKey(of_realm)};
}
