// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "corpusaudit.h"

#include <QDir>
#include <QRegularExpression>

#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "corpusdump.h"
#include "modcatalogue.h"
#include "poe/types/character.h"
#include "poe/types/item.h"
#include "poe/types/stashtab.h"
#include "strictread.h"
#include "util/json_readers.h"

namespace {

    // ----- The lists of a reply that hold items -----

    using WireList = std::optional<std::vector<poe::Item>>;

    // A character's, by their keys and in the order of the application's one
    // walk from a reply to items (src/itemsfromwire.cpp). The walk is what
    // decides: wireItems below is compared with it for every reply. A list
    // the walk does not read, the `skills` of a Path of Exile 2 character,
    // is not here, so a key under it is reported with its file and no item:
    // the example is for tests/cut_replies.py, which cuts these lists and
    // no other.
    struct CharacterList
    {
        std::string_view key;
        WireList poe::Character::*list;
    };
    constexpr std::array kCharacterLists{
        CharacterList{"equipment", &poe::Character::equipment},
        CharacterList{"inventory", &poe::Character::inventory},
        CharacterList{"rucksack", &poe::Character::rucksack},
        CharacterList{"jewels", &poe::Character::jewels},
        CharacterList{"guardian", &poe::Character::guardian},
        CharacterList{"wickerman", &poe::Character::wickerman},
    };
    // A stash's one list, and the list of the items socketed in an item.
    constexpr std::string_view kStashList = "items";
    constexpr std::string_view kSocketed = "socketedItems";

    const WireList *listOf(const poe::StashTab &stash, std::string_view key)
    {
        return (key == kStashList) ? &stash.items : nullptr;
    }

    const WireList *listOf(const poe::Character &character, std::string_view key)
    {
        for (const CharacterList &list : kCharacterLists) {
            if (key == list.key) {
                return &(character.*(list.list));
            }
        }
        return nullptr;
    }

    using WireItems = std::vector<const poe::Item *>;

    // Each item of a list, then the items socketed in it, as the walk goes.
    void append(const WireList &list, WireItems &out)
    {
        if (!list) {
            return;
        }
        for (const poe::Item &item : *list) {
            out.push_back(&item);
            append(item.socketedItems, out);
        }
    }

    // The items of a reply as it sent them, in the order of the walk.
    WireItems wireItems(const poe::StashTab &stash)
    {
        WireItems out;
        append(stash.items, out);
        return out;
    }

    WireItems wireItems(const poe::Character &character)
    {
        WireItems out;
        for (const CharacterList &list : kCharacterLists) {
            append(character.*(list.list), out);
        }
        return out;
    }

    // ----- Where a key stands in a JSON text -----

    // One step from the top of a JSON text towards a key: a key of an
    // object, or a place in a list.
    struct Step
    {
        std::string key;
        std::optional<size_t> index;
    };
    using Path = std::vector<Step>;

    // Whether two paths are the same but for the places in the lists they
    // pass: the same key of two items of one list. The id of a dictionary
    // (passives.jewel_data) is a key like any other here, so a key under
    // each of its ids costs a read for each: the walk does not know which
    // keys are ids, and a key taken out where glaze did not stop at it could
    // be one the types name.
    bool samePlace(const Path &a, const Path &b)
    {
        return std::ranges::equal(a, b, [](const Step &x, const Step &y) {
            return (x.index.has_value() == y.index.has_value()) && (x.key == y.key);
        });
    }

    // A path as the report writes it: a place in a list is "[]", and on the
    // way to the last key every number is "#", so that a key under each id of
    // a dictionary (passives.jewel_data) is one key. The last key is written
    // as the reply has it. The keys are joined with ".": the game's keys
    // hold none, and one that did would read here as two keys.
    QString shown(const Path &path)
    {
        static const QRegularExpression digits("[0-9]+");
        QString out;
        for (size_t i = 0; i < path.size(); ++i) {
            if (path[i].index) {
                out += "[]";
                continue;
            }
            QString key = QString::fromStdString(path[i].key);
            if (i + 1 < path.size()) {
                key.replace(digits, "#");
            }
            out += (out.isEmpty() ? "" : ".") + key;
        }
        return out;
    }

    // The item that holds the key at `path`, the innermost one: an item
    // socketed in another, not the other. Null when the key is in no item of
    // the lists above.
    template<typename Wire>
    const poe::Item *itemAt(const Wire &wire, const Path &path)
    {
        const poe::Item *item = nullptr;
        const WireList *list = (!path.empty() && !path[0].index) ? listOf(wire, path[0].key)
                                                                 : nullptr;
        for (size_t at = 1; list && *list && (at < path.size()); at += 2) {
            const std::optional<size_t> index = path[at].index;
            if (!index || (*index >= (*list)->size())) {
                break;
            }
            item = &(**list)[*index];
            const bool socketed = (at + 1 < path.size()) && !path[at + 1].index
                                  && (path[at + 1].key == kSocketed);
            list = socketed ? &item->socketedItems : nullptr;
        }
        return item;
    }

    bool isSpace(char c)
    {
        return (c == ' ') || (c == '\n') || (c == '\r') || (c == '\t');
    }

    // Walks a JSON text that the application's reader has taken, so one that
    // is well formed, and tells of every key of every object: its path, where
    // its opening quote is, and where its value ends. It knows nothing of
    // what the keys mean. A key is told after the keys inside its value.
    class KeyWalk
    {
    public:
        using Visit = std::function<void(const Path &path, size_t begin, size_t end)>;

        KeyWalk(std::string_view text, Visit visit)
            : m_text(text)
            , m_visit(std::move(visit))
        {
            value();
        }

    private:
        bool more() const { return m_at < m_text.size(); }

        void space()
        {
            while (more() && isSpace(m_text[m_at])) {
                ++m_at;
            }
        }

        // At a string's opening quote: what stands between its quotes, as
        // written. Leaves the place after the closing quote.
        std::string_view string()
        {
            const size_t begin = ++m_at;
            while (more() && (m_text[m_at] != '"')) {
                m_at += (m_text[m_at] == '\\') ? 2 : 1;
            }
            const size_t end = std::min(m_at, m_text.size());
            m_at = end + 1;
            return m_text.substr(begin, end - begin);
        }

        void value()
        {
            space();
            if (!more()) {
                return;
            }
            switch (m_text[m_at]) {
            case '{':
                object();
                break;
            case '[':
                list();
                break;
            case '"':
                string();
                break;
            default: // a number, true, false or null
                while (more() && !isSpace(m_text[m_at]) && (m_text[m_at] != ',')
                       && (m_text[m_at] != '}') && (m_text[m_at] != ']')) {
                    ++m_at;
                }
            }
        }

        void object()
        {
            ++m_at;
            for (space(); more() && (m_text[m_at] != '}'); space()) {
                if (m_text[m_at] == ',') {
                    ++m_at;
                    continue;
                }
                if (m_text[m_at] != '"') {
                    m_at = m_text.size(); // not JSON: nothing more is told
                    return;
                }
                const size_t begin = m_at;
                m_path.push_back({std::string(string()), std::nullopt});
                space();
                ++m_at; // the colon
                value();
                m_visit(m_path, begin, std::min(m_at, m_text.size()));
                m_path.pop_back();
            }
            ++m_at;
        }

        void list()
        {
            ++m_at;
            size_t index = 0;
            for (space(); more() && (m_text[m_at] != ']'); space()) {
                if (m_text[m_at] == ',') {
                    ++m_at;
                    continue;
                }
                m_path.push_back({std::string(), index++});
                value();
                m_path.pop_back();
            }
            ++m_at;
        }

        const std::string_view m_text;
        const Visit m_visit;
        size_t m_at{0};
        Path m_path;
    };

    // Writes spaces over a key and its value, and over the comma that set
    // them apart from their neighbour: the one after them, or else the one
    // before. The text is as long as it was and every other key is where it
    // was.
    void blank(std::string &text, size_t begin, size_t end)
    {
        std::fill(text.begin() + static_cast<std::ptrdiff_t>(begin),
                  text.begin() + static_cast<std::ptrdiff_t>(end),
                  ' ');
        size_t after = end;
        while ((after < text.size()) && isSpace(text[after])) {
            ++after;
        }
        if ((after < text.size()) && (text[after] == ',')) {
            text[after] = ' ';
            return;
        }
        size_t before = begin;
        while ((before > 0) && isSpace(text[before - 1])) {
            --before;
        }
        if ((before > 0) && (text[before - 1] == ',')) {
            text[before - 1] = ' ';
        }
    }

    // What the strict read of tst_payloads reads a reply of this type as
    // (strictread.h): the JSON library, told to refuse a key the type does
    // not name. It stops at the first such key.
    constexpr strictread::Reply strictReply(const poe::StashTab *)
    {
        return strictread::Reply::Stash;
    }

    constexpr strictread::Reply strictReply(const poe::Character *)
    {
        return strictread::Reply::Character;
    }

    // Every key of a reply that the strict read refuses: the path of each,
    // once for all the places in lists it stands at, where the read first met
    // it.
    //
    // glaze stops at the first key it refuses and has no way to go on, so the
    // reply is read again without that key: the key the read stopped at is
    // found in the text (KeyWalk), it and its value are written over with
    // spaces wherever the reply has them at that path, and the text is read
    // strictly once more, until the read finds nothing. glaze alone says
    // which key the types do not name; the walk only says where in the text a
    // key stands. A reply is read once more for each such path, not for each
    // item that carries the key. One path is one type here: the wire types
    // have no member that is one of several structs.
    template<typename Wire>
    std::vector<Path> keysNotNamed(const QString &file, const QByteArray &json)
    {
        std::string text = json.toStdString();
        std::vector<Path> found;
        for (;;) {
            const auto error = strictread::refusal(strictReply(static_cast<const Wire *>(nullptr)),
                                                   text);
            if (!error) {
                return found;
            }
            if (!error->unknown_key) {
                // The application's reader took this text, and only keys it
                // skips were taken out since.
                qFatal("the strict read of %s stops for another reason than a key (%s): a "
                       "defect of the audit",
                       qPrintable(file),
                       error->message.c_str());
            }
            // The key the read stopped at: the last one that begins at or
            // before the place glaze gives.
            std::optional<size_t> at;
            Path refused;
            KeyWalk(text, [&](const Path &path, size_t begin, size_t) {
                if ((begin <= error->at) && (!at || (begin > *at))) {
                    at = begin;
                    refused = path;
                }
            });
            const bool known = std::ranges::any_of(found, [&refused](const Path &path) {
                return samePlace(path, refused);
            });
            if (!at || known) {
                qFatal("the key the strict read of %s refuses at byte %zu is not found, or was "
                       "taken out before: a defect of the audit",
                       qPrintable(file),
                       error->at);
            }
            found.push_back(refused);
            std::vector<std::pair<size_t, size_t>> places;
            KeyWalk(text, [&](const Path &path, size_t begin, size_t end) {
                if (samePlace(path, refused)) {
                    places.emplace_back(begin, end);
                }
            });
            for (const auto &[begin, end] : places) {
                blank(text, begin, end);
            }
        }
    }

    // ----- The lines of the report -----

    // What stands for a number in the game's text.
    QString numbersOut(const QString &text)
    {
        return ModCatalogue::generic(corpus::oneLine(text));
    }

    // The example at the end of a line: a reply, or a reply and an item.
    QString example(const QString &file)
    {
        return "[" + file + "]";
    }

    QString example(const QString &file, const QString &id)
    {
        return "[" + file + " " + (id.isEmpty() ? QString("an item without an id") : id) + "]";
    }

    // How many of each thing there are, and the first example of each.
    class Tallies
    {
    public:
        void add(const QString &what, const QString &example)
        {
            Tally &tally = m_tallies[what];
            if (tally.count++ == 0) {
                tally.example = example;
            }
            ++m_total;
        }

        int total() const { return m_total; }
        qsizetype different() const { return static_cast<qsizetype>(m_tallies.size()); }

        // A line for each: the most frequent first, and those as frequent as
        // each other in the order of their text.
        QStringList lines() const
        {
            std::vector<const std::pair<const QString, Tally> *> order;
            for (const auto &entry : m_tallies) {
                order.push_back(&entry);
            }
            std::ranges::stable_sort(order, [](const auto *a, const auto *b) {
                return a->second.count > b->second.count;
            });
            QStringList out;
            for (const auto *entry : order) {
                out << QString("  %1  %2  %3")
                           .arg(entry->second.count, 7)
                           .arg(entry->first.isEmpty() ? QString("(empty)") : entry->first,
                                entry->second.example);
            }
            return out;
        }

    private:
        struct Tally
        {
            int count{0};
            QString example;
        };
        std::map<QString, Tally> m_tallies;
        int m_total{0};
    };

} // namespace

struct corpus::Audit::State
{
    int replies{0};
    // The replies the application's reader refuses.
    QStringList refused;
    int replies_with_keys{0};
    // By path; each counts the replies that carry it.
    Tallies keys;

    corpus::Census census;
    std::map<corpus::Census::Listed, Tallies> listed;

    Tallies logged;

    template<typename Wire>
    void read(const GameData &game_data,
              const QString &file,
              const QByteArray &json,
              const std::optional<Wire> &wire)
    {
        ++replies;
        if (!wire) {
            refused << file;
            return;
        }

        // Part 1. A key under two ids of a dictionary is two paths and one
        // key: it counts once for the reply.
        const std::vector<Path> paths = keysNotNamed<Wire>(file, json);
        replies_with_keys += paths.empty() ? 0 : 1;
        QStringList counted;
        for (const Path &path : paths) {
            const QString key = shown(path);
            if (counted.contains(key)) {
                continue;
            }
            counted << key;
            const poe::Item *item = itemAt(*wire, path);
            keys.add(key, item ? example(file, item->id.value_or(QString())) : example(file));
        }

        // The items, as the application builds them and corpusdump.h writes
        // them out; and as the reply sent them, for what an Item does not
        // keep.
        const corpus::Reply reply = corpus::readReply(game_data, *wire);
        const WireItems sent = wireItems(*wire);
        bool same = (sent.size() == reply.items.size());
        for (size_t i = 0; same && (i < sent.size()); ++i) {
            same = (sent[i]->id.value_or(QString()) == reply.items[i]->id());
        }
        if (!same) {
            qFatal("the items of %s are not the ones the application's walk gives "
                   "(src/itemsfromwire.cpp): a defect of the audit",
                   qPrintable(file));
        }
        const auto shows = [&](size_t at) { return example(file, reply.items[at]->id()); };

        // Part 2.
        census.add(game_data,
                   reply.items,
                   [&](corpus::Census::Listed what, size_t at, const QString &text) {
                       QString cause = numbersOut(text);
                       if (what == corpus::Census::Listed::NoCategory) {
                           cause = QString("frame type %1, base type %2")
                                       .arg(corpus::frameNumber(*reply.items[at]))
                                       .arg(numbersOut(sent[at]->baseType));
                       } else if (what == corpus::Census::Listed::TextProperty) {
                           cause = corpus::oneLine(text);
                       }
                       listed[what].add(cause, shows(at));
                   });

        // Part 3. A line as it was logged, its numbers written as part 2
        // writes them; nothing is taken out of it.
        for (const QString &line : reply.logged.no_item + reply.logged.shop) {
            logged.add(numbersOut(line), example(file));
        }
        for (size_t i = 0; i < sent.size(); ++i) {
            for (const QString &line : reply.logged.built[i] + reply.logged.written[i]) {
                logged.add(numbersOut(line), shows(i));
            }
        }
    }
};

corpus::Audit::Audit()
    : m_state(std::make_unique<State>())
{}

corpus::Audit::~Audit() = default;

void corpus::Audit::read(const GameData &game_data, const QString &file, const QByteArray &json)
{
    // The reader says in the log why it refuses a reply; the report names
    // the reply.
    if (file.startsWith("character-")) {
        m_state->read(game_data, file, json, json::readCharacter(json));
    } else {
        m_state->read(game_data, file, json, json::readStash(json));
    }
}

QStringList corpus::Audit::strictRead() const
{
    const State &state = *m_state;
    QStringList out;
    out << QString("replies: %1").arg(state.replies);
    out << QString("replies the application's reader refuses: %1").arg(state.refused.size());
    for (const QString &file : state.refused) {
        out << "  " + example(file);
    }
    out << QString("keys the wire types do not name: %1, in %2 replies; each with the number of "
                   "replies that carry it")
               .arg(state.keys.different())
               .arg(state.replies_with_keys);
    out << state.keys.lines();
    return out;
}

QStringList corpus::Audit::census() const
{
    return m_state->census.lines([this](Census::Listed what) {
        const auto found = m_state->listed.find(what);
        return (found == m_state->listed.end()) ? QStringList() : found->second.lines();
    });
}

QStringList corpus::Audit::logged() const
{
    QStringList out;
    out << QString("lines logged: %1, %2 of them different")
               .arg(m_state->logged.total())
               .arg(m_state->logged.different());
    out << m_state->logged.lines();
    return out;
}

QStringList corpus::Audit::report() const
{
    QStringList out;
    out << "1. Strict read" << strictRead() << QString();
    out << "2. Census" << census() << QString();
    out << "3. Logged at warning or above while the items were built and written out" << logged();
    return out;
}

std::unique_ptr<corpus::Audit> corpus::auditOf(const GameData &game_data, const QDir &dir)
{
    auto audit = std::make_unique<Audit>();
    for (const QString &file : payloadFiles(dir)) {
        audit->read(game_data, file, readFile(dir.filePath(file)));
    }
    return audit;
}
