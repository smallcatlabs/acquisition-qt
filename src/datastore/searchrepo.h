// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>
#include <QStringList>

#include <expected>

class QSqlDatabase;

// The search tabs of each realm, in their order, each as the text WriteSearch
// gives. A realm's leagues share them. This knows nothing of what the text
// says.
class SearchRepo
{
public:
    explicit SearchRepo(QSqlDatabase &db);

    // The searches of the realm, or why they could not be read.
    std::expected<QStringList, QString> load(const QString &realm);
    // Makes `searches` the realm's searches, all of them or, when that fails,
    // none: then those stored before stay, and the log says why.
    bool save(const QString &realm, const QStringList &searches);

    bool ensureSchema();

private:
    QSqlDatabase &m_db;
};
