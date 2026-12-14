// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

// The audit of a directory of replies (#560): not a test, run by hand.
//
//   corpus_audit <repoe-dir> <replies-dir> [--out <file>]
//
// <replies-dir> is a directory tests/export_replies.py wrote: every reply of
// a user store, each in a file of its own, character names replaced.
// <repoe-dir> is a directory of the whole game data, the RePoE files the
// application downloads, laid out as the application keeps them and of the
// game version the replies are of.
//
// It reads every reply as the application does and prints what it found
// (corpusaudit.h says what the report holds and what it may not): to
// standard output, or to <file> with --out. It exits with 0 when the report
// was written, whatever the report says.

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QStringList>

#include <algorithm>
#include <cstdio>

#include "corpusaudit.h"
#include "corpusdump.h"
#include "logcapture.h"

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QStringList arguments = app.arguments().sliced(1);
    QString out_path;
    const qsizetype out_at = arguments.indexOf("--out");
    if ((out_at >= 0) && (out_at + 1 < arguments.size())) {
        out_path = arguments[out_at + 1];
        arguments.remove(out_at, 2);
    }
    const bool option_left = std::ranges::any_of(arguments, [](const QString &argument) {
        return argument.startsWith("--");
    });
    if ((arguments.size() != 2) || option_left) {
        std::fprintf(stderr, "usage: corpus_audit <repoe-dir> <replies-dir> [--out <file>]\n");
        return 2;
    }
    const QDir repoe(arguments[0]);
    const QDir replies(arguments[1]);
    const qsizetype files = corpus::payloadFiles(replies).size();
    if (files == 0) {
        std::fprintf(stderr,
                     "%s holds no reply: no stash-*.json and no character-*.json\n",
                     qPrintable(replies.path()));
        return 2;
    }

    // The game data, every file of it read: a report made with a part of it
    // would count what is missing as what the game sent. The standard output
    // is the report's, so what is logged meanwhile is held, and said beside
    // it.
    LogCapture log(spdlog::level::warn);
    const auto game_data = corpus::loadGameData(repoe);
    for (const QString &line : LogCapture::withLevels(log.take())) {
        std::fprintf(stderr, "%s\n", qPrintable(line));
    }
    if (!game_data->errors().isEmpty()) {
        std::fprintf(stderr,
                     "the game data of %s was not read whole: %s\n",
                     qPrintable(repoe.path()),
                     qPrintable(game_data->errors().join("; ")));
        return 2;
    }

    QStringList report;
    report << "game data version: "
                  + QString::fromUtf8(corpus::readFile(repoe.filePath("version.txt")).trimmed());
    report << QString() << corpus::auditOf(*game_data, replies)->report();
    const QByteArray text = (report.join('\n') + '\n').toUtf8();
    // What was logged about no item: why the reader refuses a reply that
    // part 1 names.
    for (const QString &line : LogCapture::withLevels(log.take())) {
        std::fprintf(stderr, "%s\n", qPrintable(line));
    }

    // The report is written when the last of it has left the buffer: a full
    // disk or a closed pipe is found there, and is no report.
    if (out_path.isEmpty()) {
        const auto size = static_cast<size_t>(text.size());
        if ((std::fwrite(text.constData(), 1, size, stdout) != size) || (std::fflush(stdout) != 0)) {
            std::fprintf(stderr, "cannot write the report to the standard output\n");
            return 2;
        }
        return 0;
    }
    // The report is the account's, as the replies it was made from are, and
    // the export wrote those for their owner only: so is this file, also one
    // that was there before. Windows has no such mode; there the file takes
    // the access rules of its directory.
    constexpr auto owner_only = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
    QFile out(out_path);
    if (!out.open(QIODevice::WriteOnly, owner_only) || !out.setPermissions(owner_only)
        || (out.write(text) != text.size()) || !out.flush()) {
        std::fprintf(stderr, "cannot write %s\n", qPrintable(out_path));
        return 2;
    }
    std::fprintf(stderr,
                 "%lld replies read; the report is in %s\n",
                 static_cast<long long>(files),
                 qPrintable(out_path));
    return 0;
}
