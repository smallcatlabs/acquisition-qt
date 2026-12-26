// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QDebug>
#include <QMetaEnum>
#include <QObject>
#include <QString>
#include <QStringView>

#include <optional>
#include <utility>
#include <vector>

class QNetworkReply;

struct Buyout;

namespace poe {
    struct StashTab;
}

namespace Util {
    Q_NAMESPACE

    enum class TextWidthId {
        WIDTH_MIN_MAX,
        WIDTH_LABEL,
        WIDTH_RGB,
        WIDTH_GROUP // Unused?
    };
    Q_ENUM_NS(TextWidthId);

    enum class RefreshReason { Unknown, ItemsChanged, SearchFormChanged, TabCreated, TabChanged };
    Q_ENUM_NS(RefreshReason)

    enum class TabSelection { All, Checked, Selected, TabsOnly };
    Q_ENUM_NS(TabSelection)

    QString Md5(const QString &value);
    double AverageDamage(const QString &s);
    // The forum's CSRF token: the value of the form field named "hash".
    QString GetCsrfToken(const QByteArray &page);
    // The text between the first `left` and the next `right` after it; empty
    // when the page does not have both.
    QString FindTextBetween(const QString &page, const QString &left, const QString &right);

    // The colour of a tab; black when it has none or one that cannot be read.
    QColor GetTabColor(const poe::StashTab &stash);

    QColor recommendedForegroundTextColor(const QColor &backgroundColor);

    // The value of a mod line that fits a template: the average of the numbers
    // at its "#", or 0 when it has none. MatchMod("+# to Life", "+12.3 to Life")
    // is 12.3. Nothing when the line does not fit.
    std::optional<double> MatchMod(QStringView match, QStringView mod);

    // How long before now a time was, in the largest unit of which at least
    // one whole one has passed: "3 months ago", "1 day ago". Under five
    // seconds, or still to come, it is "just now".
    QString TimeAgoInWords(const QDateTime &then);
    QString TimeAgoInWords(const QDateTime &then, const QDateTime &now);

    QString Decode(const QString &entity);

    // A text of the game's with its markup read as the text: "Allocates
    // [additional_spectre278|Death Attunement]" is "Allocates Death
    // Attunement" (#391), and "You gain [Onslaught] for {0} seconds on Kill"
    // is "You gain Onslaught for {0} seconds on Kill" (#420). Mod lines,
    // property names and the stat translations carry it. "[DNT]", which
    // begins some names of the game data, is not markup and is kept.
    QString WithoutMarkup(const QString &text);

    // A mod line of the game's with its tags read as the text they hold:
    // "<uniqueitem>{Staff}", a divination card's reward, is "Staff" (#859).
    // WithoutMarkup leaves them, because it also reads game data, where
    // "{0}" is the place of a value.
    QString WithoutTags(const QString &line);

    // An application/x-www-form-urlencoded body: each key and value
    // percent-encoded as UTF-8, joined with '=' and '&'.
    QByteArray EncodeForm(const std::vector<std::pair<QString, QString>> &fields);

    // Convert Q_ENUM and Q_ENUM_NS objects to their string value.
    template<typename T>
    QString toString(const T &value)
    {
        return QMetaEnum::fromType<T>().valueToKey(static_cast<std::underlying_type_t<T>>(value));
    }

} // namespace Util

using TextWidthId = Util::TextWidthId;
using RefreshReason = Util::RefreshReason;
using TabSelection = Util::TabSelection;
