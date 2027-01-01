// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "util/text.h"

#include <QCryptographicHash>
#include <QRegularExpression>

QString Util::md5(const QString &value)
{
    // Hashed up to an embedded NUL, if any: image files are named by this hash
    // and the last shop posted is stored with it, so it stays as it always was.
    return QString::fromLatin1(
        QCryptographicHash::hash(value.toUtf8().constData(), QCryptographicHash::Md5).toHex());
}

QString Util::withoutMarkup(const QString &text)
{
    // Few texts carry any, and this runs for every mod line of every item.
    if (!text.contains('[')) {
        return text;
    }
    // "[id|text]" or "[text]", but not "[DNT]".
    static const QRegularExpression markup(R"(\[(?!DNT\])(?:[^\[\]|]*\|)?([^\[\]]*)\])");
    QString plain = text;
    plain.replace(markup, QStringLiteral("\\1"));
    return plain;
}

QString Util::withoutTags(const QString &line)
{
    // Few lines carry any, and this runs for the mod lines of every item.
    if (!line.contains('<')) {
        return line;
    }
    // "<tag>{text}" or "<tag:number>{text}". The text has no braces, so of
    // tags in one another the innermost is read first.
    static const QRegularExpression tag(R"(<[A-Za-z]+(?::\d+)?>\{([^{}]*)\})");
    QString plain = line;
    qsizetype length;
    do {
        length = plain.size();
        plain.replace(tag, QStringLiteral("\\1"));
    } while (plain.size() < length);
    return plain;
}
