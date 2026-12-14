// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFuture>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>
#include <stop_token>
#include <utility>

#include "poe/poe_utils.h"
#include "poe/types/character.h"
#include "ratelimit/fetcherror.h"
#include "ratelimit/ratelimiter.h"
#include "util/json_readers.h"

// The Path of Exile 2 character capture of a live run (#640): asks a
// session's rate limiter for the character list of the realm `poe2` and then
// for each character it lists, one at a time, and leaves every reply in
// `out` as it arrived.
//
// It asks for nothing else of that realm. The stash, league and website
// requests take a realm too, and nobody has seen one answer for `poe2`
// (#642), so none is built here; `tst_appsmoke` holds it to that.
//
// What it leaves, all of it under `out`:
//
//   poe2-characters.json     the list's reply, byte for byte
//   poe2-character.NN.json   one character's reply, byte for byte, numbered
//                            in the list's order
//   poe2-exchanges.jsonl     the limiter's own record of each exchange,
//                            probes included: URL, status, times and the
//                            rate-limit headers (ratelimit/networkcapture.h)
//   poe2-summary.txt         one line for each request: its file, its size,
//                            and whether the application's reader takes the
//                            reply
//
// A reply is written before anything reads it, so one the wire types refuse
// is kept like any other: those are the replies most worth having. The
// replies and the exchanges name the account's characters; the summary names
// nobody. `out` is checked by LiveOutputRefusal (liveguards.h) before
// anything is run.
//
// The first failure ends the capture: a request refused, a list that is none
// or leaves an entry unnamed, a file that cannot be written. Nothing is
// asked after it.
//
// `out` must hold nothing of an earlier capture: a second run into it would
// add to the record of the exchanges and leave the first run's surplus
// replies beside its own. Such a directory is refused before anything is
// asked or written.
//
// One capture for each session: start() replaces the limiter's record of the
// exchanges, which is only safe before the session's first request.
//
// It is run by hand, by one person, once at a time. Two captures started at
// the same moment into one directory are not kept apart: nothing locks
// `out`.
//
// No Q_OBJECT: no signals, slots or properties.
class Poe2CharacterCapture : public QObject
{
public:
    static constexpr const char *kRealm = "poe2";

    // The hub learns an endpoint's policy from the first request submitted
    // under the endpoint's label, and the request builders give one label to
    // every realm. Path of Exile 2's routes have policies of their own
    // (N41), so they are submitted under labels of their own: whatever the
    // session asks of its own realm is then paced by that realm's policy,
    // and these by theirs.
    static constexpr const char *kListEndpoint = "List Characters (poe2)";
    static constexpr const char *kCharacterEndpoint = "Get Character (poe2)";

    static constexpr const char *kListFile = "poe2-characters.json";
    static constexpr const char *kExchangesFile = "poe2-exchanges.jsonl";
    static constexpr const char *kSummaryFile = "poe2-summary.txt";
    static QString characterFile(qsizetype number)
    {
        return QString("poe2-character.%1.json").arg(number, 2, 10, QChar('0'));
    }

    // `done` is called once, when the capture has ended: with true when
    // every reply arrived and all of it was written. A directory refused at
    // the start is said from inside start().
    Poe2CharacterCapture(RateLimiter &limiter, const QDir &out, std::function<void(bool)> done)
        : m_limiter(limiter)
        , m_out(out)
        , m_done(std::move(done))
    {}

    // Whatever is still waiting is withdrawn; `done` is not called.
    ~Poe2CharacterCapture() override { m_stop.request_stop(); }

    // Call before the session has submitted anything: the limiter's record
    // has to be in place before its first request (RateLimiter::EnableCapture).
    void start()
    {
        const QStringList earlier = m_out.entryList({"poe2-*"},
                                                    QDir::AllEntries | QDir::Hidden | QDir::System
                                                        | QDir::NoDotAndDotDot);
        if (!earlier.isEmpty()) {
            refuse(QString("FAILED: %1 holds an earlier capture (%2); nothing was asked")
                       .arg(m_out.absolutePath(), earlier.join(", ")));
            return;
        }
        // The limiter's record cannot say that it could not be opened.
        QFile exchanges(m_out.filePath(kExchangesFile));
        if (!exchanges.open(QIODevice::Append)) {
            refuse(QString("FAILED: cannot write %1; nothing was asked").arg(kExchangesFile));
            return;
        }
        exchanges.close();
        m_limiter.EnableCapture(exchanges.fileName());
        const auto list = poe::MakeCharacterListRequest(kRealm);
        if (!list) {
            refuse("FAILED: no character list can be asked of the realm; nothing was asked");
            return;
        }
        submit(kListEndpoint, list->second, [this](const QByteArray &reply) { onList(reply); });
    }

    // What the summary says so far, a line for each request.
    const QStringList &summary() const { return m_summary; }

private:
    template<typename Next>
    void submit(const QString &endpoint, const QNetworkRequest &request, Next next)
    {
        // Bound to this object, so neither continuation runs once it is gone.
        m_limiter.SubmitFuture(endpoint, request, m_stop.get_token())
            .then(this,
                  [this, next](const RateLimit::FetchOutcome &outcome) {
                      if (outcome) {
                          next(*outcome);
                          return;
                      }
                      // Neither the URL nor the message: both can name a
                      // character. The log in the data directory has them.
                      const RateLimit::FetchError &error = outcome.error();
                      finish(QString("%1: FAILED (%2, HTTP status %3)")
                                 .arg(m_asking, QString(RateLimit::ToString(error.kind)))
                                 .arg(error.http_status));
                  })
            .onCanceled(this, [this] { finish(m_asking + ": FAILED (the request was dropped)"); });
    }

    void onList(const QByteArray &reply)
    {
        if (!write(kListFile, reply)) {
            return;
        }
        // The names are read here, not by the application's reader: a list
        // the reader refuses still says whom to ask for.
        const QJsonValue listed = QJsonDocument::fromJson(reply).object().value("characters");
        const QJsonArray entries = listed.toArray();
        for (const QJsonValue &character : entries) {
            const QString name = character.toObject().value("name").toString();
            if (!name.isEmpty()) {
                m_names.append(name);
            }
        }
        if (!say(QString("%1: %2 bytes in %3; the application's reader %4 it; it has %5 entries")
                     .arg(m_asking)
                     .arg(reply.size())
                     .arg(QString(kListFile),
                          verdict(json::readCharacterListWrapper(reply).has_value()))
                     .arg(entries.size()))) {
            return;
        }
        if (!listed.isArray()) {
            finish("the character list: FAILED (the reply has no list of characters)");
            return;
        }
        // The replies are numbered by the list's order, so every entry has
        // to say whom to ask for.
        if (m_names.size() != entries.size()) {
            finish(QString("the character list: FAILED (%1 of its %2 entries names no character)")
                       .arg(entries.size() - m_names.size())
                       .arg(entries.size()));
            return;
        }
        askForNext();
    }

    void askForNext()
    {
        if (m_asked == m_names.size()) {
            finish({});
            return;
        }
        const QString name = m_names.at(m_asked++);
        m_asking = QString("character %1").arg(m_asked);
        const auto character = poe::MakeCharacterRequest(kRealm, name);
        if (!character) {
            finish(m_asking + ": FAILED (no request for it can be built)");
            return;
        }
        submit(kCharacterEndpoint, character->second, [this](const QByteArray &reply) {
            onCharacter(reply);
        });
    }

    void onCharacter(const QByteArray &reply)
    {
        const QString file = characterFile(m_asked);
        if (!write(file, reply)) {
            return;
        }
        if (say(QString("%1: %2 bytes in %3; the application's reader %4 it")
                    .arg(m_asking)
                    .arg(reply.size())
                    .arg(file, verdict(json::readCharacterPayload(reply).has_value())))) {
            askForNext();
        }
    }

    static QString verdict(bool taken) { return taken ? "takes" : "REFUSES"; }

    // False, and the capture has ended, when the file could not be written.
    bool write(const QString &name, const QByteArray &bytes)
    {
        QFile file(m_out.filePath(name));
        if (file.open(QIODevice::WriteOnly) && (file.write(bytes) == bytes.size()) && file.flush()) {
            return true;
        }
        finish(QString("%1: FAILED (cannot write %2)").arg(m_asking, name));
        return false;
    }

    // Adds a line to the summary and writes the summary out again, so that a
    // run that is cut short has said what it got. False, and the capture has
    // ended, when the summary could not be written.
    bool say(const QString &line)
    {
        m_summary.append(line);
        return write(kSummaryFile, (m_summary.join('\n') + '\n').toUtf8());
    }

    // Ends a capture that never started: nothing was asked, and nothing is
    // written, since `out` is not this capture's to write to.
    void refuse(const QString &why)
    {
        m_finished = true;
        m_summary.append(why);
        if (m_done) {
            m_done(false);
        }
    }

    // Ends the capture: with `failure` when there is one to say.
    void finish(QString failure)
    {
        if (m_finished) {
            return;
        }
        m_finished = true;
        m_stop.request_stop();
        // Every reply is in the limiter's record, which cannot say that it
        // stopped being written: the list's and each character's. At least
        // that many, not exactly: a request the limiter had to send again
        // after a 429 is on the record once for each time it was sent.
        if (failure.isEmpty()) {
            QFile record(m_out.filePath(kExchangesFile));
            const qsizetype recorded = record.open(QIODevice::ReadOnly)
                                           ? record.readAll().count("\"kind\":\"reply\"")
                                           : 0;
            const qsizetype replies = 1 + m_names.size();
            if (recorded < replies) {
                failure = QString("FAILED: %1 holds %2 of the %3 replies")
                              .arg(kExchangesFile)
                              .arg(recorded)
                              .arg(replies);
            }
        }
        if (!failure.isEmpty()) {
            m_summary.append(failure);
            QFile summary(m_out.filePath(kSummaryFile));
            if (summary.open(QIODevice::WriteOnly)) {
                summary.write((m_summary.join('\n') + '\n').toUtf8());
            }
        }
        if (m_done) {
            m_done(failure.isEmpty());
        }
    }

    RateLimiter &m_limiter;
    const QDir m_out;
    const std::function<void(bool)> m_done;
    std::stop_source m_stop;
    QStringList m_names;
    qsizetype m_asked{0};
    QString m_asking{"the character list"};
    QStringList m_summary;
    bool m_finished{false};
};
