// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QFile>

#include "gamedata.h"
#include "legacyreference.h"
#include "testsuite.h"

// #840: the legacy reference dataset the application carries. The file is
// read here as the application reads it, from its resources; that it is what
// tools/legacy_dataset writes from its inputs is the `legacy_dataset` test.
class LegacyReferenceTest : public QObject
{
    Q_OBJECT

private slots:
    void theBundledFileReads();
    void theBundledFileNamesItsSourceAndCarriesItsNotice();
    void aUniqueHasItsFormsAndTheLinesOfEach();
    void aBaseTypeThatChangedIsGivenForItsVariants();
    void aUniqueWithVersionsKeepsThemApartFromItsVariants();
    void aUniqueNoLongerObtainableSaysSo();
    void aNameOnSeveralBaseTypesGivesEachOfThem();
    void anItemTypeSaysWhetherItDrops();
    void aRetiredModIsFoundByItsLineItsClassAndItsSection();
    void theBundledRetiredModsEachNameTheirPatchNote();
    void noBytesAreAnEmptyDatasetAndNoError();
    void whatCannotBeReadIsAnError_data();
    void whatCannotBeReadIsAnError();
    void gameDataHoldsTheDatasetItIsBuiltFrom();
    void gameDataSaysWhenTheDatasetCannotBeRead();
};

namespace {

    QByteArray bundledBytes()
    {
        QFile file(LegacyReference::BundledPath());
        if (!file.open(QIODevice::ReadOnly)) {
            qFatal("the legacy reference dataset is not in the resources");
        }
        return file.readAll();
    }

    const LegacyReference &bundled()
    {
        static const LegacyReference reference = [] {
            LegacyReference read;
            if (const auto error = LegacyReference::Read(bundledBytes(), read)) {
                qFatal("the bundled dataset does not read: %s", qPrintable(*error));
            }
            return read;
        }();
        return reference;
    }

    // The name is not a reference: GCC takes a reference returned by a
    // function given a temporary for one into it (-Wdangling-reference).
    const LegacyReference::Unique &only(const char *name)
    {
        const auto found = bundled().UniquesNamed(name);
        if (found.size() != 1) {
            qFatal("%s is not there once", name);
        }
        return *found.front();
    }

    QStringList texts(const std::vector<LegacyReference::Line> &lines)
    {
        QStringList result;
        for (const auto &line : lines) {
            result.append(line.text);
        }
        return result;
    }

    // A file as the script writes one, with one unique, one item type and
    // two retired modifiers; `retired` is put into the first of those.
    QByteArray smallFile(const QByteArray &format = "2",
                         const QByteArray &line_variants = "[0]",
                         const QByteArray &more = "",
                         const QByteArray &retired = "")
    {
        return R"json({"format": )json" + format + R"json(, "sources": [], "uniques": [
            {"name":"Berek's Grip","bases":[{"name":"Two-Stone Ring"}],"obtainable":true,
             "variants":[{"name":"Pre 2.6.0","retired_in":"2.6.0"},{"name":"Current"}],
             "implicits":[],
             "explicits":[{"text":"(10-15)% increased Cold Damage","variants":)json"
               + line_variants + R"json(}])json" + more + R"json(}],
            "item_types": [{"name":"Eternal Orb","drops":false,"since":"2.0.0",
                            "source":"https://www.pathofexile.com/forum/view-thread/1"}],
            "retired_mods": [
              {"name":"Resistances on weapons",
               "lines":["#% to Fire Resistance","#% to Cold Resistance"],
               "item_classes":["Daggers","One Hand Swords"],
               "sections":["explicit","crafted"],"since":"3.26.0",
               "source":"https://www.pathofexile.com/forum/view-thread/2")json"
               + retired + R"json(},
              {"name":"Synthesised resistance implicits on weapons",
               "lines":["#% to Fire Resistance"],"item_classes":["Daggers"],
               "sections":["implicit"],"synthesised":true,"since":"3.26.0",
               "source":"https://www.pathofexile.com/forum/view-thread/2"}]})json";
    }

} // namespace

void LegacyReferenceTest::theBundledFileReads()
{
    LegacyReference reference;
    const auto error = LegacyReference::Read(bundledBytes(), reference);
    QVERIFY2(!error, qPrintable(error.value_or(QString())));
    // Path of Building had 1,329 uniques written out when the file was
    // first made, and a league adds some.
    QVERIFY(reference.uniques().size() > 1300);
}

void LegacyReferenceTest::theBundledFileNamesItsSourceAndCarriesItsNotice()
{
    QCOMPARE(bundled().sources().size(), size_t(1));
    const auto &source = bundled().sources().front();
    QCOMPARE(source.name, QString("Path of Building Community"));
    QCOMPARE(source.licence, QString("MIT"));
    QCOMPARE(source.revision.size(), 40);
    // What the MIT licence asks to be kept with copies.
    QVERIFY(source.notice.contains("Copyright (c) 2016 David Gowor"));
    QVERIFY(source.notice.contains("Permission is hereby granted, free of charge"));
    QVERIFY(source.notice.contains("The above copyright notice and this permission notice"));
}

void LegacyReferenceTest::aUniqueHasItsFormsAndTheLinesOfEach()
{
    const auto &berek = only("Berek's Grip");
    QCOMPARE(berek.bases.size(), size_t(1));
    QCOMPARE(berek.bases[0].name, QString("Two-Stone Ring"));
    QVERIFY(berek.obtainable);

    QCOMPARE(berek.variants.size(), size_t(3));
    QCOMPARE(berek.variants[0].name, QString("Pre 2.6.0"));
    QCOMPARE(berek.variants[0].retired_in, QString("2.6.0"));
    QCOMPARE(berek.variants[1].retired_in, QString("3.8.0"));
    QCOMPARE(berek.variants[2].name, QString("Current"));
    QVERIFY(berek.variants[2].retired_in.isEmpty());

    QCOMPARE(texts(berek.implicits), QStringList{"+(12-16)% to Cold and Lightning Resistances"});
    // The first form's line, the line of the two after it, and one every
    // form has; without Path of Building's marks, with the rolls as ranges.
    QCOMPARE(berek.explicits[0].text, QString("(10-15)% increased Cold Damage"));
    QCOMPARE(berek.explicits[0].variants, std::vector<int>{0});
    QCOMPARE(berek.explicits[1].text, QString("(25-30)% increased Cold Damage"));
    QCOMPARE(berek.explicits[1].variants, (std::vector<int>{1, 2}));
    QVERIFY(texts(berek.explicits).contains("+(30-40) to maximum Life"));
    for (const auto &line : berek.explicits) {
        QVERIFY2(!line.text.contains('{'), qPrintable(line.text));
        if (line.text == "+(30-40) to maximum Life") {
            QVERIFY(line.variants.empty());
        }
    }
}

void LegacyReferenceTest::aBaseTypeThatChangedIsGivenForItsVariants()
{
    const auto &blightwell = only("Blightwell");
    QCOMPARE(blightwell.bases.size(), size_t(2));
    QCOMPARE(blightwell.bases[0].name, QString("Clutching Talisman"));
    QCOMPARE(blightwell.bases[0].variants, (std::vector<int>{0, 1}));
    QCOMPARE(blightwell.bases[1].name, QString("Shield Crab Talisman"));
    QCOMPARE(blightwell.bases[1].variants, std::vector<int>{2});
}

void LegacyReferenceTest::aUniqueWithVersionsKeepsThemApartFromItsVariants()
{
    const auto &eber = only("Eber's Unification");
    QVERIFY(eber.variants.empty());
    QCOMPARE(eber.versions.size(), size_t(2));
    QCOMPARE(eber.versions[0].retired_in, QString("3.5.0"));
    QCOMPARE(eber.explicits[1].text, QString("(120-150)% increased Energy Shield"));
    QCOMPARE(eber.explicits[1].versions, std::vector<int>{0});
    QVERIFY(eber.explicits[1].variants.empty());
}

void LegacyReferenceTest::aUniqueNoLongerObtainableSaysSo()
{
    size_t gone = 0;
    for (const auto &unique : bundled().uniques()) {
        gone += unique.obtainable ? 0 : 1;
    }
    // 169 when the file was first made; the game takes more away than it
    // gives back.
    QVERIFY(gone >= 100);
    QVERIFY(gone < bundled().uniques().size() / 2);
    // A jewel Heist gave and Path of Building marks as gone, and a unique
    // anyone can find.
    QVERIFY(!only("Endless Misery").obtainable);
    QVERIFY(only("Kaom's Heart").obtainable);
}

void LegacyReferenceTest::aNameOnSeveralBaseTypesGivesEachOfThem()
{
    const auto spectrums = bundled().UniquesNamed("Grand Spectrum");
    QCOMPARE(spectrums.size(), size_t(3));
    QStringList bases;
    for (const auto *unique : spectrums) {
        bases.append(unique->bases[0].name);
    }
    QCOMPARE(bases, (QStringList{"Cobalt Jewel", "Crimson Jewel", "Viridian Jewel"}));
    QVERIFY(bundled().UniquesNamed("No Such Unique").empty());
}

void LegacyReferenceTest::anItemTypeSaysWhetherItDrops()
{
    LegacyReference reference;
    QVERIFY(!LegacyReference::Read(smallFile(), reference));
    const auto *orb = reference.ItemTypeNamed("Eternal Orb");
    QVERIFY(orb);
    QVERIFY(!orb->drops);
    QCOMPARE(orb->since, QString("2.0.0"));
    QVERIFY(!reference.ItemTypeNamed("Chaos Orb"));
    QCOMPARE(reference.UniquesNamed("Berek's Grip").size(), size_t(1));

    // The one the bundled file starts with: Eternal Orbs stopped dropping
    // with The Awakening, and the ones that exist still work.
    const auto *bundled_orb = bundled().ItemTypeNamed("Eternal Orb");
    QVERIFY(bundled_orb);
    QVERIFY(!bundled_orb->drops);
    QVERIFY(bundled_orb->source.startsWith("https://www.pathofexile.com/forum/view-thread/"));
}

void LegacyReferenceTest::aRetiredModIsFoundByItsLineItsClassAndItsSection()
{
    LegacyReference reference;
    const auto error = LegacyReference::Read(smallFile(), reference);
    QVERIFY2(!error, qPrintable(error.value_or(QString())));
    QCOMPARE(reference.retired_mods().size(), size_t(2));

    const auto found = reference.RetiredModsFor("#% to Fire Resistance", "Daggers", "explicit");
    QCOMPARE(found.size(), size_t(1));
    QCOMPARE(found.front()->name, QString("Resistances on weapons"));
    QCOMPARE(found.front()->since, QString("3.26.0"));
    QVERIFY(!found.front()->synthesised);

    // An item's category is its class in lower case.
    QCOMPARE(reference.RetiredModsFor("#% to Cold Resistance", "one hand swords", "crafted").size(),
             size_t(1));

    // Another section of the same item is another entry, or none.
    const auto implicit = reference.RetiredModsFor("#% to Fire Resistance", "daggers", "implicit");
    QCOMPARE(implicit.size(), size_t(1));
    QVERIFY(implicit.front()->synthesised);
    QVERIFY(reference.RetiredModsFor("#% to Fire Resistance", "Daggers", "fractured").empty());

    // Not another class, and not another line.
    QVERIFY(reference.RetiredModsFor("#% to Fire Resistance", "Rings", "explicit").empty());
    QVERIFY(reference.RetiredModsFor("#% to Fire Resistance", "", "explicit").empty());
    QVERIFY(reference.RetiredModsFor("#% to Chaos Resistance", "Daggers", "explicit").empty());
    QVERIFY(reference.RetiredModsFor("+12% to Fire Resistance", "Daggers", "explicit").empty());
}

void LegacyReferenceTest::theBundledRetiredModsEachNameTheirPatchNote()
{
    QVERIFY(bundled().retired_mods().size() >= 19);
    for (const auto &entry : bundled().retired_mods()) {
        QVERIFY2(entry.source.startsWith("https://www.pathofexile.com/forum/view-thread/"),
                 qPrintable(entry.name));
        QVERIFY2(!entry.since.isEmpty(), qPrintable(entry.name));
    }
    // Resistances stopped rolling on weapons in 3.26.0, and being crafted.
    for (const char *section : {"explicit", "fractured", "crafted"}) {
        const auto found = bundled().RetiredModsFor("#% to Fire Resistance", "bows", section);
        QCOMPARE(found.size(), size_t(1));
        QCOMPARE(found.front()->since, QString("3.26.0"));
    }
    // A ring rolls one today.
    QVERIFY(bundled().RetiredModsFor("#% to Fire Resistance", "rings", "explicit").empty());
}

void LegacyReferenceTest::noBytesAreAnEmptyDatasetAndNoError()
{
    LegacyReference reference;
    QVERIFY(!LegacyReference::Read(smallFile(), reference));
    QVERIFY(!LegacyReference::Read({}, reference));
    QVERIFY(reference.retired_mods().empty());
    QVERIFY(reference.RetiredModsFor("#% to Fire Resistance", "Daggers", "explicit").empty());
    QVERIFY(reference.uniques().empty());
    QVERIFY(reference.item_types().empty());
    QVERIFY(reference.UniquesNamed("Berek's Grip").empty());
}

void LegacyReferenceTest::whatCannotBeReadIsAnError_data()
{
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<QString>("says");

    QTest::newRow("not JSON") << QByteArray("<html>") << QString();
    QTest::newRow("cut short") << smallFile().left(200) << QString();
    QTest::newRow("a later format") << smallFile("3") << QString("format 3");
    QTest::newRow("an earlier format") << smallFile("1") << QString("format 1");
    QTest::newRow("no format") << QByteArray(R"({"uniques": []})") << QString("format 0");
    QTest::newRow("a key this build does not know")
        << smallFile("2", "[0]", R"(,"renamed_from":"Berek's Clutch")") << QString("renamed_from");
    QTest::newRow("a line of a variant not declared")
        << smallFile("2", "[2]") << QString("Berek's Grip has a variant it does not declare");
    QTest::newRow("a retired modifier in a section no item has")
        << smallFile("2", "[0]", "", R"(,"sections":["explicit","enchant"])")
        << QString("Resistances on weapons names the section enchant");
    QTest::newRow("a retired modifier with no line")
        << smallFile("2", "[0]", "", R"(,"lines":[])")
        << QString("Resistances on weapons has no line or no item class");
    QTest::newRow("a retired modifier for no item class")
        << smallFile("2", "[0]", "", R"(,"item_classes":[])")
        << QString("Resistances on weapons has no line or no item class");
}

void LegacyReferenceTest::whatCannotBeReadIsAnError()
{
    QFETCH(QByteArray, bytes);
    QFETCH(QString, says);

    LegacyReference reference;
    QVERIFY(!LegacyReference::Read(smallFile(), reference));
    const auto error = LegacyReference::Read(bytes, reference);
    QVERIFY(error);
    QVERIFY2(error->contains(says), qPrintable(*error));
    // Nothing of a file that is refused is used.
    QVERIFY(reference.uniques().empty());
    QVERIFY(reference.item_types().empty());
    QVERIFY(reference.retired_mods().empty());
}

void LegacyReferenceTest::gameDataHoldsTheDatasetItIsBuiltFrom()
{
    const auto with = GameData::Build({.legacy_reference = smallFile()});
    QCOMPARE(with->legacy_reference().UniquesNamed("Berek's Grip").size(), size_t(1));
    for (const QString &error : with->errors()) {
        QVERIFY2(!error.contains("legacy"), qPrintable(error));
    }

    // A game without one: nothing in it, and not an error of the game data.
    const auto without = GameData::Build({});
    QVERIFY(without->legacy_reference().uniques().empty());
    for (const QString &error : without->errors()) {
        QVERIFY2(!error.contains("legacy"), qPrintable(error));
    }
}

void LegacyReferenceTest::gameDataSaysWhenTheDatasetCannotBeRead()
{
    const auto data = GameData::Build({.legacy_reference = smallFile("3")});
    QVERIFY(data->legacy_reference().uniques().empty());
    QCOMPARE(data->errors().filter("legacy reference dataset").size(), 1);
    QVERIFY(data->errors().filter("legacy reference dataset").front().contains("format 3"));
}

ACQ_TEST_GUILESS_MAIN(LegacyReferenceTest)
#include "tst_legacyreference.moc"
