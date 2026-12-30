// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

// What an item costs, in memory and in time, in an account of 26,000, of
// 260,000 and of a million items (#1003). The item's layout, and the way
// columns and filters read it, are decided by these numbers, and every later
// step is measured against them.
//
// Not a test, and not part of the default build (--target items_benchmark):
// run by hand in a Release build, one world to a process, on a machine that
// does nothing else. BUILD.md, "The items benchmark", says how.
//
//   ./items_benchmark <repoe-dir> --items 26000 [--out <file.json>]
//   ./items_benchmark <repoe-dir> --store <userstore.db> [--items <n>]
//
// <repoe-dir> is a directory of the RePoE files laid out as the application
// keeps them, as gamedata_benchmark takes one: a download made for the
// purpose. With an excerpt (tests/fixtures/scenes-repoe) the items of the
// other replies have no category, and the game data is far smaller than the
// one the application runs with.
//
// THE WORLD. The items are built from real replies by the application's own
// code: each reply is read as the start-up load reads a stored one
// (src/cacheload.cpp), and AppendWireItems builds its items. No reply's
// JSON is held but the one being read.
//
//   --items <n>   The replies are read again and again until the world has
//                 about n items. Every pass gives its places and its items
//                 ids of their own, so no two items or places are one.
//                 Without it the replies are read once.
//   --store <f>   The stashes and characters of a user store, in place of
//                 the fixtures. The file is opened with SQLite read-only and
//                 immutable, never through UserStore::open, which would
//                 migrate it, and nothing is written to it. --realm and
//                 --league narrow what is read. Nothing of it is printed
//                 but counts and sizes: no name, no note, no id.
//   --replies <d> A directory of reply files in place of the fixtures; may
//                 be given several times.
//   --fill <k>    The fixtures are cut down to a few items a reply (three,
//                 on average), where one real account has 40 (664 replies,
//                 26,000 items: BUILD.md, "The audit"). So a reply of the
//                 fixtures holds its items k times over, 13 unless said: a
//                 world of a million items then has 25,000 replies, not
//                 320,000, and what is timed per place is not out of
//                 proportion. --fill 1 reads the replies as they are. A
//                 store's replies are never filled.
//
// The fixtures are the scenes and the sample of this source tree
// (tests/fixtures/scenes, tests/fixtures/payloads), every Path of Exile 1
// stash and character reply of them, read whole: no file of them is named.
// A filled reply is written out again as JSON (json::writeStash) and that is
// what is read, so the reading is of the fields the application models, and
// is a little less than the reading of the bytes the game sent.
//
// The distinct texts of a repeated world are a floor. A real account's
// vocabulary grows with it: one of 26,094 items had 20,602 distinct modifier
// lines, and a world that repeats 500 items has theirs and no more. So "held
// once" below is the least an account of that size could take, and what
// depends on how many texts differ (sorting by name, the sets of a search)
// is at its cheapest.
//
// THE NUMBERS. Each is one line: a name, the number, its unit. --out writes
// them all to a JSON file, to compare a later run with. Timings are the
// median of --runs (5 unless said); memory is read once. MB is 1024 * 1024
// bytes.
//
// The load: the time from the first reply to all items built, with its three
// parts apart (reading a reply into its typed form, the reserve the load
// asks of the item list before each reply, building the items). Then memory,
// by three instruments that are not one number:
//   resident    what the process has in physical memory now (VmRSS): it
//               counts pages the allocator holds and nothing uses, and does
//               not count what was swapped out;
//   heap in use what malloc has handed out and not got back (mallinfo2, of
//               the main arena, which is where a single thread allocates):
//               the bytes the items really take, their allocator's rounding
//               included, and the truest of the three;
//   peak        the most that was ever resident (VmHWM). It is set back
//               before the load where the kernel allows (Linux), so that it
//               is the load's and not the game data's; elsewhere it is the
//               process's, and the line says so.
// Memory held after the load and the peak through it are separate lines. The
// heap is trimmed before the load (malloc_trim), so that the resident size
// starts without the pages the game data's parse left free. Where the C
// library is not glibc there is no heap line, and no resident line but on
// Linux; on Windows there is no memory line at all.
//
// A world that would not fit is refused, not swapped: after the first pass
// the bytes an item takes are known, and if the world asked for would need
// more than the machine has available (MemAvailable, Linux) the run ends
// with a sentence. Elsewhere nothing is checked.

#include <QByteArray>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QString>
#include <QStringList>
#include <QUrl>

// mallinfo2 and malloc_trim are glibc's, mallinfo2 from 2.33. The version is
// asked only where glibc is: elsewhere (macOS) __GLIBC_PREREQ is not a
// macro, and a condition that names it does not preprocess, whatever stands
// before it. The Qt headers above have included a C library header, which is
// what defines __GLIBC__.
#ifdef __GLIBC__
#if __GLIBC_PREREQ(2, 33)
#define ACQ_BENCHMARK_HAS_MALLINFO2
#include <malloc.h>
#endif
#endif
#ifndef Q_OS_WIN
#include <sys/resource.h>
#endif

#include <algorithm>
#include <array>
#include <cstdio>
#include <expected>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <spdlog/spdlog.h>

#include "cacheload.h"
#include "datastore/characterrepo.h"
#include "datastore/stashrepo.h"
#include "datastore/userstore.h"
#include "gamedata.h"
#include "item.h"
#include "itemlocation.h"
#include "itemsfromwire.h"
#include "legacyreference.h"
#include "poe/types/character.h"
#include "poe/types/item.h"
#include "poe/types/stashtab.h"
#include "sessionidentity.h"
#include "util/json_readers.h"
#include "util/json_writers.h"

namespace {

    constexpr double kMegabyte = 1024.0 * 1024.0;

    // ---- The instruments --------------------------------------------------

    class Stopwatch
    {
    public:
        Stopwatch() { m_timer.start(); }
        qint64 ns() const { return m_timer.nsecsElapsed(); }

    private:
        QElapsedTimer m_timer;
    };

    double toMs(qint64 nanoseconds)
    {
        return static_cast<double>(nanoseconds) / 1e6;
    }

    // A number of /proc/self/status or /proc/meminfo, which are in kB, as
    // bytes. Nothing where there is no such file (anything but Linux).
    std::optional<qint64> procBytes(const char *path, const QByteArray &key)
    {
        QFile file(QString::fromLatin1(path));
        if (!file.open(QIODevice::ReadOnly)) {
            return std::nullopt;
        }
        // These files have no size: they are read to the end.
        for (const QByteArray &line : file.readAll().split('\n')) {
            if (line.startsWith(key + ':')) {
                const QList<QByteArray> words = line.mid(key.size() + 1).simplified().split(' ');
                return words.first().toLongLong() * 1024;
            }
        }
        return std::nullopt;
    }

    // What the process has in physical memory now.
    std::optional<qint64> residentBytes()
    {
        return procBytes("/proc/self/status", "VmRSS");
    }

    // What the machine could give a process without swapping.
    std::optional<qint64> availableBytes()
    {
        return procBytes("/proc/meminfo", "MemAvailable");
    }

    // Sets the peak resident size back to what is resident now, where the
    // kernel allows it (Linux: 5 written to clear_refs). False elsewhere:
    // the peak is then of the whole process so far.
    bool resetPeak()
    {
        QFile file(QStringLiteral("/proc/self/clear_refs"));
        return file.open(QIODevice::WriteOnly) && (file.write("5") == 1);
    }

    // The most that was ever resident, since the process began or since
    // resetPeak() worked.
    std::optional<qint64> peakBytes()
    {
        if (const auto peak = procBytes("/proc/self/status", "VmHWM")) {
            return peak;
        }
#ifndef Q_OS_WIN
        // ru_maxrss is kilobytes on Linux and bytes on macOS.
        struct rusage usage{};
        getrusage(RUSAGE_SELF, &usage);
#ifdef Q_OS_MACOS
        return static_cast<qint64>(usage.ru_maxrss);
#else
        return static_cast<qint64>(usage.ru_maxrss) * 1024;
#endif
#else
        return std::nullopt;
#endif
    }

    // What malloc has handed out and not got back, in its main arena and in
    // mappings of its own. Nothing where the C library does not say.
    std::optional<qint64> heapBytes()
    {
#ifdef ACQ_BENCHMARK_HAS_MALLINFO2
        const struct mallinfo2 info = mallinfo2();
        return static_cast<qint64>(info.uordblks + info.hblkhd);
#else
        return std::nullopt;
#endif
    }

    // Gives the pages malloc holds and nothing uses back to the system, so
    // that the resident size is of what is in use.
    void trimHeap()
    {
#ifdef ACQ_BENCHMARK_HAS_MALLINFO2
        malloc_trim(0);
#endif
    }

    // The lines of the run: printed as they are found, and kept for --out.
    class Results
    {
    public:
        void add(const QString &name, double value, const char *unit, int decimals = 0)
        {
            std::printf("  %-52s %16s %s\n",
                        qPrintable(name),
                        qPrintable(QString::number(value, 'f', decimals)),
                        unit);
            std::fflush(stdout);
            m_lines.append(QJsonObject{{"name", name}, {"value", value}, {"unit", unit}});
        }
        void addMegabytes(const QString &name, std::optional<qint64> bytes)
        {
            if (bytes) {
                add(name, static_cast<double>(*bytes) / kMegabyte, "MB", 1);
            }
        }
        // What the numbers are of, which is written with them.
        void describe(const QString &key, const QJsonValue &value) { m_world.insert(key, value); }

        bool write(const QString &path) const
        {
            QFile file(path);
            const QByteArray bytes
                = QJsonDocument(QJsonObject{{"world", m_world}, {"results", m_lines}}).toJson();
            return file.open(QIODevice::WriteOnly) && (file.write(bytes) == bytes.size());
        }

    private:
        QJsonObject m_world;
        QJsonArray m_lines;
    };

    // ---- The replies -------------------------------------------------------

    // The children of a unique or map stash are not tabs of their own: their
    // items display under the parent (IsSpecialChild of src/cacheload.cpp).
    bool isSpecialChild(const poe::StashTab &stash)
    {
        return stash.parent && ((stash.type == "UniqueStash") || (stash.type == "MapStash"));
    }

    // Where the replies of a world come from: what the stash list and the
    // character list say, and each reply in its typed form, read anew each
    // time it is asked for. Ids are unique among the stashes and among the
    // characters.
    class Source
    {
    public:
        struct Stash
        {
            poe::StashTab listed; // without items
            QString realm;
            QString league;
        };
        struct Character
        {
            poe::Character listed; // without items
            QString realm;
        };
        using StashRead = StashRepo::StashRead;
        using CharacterRead = CharacterRepo::CharacterRead;

        Source() = default;
        virtual ~Source() = default;
        Source(const Source &) = delete;
        Source &operator=(const Source &) = delete;

        const std::vector<Stash> &stashes() const { return m_stashes; }
        const std::vector<Character> &characters() const { return m_characters; }

        // Nothing where the list has an entry and no reply is stored for it.
        virtual StashRead readStash(size_t index) = 0;
        virtual CharacterRead readCharacter(size_t index) = 0;

    protected:
        std::vector<Stash> m_stashes;
        std::vector<Character> m_characters;
    };

    // The item lists of a character's reply.
    std::array<std::optional<std::vector<poe::Item>> poe::Character::*, 7> characterContainers()
    {
        return {&poe::Character::equipment,
                &poe::Character::skills,
                &poe::Character::inventory,
                &poe::Character::rucksack,
                &poe::Character::jewels,
                &poe::Character::guardian,
                &poe::Character::wickerman};
    }

    void repeat(std::optional<std::vector<poe::Item>> &items, int times)
    {
        if (!items) {
            return;
        }
        const std::vector<poe::Item> once = *items;
        items->reserve(once.size() * static_cast<size_t>(times));
        for (int n = 1; n < times; ++n) {
            items->insert(items->end(), once.begin(), once.end());
        }
    }

    // The reply files of some directories: every Path of Exile 1 stash and
    // character reply in them, in the order of their names, each holding its
    // items `fill` times over. The bytes of the filled replies are held (one
    // account's worth), and a read parses them again.
    class FixtureSource : public Source
    {
    public:
        FixtureSource(const QStringList &dirs, int fill)
        {
            QSet<QString> stash_ids;
            QSet<QString> character_ids;
            for (const QString &path : dirs) {
                const QDir dir(path);
                for (const QString &name :
                     dir.entryList({"stash-*.json"}, QDir::Files, QDir::Name)) {
                    auto stash = json::readStash(bytesOf(dir.filePath(name)));
                    if (!stash) {
                        ++m_unread;
                        continue;
                    }
                    // A scene can be a copy of a reply of the sample: the
                    // second of one id is another stash here, whose children,
                    // if it has any, stay the first's.
                    if (stash_ids.contains(stash->id)) {
                        stash->id += QString("~%1").arg(m_stashes.size());
                    }
                    stash_ids.insert(stash->id);
                    repeat(stash->items, fill);
                    m_stash_bytes.push_back(json::writeStash(*stash));
                    m_bytes += m_stash_bytes.back().size();
                    stash->items.reset();
                    stash->children.reset();
                    m_stashes.push_back({std::move(*stash), "pc", "Standard"});
                }
                for (const QString &name :
                     dir.entryList({"character-*.json"}, QDir::Files, QDir::Name)) {
                    auto character = json::readCharacter(bytesOf(dir.filePath(name)));
                    if (!character) {
                        ++m_unread;
                        continue;
                    }
                    if (character_ids.contains(character->id)) {
                        character->id += QString("~%1").arg(m_characters.size());
                    }
                    character_ids.insert(character->id);
                    for (const auto container : characterContainers()) {
                        repeat((*character).*container, fill);
                    }
                    m_character_bytes.push_back(json::writeCharacter(*character));
                    m_bytes += m_character_bytes.back().size();
                    for (const auto container : characterContainers()) {
                        ((*character).*container).reset();
                    }
                    const QString realm = character->realm.isEmpty() ? QString("pc")
                                                                     : character->realm;
                    m_characters.push_back({std::move(*character), realm});
                }
            }
        }

        StashRead readStash(size_t index) override { return json::readStash(m_stash_bytes[index]); }
        CharacterRead readCharacter(size_t index) override
        {
            return json::readCharacter(m_character_bytes[index]);
        }

        // The files that did not read as a reply.
        qint64 unread() const { return m_unread; }
        // The JSON of the filled replies, which is held.
        qint64 bytes() const { return m_bytes; }

    private:
        static QByteArray bytesOf(const QString &path)
        {
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly)) {
                qFatal("cannot read %s", qPrintable(path));
            }
            return file.readAll();
        }

        std::vector<QByteArray> m_stash_bytes;
        std::vector<QByteArray> m_character_bytes;
        qint64 m_unread{0};
        qint64 m_bytes{0};
    };

    // The stashes and characters of a user store, read through the
    // application's own repos on a connection of this program's: read-only
    // and immutable, so SQLite takes no lock, writes no journal and changes
    // nothing, whatever is asked of the connection. A store is never opened
    // through UserStore, which would bring it up to this build's schema; one
    // of another schema reads as far as its columns are this build's, and
    // the failed read is said.
    class StoreSource : public Source
    {
    public:
        // The store at `path`, of the realm and league given, or of all of
        // them. An error is why it cannot be read.
        static std::expected<std::unique_ptr<StoreSource>, QString> open(const QString &path,
                                                                         const QString &realm,
                                                                         const QString &league)
        {
            if (!QFileInfo(path).isFile()) {
                return std::unexpected(QString("there is no such file"));
            }
            std::unique_ptr<StoreSource> source(new StoreSource);
            // A file: URI, its path percent-encoded; a Windows path gets the
            // slash a URI's path begins with.
            QString absolute = QFileInfo(path).absoluteFilePath();
            if (!absolute.startsWith('/')) {
                absolute.prepend('/');
            }
            source->m_db.setDatabaseName(
                "file:" + QString::fromLatin1(QUrl::toPercentEncoding(absolute, "/"))
                + "?mode=ro&immutable=1");
            source->m_db.setConnectOptions("QSQLITE_OPEN_URI;QSQLITE_OPEN_READONLY");
            if (!source->m_db.open()) {
                return std::unexpected(source->m_db.lastError().text());
            }
            if (const auto error = source->list(realm, league)) {
                return std::unexpected(*error);
            }
            return source;
        }

        ~StoreSource() override
        {
            m_characters_repo.reset();
            m_stashes_repo.reset();
            const QString name = m_db.connectionName();
            m_db = QSqlDatabase();
            QSqlDatabase::removeDatabase(name);
        }

        StashRead readStash(size_t index) override
        {
            const Stash &stash = m_stashes[index];
            return m_stashes_repo->getStash(stash.listed.id, stash.realm, stash.league);
        }
        CharacterRead readCharacter(size_t index) override
        {
            return m_characters_repo->getCharacter(m_characters[index].listed.id);
        }

    private:
        StoreSource()
            : m_db(QSqlDatabase::addDatabase("QSQLITE", "items_benchmark_store"))
            , m_stashes_repo(std::make_unique<StashRepo>(m_db))
            , m_characters_repo(std::make_unique<CharacterRepo>(m_db))
        {}

        // Reads the lists. What it returns is why it could not.
        std::optional<QString> list(const QString &only_realm, const QString &only_league)
        {
            QSqlQuery query(m_db);
            if (!query.exec("SELECT DISTINCT realm, league FROM stashes ORDER BY realm, league")) {
                return query.lastError().text();
            }
            std::vector<std::pair<QString, QString>> leagues;
            while (query.next()) {
                leagues.emplace_back(query.value(0).toString(), query.value(1).toString());
            }
            for (const auto &[realm, league] : leagues) {
                if ((!only_realm.isEmpty() && (realm != only_realm))
                    || (!only_league.isEmpty() && (league != only_league))) {
                    continue;
                }
                auto stashes = m_stashes_repo->getStashList(realm, league);
                if (!stashes) {
                    return stashes.error();
                }
                for (poe::StashTab &stash : *stashes) {
                    m_stashes.push_back({std::move(stash), realm, league});
                }
            }
            if (!query.exec("SELECT DISTINCT realm FROM characters ORDER BY realm")) {
                return query.lastError().text();
            }
            QStringList realms;
            while (query.next()) {
                realms.append(query.value(0).toString());
            }
            for (const QString &realm : realms) {
                if (!only_realm.isEmpty() && (realm != only_realm)) {
                    continue;
                }
                auto characters = m_characters_repo->getCharacterList(realm,
                                                                      only_league.isEmpty()
                                                                          ? std::nullopt
                                                                          : std::optional(
                                                                                only_league));
                if (!characters) {
                    return characters.error();
                }
                for (poe::Character &character : *characters) {
                    m_characters.push_back({std::move(character), realm});
                }
            }
            return std::nullopt;
        }

        QSqlDatabase m_db;
        std::unique_ptr<StashRepo> m_stashes_repo;
        std::unique_ptr<CharacterRepo> m_characters_repo;
    };

    // ---- The world ---------------------------------------------------------

    struct World
    {
        Items items;
        // The places, as the stash and character lists of every pass gave
        // them: a pass that ended early has those it came to.
        std::vector<ItemLocation> places;
        qint64 passes{0};
        // Replies read and built, and list entries nothing was stored for.
        qint64 replies{0};
        qint64 not_stored{0};
        // Children whose parent no list had: places of their own here.
        qint64 orphans{0};
        // The parts of the load.
        qint64 read_ns{0};
        qint64 reserve_ns{0};
        qint64 build_ns{0};
        qint64 next_item_id{0};
    };

    // Gives each item of a reply an id no other item of the world has: a
    // number in place of the first sixteen characters, so an id keeps its
    // length. An item the game sent without an id stays without one.
    void renumber(std::vector<poe::Item> &items, qint64 &next)
    {
        for (poe::Item &item : items) {
            if (item.id && !item.id->isEmpty()) {
                *item.id = QString("%1").arg(next++, 16, 16, QChar('0')) + item.id->mid(16);
            }
            if (item.socketedItems) {
                renumber(*item.socketedItems, next);
            }
        }
    }

    // One pass over a source's replies, as the start-up load makes it
    // (LoadCachedItems, src/cacheload.cpp): the lists give the places, then
    // each stored reply is read and its items are built in its place.
    class Pass
    {
    public:
        Pass(Source &source, const GameData &game_data, World &world)
            : m_source(source)
            , m_game_data(game_data)
            , m_world(world)
            , m_suffix(QString("-%1").arg(world.passes))
        {
            for (const Source::Stash &stash : source.stashes()) {
                m_listed_ids.insert(stash.listed.id);
            }
            for (const Source::Stash &stash : source.stashes()) {
                const poe::StashTab tab = renamed(stash.listed);
                if (!isSpecialChild(tab)) {
                    m_tabs.insert(tab.id, {ItemLocation(tab, stash.realm), false});
                }
            }
        }

        // Reads and builds until the source is read once or the world has
        // `target` items. An error is a reply that could not be read.
        std::optional<QString> run(qsizetype target)
        {
            ++m_world.passes;
            for (size_t index = 0; index < m_source.stashes().size(); ++index) {
                if (static_cast<qsizetype>(m_world.items.size()) >= target) {
                    return std::nullopt;
                }
                if (const auto error = stash(index)) {
                    return error;
                }
            }
            for (size_t index = 0; index < m_source.characters().size(); ++index) {
                if (static_cast<qsizetype>(m_world.items.size()) >= target) {
                    return std::nullopt;
                }
                if (const auto error = character(index)) {
                    return error;
                }
            }
            return std::nullopt;
        }

    private:
        struct Tab
        {
            ItemLocation location;
            bool placed;
        };

        // A stash with this pass's ids: its own, its parent's, and its
        // folder's where the folder is a stash of the list.
        poe::StashTab renamed(poe::StashTab stash) const
        {
            stash.id += m_suffix;
            if (stash.parent) {
                *stash.parent += m_suffix;
            }
            if (stash.folder && m_listed_ids.contains(*stash.folder)) {
                *stash.folder += m_suffix;
            }
            return stash;
        }

        void place(Tab &tab)
        {
            if (!std::exchange(tab.placed, true)) {
                m_world.places.push_back(tab.location);
            }
        }

        std::optional<QString> stash(size_t index)
        {
            const Source::Stash &entry = m_source.stashes()[index];
            if (const auto tab = m_tabs.find(entry.listed.id + m_suffix); tab != m_tabs.end()) {
                place(*tab);
            }
            const Stopwatch reading;
            auto read = m_source.readStash(index);
            m_world.read_ns += reading.ns();
            if (!read) {
                return read.error();
            }
            if (!*read) {
                ++m_world.not_stored;
                return std::nullopt;
            }
            poe::StashTab stash = renamed(std::move(**read));
            if (stash.items) {
                renumber(*stash.items, m_world.next_item_id);
            }
            ItemLocation location;
            if (!isSpecialChild(stash)) {
                location = ItemLocation{stash, entry.realm};
            } else if (const auto parent = m_tabs.find(*stash.parent); parent != m_tabs.end()) {
                // A special child's items display under its parent, and were
                // fetched from the child.
                place(*parent);
                location = parent->location;
                location.setFetchId(stash.id);
            } else {
                // The load leaves such items out. No list of the fixtures
                // has the parent of some of their children, and the items
                // are wanted: here the child is a place.
                ++m_world.orphans;
                location = ItemLocation{stash, entry.realm};
                m_world.places.push_back(location);
            }
            if (!stash.items || DiscardFolderItems(stash)) {
                return std::nullopt;
            }
            const Stopwatch reserving;
            m_world.items.reserve(m_world.items.size() + stash.items->size());
            m_world.reserve_ns += reserving.ns();
            const Stopwatch building;
            AppendWireItems(m_game_data, stash, location, m_world.items);
            m_world.build_ns += building.ns();
            ++m_world.replies;
            return std::nullopt;
        }

        std::optional<QString> character(size_t index)
        {
            const Source::Character &entry = m_source.characters()[index];
            poe::Character listed = entry.listed;
            listed.id += m_suffix;
            // The place is the one the list entry makes, as in the load.
            const ItemLocation location(listed, entry.realm);
            m_world.places.push_back(location);
            const Stopwatch reading;
            auto read = m_source.readCharacter(index);
            m_world.read_ns += reading.ns();
            if (!read) {
                return read.error();
            }
            if (!*read) {
                ++m_world.not_stored;
                return std::nullopt;
            }
            poe::Character &character = **read;
            for (const auto container : characterContainers()) {
                if (character.*container) {
                    renumber(*(character.*container), m_world.next_item_id);
                }
            }
            qint64 reserve_ns = 0;
            const Stopwatch building;
            AppendWireItems(m_game_data,
                            character,
                            location,
                            m_world.items,
                            [&](const char *, size_t count) {
                                const Stopwatch reserving;
                                m_world.items.reserve(m_world.items.size() + count);
                                reserve_ns += reserving.ns();
                            });
            m_world.build_ns += building.ns() - reserve_ns;
            m_world.reserve_ns += reserve_ns;
            ++m_world.replies;
            return std::nullopt;
        }

        Source &m_source;
        const GameData &m_game_data;
        World &m_world;
        const QString m_suffix;
        QSet<QString> m_listed_ids;
        // By the id a stash has in this pass.
        QHash<QString, Tab> m_tabs;
    };

    // ---- The game data -----------------------------------------------------

    std::optional<QByteArray> readFile(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            std::fprintf(stderr, "cannot read %s\n", qPrintable(path));
            return std::nullopt;
        }
        return file.readAll();
    }

    // The game data of a directory of the RePoE files, read as the
    // application reads its own (RePoE::Build), with the legacy reference the
    // application carries. Nothing, with the reason printed, when a file is
    // missing or does not read.
    std::shared_ptr<const GameData> buildGameData(const QDir &dir)
    {
        const auto item_classes = readFile(dir.filePath("item_classes.min.json"));
        const auto base_items = readFile(dir.filePath("base_items.min.json"));
        const auto mods = readFile(dir.filePath("mods.min.json"));
        const auto translations = readFile(dir.filePath("stat_translations.min.json"));
        const auto necropolis = readFile(dir.filePath("stat_translations/necropolis.min.json"));
        const auto legacy = readFile(LegacyReference::BundledPath());
        if (!item_classes || !base_items || !mods || !translations || !necropolis || !legacy) {
            return nullptr;
        }
        auto data = GameData::Build({.item_classes = *item_classes,
                                     .base_items = *base_items,
                                     .stat_translations = {*translations, *necropolis},
                                     .mods = *mods,
                                     .legacy_reference = *legacy});
        for (const QString &error : data->errors()) {
            std::fprintf(stderr, "%s\n", qPrintable(error));
        }
        return data->errors().isEmpty() ? data : nullptr;
    }

    // ---- A store to try --store on -----------------------------------------

    // Writes the replies of `source` into a new user store in `dir`, with
    // the application's own code, and says where it is. So --store can be
    // tried without a store of a person's. A directory that holds anything
    // is refused: no store that exists is opened here.
    int writeStore(Source &source, const QString &dir)
    {
        if (!QDir().mkpath(dir) || !QDir(dir).isEmpty()) {
            std::fprintf(stderr, "--write-store wants a directory with nothing in it\n");
            return 2;
        }
        const auto identity = SessionIdentity::Make("items-benchmark", "pc", "Standard");
        auto store = UserStore::open(QDir(dir), *identity);
        if (!store) {
            std::fprintf(stderr,
                         "the store could not be made: %s\n",
                         qPrintable(store.error().message()));
            return 1;
        }
        std::vector<poe::StashTab> stashes;
        for (const Source::Stash &stash : source.stashes()) {
            stashes.push_back(stash.listed);
        }
        std::vector<poe::Character> characters;
        for (const Source::Character &character : source.characters()) {
            characters.push_back(character.listed);
        }
        bool saved = (*store)->stashes().saveStashList(stashes, "pc", "Standard")
                     && (*store)->characters().saveCharacterList(characters);
        for (size_t index = 0; saved && (index < stashes.size()); ++index) {
            const auto stash = source.readStash(index);
            saved = stash && *stash
                    && (*store)->stashes().saveStash(**stash,
                                                     json::writeStash(**stash),
                                                     "pc",
                                                     "Standard");
        }
        for (size_t index = 0; saved && (index < characters.size()); ++index) {
            const auto character = source.readCharacter(index);
            saved = character && *character
                    && (*store)->characters().saveCharacter(**character,
                                                            json::writeCharacter(**character));
        }
        if (!saved) {
            std::fprintf(stderr, "the store could not be written\n");
            return 1;
        }
        std::printf("%s\n", qPrintable(QDir(dir).filePath("userstore-items-benchmark.db")));
        return 0;
    }

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCommandLineParser parser;
    parser.addPositionalArgument("repoe-dir", "A directory of the RePoE files.");
    const QCommandLineOption items_option("items", "About how many items the world has.", "n");
    const QCommandLineOption store_option("store", "A user store to read the replies of.", "file");
    const QCommandLineOption realm_option("realm", "Of the store, only this realm.", "realm");
    const QCommandLineOption league_option("league", "Of the store, only this league.", "league");
    const QCommandLineOption replies_option("replies", "A directory of reply files.", "dir");
    const QCommandLineOption fill_option("fill",
                                         "How many times over a reply of the fixtures "
                                         "holds its items.",
                                         "k",
                                         "13");
    const QCommandLineOption runs_option("runs", "How many times each timing is taken.", "n", "5");
    const QCommandLineOption out_option("out", "A JSON file for the numbers.", "file");
    const QCommandLineOption
        write_store_option("write-store",
                           "Write the replies into a new user store in this directory, and end.",
                           "dir");
    parser.addOptions({items_option,
                       store_option,
                       realm_option,
                       league_option,
                       replies_option,
                       fill_option,
                       runs_option,
                       out_option,
                       write_store_option});
    parser.addHelpOption();
    parser.process(app);
    if (parser.positionalArguments().size() != 1) {
        std::fprintf(stderr,
                     "usage: items_benchmark <repoe-dir> [--items <n>] [--store <file>] "
                     "[--out <file>]\n");
        return 2;
    }
    const qsizetype asked = parser.isSet(items_option) ? parser.value(items_option).toLongLong()
                                                       : 0;
    const int fill = std::max(1, parser.value(fill_option).toInt());
    const int runs = std::max(1, parser.value(runs_option).toInt());

    // What the application logs while it builds an item names the item and
    // its place. Nothing of a store is printed, so nothing is logged.
    spdlog::set_level(spdlog::level::off);

#ifndef __OPTIMIZE__
    std::printf("NOT AN OPTIMIZED BUILD: the timings below are not the application's.\n");
#endif

    Results results;
    results.describe("qt", qVersion());
    results.describe("runs", runs);
    results.describe("items_asked", asked);

    // The replies.
    std::unique_ptr<Source> source;
    if (parser.isSet(store_option)) {
        auto store = StoreSource::open(parser.value(store_option),
                                       parser.value(realm_option),
                                       parser.value(league_option));
        if (!store) {
            std::fprintf(stderr, "the store cannot be read: %s\n", qPrintable(store.error()));
            return 1;
        }
        source = std::move(*store);
        results.describe("replies_from", "a user store");
        std::printf("the replies of a user store: %zu stashes and %zu characters listed\n",
                    source->stashes().size(),
                    source->characters().size());
    } else {
        QStringList dirs = parser.values(replies_option);
        if (dirs.isEmpty()) {
            const QDir fixtures(QStringLiteral(ACQ_SOURCE_DIR "/tests/fixtures"));
            dirs = {fixtures.filePath("scenes"), fixtures.filePath("payloads")};
        }
        auto fixtures = std::make_unique<FixtureSource>(dirs, fill);
        results.describe("replies_from", "reply files");
        results.describe("fill", fill);
        std::printf("reply files: %zu stashes and %zu characters, their items %d times over, "
                    "%.1f MB of JSON held; %lld files did not read\n",
                    fixtures->stashes().size(),
                    fixtures->characters().size(),
                    fill,
                    static_cast<double>(fixtures->bytes()) / kMegabyte,
                    static_cast<long long>(fixtures->unread()));
        source = std::move(fixtures);
    }
    if (source->stashes().empty() && source->characters().empty()) {
        std::fprintf(stderr, "there is no reply to build a world from\n");
        return 1;
    }
    if (parser.isSet(write_store_option)) {
        return writeStore(*source, parser.value(write_store_option));
    }

    // The game data.
    const QDir repoe(parser.positionalArguments().first());
    const std::shared_ptr<const GameData> game_data = buildGameData(repoe);
    if (!game_data) {
        return 1;
    }
    const QString game_version = QString::fromUtf8(
        readFile(repoe.filePath("version.txt")).value_or("?").trimmed());
    results.describe("game_data", game_version);
    std::printf("game data version %s, Qt %s, timings the median of %d\n",
                qPrintable(game_version),
                qVersion(),
                runs);

    // The load.
    trimHeap();
    const std::optional<qint64> resident_before = residentBytes();
    const std::optional<qint64> heap_before = heapBytes();
    const bool peak_is_the_loads = resetPeak();

    World world;
    const qsizetype target = (asked > 0) ? asked : std::numeric_limits<qsizetype>::max();
    do {
        if (const auto error = Pass(*source, *game_data, world).run(target)) {
            std::fprintf(stderr, "a reply could not be read: %s\n", qPrintable(*error));
            return 1;
        }
        if (world.items.empty()) {
            std::fprintf(stderr, "the replies hold no item\n");
            return 1;
        }
        // After the first pass an item's bytes are known: a world that would
        // not fit in what the machine has available is not begun. Half as
        // much again is for what the measurements make of the items (sort
        // keys, buckets, the count of the texts).
        if ((asked > 0) && (world.passes == 1)
            && (static_cast<qsizetype>(world.items.size()) < target)) {
            const std::optional<qint64> now = heap_before ? heapBytes() : residentBytes();
            const std::optional<qint64> before = heap_before ? heap_before : resident_before;
            const std::optional<qint64> available = availableBytes();
            if (now && before && available) {
                const double an_item = static_cast<double>(*now - *before)
                                       / static_cast<double>(world.items.size());
                const double needed = an_item * static_cast<double>(target) * 1.5;
                if (needed > static_cast<double>(*available)) {
                    std::fprintf(stderr,
                                 "A world of %lld items would need about %.1f GB, and %.1f GB "
                                 "is available: not run.\n",
                                 static_cast<long long>(target),
                                 needed / (kMegabyte * 1024),
                                 static_cast<double>(*available) / (kMegabyte * 1024));
                    return 3;
                }
            }
        }
    } while ((asked > 0) && (static_cast<qsizetype>(world.items.size()) < target));

    const std::optional<qint64> peak = peakBytes();
    const std::optional<qint64> resident_after = residentBytes();
    const std::optional<qint64> heap_after = heapBytes();
    const double item_count = static_cast<double>(world.items.size());

    results.describe("items", static_cast<qint64>(world.items.size()));
    results.add("world.items", item_count, "items");
    results.add("world.places", static_cast<double>(world.places.size()), "places");
    results.add("world.replies", static_cast<double>(world.replies), "replies");
    results.add("world.passes", static_cast<double>(world.passes), "passes");
    if (world.not_stored > 0) {
        results.add("world.listed_without_a_reply",
                    static_cast<double>(world.not_stored),
                    "entries");
    }
    if (world.orphans > 0) {
        results.add("world.children_without_a_parent",
                    static_cast<double>(world.orphans),
                    "replies");
    }

    const qint64 load_ns = world.read_ns + world.reserve_ns + world.build_ns;
    results.add("load.total", toMs(load_ns), "ms", 1);
    results.add("load.read_replies", toMs(world.read_ns), "ms", 1);
    results.add("load.reserve_item_list", toMs(world.reserve_ns), "ms", 1);
    results.add("load.build_items", toMs(world.build_ns), "ms", 1);
    results.add("load.per_item", static_cast<double>(load_ns) / 1e3 / item_count, "us", 2);

    results.add("memory.sizeof_item", static_cast<double>(sizeof(Item)), "bytes");
    results.addMegabytes("memory.before_load.resident", resident_before);
    results.addMegabytes("memory.before_load.heap_in_use", heap_before);
    results.addMegabytes(peak_is_the_loads ? "memory.load.peak_resident"
                                           : "memory.process.peak_resident",
                         peak);
    results.addMegabytes("memory.after_load.resident", resident_after);
    results.addMegabytes("memory.after_load.heap_in_use", heap_after);
    if (resident_before && resident_after) {
        results.add("memory.per_item.resident",
                    static_cast<double>(*resident_after - *resident_before) / item_count,
                    "bytes");
    }
    if (heap_before && heap_after) {
        results.add("memory.per_item.heap_in_use",
                    static_cast<double>(*heap_after - *heap_before) / item_count,
                    "bytes");
    }

    if (parser.isSet(out_option) && !results.write(parser.value(out_option))) {
        std::fprintf(stderr, "cannot write %s\n", qPrintable(parser.value(out_option)));
        return 1;
    }
    return 0;
}
