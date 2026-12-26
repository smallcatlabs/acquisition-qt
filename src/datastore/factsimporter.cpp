// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "datastore/factsimporter.h"

#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

#include <algorithm>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "datastore/characterrepo.h"
#include "datastore/datastore_utils.h"
#include "datastore/stashrepo.h"
#include "poe/types/character.h"
#include "poe/types/stashtab.h"
#include "util/glaze_qt.h" // IWYU pragma: keep
#include "util/json_readers.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

// The facts file's shape, as this code reads it (acquisition-store's
// schema.sql at FACT_SCHEMA_VERSION; the split is `Store::record`'s):
//
//   account(name)       the profile's account name
//   tabs(realm, league, id, parent, type, idx, json, listed_json,
//        listed_at, fetched_at, removed_at)
//                       `json` is the fetched `stash` object without `items`
//                       and `children`, with `_split: {"items": N}` added;
//                       `listed_json` is the list entry, or the stub a
//                       parent's reply listed a substash by
//   characters(id, realm, league, name, json, listed_json, listed_at,
//              fetched_at, removed_at)
//                       `json` is the fetched `character` object without its
//                       item lists, with `_split: {<list>: N, ...}` added
//   items(id, realm, league, location_kind, location_id, container,
//         socketed_in, json, seen_response, removed_at)
//                       `json` is the item without `socketedItems`;
//                       `container` is the list it came from; a socketed
//                       item names its host in `socketed_in`
//
// Times are unix seconds. A row whose `removed_at` is set is history.

namespace {

    // An object with each value kept as the text it was written in, so that
    // joining changes nothing it does not have to.
    using Object = std::map<std::string, glz::raw_json>;

    std::optional<Object> readObject(const QByteArray &json)
    {
        Object object;
        const std::string_view text{json.constData(), size_t(json.size())};
        if (glz::read_json(object, text)) {
            return std::nullopt;
        }
        return object;
    }

    QByteArray writeObject(const Object &object)
    {
        std::string out;
        if (glz::write_json(object, out)) {
            return {};
        }
        return QByteArray::fromStdString(out);
    }

    // The item counts a reply's row records, by list.
    std::optional<std::map<std::string, qint64>> readSplit(const Object &envelope)
    {
        const auto it = envelope.find("_split");
        if (it == envelope.end()) {
            return std::nullopt;
        }
        std::map<std::string, qint64> split;
        if (glz::read_json(split, it->second.str)) {
            return std::nullopt;
        }
        return split;
    }

    // A tab under its parent's retirement is gone too, though its own row
    // is not marked (the facts store's TAB_GONE).
    constexpr const char *LIVE_TABS{R"(
        FROM tabs t
        WHERE t.realm = ? AND t.league = ?
          AND COALESCE(t.removed_at,
                       (SELECT p.removed_at FROM tabs p
                         WHERE p.realm = t.realm AND p.league = t.league AND p.id = t.parent))
              IS NULL
    )"};

    constexpr const char *LIVE_CHARACTERS{R"(
        FROM characters c
        WHERE c.realm = ? AND c.league = ? AND c.removed_at IS NULL
    )"};

    // The facts file, open read-only inside one read transaction, and
    // checked to be one this code reads and the session's own.
    class FactsFile
    {
    public:
        FactsFile(const QString &path, const SessionIdentity &identity)
            : m_connection("FactsFile:" + QUuid::createUuid().toString(QUuid::WithoutBraces))
        {
            m_error = open(path, identity);
        }

        ~FactsFile()
        {
            if (m_db.isOpen()) {
                m_db.rollback();
                m_db.close();
            }
            m_db = QSqlDatabase();
            QSqlDatabase::removeDatabase(m_connection);
        }

        FactsFile(const FactsFile &) = delete;
        FactsFile &operator=(const FactsFile &) = delete;

        // Empty when the file can be read.
        const QString &error() const { return m_error; }

        // A statement, run. `ok` is cleared when it could not be.
        QSqlQuery run(const QString &sql, const QVariantList &binds, bool &ok)
        {
            QSqlQuery q(m_db);
            q.setForwardOnly(true);
            if (!q.prepare(sql)) {
                ds::logQueryError("FactsFile", q);
                ok = false;
                return q;
            }
            for (const QVariant &bind : binds) {
                q.addBindValue(bind);
            }
            if (!q.exec()) {
                ds::logQueryError("FactsFile", q);
                ok = false;
            }
            return q;
        }

    private:
        QString open(const QString &path, const SessionIdentity &identity)
        {
            // The driver would create a file that is not there.
            if (!QFileInfo(path).isFile()) {
                return QString("There is no file at %1.").arg(path);
            }
            m_db = QSqlDatabase::addDatabase("QSQLITE", m_connection);
            m_db.setDatabaseName(path);
            m_db.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=5000");
            if (!m_db.open()) {
                return QString("The file could not be opened: %1").arg(m_db.lastError().text());
            }
            // One snapshot for everything read: the other implementation's
            // daemon may be writing.
            if (!m_db.transaction()) {
                return QString("The file could not be read: %1").arg(m_db.lastError().text());
            }

            bool ok = true;
            QSqlQuery version = run("PRAGMA user_version", {}, ok);
            if (!ok || !version.next()) {
                return "The file is not an Acquisition store file.";
            }
            if (version.value(0).toInt() != FactsImporter::FACT_SCHEMA_VERSION) {
                return QString("The file's schema version is %1, and this version of Acquisition "
                               "reads only version %2.")
                    .arg(version.value(0).toInt())
                    .arg(FactsImporter::FACT_SCHEMA_VERSION);
            }

            QSqlQuery owner = run("SELECT name FROM account", {}, ok);
            if (!ok) {
                return "The file is not an Acquisition store file.";
            }
            QStringList names;
            while (owner.next()) {
                names.append(owner.value(0).toString());
            }
            if (names.isEmpty()) {
                return "The file does not say which account it belongs to.";
            }
            if (!names.contains(identity.account())) {
                return QString("The file belongs to %1, and you are logged in as %2.")
                    .arg(names.join(", "), identity.account());
            }
            return {};
        }

        QString m_connection;
        QSqlDatabase m_db;
        QString m_error;
    };

    struct ItemRow
    {
        QString id;
        QString host; // empty for an item that is not socketed
        QString container;
        QByteArray json;
        QVariant seen;
    };

    // The live item rows of one tab or character.
    std::optional<std::vector<ItemRow>> readItems(FactsFile &facts,
                                                  const QString &realm,
                                                  const QString &kind,
                                                  const QString &location,
                                                  const std::optional<QString> &league)
    {
        QString sql{"SELECT id, socketed_in, container, json, seen_response FROM items"
                    " WHERE realm = ? AND location_kind = ? AND location_id = ?"
                    " AND removed_at IS NULL"};
        QVariantList binds{realm, kind, location};
        if (league) {
            sql += " AND league = ?";
            binds.append(*league);
        }
        // The file keeps no order for the items of a list; id order is one
        // that does not depend on how the file was built.
        sql += " ORDER BY id";

        bool ok = true;
        QSqlQuery q = facts.run(sql, binds, ok);
        if (!ok) {
            return std::nullopt;
        }
        std::vector<ItemRow> rows;
        while (q.next()) {
            rows.push_back(ItemRow{.id = q.value(0).toString(),
                                   .host = q.value(1).toString(),
                                   .container = q.value(2).toString(),
                                   .json = q.value(3).toByteArray(),
                                   .seen = q.value(4)});
        }
        return rows;
    }

    // Puts the items of one tab or character back into lists.
    class Joiner
    {
    public:
        explicit Joiner(const std::vector<ItemRow> &rows)
            : m_rows(rows)
        {
            for (size_t i = 0; i < rows.size(); ++i) {
                if (!rows[i].host.isEmpty()) {
                    m_socketed.emplace(rows[i].host, i);
                }
            }
        }

        // The JSON array of the top-level items that came from `container`,
        // each with its socketed items back inside it. `count` is how many
        // top-level items that is. False, with `why` set, when an item
        // cannot be put back.
        bool list(const QString &container, glz::raw_json &out, qint64 &count, QString &why)
        {
            std::string array{"["};
            count = 0;
            for (const ItemRow &row : m_rows) {
                if (!row.host.isEmpty() || (row.container != container)) {
                    continue;
                }
                QByteArray item;
                if (!join(row, item, why, 0)) {
                    return false;
                }
                if (count > 0) {
                    array += ',';
                }
                array.append(item.constData(), size_t(item.size()));
                ++count;
            }
            array += ']';
            out.str = std::move(array);
            return true;
        }

        // How many rows the lists made so far took, socketed items included.
        qint64 used() const { return m_used; }

    private:
        static constexpr int MAX_DEPTH = 4;

        static int socketOf(const ItemRow &row)
        {
            const auto object = readObject(row.json);
            if (object) {
                const auto it = object->find("socket");
                if (it != object->end()) {
                    int socket = 0;
                    if (!glz::read_json(socket, it->second.str)) {
                        return socket;
                    }
                }
            }
            return std::numeric_limits<int>::max();
        }

        bool join(const ItemRow &row, QByteArray &out, QString &why, int depth)
        {
            ++m_used;
            const auto [first, last] = m_socketed.equal_range(row.id);
            if (first == last) {
                out = row.json;
                return true;
            }
            if (depth >= MAX_DEPTH) {
                why = QString("item %1: socketed items nest too deep").arg(row.id);
                return false;
            }
            auto object = readObject(row.json);
            if (!object) {
                why = QString("item %1 does not read as an object").arg(row.id);
                return false;
            }
            if (object->contains("socketedItems")) {
                // What the facts store leaves in place is a skill the item
                // grants (PoE2), which has no row to merge it with.
                why = QString("item %1 keeps socketed items of its own").arg(row.id);
                return false;
            }
            // In socket order, which is the order the API lists them in.
            std::vector<std::pair<int, const ItemRow *>> socketed;
            for (auto it = first; it != last; ++it) {
                const ItemRow &gem = m_rows[it->second];
                socketed.emplace_back(socketOf(gem), &gem);
            }
            std::stable_sort(socketed.begin(), socketed.end(), [](const auto &a, const auto &b) {
                return a.first < b.first;
            });
            std::string array{"["};
            for (size_t i = 0; i < socketed.size(); ++i) {
                QByteArray gem;
                if (!join(*socketed[i].second, gem, why, depth + 1)) {
                    return false;
                }
                if (i > 0) {
                    array += ',';
                }
                array.append(gem.constData(), size_t(gem.size()));
            }
            array += ']';
            (*object)["socketedItems"].str = std::move(array);
            out = writeObject(*object);
            if (out.isEmpty()) {
                why = QString("item %1 could not be written").arg(row.id);
                return false;
            }
            return true;
        }

        const std::vector<ItemRow> &m_rows;
        std::multimap<QString, size_t> m_socketed;
        qint64 m_used{0};
    };

    // Membership in the facts file is per reply: the rows of a tab that its
    // last reply carried all name that reply.
    bool seenByOneReply(const std::vector<ItemRow> &rows)
    {
        for (const ItemRow &row : rows) {
            if (row.seen.isNull() || (row.seen != rows.front().seen)) {
                return false;
            }
        }
        return true;
    }

    struct Rebuilt
    {
        QByteArray json;
        qint64 items{0};
    };

    // The `stash` object of a tab's last reply. Nullopt, with `why` set,
    // when the file does not hold exactly what that reply carried.
    std::optional<Rebuilt> joinStash(FactsFile &facts,
                                     const SessionIdentity &identity,
                                     const QString &id,
                                     const QString &type,
                                     const QByteArray &json,
                                     QString &why)
    {
        auto envelope = readObject(json);
        if (!envelope) {
            why = "its reply does not read as an object";
            return std::nullopt;
        }
        const auto split = readSplit(*envelope);
        if (!split || !split->contains("items")) {
            why = "its reply records no item count";
            return std::nullopt;
        }
        envelope->erase("_split");

        const auto rows = readItems(facts, identity.realm(), "stash", id, identity.league());
        if (!rows) {
            why = "its items could not be read";
            return std::nullopt;
        }
        if (!seenByOneReply(*rows)) {
            why = "its items were not all seen by one reply";
            return std::nullopt;
        }
        Joiner joiner(*rows);
        qint64 count = 0;
        if (!joiner.list("items", (*envelope)["items"], count, why)) {
            return std::nullopt;
        }
        if (count != split->at("items")) {
            why = QString("its last reply carried %1 items and the file holds %2")
                      .arg(split->at("items"))
                      .arg(count);
            return std::nullopt;
        }
        if (joiner.used() != qint64(rows->size())) {
            why = "it holds a socketed item whose host is not there";
            return std::nullopt;
        }

        // A map or unique tab's reply lists its substashes; the facts file
        // keeps each stub on the substash's own row. A folder's children
        // are the stash list's and no part of the folder's reply.
        if (type != "Folder") {
            bool ok = true;
            QSqlQuery q = facts.run("SELECT listed_json FROM tabs WHERE realm = ? AND league = ?"
                                    " AND parent = ? AND removed_at IS NULL"
                                    " AND listed_json IS NOT NULL ORDER BY idx, id",
                                    {identity.realm(), identity.league(), id},
                                    ok);
            if (!ok) {
                why = "its substashes could not be read";
                return std::nullopt;
            }
            std::string children;
            while (q.next()) {
                const QByteArray stub = q.value(0).toByteArray();
                children += children.empty() ? '[' : ',';
                children.append(stub.constData(), size_t(stub.size()));
            }
            if (!children.empty()) {
                children += ']';
                (*envelope)["children"].str = std::move(children);
            }
        }

        Rebuilt rebuilt{.json = writeObject(*envelope), .items = qint64(rows->size())};
        if (rebuilt.json.isEmpty()) {
            why = "its reply could not be written";
            return std::nullopt;
        }
        return rebuilt;
    }

    // The `character` object of a character's last reply, on the same terms.
    std::optional<Rebuilt> joinCharacter(FactsFile &facts,
                                         const SessionIdentity &identity,
                                         const QString &id,
                                         const QByteArray &json,
                                         QString &why)
    {
        auto envelope = readObject(json);
        if (!envelope) {
            why = "its reply does not read as an object";
            return std::nullopt;
        }
        const auto split = readSplit(*envelope);
        if (!split) {
            why = "its reply records no item counts";
            return std::nullopt;
        }
        if (envelope->contains("_granted")) {
            // Skills its items grant (PoE2) stay in the reply's row beside
            // the ones lifted out, and the file keeps no order to merge by.
            why = "it holds skills granted by items";
            return std::nullopt;
        }
        envelope->erase("_split");
        // A count of a list the facts store saw and left in place: the list
        // is still in the object.
        envelope->erase("_unlifted");

        // A character's items sit at its id whatever league they record.
        const auto rows = readItems(facts, identity.realm(), "character", id, std::nullopt);
        if (!rows) {
            why = "its items could not be read";
            return std::nullopt;
        }
        if (!seenByOneReply(*rows)) {
            why = "its items were not all seen by one reply";
            return std::nullopt;
        }
        Joiner joiner(*rows);
        for (const auto &[list, recorded] : *split) {
            qint64 count = 0;
            if (!joiner.list(QString::fromStdString(list), (*envelope)[list], count, why)) {
                return std::nullopt;
            }
            if (count != recorded) {
                why = QString("its last reply carried %1 items in %2 and the file holds %3")
                          .arg(recorded)
                          .arg(QString::fromStdString(list))
                          .arg(count);
                return std::nullopt;
            }
        }
        if (joiner.used() != qint64(rows->size())) {
            why = "it holds an item that belongs to none of its reply's lists";
            return std::nullopt;
        }

        Rebuilt rebuilt{.json = writeObject(*envelope), .items = qint64(rows->size())};
        if (rebuilt.json.isEmpty()) {
            why = "its reply could not be written";
            return std::nullopt;
        }
        return rebuilt;
    }

    QString refusal(const QString &what, const QString &name, const QString &id, const QString &why)
    {
        return QString("%1 '%2' (%3): %4").arg(what, name, id, why);
    }

    QString moment(const QDateTime &at)
    {
        return at.toLocalTime().toString("yyyy-MM-dd HH:mm");
    }

} // namespace

FactsImporter::FactsImporter(StashRepo &stashes,
                             CharacterRepo &characters,
                             const SessionIdentity &identity)
    : m_stashes(stashes)
    , m_characters(characters)
    , m_identity(identity)
{}

QString FactsImporter::Survey::summary() const
{
    if (!readable) {
        return error;
    }
    if ((stashes == 0) && (characters == 0)) {
        return "The file holds no fetched stash tabs or characters for this league.";
    }
    return QString("The file holds %1 fetched stash tabs and %2 characters for this league, with "
                   "%3 items, fetched between %4 and %5.")
        .arg(stashes)
        .arg(characters)
        .arg(items)
        .arg(moment(oldest_fetch), moment(newest_fetch));
}

QString FactsImporter::Report::summary() const
{
    if (!success) {
        return error;
    }
    QString text = QString("Imported %1 stash tabs and %2 characters, with %3 items.")
                       .arg(stashes)
                       .arg(characters)
                       .arg(items);
    if (kept > 0) {
        text += QString("\nKept as they are: %1, fetched more recently here.").arg(kept);
    }
    if (!refused.isEmpty()) {
        constexpr qsizetype SHOWN = 8;
        text += QString("\nNot imported: %1. Refresh them to fetch what they hold now.")
                    .arg(refused.size());
        text += "\n\n" + refused.mid(0, SHOWN).join("\n");
        if (refused.size() > SHOWN) {
            text += QString("\n… and %1 more, listed in the log.").arg(refused.size() - SHOWN);
        }
    }
    return text;
}

FactsImporter::Survey FactsImporter::survey(const QString &facts_file)
{
    Survey survey;
    FactsFile facts(facts_file, m_identity);
    if (!facts.error().isEmpty()) {
        survey.error = facts.error();
        return survey;
    }

    const QVariantList session{m_identity.realm(), m_identity.league()};
    bool ok = true;
    const auto count = [&](const QString &sql, const QVariantList &binds) {
        QSqlQuery q = facts.run(sql, binds, ok);
        return (ok && q.next()) ? q.value(0).toInt() : 0;
    };
    const auto span = [&](const QString &sql) {
        QSqlQuery q = facts.run(sql, session, ok);
        if (!ok || !q.next() || q.isNull(0)) {
            return;
        }
        const QDateTime oldest = ds::timestampAt(q.value(0).toLongLong());
        const QDateTime newest = ds::timestampAt(q.value(1).toLongLong());
        if (!survey.oldest_fetch.isValid() || (oldest < survey.oldest_fetch)) {
            survey.oldest_fetch = oldest;
        }
        if (!survey.newest_fetch.isValid() || (newest > survey.newest_fetch)) {
            survey.newest_fetch = newest;
        }
    };

    const QString fetched_tabs = QString(LIVE_TABS) + " AND t.fetched_at IS NOT NULL";
    const QString fetched_characters = QString(LIVE_CHARACTERS) + " AND c.fetched_at IS NOT NULL";
    survey.stashes = count("SELECT count(*) " + fetched_tabs, session);
    survey.characters = count("SELECT count(*) " + fetched_characters, session);
    survey.items = count("SELECT count(*) FROM items i WHERE i.removed_at IS NULL"
                         " AND i.realm = ? AND i.league = ? AND i.location_kind = 'stash'"
                         " AND i.location_id IN (SELECT t.id "
                             + fetched_tabs + ")",
                         session + session)
                   + count("SELECT count(*) FROM items i WHERE i.removed_at IS NULL"
                           " AND i.realm = ? AND i.location_kind = 'character'"
                           " AND i.location_id IN (SELECT c.id "
                               + fetched_characters + ")",
                           QVariantList{m_identity.realm()} + session);
    span("SELECT min(t.fetched_at), max(t.fetched_at) " + fetched_tabs);
    span("SELECT min(c.fetched_at), max(c.fetched_at) " + fetched_characters);
    if (!ok) {
        survey.error = "The file could not be read; the log says why.";
        return survey;
    }
    survey.readable = true;
    return survey;
}

FactsImporter::Report FactsImporter::apply(const QString &facts_file)
{
    Report report;
    FactsFile facts(facts_file, m_identity);
    if (!facts.error().isEmpty()) {
        report.error = facts.error();
        return report;
    }
    const QString &realm = m_identity.realm();
    const QString &league = m_identity.league();
    const QString unreadable = "The file could not be read; the log says why.";
    const QString unwritable = "The user store could not be written; the log says why.";

    bool ok = true;
    QSqlQuery tabs = facts.run("SELECT t.id, t.name, t.type, t.json, t.listed_json, t.listed_at,"
                               " t.fetched_at "
                                   + QString(LIVE_TABS)
                                   + " ORDER BY t.parent IS NOT NULL, t.idx, t.id",
                               {realm, league},
                               ok);
    if (!ok) {
        report.error = unreadable;
        return report;
    }
    while (tabs.next()) {
        const QString id = tabs.value(0).toString();
        const QString name = tabs.value(1).toString();
        const QString type = tabs.value(2).toString();
        const QByteArray json = tabs.value(3).toByteArray();
        const bool fetched = !tabs.isNull(6);

        // Listed first, as a refresh lists a tab before it fetches it. A row
        // the cache already has keeps what the cache says of it.
        const StashRepo::CachedRow mine = m_stashes.cachedRow(id);
        if (!mine.listed) {
            const auto entry = json::readStash(tabs.isNull(4) ? json : tabs.value(4).toByteArray());
            if (!entry || (entry->id != id)) {
                report.refused.append(
                    refusal("Stash tab", name, id, "its list entry does not read as a stash tab"));
                continue;
            }
            const qint64 listed_at = tabs.isNull(5) ? tabs.value(6).toLongLong()
                                                    : tabs.value(5).toLongLong();
            if (!m_stashes.addStashEntry(*entry, realm, league, ds::timestampAt(listed_at))) {
                report.error = unwritable;
                return report;
            }
            ++report.listed;
        }
        if (!fetched) {
            continue;
        }
        const QDateTime fetched_at = ds::timestampAt(tabs.value(6).toLongLong());
        if (mine.fetched_at.isValid() && (mine.fetched_at >= fetched_at)) {
            ++report.kept;
            continue;
        }

        QString why;
        const auto rebuilt = joinStash(facts, m_identity, id, type, json, why);
        if (!rebuilt) {
            report.refused.append(refusal("Stash tab", name, id, why));
            continue;
        }
        // The reader the cache is loaded with has the last word.
        const auto stash = json::readStash(rebuilt->json);
        if (!stash || (stash->id != id)) {
            report.refused.append(refusal("Stash tab",
                                          name,
                                          id,
                                          "what was put together does not read as a stash tab"));
            continue;
        }
        if (!m_stashes.saveStashAt(*stash, rebuilt->json, realm, league, fetched_at)) {
            report.error = unwritable;
            return report;
        }
        ++report.stashes;
        report.items += int(rebuilt->items);
    }

    QSqlQuery characters = facts.run("SELECT c.id, c.name, c.json, c.listed_json, c.listed_at,"
                                     " c.fetched_at "
                                         + QString(LIVE_CHARACTERS) + " ORDER BY c.name, c.id",
                                     {realm, league},
                                     ok);
    if (!ok) {
        report.error = unreadable;
        return report;
    }
    while (characters.next()) {
        const QString id = characters.value(0).toString();
        const QString name = characters.value(1).toString();
        const QByteArray json = characters.value(2).toByteArray();
        const bool fetched = !characters.isNull(5);

        const CharacterRepo::CachedRow mine = m_characters.cachedRow(id);
        if (!mine.listed) {
            const auto entry = json::readCharacter(
                characters.isNull(3) ? json : characters.value(3).toByteArray());
            if (!entry || (entry->id != id)) {
                report.refused.append(
                    refusal("Character", name, id, "its list entry does not read as a character"));
                continue;
            }
            const qint64 listed_at = characters.isNull(4) ? characters.value(5).toLongLong()
                                                          : characters.value(4).toLongLong();
            if (!m_characters.addCharacterEntry(*entry, ds::timestampAt(listed_at))) {
                report.error = unwritable;
                return report;
            }
            ++report.listed;
        }
        if (!fetched) {
            continue;
        }
        const QDateTime fetched_at = ds::timestampAt(characters.value(5).toLongLong());
        if (mine.fetched_at.isValid() && (mine.fetched_at >= fetched_at)) {
            ++report.kept;
            continue;
        }

        QString why;
        const auto rebuilt = joinCharacter(facts, m_identity, id, json, why);
        if (!rebuilt) {
            report.refused.append(refusal("Character", name, id, why));
            continue;
        }
        const auto character = json::readCharacter(rebuilt->json);
        if (!character || (character->id != id)) {
            report.refused.append(refusal("Character",
                                          name,
                                          id,
                                          "what was put together does not read as a character"));
            continue;
        }
        if (!m_characters.saveCharacterAt(*character, rebuilt->json, fetched_at)) {
            report.error = unwritable;
            return report;
        }
        ++report.characters;
        report.items += int(rebuilt->items);
    }

    report.success = true;
    return report;
}
