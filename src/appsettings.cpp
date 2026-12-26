// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "appsettings.h"

#include "poe/realm.h"

AppSettings::AppSettings(const QDir &data_dir)
    : m_file(data_dir.filePath("settings.ini"), QSettings::IniFormat)
{}

Setting<QString> AppSettings::league(const QString &of_realm)
{
    // `league` is shared, as earlier versions wrote it.
    return {m_file,
            poe::RealmServes(of_realm, poe::RealmService::LeagueList) ? "league"
                                                                      : "league_" + of_realm};
}
