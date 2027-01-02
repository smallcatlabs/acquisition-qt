// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <optional>

#include "appsettings.h"
#include "testsuite.h"

// The keys of settings.ini, their defaults and how their values are read and
// written. A user's file depends on each, so the keys are spelled out here
// and not taken from AppSettings.
class AppSettingsTest : public QObject
{
    Q_OBJECT

private slots:
    void bools_data();
    void bools();
    void numbers_data();
    void numbers();
    void texts_data();
    void texts();
    void leagueIsKeptByRealm();
    void namesItsKeysAndNoOther();
};

using BoolSetting = Setting<bool> AppSettings::*;
using NumberSetting = Setting<int> AppSettings::*;
using TextSetting = Setting<QString> AppSettings::*;
Q_DECLARE_METATYPE(BoolSetting)
Q_DECLARE_METATYPE(NumberSetting)
Q_DECLARE_METATYPE(TextSetting)

namespace {

    // The settings of a file with one line, or with none for a null `line`.
    struct OneLine
    {
        explicit OneLine(const QString &line)
        {
            if (!line.isNull()) {
                QFile file(path());
                if (!file.open(QIODevice::WriteOnly)) {
                    qFatal("OneLine: cannot write settings.ini");
                }
                file.write("[General]\n" + line.toUtf8() + "\n");
            }
            settings.emplace(QDir(dir.path()));
        }
        QString path() const { return dir.filePath("settings.ini"); }
        // What the file holds once `settings` has written it.
        QString written()
        {
            settings.reset();
            QFile file(path());
            return file.open(QIODevice::ReadOnly)
                       ? QString::fromUtf8(file.readAll()).replace("\r\n", "\n")
                       : QString();
        }

        QTemporaryDir dir;
        std::optional<AppSettings> settings;
    };

    template<typename T>
    T read(Setting<T> AppSettings::*setting, const QString &line)
    {
        OneLine file(line);
        return ((*file.settings).*setting).get();
    }

    template<typename T>
    QString write(Setting<T> AppSettings::*setting, const T &value)
    {
        OneLine file({});
        ((*file.settings).*setting).set(value);
        return file.written();
    }

    QString line(const QString &key, const QString &value)
    {
        return key + "=" + value;
    }

    QString fileOf(const QString &line)
    {
        return "[General]\n" + line + "\n";
    }

    bool named(const QString &key)
    {
        return OneLine({}).settings->names(key);
    }

} // namespace

void AppSettingsTest::bools_data()
{
    QTest::addColumn<BoolSetting>("setting");
    QTest::addColumn<bool>("fallback");
    const auto row = [](const char *key, BoolSetting setting, bool fallback) {
        QTest::newRow(key) << setting << fallback;
    };
    row("show_advanced_login_options", &AppSettings::showAdvancedLoginOptions, false);
    row("remember_user", &AppSettings::rememberUser, true);
    row("use_system_proxy", &AppSettings::useSystemProxy, false);
    row("report_crashes", &AppSettings::reportCrashes, true);
    row("autoupdate", &AppSettings::autoupdate, false);
    row("get_map_stashes", &AppSettings::getMapStashes, false);
    row("get_unique_stashes", &AppSettings::getUniqueStashes, false);
    row("network_capture_enabled", &AppSettings::networkCaptureEnabled, false);
    row("shop_autoupdate", &AppSettings::shopAutoupdate, false);
    row("local_control", &AppSettings::localControl, false);
    row("show_chaos", &AppSettings::showChaos, false);
    row("show_divine", &AppSettings::showDivine, false);
    row("show_exalt", &AppSettings::showExalt, false);
}

void AppSettingsTest::bools()
{
    QFETCH(BoolSetting, setting);
    QFETCH(bool, fallback);
    const QString key = QTest::currentDataTag();
    QVERIFY(named(key));
    QCOMPARE(read(setting, {}), fallback);
    for (const char *value : {"", "0", "false", "False"}) {
        QVERIFY2(!read(setting, line(key, value)), value);
    }
    for (const char *value : {"true", "1", "no"}) {
        QVERIFY2(read(setting, line(key, value)), value);
    }
    QCOMPARE(write(setting, true), fileOf(key + "=true"));
    QCOMPARE(write(setting, false), fileOf(key + "=false"));
}

void AppSettingsTest::numbers_data()
{
    QTest::addColumn<NumberSetting>("setting");
    QTest::addColumn<int>("fallback");
    QTest::newRow("autoupdate_interval") << &AppSettings::autoupdateInterval << 30;
    QTest::newRow("tooltip_tab") << &AppSettings::tooltipTab << 0;
}

void AppSettingsTest::numbers()
{
    QFETCH(NumberSetting, setting);
    QFETCH(int, fallback);
    const QString key = QTest::currentDataTag();
    QVERIFY(named(key));
    QCOMPARE(read(setting, {}), fallback);
    QCOMPARE(read(setting, line(key, "45")), 45);
    for (const char *value : {"", "soon"}) {
        QCOMPARE(read(setting, line(key, value)), 0);
    }
    QCOMPARE(write(setting, 45), fileOf(key + "=45"));
}

void AppSettingsTest::texts_data()
{
    QTest::addColumn<TextSetting>("setting");
    QTest::addColumn<QString>("fallback");
    const auto row = [](const char *key, TextSetting setting, const char *fallback = "") {
        QTest::newRow(key) << setting << QString(fallback);
    };
    row("account", &AppSettings::account);
    row("realm", &AppSettings::realm);
    row("login_tab", &AppSettings::loginTab);
    row("poe2_characters_not_before", &AppSettings::poe2CharactersNotBefore);
    row("log_level", &AppSettings::logLevel);
    row("theme", &AppSettings::theme, "default");
    row("session_id", &AppSettings::sessionId);
    row("skip_release", &AppSettings::skipRelease);
    row("skip_prerelease", &AppSettings::skipPrerelease);
    row("version", &AppSettings::version);
}

void AppSettingsTest::texts()
{
    QFETCH(TextSetting, setting);
    QFETCH(QString, fallback);
    const QString key = QTest::currentDataTag();
    QVERIFY(named(key));
    QCOMPARE(read(setting, {}), fallback);
    QCOMPARE(read(setting, line(key, "")), QString());
    QCOMPARE(read(setting, line(key, "Example#0000")), QString("Example#0000"));
    QCOMPARE(write(setting, QString("Example#0000")), fileOf(key + "=Example#0000"));
    QCOMPARE(write(setting, QString()), fileOf(key + "="));

    OneLine file(line(key, ""));
    Setting<QString> &stored = (*file.settings).*setting;
    QVERIFY(stored.isStored());
    stored.remove();
    QVERIFY(!stored.isStored());
}

// The realms with a league list share `league`, as earlier versions wrote it.
void AppSettingsTest::leagueIsKeptByRealm()
{
    for (const char *realm : {"pc", "sony", "xbox"}) {
        OneLine file({});
        file.settings->league(realm).set("Hardcore");
        QCOMPARE(file.written(), fileOf("league=Hardcore"));
    }
    OneLine file({});
    file.settings->league("poe2").set("Early Access");
    QCOMPARE(file.written(), fileOf("league_poe2=Early Access"));
}

// Whoever writes the file by a key it was handed asks first, as the scenario
// driver's `setting` line does (#1025): a key that no setting has is read by
// nothing. A league's key is named before league() was asked for it.
void AppSettingsTest::namesItsKeysAndNoOther()
{
    for (const char *key : {"league", "league_poe2"}) {
        QVERIFY2(named(key), key);
    }
    for (const char *key : {"",
                            "shop_autoupdat",
                            "shop_autoupdate ",
                            "Theme",
                            "leagues",
                            "league_pc",
                            "league_",
                            "league_poe3"}) {
        QVERIFY2(!named(key), key);
    }
}

ACQ_TEST_GUILESS_MAIN(AppSettingsTest)

#include "tst_appsettings.moc"
