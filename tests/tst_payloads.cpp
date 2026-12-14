// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

// The poe:: wire types against real replies (#246). tests/fixtures/payloads
// holds the `stash` and `character` objects of replies the API actually
// sent, a sample read whole, and tests/fixtures/scenes the ones
// other tests assert on (#557). The application reads replies tolerantly, so
// a key GGG sends that the types do not name is silently dropped; here every
// reply of both is read strictly, and such a key fails the test and is named.

#include <QTest>

#include <QDir>
#include <QFile>

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>

#include "poe/types/character.h"
#include "poe/types/stashtab.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "util/json_glaze.h"
#include "util/json_readers.h"

namespace {

    // The real replies named like `pattern`, each as its path below
    // tests/fixtures: the sample's, then the scenes'.
    QStringList replies(const QString &pattern)
    {
        QStringList found;
        for (const QString &dir : {QStringLiteral("payloads"), QStringLiteral("scenes")}) {
            const QDir files(QFINDTESTDATA("fixtures/" + dir));
            for (const QString &name : files.entryList({pattern}, QDir::Files, QDir::Name)) {
                found << dir + "/" + name;
            }
        }
        return found;
    }

    QByteArray readFile(const QString &path)
    {
        QFile file(QFINDTESTDATA("fixtures/" + path));
        if (!file.open(QIODevice::ReadOnly)) {
            qFatal("cannot read reply %s", qPrintable(path));
        }
        return file.readAll();
    }

    // Empty when `json` reads as a T with no unknown key; otherwise glaze's
    // message, which shows the place.
    template<typename T>
    std::string strictReadError(const QByteArray &json)
    {
        static constexpr glz::opts strict{.error_on_unknown_keys = true};
        T value;
        const std::string text = json.toStdString();
        const auto error = glz::read<strict>(value, text);
        return error ? glz::format_error(error, text) : std::string();
    }

} // namespace

class PayloadsTest : public QObject
{
    Q_OBJECT

private slots:
    void bothDirectoriesHoldStashesAndCharacters();

    void stashPayloadHasNoUnmodelledKey_data();
    void stashPayloadHasNoUnmodelledKey();
    void characterPayloadHasNoUnmodelledKey_data();
    void characterPayloadHasNoUnmodelledKey();

    // The strict read above is only worth something if it can fail.
    void strictReadRejectsAnUnmodelledKey();
    void strictReadRejectsAnUnmodelledKeyInsideAnItem();
    void applicationReadToleratesAnUnmodelledKey();
    // A key left out of the types on purpose is not unmodelled (#422).
    void strictReadAcceptsAKeyLeftOutOnPurpose();

    // Path of Exile 2 (#640): replies captured on December 13, 2026.
    void poe2CharacterWithANullSkillOverrideIsRead();
};

void PayloadsTest::bothDirectoriesHoldStashesAndCharacters()
{
    for (const char *dir : {"payloads/", "scenes/"}) {
        QVERIFY2(!replies("stash-*.json").filter(dir).isEmpty(), dir);
        QVERIFY2(!replies("character-*.json").filter(dir).isEmpty(), dir);
    }
}

void PayloadsTest::stashPayloadHasNoUnmodelledKey_data()
{
    QTest::addColumn<QString>("file");
    for (const QString &name : replies("stash-*.json")) {
        QTest::newRow(qPrintable(name)) << name;
    }
}

void PayloadsTest::stashPayloadHasNoUnmodelledKey()
{
    QFETCH(QString, file);
    const QByteArray json = readFile(file);
    const std::string error = strictReadError<poe::StashTab>(json);
    QVERIFY2(error.empty(), error.c_str());
    // And the reader the application uses for a stored reply accepts it.
    QVERIFY(json::readStash(json).has_value());
}

void PayloadsTest::characterPayloadHasNoUnmodelledKey_data()
{
    QTest::addColumn<QString>("file");
    for (const QString &name : replies("character-*.json")) {
        QTest::newRow(qPrintable(name)) << name;
    }
}

void PayloadsTest::characterPayloadHasNoUnmodelledKey()
{
    QFETCH(QString, file);
    const QByteArray json = readFile(file);
    const std::string error = strictReadError<poe::Character>(json);
    QVERIFY2(error.empty(), error.c_str());
    QVERIFY(json::readCharacter(json).has_value());
}

// A real stash payload with one key added to it that no type names.
static QByteArray payloadWithAnUnmodelledKey()
{
    QByteArray json = readFile(replies("stash-*.json").first());
    const qsizetype brace = json.indexOf('{');
    json.insert(brace + 1, R"("notInTheModel": 1,)");
    return json;
}

void PayloadsTest::strictReadRejectsAnUnmodelledKey()
{
    const std::string error = strictReadError<poe::StashTab>(payloadWithAnUnmodelledKey());
    QVERIFY(!error.empty());
    QVERIFY2(error.find("notInTheModel") != std::string::npos, error.c_str());
}

void PayloadsTest::strictReadRejectsAnUnmodelledKeyInsideAnItem()
{
    // The strictness has to reach the nested types, where most keys live.
    for (const QString &name : replies("stash-*.json")) {
        QByteArray json = readFile(name);
        const qsizetype items = json.indexOf("\"items\": [");
        const qsizetype brace = (items < 0) ? -1 : json.indexOf('{', items);
        if (brace < 0) {
            continue; // a tab with no items
        }
        json.insert(brace + 1, R"("notInTheModel": 1,)");
        const std::string error = strictReadError<poe::StashTab>(json);
        QVERIFY2(error.find("notInTheModel") != std::string::npos, error.c_str());
        return;
    }
    QFAIL("no stash payload has an item");
}

void PayloadsTest::applicationReadToleratesAnUnmodelledKey()
{
    QVERIFY(json::readStash(payloadWithAnUnmodelledKey()).has_value());
}

void PayloadsTest::strictReadAcceptsAKeyLeftOutOnPurpose()
{
    // Two keys the types name as skipped (nothing reads them), in shapes
    // their types refused when they were modeled, in a real stash's first
    // item. A key on no list beside them still fails the strict read.
    const QByteArray skipped = R"("foreseeing": "yes", "notableProperties": "text",)";
    for (const QString &name : replies("stash-*.json")) {
        QByteArray json = readFile(name);
        const qsizetype items = json.indexOf("\"items\": [");
        const qsizetype brace = (items < 0) ? -1 : json.indexOf('{', items);
        if (brace < 0) {
            continue; // a tab with no items
        }
        QByteArray unmodelled = json;
        json.insert(brace + 1, skipped);
        const std::string error = strictReadError<poe::StashTab>(json);
        QVERIFY2(error.empty(), error.c_str());

        unmodelled.insert(brace + 1, skipped + R"("notInTheModel": 1,)");
        const std::string unknown = strictReadError<poe::StashTab>(unmodelled);
        QVERIFY2(unknown.find("notInTheModel") != std::string::npos, unknown.c_str());
        return;
    }
    QFAIL("no stash payload has an item");
}

// #678: one of this character's nine skill overrides is null. The reply is
// read all the same, and the key is kept as it was sent, with no node.
void PayloadsTest::poe2CharacterWithANullSkillOverrideIsRead()
{
    const QByteArray scene = readScene("poe2-character-null-override.json");

    // As the store holds it, and as a fetch reads it out of the reply.
    const auto stored = json::readCharacter(scene);
    QVERIFY(stored);
    const auto fetched = json::readCharacterPayload("{\"character\":" + scene + "}");
    QVERIFY(fetched);

    for (const poe::Character &character : {*stored, fetched->character}) {
        QVERIFY(character.passives);
        const auto &overrides = character.passives->skill_overrides;
        QCOMPARE(overrides.size(), size_t(9));
        QVERIFY(overrides.contains("22820"));
        QVERIFY(!overrides.at("22820"));
        const auto nodes = std::ranges::count_if(overrides, [](const auto &entry) {
            return entry.second.has_value();
        });
        QCOMPARE(nodes, 8);
        // One that has a node, to see that the others are read as before.
        QVERIFY(overrides.contains("8616") && overrides.at("8616"));
        QCOMPARE(overrides.at("8616")->name, std::optional<QString>("Dexterity"));
    }
}

ACQ_TEST_GUILESS_MAIN(PayloadsTest)
#include "tst_payloads.moc"
