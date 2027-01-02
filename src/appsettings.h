// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QDir>
#include <QSet>
#include <QSettings>
#include <QString>

#include <utility>

// settings.ini as AppSettings holds it: the file, and the key of every
// Setting built over it. A key is written once, where its Setting is built,
// and this is how it can be asked for (AppSettings::names).
struct SettingsFile
{
    QSettings ini;
    QSet<QString> keys = {};
};

// One key of settings.ini, with its type and the value it has while the file
// does not hold it. A value that is there but does not read as the type is
// what Qt makes of it: 0 for a number, and true for a bool unless it is
// empty, "0" or "false".
template<typename T>
class Setting
{
public:
    Setting(SettingsFile &file, QString key, T fallback = {})
        : m_file(file.ini)
        , m_key(std::move(key))
        , m_fallback(std::move(fallback))
    {
        file.keys.insert(m_key);
    }

    T get() const { return m_file.value(m_key, m_fallback).template value<T>(); }
    void set(const T &value) { m_file.setValue(m_key, value); }
    void remove() { m_file.remove(m_key); }
    bool isStored() const { return m_file.contains(m_key); }
    const QString &key() const { return m_key; }
    const T &fallback() const { return m_fallback; }

private:
    QSettings &m_file;
    const QString m_key;
    const T m_fallback;
};

// settings.ini in the data directory: the settings every session shares, each
// named here and nowhere else. Those a session keeps per realm and league are
// LeagueSettings. Main thread only. main() reads it before the log is open.
class AppSettings
{
    Q_DISABLE_COPY_MOVE(AppSettings)

    SettingsFile m_file;

public:
    explicit AppSettings(const QDir &data_dir);

    // Writes what was set to the file now, and says whether it could: for a
    // caller that ends at once and has to say so if nothing was stored.
    bool save();

    // Whether a setting here has this key. For a caller that is handed a key
    // as text and writes the file itself, as a test does: a key that is not
    // named is read by nothing.
    bool names(const QString &key) const;

    // The last login. A realm with a league list shares its league with the
    // others that have one; any other realm has a league of its own.
    Setting<QString> account{m_file, "account"};
    Setting<QString> realm{m_file, "realm"};
    Setting<QString> league(const QString &of_realm);

    // The login dialog.
    Setting<QString> loginTab{m_file, "login_tab"}; // the tab's object name
    Setting<bool> showAdvancedLoginOptions{m_file, "show_advanced_login_options"};
    Setting<bool> rememberUser{m_file, "remember_user", true};
    Setting<bool> useSystemProxy{m_file, "use_system_proxy"};
    // Until when the account's Path of Exile 2 characters are not asked for:
    // UTC, Qt::ISODateWithMs.
    Setting<QString> poe2CharactersNotBefore{m_file, "poe2_characters_not_before"};

    // main() follows these at the start: whether Sentry and its crashpad
    // handler start, and the name of the log level (logging::parseLevel),
    // whose default is the build's.
    Setting<bool> reportCrashes{m_file, "report_crashes", true};
    Setting<QString> logLevel{m_file, "log_level"};

    Setting<QString> theme{m_file, "theme", "default"}; // or "light" or "dark"
    Setting<QString> sessionId{m_file, "session_id"};   // POESESSID, a credential
    Setting<int> tooltipTab{m_file, "tooltip_tab"};

    // Refreshes.
    Setting<bool> autoupdate{m_file, "autoupdate"};
    Setting<int> autoupdateInterval{m_file, "autoupdate_interval", 30}; // minutes
    Setting<bool> getMapStashes{m_file, "get_map_stashes"};
    Setting<bool> getUniqueStashes{m_file, "get_unique_stashes"};
    // Only ever set by hand (network-ground-truth.md).
    Setting<bool> networkCaptureEnabled{m_file, "network_capture_enabled"};

    Setting<bool> shopAutoupdate{m_file, "shop_autoupdate"};

    // Whether a session listens for the local control (src/control, #930).
    Setting<bool> localControl{m_file, "local_control"};

    // The currency dialog. `show_exalt` is what versions from before #38
    // wrote in place of `show_divine`.
    Setting<bool> showChaos{m_file, "show_chaos"};
    Setting<bool> showDivine{m_file, "show_divine"};
    Setting<bool> showExalt{m_file, "show_exalt"};

    // The versions the user asked not to be offered again.
    Setting<QString> skipRelease{m_file, "skip_release"};
    Setting<QString> skipPrerelease{m_file, "skip_prerelease"};

    // Where v0.16 to v0.18 kept the version that last used the data, and
    // where it is kept while the global store cannot take it
    // (openGlobalStore).
    Setting<QString> version{m_file, "version"};
};
