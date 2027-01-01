// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <QApplication>
#include <QPointer>
#include <QProxyStyle>
#include <QStringListModel>
#include <QStyle>

#include <memory>

#include "column.h"
#include "influence.h"
#include "testfixtures.h"
#include "testsuite.h"
#include "ui/itemtooltip.h"
#include "ui/mainwindowhelpers.h"
#include "ui/searchcombobox.h"

// Small pure functions behind the main window and the item panel.
class UiSmallTest : public QObject
{
    Q_OBJECT

private slots:
    void aSearchComboBoxOwnsItsStyleAndNoOther();
    // #275
    void imgurSuccessReplyYieldsLink();
    void imgurErrorReplyYieldsError_data();
    void imgurErrorReplyYieldsError();

    // #277
    void shaperItemGetsShaperBackground();
    void elderItemGetsElderBackground();
    void influencedSizesWithoutArtGetNoBackground();
    void frameTypeStyle_data();
    void frameTypeStyle();

    // #252
    void buyoutValue_data();
    void buyoutValue();

    // #267
    void resonatorSocketIsNotDrawnGreen();

    // #319
    void influenceSymbolsExist();
    void infColumnDrawsInfluenceIcons();
};

void UiSmallTest::imgurSuccessReplyYieldsLink()
{
    // The shape of the example upload reply in Imgur's v3 API documentation.
    const QByteArray body
        = R"json({"data":{"id":"orunSTu","title":null,"description":null,"datetime":1495556889,"type":"image/png","animated":false,"width":1,"height":1,"size":42,"views":0,"bandwidth":0,"vote":null,"favorite":false,"nsfw":null,"section":null,"account_url":null,"account_id":0,"is_ad":false,"in_most_viral":false,"tags":[],"ad_type":0,"ad_url":"","in_gallery":false,"deletehash":"x70po4w7BVvSUzZ","name":"","link":"https://i.imgur.com/orunSTu.png"},"success":true,"status":200})json";
    const auto result = parseImgurUploadReply(body);
    QVERIFY2(result.has_value(), qPrintable(result.error_or(QString())));
    QCOMPARE(*result, QString("https://i.imgur.com/orunSTu.png"));
}

void UiSmallTest::imgurErrorReplyYieldsError_data()
{
    QTest::addColumn<QByteArray>("body");
    QTest::newRow("403 with a string error") << QByteArray(
        R"json({"data":{"error":"Invalid client_id","request":"\/3\/upload","method":"POST"},"success":false,"status":403})json");
    QTest::newRow("400 with an object error") << QByteArray(
        R"json({"data":{"error":{"code":1003,"message":"File type invalid (1)","type":"ImgurException","exception":[]},"request":"\/3\/upload","method":"POST"},"success":false,"status":400})json");
    QTest::newRow("garbage") << QByteArray("<html>502 Bad Gateway</html>");
    QTest::newRow("empty") << QByteArray();
}

void UiSmallTest::imgurErrorReplyYieldsError()
{
    QFETCH(QByteArray, body);
    const auto result = parseImgurUploadReply(body);
    QVERIFY2(!result.has_value(), qPrintable(result.value_or(QString())));
    QVERIFY(!result.error().isEmpty());
}

// #795: the style of a box goes with the box, and the application's style, which
// a QProxyStyle takes over when it is given it, stays the application's.
void UiSmallTest::aSearchComboBoxOwnsItsStyleAndNoOther()
{
    const QStyle *applications = qApp->style();
    const QObject *owner = applications->parent();
    QStringListModel model({"Belts", "Rings"});
    auto box = std::make_unique<SearchComboBox>(&model, "");
    const QPointer<QStyle> style = box->style();
    QVERIFY(style && (style != applications));
    QCOMPARE(style->styleHint(QStyle::SH_ToolTip_WakeUpDelay), 50);
    const auto *proxy = qobject_cast<QProxyStyle *>(style.data());
    QVERIFY(proxy);
    QCOMPARE(proxy->baseStyle()->name(), applications->name());
    QCOMPARE(applications->parent(), owner);
    QCOMPARE(applications->proxy(), applications);
    box.reset();
    QVERIFY(!style);
    QCOMPARE(qApp->style(), applications);
}

static Item makeInfluencedItem(const char *influence, int w, int h)
{
    const QByteArray json = QString(R"json({
        "baseType": "Astral Plate",
        "frameType": 2,
        "frameTypeId": "Rare",
        "h": %3,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "influenced-%1-%2x%3",
        "identified": true,
        "ilvl": 86,
        "influences": {"%1": true},
        "inventoryId": "Stash1",
        "name": "Dusk Shell",
        "typeLine": "Astral Plate",
        "verified": false,
        "w": %2,
        "x": 0,
        "y": 0
    })json")
                                .arg(influence)
                                .arg(w)
                                .arg(h)
                                .toUtf8();
    return makeTestItem(json.constData(), ItemLocation());
}

// The Shaper art is a starfield and the Elder art is tentacles; the files are
// named for what they show.
void UiSmallTest::shaperItemGetsShaperBackground()
{
    const QString path = influenceBackgroundFor(makeInfluencedItem("shaper", 2, 3));
    QCOMPARE(path, QString(":/backgrounds/ShaperBackground_2x3.png"));
    QVERIFY(QFile::exists(path));
}

void UiSmallTest::elderItemGetsElderBackground()
{
    const QString path = influenceBackgroundFor(makeInfluencedItem("elder", 1, 4));
    QCOMPARE(path, QString(":/backgrounds/ElderBackground_1x4.png"));
    QVERIFY(QFile::exists(path));
}

void UiSmallTest::influencedSizesWithoutArtGetNoBackground()
{
    // No 1x2 art exists in assets/backgrounds.
    QVERIFY(influenceBackgroundFor(makeInfluencedItem("shaper", 1, 2)).isEmpty());
    QVERIFY(influenceBackgroundFor(makeInfluencedItem("elder", 1, 2)).isEmpty());
    // Other influences have no background art at all.
    QVERIFY(influenceBackgroundFor(makeInfluencedItem("hunter", 2, 2)).isEmpty());
    // Every other supported size has art for both.
    for (const char *influence : {"shaper", "elder"}) {
        for (int w = 1; w <= 2; ++w) {
            for (int h = 1; h <= 4; ++h) {
                if (w == 1 && h == 2) {
                    continue;
                }
                const QString path = influenceBackgroundFor(makeInfluencedItem(influence, w, h));
                QVERIFY2(QFile::exists(path), qPrintable(path));
            }
        }
    }
}

// An item with this frameType, or with none when it is empty.
static Item makeItemOfFrame(const QString &frame)
{
    const QByteArray json = QString(R"json({
        "baseType": "Test Item",%1
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "frame",
        "identified": true,
        "ilvl": 1,
        "name": "",
        "typeLine": "Test Item",
        "verified": false,
        "w": 1
    })json")
                                .arg(frame.isEmpty() ? QString()
                                                     : QString("\"frameType\": %1,").arg(frame))
                                .toUtf8();
    return makeTestItem(json.constData(), makeTestStashLocation());
}

// The frame is the number the API sends. The last colour is the one of the
// item's name in the tree; empty is the colour of any other text.
void UiSmallTest::frameTypeStyle_data()
{
    QTest::addColumn<QString>("frame");
    QTest::addColumn<bool>("singleline");
    QTest::addColumn<QString>("header");
    QTest::addColumn<QString>("separator");
    QTest::addColumn<QString>("color");
    QTest::addColumn<QString>("tree_color");

    // clang-format off
    QTest::newRow("normal")         << "0"  << false << "White"            << "White"    << "#c8c8c8" << "";
    QTest::newRow("magic")          << "1"  << false << "Magic"            << "Magic"    << "#88f"    << "#006699";
    QTest::newRow("rare")           << "2"  << false << "Rare"             << "Rare"     << "#ff7"    << "#808000";
    QTest::newRow("rare 1 line")    << "2"  << true  << "RareSingleLine"   << "Rare"     << "#ff7"    << "#808000";
    QTest::newRow("unique")         << "3"  << false << "Unique"           << "Unique"   << "#af6025" << "#ea7500";
    QTest::newRow("unique 1 line")  << "3"  << true  << "UniqueSingleLine" << "Unique"   << "#af6025" << "#ea7500";
    QTest::newRow("gem")            << "4"  << true  << "Gem"              << "Gem"      << "#1ba29b" << "#1ba29b";
    QTest::newRow("currency")       << "5"  << true  << "Currency"         << "Currency" << "#aa9e82" << "#776e59";
    QTest::newRow("divination")     << "6"  << true  << "Currency"         << "Currency" << "#0ebaff" << "#01bcba";
    QTest::newRow("quest")          << "7"  << true  << "Gem"              << "Gem"      << "#4ae63a" << "#4ae63a";
    QTest::newRow("prophecy")       << "8"  << true  << "Magic"            << "Magic"    << "#b54bff" << "#b54bff";
    QTest::newRow("foil")           << "9"  << false << "Unique"           << "Unique"   << "#82ad6a" << "#82ad6a";
    QTest::newRow("foil 1 line")    << "9"  << true  << "UniqueSingleLine" << "Unique"   << "#82ad6a" << "#82ad6a";
    QTest::newRow("supporter foil") << "10" << false << "Unique"           << "Unique"   << "#82ad6a" << "#82ad6a";
    QTest::newRow("necropolis")     << "11" << true  << "White"            << "White"    << "#c8c8c8" << "";
    QTest::newRow("gold")           << "12" << true  << "White"            << "White"    << "#c8c8c8" << "";
    QTest::newRow("breach skill")   << "13" << true  << "White"            << "White"    << "#c8c8c8" << "";
    QTest::newRow("cocooned item")  << "14" << true  << "White"            << "White"    << "#c8c8c8" << "";
    QTest::newRow("viscera")        << "15" << true  << "White"            << "White"    << "#c8c8c8" << "";
    QTest::newRow("unknown")        << "99" << true  << "White"            << "White"    << "#c8c8c8" << "";
    QTest::newRow("none sent")      << ""   << true  << "White"            << "White"    << "#c8c8c8" << "";
    // clang-format on
}

void UiSmallTest::frameTypeStyle()
{
    QFETCH(QString, frame);
    QFETCH(bool, singleline);
    QFETCH(QString, header);
    QFETCH(QString, separator);
    QFETCH(QString, color);
    QFETCH(QString, tree_color);

    const Item item = makeItemOfFrame(frame);
    QCOMPARE(NameColumn().color(item),
             tree_color.isEmpty() ? QGuiApplication::palette().color(QPalette::WindowText)
                                  : QColor(tree_color));

    const ItemFrameStyle style = itemFrameStyleFor(item.frameType(), singleline);
    QCOMPARE(style.header_prefix, "art:headers/" + header);
    QCOMPARE(style.separator_key, separator);
    QCOMPARE(style.color, color);
    for (const char *side : {"Left.png", "Middle.png", "Right.png"}) {
        QVERIFY2(QFile::exists(style.header_prefix + side), qPrintable(style.header_prefix + side));
    }
    const QString separator_path = "art:separators/Separator" + style.separator_key + ".png";
    QVERIFY2(QFile::exists(separator_path), qPrintable(separator_path));
}

void UiSmallTest::buyoutValue_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<bool>("valid");
    QTest::addColumn<double>("value");

    QTest::newRow("integer") << "150" << true << 150.0;
    QTest::newRow("point") << "2.5" << true << 2.5;
    QTest::newRow("comma") << "2,5" << true << 2.5;
    QTest::newRow("two decimals by comma") << "0,25" << true << 0.25;
    QTest::newRow("four digits after comma") << "1,0005" << true << 1.0005;
    QTest::newRow("surrounding spaces") << " 3 " << true << 3.0;
    QTest::newRow("trailing point") << "1." << true << 1.0;
    QTest::newRow("trailing comma") << "1," << true << 1.0;
    QTest::newRow("empty") << "" << false << 0.0;
    QTest::newRow("zero") << "0" << false << 0.0;
    QTest::newRow("negative") << "-3" << false << 0.0;
    QTest::newRow("ratio") << "79/20" << false << 0.0;
    QTest::newRow("letters") << "abc" << false << 0.0;
    QTest::newRow("a number and a currency word") << "5 exal" << false << 0.0;
    QTest::newRow("lone point") << "." << false << 0.0;
    QTest::newRow("thousands comma") << "1,000" << false << 0.0;
    QTest::newRow("thousands comma, zero lead") << "0,500" << false << 0.0;
    QTest::newRow("two commas") << "1,000,000" << false << 0.0;
    QTest::newRow("comma and point") << "1,000.5" << false << 0.0;
    QTest::newRow("infinity") << "inf" << false << 0.0;
    QTest::newRow("not a number") << "nan" << false << 0.0;
}

void UiSmallTest::buyoutValue()
{
    QFETCH(QString, text);
    QFETCH(bool, valid);
    QFETCH(double, value);

    const auto parsed = parseBuyoutValue(text);
    QCOMPARE(parsed.has_value(), valid);
    if (valid) {
        QCOMPARE(*parsed, value);
    }
}

static Item makeSocketedItem(const char *attr, const char *colour)
{
    const QByteArray json = QString(R"json({
        "baseType": "Primitive Chaotic Resonator",
        "frameType": 5,
        "frameTypeId": "Currency",
        "h": 1,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "socketed-%1",
        "identified": true,
        "ilvl": 0,
        "inventoryId": "Stash1",
        "name": "",
        "sockets": [{"group": 0, "attr": "%1", "sColour": "%2"}],
        "typeLine": "Primitive Chaotic Resonator",
        "verified": false,
        "w": 1,
        "x": 0,
        "y": 0
    })json")
                                .arg(attr, colour)
                                .toUtf8();
    return makeTestItem(json.constData(), ItemLocation());
}

static bool fullyTransparent(const QImage &image)
{
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (qAlpha(image.pixel(x, y)) != 0) {
                return false;
            }
        }
    }
    return true;
}

// #267: a Delve resonator socket ("DV") has no art of its own; it was drawn
// with the green socket's art because only its first letter was read.
void UiSmallTest::resonatorSocketIsNotDrawnGreen()
{
    QImage blank(47, 47, QImage::Format_ARGB32);
    blank.fill(Qt::transparent);

    const QImage green = generateItemIcon(makeSocketedItem("D", "G"), blank).toImage();
    QVERIFY(!fullyTransparent(green));

    const QImage resonator = generateItemIcon(makeSocketedItem("DV", "DV"), blank).toImage();
    QVERIFY(fullyTransparent(resonator));
}

// #319: the Inf column and the tooltip draw these symbols.
void UiSmallTest::influenceSymbolsExist()
{
    for (const auto influence : {Item::SHAPER,
                                 Item::ELDER,
                                 Item::CRUSADER,
                                 Item::REDEEMER,
                                 Item::HUNTER,
                                 Item::WARLORD,
                                 Item::SYNTHESISED,
                                 Item::FRACTURED,
                                 Item::SEARING_EXARCH,
                                 Item::EATER_OF_WORLDS}) {
        const QString path = influenceSymbolPath(influence);
        QVERIFY2(QFile::exists(path), qPrintable(path));
    }
    QVERIFY(influenceSymbolPath(Item::NONE).isEmpty());
}

static Item makeItemWithInfluences(const QString &influences)
{
    const QByteArray json = QString(R"json({
        "baseType": "Astral Plate",
        "frameType": 2,
        "frameTypeId": "Rare",
        "h": 3,
        "icon": "https://web.poecdn.com/image/test.png",
        "id": "inf-column",
        "identified": true,
        "ilvl": 86,
        "influences": {%1},
        "inventoryId": "Stash1",
        "name": "Dusk Shell",
        "typeLine": "Astral Plate",
        "verified": false,
        "w": 2,
        "x": 0,
        "y": 0
    })json")
                                .arg(influences)
                                .toUtf8();
    return makeTestItem(json.constData(), ItemLocation());
}

// #319: the Inf column, the consumer that drew nothing, shows the symbols:
// one for a single influence, both halves of the combined icon for two.
void UiSmallTest::infColumnDrawsInfluenceIcons()
{
    const InfluencedColumn column;

    const QIcon single = column.icon(makeItemWithInfluences(R"("shaper": true)")).value<QIcon>();
    QVERIFY(!single.pixmap(27, 27).isNull());
    QVERIFY(!fullyTransparent(single.pixmap(27, 27).toImage()));

    const QIcon both = column.icon(makeItemWithInfluences(R"("shaper": true, "elder": true)"))
                           .value<QIcon>();
    const QImage image = both.pixmap(54, 27).toImage();
    QVERIFY(!image.isNull());
    QVERIFY(!fullyTransparent(image.copy(0, 0, 27, 27)));
    QVERIFY(!fullyTransparent(image.copy(27, 0, 27, 27)));

    QVERIFY(column.icon(makeItemWithInfluences("")).value<QIcon>().isNull());
}

// generateItemIcon paints on a QPixmap, which needs a GUI application.
ACQ_TEST_MAIN(UiSmallTest)
#include "tst_uismall.moc"
