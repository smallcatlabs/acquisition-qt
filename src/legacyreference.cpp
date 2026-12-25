// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "legacyreference.h"

#include <algorithm>
#include <array>
#include <string_view>

#include "util/json_glaze.h"

// The file, as tools/legacy_dataset/build_legacy_dataset.py writes it. Not in
// an anonymous namespace: glaze reads it by reflection.
struct LegacyReferenceFile
{
    int format{0};
    std::vector<LegacyReference::Source> sources;
    std::vector<LegacyReference::Unique> uniques;
    std::vector<LegacyReference::ItemType> item_types;
    std::vector<LegacyReference::UniqueNote> unique_notes;
    std::vector<LegacyReference::RetiredMod> retired_mods;
};

namespace {

    // The format this build reads (FORMAT in the script).
    constexpr int FORMAT = 4;

    // The script and this reader change together, so a key this reader does
    // not know is a file it would misread. A key left out has its default.
    constexpr glz::opts strict{.error_on_unknown_keys = true, .error_on_missing_keys = false};

    QString IndexError(const QString &unique, const char *what)
    {
        return QString("the unique %1 has a %2 it does not declare").arg(unique, what);
    }

    bool Within(const std::vector<int> &indices, size_t count)
    {
        for (const int index : indices) {
            if ((index < 0) || (size_t(index) >= count)) {
                return false;
            }
        }
        return true;
    }

} // namespace

QString LegacyReference::BundledPath()
{
    return QStringLiteral(":/gamedata/legacy_reference.json");
}

std::optional<QString> LegacyReference::Read(const QByteArray &bytes, LegacyReference &reference)
{
    reference = {};
    if (bytes.isEmpty()) {
        return std::nullopt;
    }

    LegacyReferenceFile file;
    const std::string_view sv{bytes.constData(), size_t(bytes.size())};
    if (const auto ec = glz::read<strict>(file, sv)) {
        return QString::fromStdString(glz::format_error(ec, sv));
    }
    if (file.format != FORMAT) {
        return QString("format %1, and this build reads format %2").arg(file.format).arg(FORMAT);
    }
    // A reader of the dataset indexes a unique's forms by what its lines
    // say, so those are checked here, once.
    for (const Unique &unique : file.uniques) {
        if (unique.name.isEmpty() || unique.bases.empty()) {
            return QString("a unique without a name or a base type");
        }
        for (const Base &base : unique.bases) {
            if (!Within(base.variants, unique.variants.size())) {
                return IndexError(unique.name, "variant");
            }
        }
        for (const auto *lines : {&unique.implicits, &unique.explicits}) {
            for (const Line &line : *lines) {
                if (!Within(line.variants, unique.variants.size())) {
                    return IndexError(unique.name, "variant");
                }
                if (!Within(line.versions, unique.versions.size())) {
                    return IndexError(unique.name, "version");
                }
            }
        }
    }
    // A retired modifier that names nothing would be found by nothing, and
    // one in a section this build does not read would never be asked for.
    static const std::array<QString, 4> sections{QStringLiteral("implicit"),
                                                 QStringLiteral("explicit"),
                                                 QStringLiteral("fractured"),
                                                 QStringLiteral("crafted")};
    for (const RetiredMod &entry : file.retired_mods) {
        if (entry.lines.empty() || entry.item_classes.empty()) {
            return QString("the retired modifier %1 has no line or no item class").arg(entry.name);
        }
        for (const QString &section : entry.sections) {
            if (std::ranges::find(sections, section) == sections.end()) {
                return QString("the retired modifier %1 names the section %2")
                    .arg(entry.name, section);
            }
        }
    }

    reference.m_sources = std::move(file.sources);
    reference.m_uniques = std::move(file.uniques);
    reference.m_item_types = std::move(file.item_types);
    reference.m_unique_notes = std::move(file.unique_notes);
    reference.m_retired_mods = std::move(file.retired_mods);
    for (size_t i = 0; i < reference.m_uniques.size(); ++i) {
        reference.m_uniques_by_name[reference.m_uniques[i].name].push_back(i);
    }
    for (size_t i = 0; i < reference.m_item_types.size(); ++i) {
        reference.m_item_types_by_name[reference.m_item_types[i].name] = i;
    }
    for (size_t i = 0; i < reference.m_unique_notes.size(); ++i) {
        reference.m_unique_notes_by_name[reference.m_unique_notes[i].name] = i;
    }
    for (size_t i = 0; i < reference.m_retired_mods.size(); ++i) {
        for (const QString &line : reference.m_retired_mods[i].lines) {
            auto &entries = reference.m_retired_mods_by_line[line];
            if (entries.empty() || (entries.back() != i)) {
                entries.push_back(i);
            }
        }
    }
    return std::nullopt;
}

std::vector<const LegacyReference::Unique *> LegacyReference::UniquesNamed(const QString &name) const
{
    std::vector<const Unique *> found;
    if (const auto it = m_uniques_by_name.find(name); it != m_uniques_by_name.end()) {
        for (const size_t index : it->second) {
            found.push_back(&m_uniques[index]);
        }
    }
    return found;
}

const LegacyReference::ItemType *LegacyReference::ItemTypeNamed(const QString &name) const
{
    const auto it = m_item_types_by_name.find(name);
    return (it == m_item_types_by_name.end()) ? nullptr : &m_item_types[it->second];
}

const LegacyReference::UniqueNote *LegacyReference::UniqueNoteNamed(const QString &name) const
{
    const auto it = m_unique_notes_by_name.find(name);
    return (it == m_unique_notes_by_name.end()) ? nullptr : &m_unique_notes[it->second];
}

std::vector<const LegacyReference::RetiredMod *> LegacyReference::RetiredModsFor(
    const QString &line_key, const QString &item_class, const QString &section) const
{
    std::vector<const RetiredMod *> found;
    const auto it = m_retired_mods_by_line.find(line_key);
    if (it == m_retired_mods_by_line.end()) {
        return found;
    }
    const auto same_class = [&](const QString &name) {
        return name.compare(item_class, Qt::CaseInsensitive) == 0;
    };
    for (const size_t index : it->second) {
        const RetiredMod &entry = m_retired_mods[index];
        if (std::ranges::any_of(entry.item_classes, same_class)
            && (std::ranges::find(entry.sections, section) != entry.sections.end())) {
            found.push_back(&entry);
        }
    }
    return found;
}
