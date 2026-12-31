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
// (src/cacheload.cpp), and AppendWireItems builds its items. The world's
// JSON is never held: every pass reads the same replies again, a store's
// from its file and the fixtures' from the 9 MB that one pass of them is.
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
//                 be given several times. With --fill 1 it is how a real
//                 account is measured whose store is of another schema: an
//                 export of the store (tests/export_replies.py).
//   --fill <k>    The fixtures are cut down to a few items a reply (three,
//                 on average), where one real account has 40 (664 replies,
//                 26,000 items: BUILD.md, "The audit"). So a reply of the
//                 fixtures holds its items k times over, 13 unless said: a
//                 world of a million items then has 25,000 replies, not
//                 320,000, and what is timed per place is not out of
//                 proportion. --fill 1 reads the replies as they are. A
//                 store's replies are never filled.
//   --write-store <d>
//                 Writes the fixtures into a new user store in the empty
//                 directory d, with the application's own code, and ends: a
//                 store to try --store on that is nobody's. So it is refused
//                 together with --store or --replies, before either is
//                 opened: it copies no account's replies.
//
// THE GAME is Path of Exile 1, whose game data <repoe-dir> holds: an item of
// the other game built with it would be measured as something it is not. So
// a reply of a realm that is not that game's (`poe2`) is left out, wherever
// it comes from, and the first lines of the output say how many were: a
// store's by the realm they are stored under, a file's by its name, which
// says such a realm first (poe2-character-<n>.json), and a character's by
// the realm the reply itself says. --realm poe2 is refused.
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
// them all to a JSON file, to compare a later run with. The file is a new
// one: a name that exists is refused before anything is read, whatever it
// names, so no run writes over a store, a link to one or an earlier run's
// numbers. The load is timed once: it is what builds the world, and a
// million items are not built five times for a median. Every other timing
// is the median of --runs (5 unless said). Memory is read once. MB is
// 1024 * 1024 bytes.
//
// The load: load.total is the time that passed from before the first reply
// to all items built, by one clock. Its parts are timed apart and add up to
// it:
//   read_replies       reading a reply into its typed form;
//   reserve_item_list  the reserve the load asks of the item list before
//                      each reply;
//   build_items        building the items;
//   ids_of_the_copy    what only this program does, and the application's
//                      load does not: giving the places and the items of a
//                      pass ids of their own. It is a part of the total, and
//                      of load.per_item, and is said so that it can be taken
//                      off;
//   rest               the total less those four: what the load does between
//                      reading a reply and building it (the place, the
//                      lookup of a parent, freeing the parsed reply), the
//                      places of a pass's lists, and the clocks themselves.
// Then memory, by three instruments that are not one number:
//   resident    what the process has in physical memory now (VmRSS): it
//               counts pages the allocator holds and nothing uses, and does
//               not count what was swapped out;
//   heap in use what malloc has handed out and not got back (mallinfo2, of
//               the main arena, which is where a single thread allocates):
//               the bytes the items take, their allocator's rounding and
//               capacity that was asked for and never written included. It
//               is the truest of the three for what an item costs: the
//               resident size grows by less where the load fills pages the
//               game data's parse left free;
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
// The texts: of every text an item holds (its name, type line, base type,
// icon, category, class, id and note, each property's and requirement's name
// and value in every form the item keeps it in, each modifier line, and the
// texts of its place) how many there are, how
// many buffers hold them, how many are distinct, the bytes as held and the
// bytes if each distinct text were held once. Qt shares a buffer between
// copies of a string, so buffers are told apart by their address and a
// shared one is counted once, under the first kind that has it. A buffer's
// bytes are its header and its capacity, without the allocator's rounding.
// A text that was never allocated (a literal of the program) has no buffer.
// An item holds a modifier line as an id, and the text is in the table of
// lines the items share (ModLineTable): the count is of the items' lines, and
// the buffers are the table's.
// Not reached, since the item has no reader for them: the inventory id and
// the sort name of the place, and the reasons of the legacy kinds.
//
// The table of modifier lines, as modifier_table.*: how many distinct lines
// it holds, the templates, names, addends and numbers they are made of, and
// the bytes of its records, by its own gauge (an estimate) and without the
// texts, which modifier_line counts. It is part of the heap after the load
// and of what an item is said to take there. It grows with the lines that
// differ, so in a repeated world it is as small as it can be.
//
// A refilter, for each of eleven searches: the matching alone (the loop of
// Search::FilterItems over every item, with a matcher that is new to the
// search, as after a change of the form, whose reading of the table of lines
// is in it), the whole of Search::FilterItems in the By Tab and in the By Item
// view, and the sort pass the window makes after it (ItemsModel::sort), which
// is where the views differ: By Tab it sorts no bucket of a search that
// filters nothing and every bucket of one that filters, By Item it sorts all
// that matched. FilterItems less the matching is the bookkeeping: buckets
// and the tree of tabs. A bound is the median of what the
// items have, so it takes about half of them, and the share that matched is
// said with each search; where a value is chosen it is the commonest one.
//
// The sort keys of four columns: building the keys of all rows, sorting
// them, and the bytes the keys take, by the model's own gauge (an estimate)
// and by the heap. Every second stash has a price for it.
//
// A delta: the items of the largest stash of the first pass replaced by the
// same items built anew, as a refresh of that tab would bring them, with a
// filter in force, the item level and then a row of a modifier
// (delta.mods_one_row): in the published copy (SourceKeyedItems::ReplaceSource)
// and in the search (Search::ApplyTabDelta), By Tab and By Item. By Tab its
// cost should follow the place and not the world; By Item the flat list is
// rebuilt in one pass by design (M3 D4).
//
// Not measured: the local control's `items`. What answers it is in
// ControlService (src/control/controlservice.cpp), which is built on the
// main window, the refresh worker and the shop, and what makes a row of an
// item is local to that file. Measuring it needs the whole application over
// a store of the world's size (tests/appfixture.h), or the row and the
// selecting moved to where the core can reach them.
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
#include <QTemporaryDir>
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
#include <ranges>
#include <set>
#include <utility>
#include <variant>
#include <vector>

#include <spdlog/spdlog.h>

#include "bucket.h"
#include "buyout.h"
#include "buyoutmanager.h"
#include "cacheload.h"
#include "column.h"
#include "currency.h"
#include "datastore/characterrepo.h"
#include "datastore/stashrepo.h"
#include "datastore/userstore.h"
#include "fetchsourcekey.h"
#include "filters/filtermatchers.h"
#include "filters/filterspec.h"
#include "filters/filterstate.h"
#include "gamedata.h"
#include "item.h"
#include "itemlocation.h"
#include "itemsfromwire.h"
#include "legacyreference.h"
#include "locationinventory.h"
#include "modelprobes.h"
#include "modtable.h"
#include "poe/realm.h"
#include "poe/types/character.h"
#include "poe/types/item.h"
#include "poe/types/stashtab.h"
#include "pseudomods.h"
#include "search.h"
#include "sessionidentity.h"
#include "sourcekeyeditems.h"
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

    qint64 median(std::vector<qint64> values)
    {
        std::ranges::sort(values);
        return values[values.size() / 2];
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

        // Writes a new file, and fails where there is one of that name: the
        // start of the run refused such a name, and one made since is not
        // written over either.
        bool write(const QString &path) const
        {
            QFile file(path);
            const QByteArray bytes
                = QJsonDocument(QJsonObject{{"world", m_world}, {"results", m_lines}}).toJson();
            if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)
                || (file.write(bytes) != bytes.size()) || !file.flush()) {
                return false;
            }
            // What write() took is the file's only once it is flushed, and
            // closing can fail too: written is said after both.
            file.close();
            return file.error() == QFileDevice::NoError;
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

        // Whether replies of `realm` are measured: those of Path of Exile 1,
        // the game whose data the items are built with. The one place that
        // says so; a source leaves the others out and counts them.
        static bool measures(QStringView realm)
        {
            return poe::GameOfRealm(realm) == poe::Game::PathOfExile1;
        }
        // The replies, or the list entries where a reply was not looked at,
        // left out for their realm.
        qint64 leftOut() const { return m_left_out; }

        // Nothing where the list has an entry and no reply is stored for it.
        virtual StashRead readStash(size_t index) = 0;
        virtual CharacterRead readCharacter(size_t index) = 0;

    protected:
        std::vector<Stash> m_stashes;
        std::vector<Character> m_characters;
        qint64 m_left_out{0};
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
                // A reply file of a realm that is not Path of Exile 1's says
                // the realm first, and is not read.
                m_left_out += dir.entryList({"poe2-stash-*.json", "poe2-character-*.json"},
                                            QDir::Files)
                                  .size();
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
                    const QString realm = character->realm.isEmpty() ? QString("pc")
                                                                     : character->realm;
                    if (!measures(realm)) {
                        ++m_left_out;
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
                if (!measures(realm)) {
                    m_left_out += static_cast<qint64>(stashes->size());
                    continue;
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
                if (!measures(realm)) {
                    m_left_out += static_cast<qint64>(characters->size());
                    continue;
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
        // How many of the items the first pass built.
        size_t first_pass_items{0};
        // Replies read and built, and list entries nothing was stored for.
        qint64 replies{0};
        qint64 not_stored{0};
        // Children whose parent no list had: places of their own here.
        qint64 orphans{0};
        // The time the load took, and its parts: what is in none of them is
        // the rest. `ids_ns` is of what only this program does.
        qint64 total_ns{0};
        qint64 read_ns{0};
        qint64 reserve_ns{0};
        qint64 build_ns{0};
        qint64 ids_ns{0};
        qint64 next_item_id{0};
        // The stash of the first pass with the most items, which the delta
        // replaces: the reply it is of, the id its first item got, and its
        // place.
        struct LargestStash
        {
            size_t index{0};
            qint64 first_item_id{0};
            ItemLocation location;
            size_t items{0};
        };
        std::optional<LargestStash> largest_stash;
    };

    // Gives each item of a reply an id no other item of the world has: a
    // number in place of the first sixteen characters, so an id keeps its
    // length; and its size, as a reply's texts have: a joined string keeps
    // spare room, which the item would hold. An item the game sent without an
    // id stays without one.
    void renumber(std::vector<poe::Item> &items, qint64 &next)
    {
        for (poe::Item &item : items) {
            if (item.id && !item.id->isEmpty()) {
                *item.id = QString("%1").arg(next++, 16, 16, QChar('0')) + item.id->mid(16);
                item.id->squeeze();
            }
            if (item.socketedItems) {
                renumber(*item.socketedItems, next);
            }
        }
    }

    // The ids of the stashes a source lists.
    QSet<QString> listedIds(const Source &source)
    {
        QSet<QString> ids;
        for (const Source::Stash &stash : source.stashes()) {
            ids.insert(stash.listed.id);
        }
        return ids;
    }

    // A stash with the ids of one pass: its own, its parent's, and its
    // folder's where the folder is a stash of the list.
    poe::StashTab renamedStash(poe::StashTab stash,
                               const QString &suffix,
                               const QSet<QString> &listed)
    {
        stash.id += suffix;
        if (stash.parent) {
            *stash.parent += suffix;
        }
        if (stash.folder && listed.contains(*stash.folder)) {
            *stash.folder += suffix;
        }
        return stash;
    }

    QString suffixOfPass(qint64 pass)
    {
        return QString("-%1").arg(pass);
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
            , m_suffix(suffixOfPass(world.passes))
        {
            const Stopwatch listing;
            m_listed_ids = listedIds(source);
            m_world.ids_ns += listing.ns();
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

        poe::StashTab renamed(poe::StashTab stash) const
        {
            const Stopwatch naming;
            stash = renamedStash(std::move(stash), m_suffix, m_listed_ids);
            m_world.ids_ns += naming.ns();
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
            const qint64 first_item_id = m_world.next_item_id;
            if (stash.items) {
                const Stopwatch numbering;
                renumber(*stash.items, m_world.next_item_id);
                m_world.ids_ns += numbering.ns();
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
            const size_t before = m_world.items.size();
            const Stopwatch building;
            AppendWireItems(m_game_data, stash, location, m_world.items);
            m_world.build_ns += building.ns();
            ++m_world.replies;
            if (const size_t built = m_world.items.size() - before;
                (m_world.passes == 1) && !isSpecialChild(stash)
                && (!m_world.largest_stash || (built > m_world.largest_stash->items))) {
                m_world.largest_stash = {index, first_item_id, location, built};
            }
            return std::nullopt;
        }

        std::optional<QString> character(size_t index)
        {
            const Source::Character &entry = m_source.characters()[index];
            const Stopwatch naming;
            poe::Character listed = entry.listed;
            listed.id += m_suffix;
            m_world.ids_ns += naming.ns();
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
            const Stopwatch numbering;
            for (const auto container : characterContainers()) {
                if (character.*container) {
                    renumber(*(character.*container), m_world.next_item_id);
                }
            }
            m_world.ids_ns += numbering.ns();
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

    // ---- The texts ---------------------------------------------------------

    enum class TextKind : quint32 {
        Name,
        TypeLine,
        BaseType,
        Icon,
        Category,
        ItemClass,
        Id,
        Note,
        PropertyName,
        PropertyValue,
        RequirementName,
        RequirementValue,
        ModifierLine,
        Place,
    };
    constexpr std::array kTextKinds{"name",
                                    "type_line",
                                    "base_type",
                                    "icon",
                                    "category",
                                    "item_class",
                                    "id",
                                    "note",
                                    "property_name",
                                    "property_value",
                                    "requirement_name",
                                    "requirement_value",
                                    "modifier_line",
                                    "place"};

    // Every text an item holds that it has a reader for, with its kind, those
    // of the lines it shares with other items among them.
    template<typename Visit>
    void forEachText(const Item &item, Visit &&visit)
    {
        visit(TextKind::Name, item.name());
        visit(TextKind::TypeLine, item.typeLine());
        visit(TextKind::BaseType, item.baseType());
        visit(TextKind::Icon, item.icon());
        visit(TextKind::Category, item.category());
        visit(TextKind::ItemClass, item.item_class());
        visit(TextKind::Id, item.id());
        visit(TextKind::Note, item.note());
        for (const PropertyLine *line : item.property_lines()) {
            const bool required = (line->kind == PropertyKind::Requirement);
            const TextKind name = required ? TextKind::RequirementName : TextKind::PropertyName;
            const TextKind value = required ? TextKind::RequirementValue : TextKind::PropertyValue;
            visit(name, line->shown.name);
            visit(name, line->key.value_or(QString()));
            visit(value, line->text);
            for (const ItemPropertyValue &shown : line->shown.values) {
                visit(value, shown.str);
            }
        }
        for (const ItemProperty &property : item.granted_skills()) {
            visit(TextKind::PropertyName, property.name);
            for (const ItemPropertyValue &value : property.values) {
                visit(TextKind::PropertyValue, value.str);
            }
        }
        for (const ItemMods &section : item.text_mods()) {
            for (const QString &line : section) {
                visit(TextKind::ModifierLine, line);
            }
        }
        for (const QString &line : item.utility_mods()) {
            visit(TextKind::ModifierLine, line);
        }
        for (const QString &line : item.scourge_mods()) {
            visit(TextKind::ModifierLine, line);
        }
        const ItemLocation &place = item.location();
        for (const QString &text : {place.tab_label(),
                                    place.tab_type(),
                                    place.character(),
                                    place.id(),
                                    place.fetch_id(),
                                    place.realm(),
                                    place.folder_id(),
                                    place.colour_sent()}) {
            visit(TextKind::Place, text);
        }
    }

    // What a string's buffer takes: its header and its characters with the
    // terminator, without the allocator's rounding.
    qint64 bufferBytes(qsizetype characters)
    {
        return static_cast<qint64>(sizeof(QArrayData))
               + (static_cast<qint64>(characters) + 1) * static_cast<qint64>(sizeof(char16_t));
    }

    // Returns the bytes the items' texts take as held.
    qint64 measureTexts(const Items &items, Results &results)
    {
        // A text's buffer, by its address. A string the program never
        // allocated (capacity 0: a literal) has none.
        struct Held
        {
            quintptr buffer;
            quint32 capacity;
            TextKind kind;
        };
        struct Tally
        {
            qint64 texts{0};
            qint64 buffers{0};
            qint64 held_bytes{0};
            QSet<QString> distinct;
        };
        std::array<Tally, kTextKinds.size()> tallies;
        std::vector<Held> held;
        qint64 modifier_lines = 0;
        qint64 properties = 0;
        for (const auto &item : items) {
            properties += std::ranges::count_if(item->property_lines(),
                                                [](const PropertyLine *line) {
                                                    return line->kind != PropertyKind::Requirement;
                                                });
            forEachText(*item, [&](TextKind kind, const QString &text) {
                if (text.isEmpty()) {
                    return;
                }
                Tally &tally = tallies[static_cast<size_t>(kind)];
                ++tally.texts;
                tally.distinct.insert(text);
                modifier_lines += (kind == TextKind::ModifierLine);
                if (text.capacity() > 0) {
                    held.push_back({reinterpret_cast<quintptr>(text.constData()),
                                    static_cast<quint32>(text.capacity()),
                                    kind});
                }
            });
        }
        // Each buffer once, under the first kind that has it.
        std::ranges::sort(held, [](const Held &a, const Held &b) {
            return std::tie(a.buffer, a.kind) < std::tie(b.buffer, b.kind);
        });
        for (size_t n = 0; n < held.size(); ++n) {
            if ((n == 0) || (held[n].buffer != held[n - 1].buffer)) {
                Tally &tally = tallies[static_cast<size_t>(held[n].kind)];
                ++tally.buffers;
                tally.held_bytes += bufferBytes(held[n].capacity);
            }
        }

        const double item_count = static_cast<double>(items.size());
        results.add("world.modifier_lines_per_item",
                    static_cast<double>(modifier_lines) / item_count,
                    "lines",
                    2);
        results.add("world.properties_per_item",
                    static_cast<double>(properties) / item_count,
                    "properties",
                    2);
        Tally all;
        qint64 all_distinct = 0;
        qint64 all_once = 0;
        const auto report = [&](const QString &kind,
                                const Tally &tally,
                                qint64 distinct,
                                qint64 once_bytes) {
            const QString name = "texts." + kind;
            results.add(name + ".count", static_cast<double>(tally.texts), "texts");
            results.add(name + ".buffers", static_cast<double>(tally.buffers), "buffers");
            results.add(name + ".distinct", static_cast<double>(distinct), "texts");
            results.add(name + ".held", static_cast<double>(tally.held_bytes) / kMegabyte, "MB", 2);
            results.add(name + ".held_once", static_cast<double>(once_bytes) / kMegabyte, "MB", 2);
        };
        for (size_t kind = 0; kind < kTextKinds.size(); ++kind) {
            const Tally &tally = tallies[kind];
            qint64 once_bytes = 0;
            for (const QString &text : tally.distinct) {
                once_bytes += bufferBytes(text.size());
            }
            report(kTextKinds[kind], tally, tally.distinct.size(), once_bytes);
            all.texts += tally.texts;
            all.buffers += tally.buffers;
            all.held_bytes += tally.held_bytes;
            all_distinct += tally.distinct.size();
            all_once += once_bytes;
        }
        // Distinct within its kind: a text that is a name and a type line is
        // two.
        report("all", all, all_distinct, all_once);
        results.add("texts.all.held_per_item",
                    static_cast<double>(all.held_bytes) / item_count,
                    "bytes");
        results.add("texts.all.held_once_per_item",
                    static_cast<double>(all_once) / item_count,
                    "bytes");

        // The items of one load share one table.
        const auto lines = items.front()->mod_line_table()->read();
        const auto count = [&results](const char *name, size_t number, const char *unit) {
            results.add(QString("modifier_table.") + name, static_cast<double>(number), unit);
        };
        count("lines", lines.lineCount(), "lines");
        count("templates", lines.templateCount(), "templates");
        count("names", lines.nameCount(), "names");
        count("addends", lines.addendCount(), "addends");
        count("numbers", lines.numberCount(), "numbers");
        results.add("modifier_table.records",
                    static_cast<double>(lines.recordBytes()) / kMegabyte,
                    "MB",
                    3);
        return all.held_bytes;
    }

    // ---- A search over the world --------------------------------------------

    // A search as the window has one, without the window: the prices and the
    // league's settings are those of a new user store in a temporary
    // directory, the filters those of the game data.
    struct Rig
    {
        QTemporaryDir dir;
        std::unique_ptr<UserStore> store;
        std::unique_ptr<BuyoutManager> prices;
        std::unique_ptr<FilterCatalog> catalog;
        LocationInventory inventory;
        std::unique_ptr<Search> search;

        // False, with the reason printed, when the store cannot be made.
        bool build(const GameData &game_data, const std::vector<ItemLocation> &places)
        {
            const auto identity = SessionIdentity::Make("items-benchmark", "pc", "Standard");
            auto opened = dir.isValid() ? UserStore::open(QDir(dir.path()), *identity)
                                        : std::unexpected(UserStoreError{});
            if (!opened) {
                std::fprintf(stderr, "no user store for the search's prices could be made\n");
                return false;
            }
            store = std::move(*opened);
            prices = std::make_unique<BuyoutManager>(store->league(), store->buyouts());
            catalog = std::make_unique<FilterCatalog>(BuildFilterCatalog(*prices, game_data));
            inventory.ResetTo(places);
            search = std::make_unique<Search>(*prices, "benchmark", *catalog, &inventory);
            return true;
        }
    };

    // One search of the refilter: what each filter asks, and a word for what
    // was chosen where the items decided it.
    struct Asked
    {
        QString name;
        std::vector<FilterState> states;
        QString chosen;
    };

    // Calls `visit` with the first `count` items: those of the first pass,
    // which every later pass repeats. A bound or a value is chosen by them,
    // so worlds of every size from the same replies are asked the same.
    template<typename Visit>
    void sample(const Items &items, size_t count, Visit &&visit)
    {
        for (size_t n = 0; (n < count) && (n < items.size()); ++n) {
            visit(*items[n]);
        }
    }

    // The searches: for each kind of filter one that takes about half of the
    // items, or, where most items have nothing to ask, about half of those
    // that have.
    std::vector<Asked> chooseSearches(const Search &search, const Items &items, size_t first_pass)
    {
        const FilterCatalog &catalog = search.catalog();
        const std::vector<FilterState> nothing = search.filterStates();
        const auto with = [&](const char *id, FilterState state) {
            const qsizetype index = catalog.indexOf(id);
            if (index < 0) {
                qFatal("the catalogue has no filter %s", id);
            }
            std::vector<FilterState> states = nothing;
            states[static_cast<size_t>(index)] = std::move(state);
            return states;
        };
        // The median of what the items that have the number have.
        const auto median_of = [&](const char *id) -> std::optional<double> {
            const qsizetype index = catalog.indexOf(id);
            if (index < 0) {
                qFatal("the catalogue has no filter %s", id);
            }
            const auto &payload = std::get<MinMaxPayload>(catalog[index].payload);
            std::vector<double> values;
            sample(items, first_pass, [&](const Item &item) {
                if (payload.present(item)) {
                    values.push_back(payload.value(item));
                }
            });
            if (values.empty()) {
                return std::nullopt;
            }
            std::ranges::nth_element(values, values.begin() + values.size() / 2);
            return values[values.size() / 2];
        };
        // The commonest of some texts, the smaller text first among equals.
        const auto commonest = [](const QHash<QString, int> &counts, size_t how_many) {
            std::vector<std::pair<int, QString>> order;
            for (auto it = counts.begin(); it != counts.end(); ++it) {
                order.emplace_back(-it.value(), it.key());
            }
            std::ranges::sort(order);
            QStringList texts;
            for (size_t n = 0; (n < how_many) && (n < order.size()); ++n) {
                texts.append(order[n].second);
            }
            return texts;
        };

        std::vector<Asked> searches;
        searches.push_back({"none", nothing, {}});
        searches.push_back({"flag", with("misc_filters.corrupted", BoolState{true}), "corrupted"});
        const std::array ranges{std::make_pair("item_level", "misc_filters.ilvl"),
                                std::make_pair("armour", "armour_filters.ar"),
                                std::make_pair("dps", "weapon_filters.dps")};
        for (const auto &[name, id] : ranges) {
            if (const auto bound = median_of(id)) {
                searches.push_back({name,
                                    with(id, MinMaxState{.min = *bound, .max = std::nullopt}),
                                    QString("at least %1").arg(*bound)});
            }
        }

        // A name's text: of some short texts the one nearest to half.
        {
            const qsizetype index = catalog.indexOf("acquisition.name");
            const auto &payload = std::get<TextPayload>(catalog[index].payload);
            const QStringList candidates{"the", "of", "ring", "orb", "an", "er", "ar", "st", "le"};
            std::vector<int> matched(static_cast<size_t>(candidates.size()), 0);
            int sampled = 0;
            sample(items, first_pass, [&](const Item &item) {
                ++sampled;
                const QString text = payload.value(item).toLower();
                for (qsizetype n = 0; n < candidates.size(); ++n) {
                    matched[static_cast<size_t>(n)] += text.contains(candidates[n]);
                }
            });
            qsizetype best = 0;
            for (qsizetype n = 1; n < candidates.size(); ++n) {
                if (std::abs(2 * matched[static_cast<size_t>(n)] - sampled)
                    < std::abs(2 * matched[static_cast<size_t>(best)] - sampled)) {
                    best = n;
                }
            }
            searches.push_back({"name_text",
                                with("acquisition.name", TextState{candidates[best]}),
                                candidates[best]});
        }

        // The commonest category, as the items have it.
        {
            QHash<QString, int> categories;
            sample(items, first_pass, [&](const Item &item) {
                if (!item.category().isEmpty()) {
                    ++categories[item.category()];
                }
            });
            if (const QStringList category = commonest(categories, 1); !category.isEmpty()) {
                searches.push_back({"category",
                                    with("type_filters.category", ComboState{category.first()}),
                                    category.first()});
            }
        }

        // The commonest modifiers of the items' tables, and the commonest
        // pseudo modifier: a total the application sums from other lines
        // (PseudoMods), which is in the table under its own name.
        {
            QHash<QString, int> mods;
            QHash<QString, int> pseudo_mods;
            sample(items, first_pass, [&](const Item &item) {
                for (const auto &[name, value] : modTableOf(item)) {
                    ++(PseudoMods().contains(name) ? pseudo_mods : mods)[name];
                }
            });
            const auto rows = [](const QStringList &names) {
                std::vector<ModRow> rows;
                for (const QString &name : names) {
                    rows.push_back(ModRow{.mod = name});
                }
                return rows;
            };
            const auto group = [&](StatGroupType type, const QStringList &names) {
                return ModsState{
                    .groups = {StatGroup{.type = type, .rows = rows(names), .min = 1.0}}};
            };
            const QStringList three = commonest(mods, 3);
            if (!three.isEmpty()) {
                searches.push_back(
                    {"mods_one_row",
                     with("acquisition.stats", group(StatGroupType::And, three.first(1))),
                     three.first()});
            }
            if (three.size() == 3) {
                searches.push_back({"mods_three_rows_and",
                                    with("acquisition.stats", group(StatGroupType::And, three)),
                                    three.join(" | ")});
                searches.push_back({"mods_three_rows_count",
                                    with("acquisition.stats", group(StatGroupType::Count, three)),
                                    "at least one of: " + three.join(" | ")});
            }
            if (const QStringList pseudo = commonest(pseudo_mods, 1); !pseudo.isEmpty()) {
                searches.push_back({"mods_pseudo",
                                    with("acquisition.stats", group(StatGroupType::And, pseudo)),
                                    pseudo.first()});
            }
        }
        return searches;
    }

    // The refilter the window makes after the search form changed, on the
    // view the search is in: Search::FilterItems, then the sort pass of the
    // header's indicator (MainWindow::RefilterCurrentSearch, and
    // TreeViewController::ShowModel after it).
    struct Refilter
    {
        qint64 filter_ns;
        qint64 sort_ns;
    };
    Refilter refilter(Search &search, const Items &items)
    {
        search.SetRefreshReason(Search::RefreshReason::SearchFormChanged);
        const Stopwatch filtering;
        search.ReleaseMatcher(); // as a changed filter does
        search.FilterItems(items);
        const qint64 filter_ns = filtering.ns();
        const Stopwatch sorting;
        search.model().sort(search.model().GetSortColumn(), search.model().GetSortOrder());
        return {filter_ns, sorting.ns()};
    }

    // Puts the search in a view without the work a change of view does for a
    // search that is up to date: the refilter that follows does it all.
    void setView(Search &search, Search::ViewMode mode)
    {
        search.setItemsDirty(true);
        search.SetViewMode(mode);
    }

    void measureRefilter(
        Search &search, const Items &items, const Asked &asked, int runs, Results &results)
    {
        const QString name = "refilter." + asked.name;
        search.setFilters(asked.states, {});

        // The matching alone: the loop of Search::FilterItems, without what
        // it does with an item that matched.
        // Once more than asked: the first pass, which brings the items into
        // the processor's caches, is not kept.
        std::vector<qint64> match_ns;
        qint64 matched = 0;
        for (int run = 0; run <= runs; ++run) {
            matched = 0;
            const Stopwatch matching;
            search.ReleaseMatcher();
            for (const auto &item : items) {
                matched += search.MatchesActiveFilters(*item);
            }
            if (run > 0) {
                match_ns.push_back(matching.ns());
            }
        }
        results.add(name + ".matched",
                    100.0 * static_cast<double>(matched) / static_cast<double>(items.size()),
                    "%",
                    1);
        results.add(name + ".matching", toMs(median(match_ns)), "ms", 2);

        const std::array views{std::make_pair("by_tab", Search::ViewMode::ByTab),
                               std::make_pair("by_item", Search::ViewMode::ByItem)};
        for (const auto &[view, mode] : views) {
            setView(search, mode);
            std::vector<qint64> filter_ns;
            std::vector<qint64> sort_ns;
            for (int run = 0; run < runs; ++run) {
                const Refilter took = refilter(search, items);
                filter_ns.push_back(took.filter_ns);
                sort_ns.push_back(took.sort_ns);
            }
            results.add(name + "." + view + ".filter_items", toMs(median(filter_ns)), "ms", 2);
            results.add(name + "." + view + ".sort_pass", toMs(median(sort_ns)), "ms", 2);
        }
    }

    // ---- The sort keys ------------------------------------------------------

    void measureSortKeys(Rig &rig, const Items &items, int runs, Results &results)
    {
        // A price for every second stash, which its items take.
        const Buyout price(10.0,
                           Buyout::BUYOUT_TYPE_BUYOUT,
                           Currency::CURRENCY_CHAOS_ORB,
                           QDateTime::fromSecsSinceEpoch(1));
        bool second = false;
        for (const auto &[key, place] : rig.inventory.entries()) {
            if ((place.type() == ItemLocationType::STASH) && !place.IsFolder()
                && std::exchange(second, !second)) {
                rig.prices->SetTab(place, price);
            }
        }
        qint64 priced = 0;
        for (const auto &item : items) {
            priced += rig.prices->Effective(*item).buyout.IsActive();
        }
        results.add("sort_keys.price.items_priced",
                    100.0 * static_cast<double>(priced) / static_cast<double>(items.size()),
                    "%",
                    1);

        for (const char *row_key : {"name", "armour", "dps", "price"}) {
            const auto column = std::ranges::find(rig.search->columns(),
                                                  QString(row_key),
                                                  &Column::rowKey);
            if (column == rig.search->columns().end()) {
                qFatal("the item list has no column %s", row_key);
            }
            std::vector<qint64> build_ns;
            std::vector<qint64> sort_ns;
            qint64 gauge_bytes = 0;
            std::optional<qint64> heap_bytes;
            for (int run = 0; run < runs; ++run) {
                // The flat bucket of a By Item view: every item, in the
                // order of the world.
                Bucket bucket{ItemLocation()};
                bucket.AddItems(items);
                const std::optional<qint64> heap_before = heapBytes();
                const qint64 gauge_before = ModelProbes::instance().live_key_bytes;
                const Stopwatch building;
                bucket.EnsureResidentKeys(**column);
                build_ns.push_back(building.ns());
                gauge_bytes = ModelProbes::instance().live_key_bytes - gauge_before;
                if (const auto heap_after = heapBytes(); heap_before && heap_after) {
                    heap_bytes = *heap_after - *heap_before;
                }
                const Stopwatch sorting;
                bucket.Sort(**column, Qt::AscendingOrder);
                sort_ns.push_back(sorting.ns());
            }
            const QString name = QString("sort_keys.") + row_key;
            results.add(name + ".build", toMs(median(build_ns)), "ms", 2);
            results.add(name + ".sort", toMs(median(sort_ns)), "ms", 2);
            results.add(name + ".keys_by_gauge",
                        static_cast<double>(gauge_bytes) / kMegabyte,
                        "MB",
                        2);
            if (heap_bytes) {
                results.add(name + ".keys_by_heap",
                            static_cast<double>(*heap_bytes) / kMegabyte,
                            "MB",
                            2);
            }
            results.add(name + ".keys_per_item",
                        static_cast<double>(heap_bytes.value_or(gauge_bytes))
                            / static_cast<double>(items.size()),
                        "bytes");
        }
    }

    // ---- A delta ------------------------------------------------------------

    // The items of the delta's stash, built anew from its reply with the ids
    // they have in the world: what a refresh of the tab brings.
    Items rebuilt(Source &source, const GameData &game_data, const World::LargestStash &place)
    {
        auto read = source.readStash(place.index);
        if (!read || !*read) {
            qFatal("the reply of the delta's stash no longer reads");
        }
        poe::StashTab stash = renamedStash(std::move(**read), suffixOfPass(0), listedIds(source));
        qint64 next = place.first_item_id;
        if (stash.items) {
            renumber(*stash.items, next);
        }
        Items items;
        AppendWireItems(game_data, stash, place.location, items);
        return items;
    }

    // Under the filters of `asked`. The lines of the application begin with
    // `prefix`; those of the published copy, which no filter changes, are
    // the caller's to add from what is returned.
    std::vector<qint64> measureDelta(const QString &prefix,
                                     Rig &rig,
                                     Source &source,
                                     const GameData &game_data,
                                     const World::LargestStash &place,
                                     SourceKeyedItems &published,
                                     const Asked &asked,
                                     int runs,
                                     Results &results)
    {
        Search &search = *rig.search;
        search.setFilters(asked.states, {});
        const FetchSourceKey key = FetchSourceKey::ForLocation(place.location);

        const std::array views{std::make_pair("by_tab", Search::ViewMode::ByTab),
                               std::make_pair("by_item", Search::ViewMode::ByItem)};
        std::vector<qint64> replace_ns;
        for (const auto &[view, mode] : views) {
            // The search as the window shows it: filtered, sorted, and By
            // Item with the keys of its rows at hand (M3 D4 rule 1).
            setView(search, mode);
            refilter(search, published.Flat());
            search.HydrateFlatBucketKeys();
            std::vector<qint64> apply_ns;
            bool applied = true;
            for (int run = 0; run < runs; ++run) {
                const Items fresh = rebuilt(source, game_data, place);
                const Stopwatch replacing;
                published.ReplaceSource(key, fresh);
                replace_ns.push_back(replacing.ns());
                const Stopwatch applying;
                applied = search.ApplyTabDelta(place.location, fresh).processed && applied;
                apply_ns.push_back(applying.ns());
            }
            if (!applied) {
                std::printf("  the search did not apply a delta %s: the line below is of a skip\n",
                            view);
            }
            results.add(prefix + view + ".apply",
                        static_cast<double>(median(apply_ns)) / 1e3,
                        "us",
                        1);
        }
        return replace_ns;
    }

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

    // Writes the replies of `source`, which is the fixtures (main refuses
    // any other), into a new user store in `dir`, with the application's
    // own code, and says where it is. So --store can be tried without a
    // store of a person's. A directory that holds anything is refused: no
    // store that exists is opened here.
    int writeStore(Source &source, const QString &dir)
    {
        const QDir::Filters everything = QDir::AllEntries | QDir::Hidden | QDir::System
                                         | QDir::NoDotAndDotDot;
        if (!QDir().mkpath(dir) || !QDir(dir).isEmpty(everything)) {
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
    const QCommandLineOption realm_option("realm",
                                          "Of the store, only this realm: pc, sony or xbox.",
                                          "realm");
    const QCommandLineOption league_option("league", "Of the store, only this league.", "league");
    const QCommandLineOption replies_option("replies", "A directory of reply files.", "dir");
    const QCommandLineOption fill_option("fill",
                                         "How many times over a reply of the fixtures "
                                         "holds its items.",
                                         "k",
                                         "13");
    const QCommandLineOption runs_option("runs",
                                         "How many times each timing but the load's is taken.",
                                         "n",
                                         "5");
    const QCommandLineOption out_option("out", "A JSON file for the numbers.", "file");
    const QCommandLineOption
        write_store_option("write-store",
                           "Write the fixtures into a new user store in this directory, and end.",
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
    // The numbers go to a new file. A name that exists is refused whatever
    // it names, and here, before a store is opened: no rule about which
    // names are one file (a link, another spelling of the path) is needed.
    if (parser.isSet(out_option)) {
        const QFileInfo out(parser.value(out_option));
        if (out.exists() || out.isSymLink()) {
            std::fprintf(stderr,
                         "--out names a file that exists, and no file is written over: "
                         "give the name of a new one\n");
            return 2;
        }
    }
    // The store --write-store makes is nobody's: it is of the fixtures of
    // this source tree, never of a store's replies or a directory's, which
    // hold an account's names, ids and notes.
    if (parser.isSet(write_store_option)
        && (parser.isSet(store_option) || parser.isSet(replies_option))) {
        std::fprintf(stderr,
                     "--write-store writes the fixtures of the source tree and nothing else: "
                     "it is not given together with --store or --replies\n");
        return 2;
    }
    // The game data is Path of Exile 1's, so the replies are.
    if (parser.isSet(realm_option) && !Source::measures(parser.value(realm_option))) {
        std::fprintf(stderr,
                     "this program measures Path of Exile 1, with that game's data: "
                     "--realm takes pc, sony or xbox\n");
        return 2;
    }
    const qsizetype asked = parser.isSet(items_option) ? parser.value(items_option).toLongLong()
                                                       : 0;
    const int fill = std::max(1, parser.value(fill_option).toInt());
    const int runs = std::max(1, parser.value(runs_option).toInt());

    // What the application logs while it builds an item names the item and
    // its place. Nothing of a store is printed, so nothing is logged.
    spdlog::set_level(spdlog::level::off);

    // GCC and Clang say whether they optimize. MSVC has no such macro, and
    // a build with it says nothing either way.
#if (defined(__GNUC__) || defined(__clang__)) && !defined(__OPTIMIZE__)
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
        std::printf("the replies of a user store: %zu stashes and %zu characters listed; "
                    "%lld more left out, of a realm that is not Path of Exile 1's\n",
                    source->stashes().size(),
                    source->characters().size(),
                    static_cast<long long>(source->leftOut()));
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
                    "%.1f MB of JSON held; %lld files did not read; "
                    "%lld left out, of a realm that is not Path of Exile 1's\n",
                    fixtures->stashes().size(),
                    fixtures->characters().size(),
                    fill,
                    static_cast<double>(fixtures->bytes()) / kMegabyte,
                    static_cast<long long>(fixtures->unread()),
                    static_cast<long long>(fixtures->leftOut()));
        source = std::move(fixtures);
    }
    results.describe("left_out_for_their_realm", source->leftOut());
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
    std::printf("game data version %s, Qt %s; the load is timed once, "
                "every other timing is the median of %d\n",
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
    // One clock over the whole load: its parts are timed inside it.
    const Stopwatch loading;
    do {
        if (const auto error = Pass(*source, *game_data, world).run(target)) {
            std::fprintf(stderr, "a reply could not be read: %s\n", qPrintable(*error));
            return 1;
        }
        if (world.items.empty()) {
            std::fprintf(stderr, "the replies hold no item\n");
            return 1;
        }
        if (world.passes == 1) {
            world.first_pass_items = world.items.size();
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
    world.total_ns = loading.ns();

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

    // One load, not a median: the load is what built the world. The total
    // is the time that passed, and the parts with the rest add up to it.
    const qint64 load_ns = world.total_ns;
    const qint64 parts_ns = world.read_ns + world.reserve_ns + world.build_ns + world.ids_ns;
    results.add("load.total", toMs(load_ns), "ms", 1);
    results.add("load.read_replies", toMs(world.read_ns), "ms", 1);
    results.add("load.reserve_item_list", toMs(world.reserve_ns), "ms", 1);
    results.add("load.build_items", toMs(world.build_ns), "ms", 1);
    results.add("load.ids_of_the_copy", toMs(world.ids_ns), "ms", 1);
    results.add("load.rest", toMs(load_ns - parts_ns), "ms", 1);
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

    // What of an item's heap is neither the object nor a text: the nodes
    // and arrays of its containers, the shared pointer's block, and the
    // allocator's header and rounding for each of them and for each text.
    const qint64 text_bytes = measureTexts(world.items, results);
    if (heap_before && heap_after) {
        results.add("memory.per_item.neither_object_nor_text",
                    static_cast<double>(*heap_after - *heap_before - text_bytes) / item_count
                        - static_cast<double>(sizeof(Item)),
                    "bytes");
    }

    // The published copy, as the items manager holds one and the refresh
    // worker another: the items by the source they were fetched from, and
    // the flat list.
    SourceKeyedItems published;
    {
        const std::optional<qint64> before = heapBytes();
        published.ResetTo(std::move(world.items));
        if (const auto after = heapBytes(); before && after) {
            results.add("memory.published_copy.heap_in_use",
                        static_cast<double>(*after - *before) / kMegabyte,
                        "MB",
                        1);
        }
    }
    const Items &items = published.Flat();

    Rig rig;
    if (!rig.build(*game_data, world.places)) {
        return 1;
    }
    const std::vector<Asked> searches = chooseSearches(*rig.search, items, world.first_pass_items);
    // What the items of a store decided is not said.
    if (!parser.isSet(store_option)) {
        QJsonObject chosen;
        for (const Asked &asked : searches) {
            if (!asked.chosen.isEmpty()) {
                std::printf("  %s asks: %s\n", qPrintable(asked.name), qPrintable(asked.chosen));
                chosen.insert(asked.name, asked.chosen);
            }
        }
        results.describe("searches", chosen);
    }
    for (const Asked &asked : searches) {
        measureRefilter(*rig.search, items, asked, runs, results);
    }
    measureSortKeys(rig, items, runs, results);
    // Again as the first two are after a refresh, which leaves the items
    // ordered by name (SortFlat in RefreshWorker::FinishUpdate) and so spread
    // over the memory that the load filled in the order of the places.
    {
        Items by_name = items;
        std::ranges::stable_sort(by_name, [](const auto &a, const auto &b) { return *a < *b; });
        for (Asked asked : searches | std::views::take(2)) {
            asked.name = "after_refresh." + asked.name;
            measureRefilter(*rig.search, by_name, asked, runs, results);
        }
    }
    // The delta comes last: it leaves the flat list to be rebuilt. Its
    // filter is the first range, which every world has, and then a row of a
    // modifier.
    if (world.largest_stash && (searches.size() > 2)) {
        const auto measure = [&](const QString &prefix, const Asked &asked) {
            return measureDelta(prefix,
                                rig,
                                *source,
                                *game_data,
                                *world.largest_stash,
                                published,
                                asked,
                                runs,
                                results);
        };
        results.add("delta.place_items", static_cast<double>(world.largest_stash->items), "items");
        const std::vector<qint64> replace_ns = measure("delta.", searches[2]);
        results.add("delta.published_copy.replace",
                    static_cast<double>(median(replace_ns)) / 1e3,
                    "us",
                    1);
        const auto mods = std::ranges::find(searches, QString("mods_one_row"), &Asked::name);
        if (mods != searches.end()) {
            measure("delta.mods_one_row.", *mods);
        }
    }
    results.addMegabytes(peak_is_the_loads ? "memory.run.peak_resident"
                                           : "memory.process.peak_resident_at_end",
                         peakBytes());

    if (parser.isSet(out_option) && !results.write(parser.value(out_option))) {
        std::fprintf(stderr, "cannot write %s\n", qPrintable(parser.value(out_option)));
        return 1;
    }
    return 0;
}
