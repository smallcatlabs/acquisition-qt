// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "itemlegacy/rules.h"

#include <algorithm>
#include <set>
#include <vector>

#include <QStringList>

#include "gamedata.h"
#include "item.h"
#include "itemlegacy/baseimplicit.h"
#include "itemlegacy/modline.h"
#include "itemlegacy/names.h"
#include "legacyreference.h"
#include "poe/types/frametype.h"
#include "poe/types/item.h"

namespace {

    using Unique = LegacyReference::Unique;
    using Line = LegacyReference::Line;

    // Whether game version `a` is before `b`: "3.8.0" is before "3.25.0".
    bool Before(const QString &a, const QString &b)
    {
        const auto numbers = [](const QString &version) {
            std::vector<int> parts;
            for (const QString &part : version.split(u'.')) {
                parts.push_back(part.toInt());
            }
            return parts;
        };
        return numbers(a) < numbers(b);
    }

    // The later of two versions, of which either can be none.
    QString Later(const QString &a, const QString &b)
    {
        return (a.isEmpty() || (!b.isEmpty() && Before(a, b))) ? b : a;
    }

    // A form the unique has or had: one of its variants, as one of its
    // versions where it has those too. -1 where the unique has none.
    struct Form
    {
        int variant;
        int version;
        // The version that ended it; empty for a form of today.
        QString retired_in;
    };

    // The forms of today and the retired ones. A form named by a version
    // alone (`as_of`) is neither, and is left out: the lines only it has
    // are known and say nothing.
    std::vector<Form> FormsOf(const Unique &unique)
    {
        const auto indices = [](const std::vector<LegacyReference::Form> &forms) {
            std::vector<int> all;
            for (int i = 0; i < int(forms.size()); ++i) {
                all.push_back(i);
            }
            return forms.empty() ? std::vector<int>{-1} : all;
        };
        std::vector<Form> forms;
        for (const int variant : indices(unique.variants)) {
            for (const int version : indices(unique.versions)) {
                static const LegacyReference::Form none;
                const auto &a = (variant < 0) ? none : unique.variants[size_t(variant)];
                const auto &b = (version < 0) ? none : unique.versions[size_t(version)];
                if (!a.as_of.isEmpty() || !b.as_of.isEmpty()) {
                    continue;
                }
                // The form was there until the earlier of the two ended.
                QString retired_in = a.retired_in;
                if (retired_in.isEmpty()
                    || (!b.retired_in.isEmpty() && Before(b.retired_in, retired_in))) {
                    retired_in = b.retired_in;
                }
                forms.push_back({variant, version, retired_in});
            }
        }
        return forms;
    }

    bool Among(const std::vector<int> &indices, int index)
    {
        return indices.empty() || (std::ranges::find(indices, index) != indices.end());
    }

    bool Has(const Form &form, const Line &line)
    {
        return line.retired_in.isEmpty() && Among(line.variants, form.variant)
               && Among(line.versions, form.version);
    }

    // A line of the dataset, read, with what its forms say of it.
    struct Known
    {
        const Line *line;
        ModLine read;
        // A form of today has it.
        bool today{false};
        // Where none has: the version that ended the last form with it.
        QString retired_in{};
    };

    // A crafted, enchanted or fractured line of Path of Building's is not
    // among the lines the game sends as the unique's own.
    std::vector<Known> KnownLines(const std::vector<Line> &lines, const std::vector<Form> &forms)
    {
        std::vector<Known> known;
        for (const Line &line : lines) {
            if (!line.flags.empty()) {
                continue;
            }
            Known entry{.line = &line,
                        .read = ModLine::Read(line.text),
                        .retired_in = line.retired_in};
            for (const Form &form : forms) {
                if (!Has(form, line)) {
                    continue;
                }
                if (form.retired_in.isEmpty()) {
                    entry.today = true;
                } else {
                    entry.retired_in = Later(entry.retired_in, form.retired_in);
                }
            }
            if (entry.today) {
                entry.retired_in.clear();
            }
            known.push_back(std::move(entry));
        }
        return known;
    }

    // What makes a copy an old variant: the reason, as a sentence's end
    // with the version still to be named.
    struct Finding
    {
        QString reason;
        QString before;
    };

    struct Judged
    {
        std::vector<Finding> findings;
        // Every line of the item is one the dataset has for the unique, in
        // these words.
        bool whole{true};
        // A line of the item is one whose change reached existing copies.
        bool updated{false};
        std::set<QString> words;
    };

    // The lines of an item as the dataset has them: a mod the game writes
    // over two lines is two.
    QStringList Parts(const ItemMods &mods)
    {
        QStringList parts;
        for (const QString &mod : mods) {
            parts += mod.split(u'\n', Qt::SkipEmptyParts);
        }
        return parts;
    }

    QStringList SectionOf(const LegacySubject &subject, const char *name)
    {
        const auto &sections = subject.item.text_mods();
        const auto it = sections.find(QLatin1String(name));
        return (it == sections.end()) ? QStringList() : Parts(it->second);
    }

    // "Implicit Modifier magnitudes are doubled" (The Grey Spire).
    bool ScalesImplicits(const QStringList &explicits)
    {
        return std::ranges::any_of(explicits, [](const QString &line) {
            return line.contains(QLatin1String("Implicit Modifier magnitudes"), Qt::CaseInsensitive);
        });
    }

    // Judges each line of the item against the lines of the unique.
    //
    // A line a form of today can have says nothing, and neither does one
    // the dataset does not have: a value inside both an old and today's
    // range is the same item either way, and a line in other words than
    // Path of Building's is not known to be old (#842).
    Judged Judge(const QStringList &lines,
                 const std::vector<Known> &known,
                 bool judge_values,
                 const QString &old_line,
                 const QString &old_value)
    {
        Judged judged;
        for (const QString &text : lines) {
            const ModLine read = ModLine::Read(text);
            judged.words.insert(read.words);
            bool found = false;
            bool words_today = false;
            bool fits_today = false;
            bool words_updated = false;
            bool fits_updated = false;
            QString words_old;
            QString fits_old;
            for (const Known &entry : known) {
                if (entry.read.words != read.words) {
                    continue;
                }
                found = true;
                const bool fits = read.FitsWithin(entry.read);
                if (entry.today) {
                    words_today = true;
                    fits_today = fits_today || fits;
                } else if (!entry.line->updated_in.isEmpty()) {
                    words_updated = true;
                    fits_updated = fits_updated || fits;
                } else if (!entry.retired_in.isEmpty()) {
                    words_old = Later(words_old, entry.retired_in);
                    if (fits) {
                        fits_old = Later(fits_old, entry.retired_in);
                    }
                }
            }
            if (!found) {
                judged.whole = false;
            } else if (fits_today) {
                continue;
            } else if (fits_updated) {
                judged.updated = true;
            } else if (words_today) {
                if (judge_values && !fits_old.isEmpty()) {
                    judged.findings.push_back({old_value.arg(text), fits_old});
                }
            } else if (!words_old.isEmpty()) {
                judged.findings.push_back(
                    {old_line.arg(text), fits_old.isEmpty() ? words_old : fits_old});
            } else if (words_updated) {
                judged.updated = true;
            }
        }
        return judged;
    }

    // Path of Building writes two of an item's flags as lines of a unique
    // that is found with them: "Corrupted" on the jewels that drop
    // corrupted since 3.20.0, and "Mirrored" on Kalandra's Touch. The game
    // sends the flag and no line.
    bool IsFlagLine(const QString &text)
    {
        return (text == QLatin1String("Corrupted")) || (text == QLatin1String("Mirrored"));
    }

    // A copy that has every line of a retired form and lacks a line of each
    // form of today: the unique gained a line, and a Divine Orb gives an
    // old copy today's values and no line.
    std::optional<Finding> MissingLine(const Judged &judged,
                                       const std::vector<Known> &known,
                                       const std::vector<Form> &forms)
    {
        const Line *lacking = nullptr;
        size_t fewest = 0;
        QString whole_before;
        for (const Form &form : forms) {
            const Line *first = nullptr;
            size_t missing = 0;
            for (const Known &entry : known) {
                if (Has(form, *entry.line) && !judged.words.contains(entry.read.words)) {
                    first = first ? first : entry.line;
                    ++missing;
                }
            }
            if (!form.retired_in.isEmpty()) {
                if (missing == 0) {
                    whole_before = Later(whole_before, form.retired_in);
                }
            } else if (missing == 0) {
                return std::nullopt;
            } else if (!lacking || (missing < fewest)) {
                lacking = first;
                fewest = missing;
            }
        }
        if (!lacking || whole_before.isEmpty()) {
            return std::nullopt;
        }
        if (IsFlagLine(lacking->text)) {
            return Finding{QStringLiteral("is not %1, as the unique was not")
                               .arg(lacking->text.toLower()),
                           whole_before};
        }
        return Finding{QStringLiteral("lacks the line \"%1\", as the unique did").arg(lacking->text),
                       whole_before};
    }

    bool HasCatalystQuality(const poe::Item &reply)
    {
        // "Quality (Resistance Modifiers)".
        return reply.properties
               && std::ranges::any_of(*reply.properties, [](const poe::ItemProperty &property) {
                      return property.name.startsWith(QLatin1String("Quality ("));
                  });
    }

    std::vector<Finding> FindingsOf(const LegacySubject &subject, const Unique &unique)
    {
        const std::vector<Form> forms = FormsOf(unique);
        const bool any_today = std::ranges::any_of(forms, [](const Form &form) {
            return form.retired_in.isEmpty();
        });
        if (!any_today) {
            return {};
        }
        const poe::Item &reply = subject.reply;
        const auto section = [&](const char *name) { return SectionOf(subject, name); };

        // A catalyst raises the values of a ring's, an amulet's or a belt's
        // lines, so on a copy with one a value says nothing.
        const bool judge_values = !HasCatalystQuality(reply);

        const QStringList explicits = section("explicitMods");
        const auto known_explicits = KnownLines(unique.explicits, forms);
        Judged judged = Judge(explicits,
                              known_explicits,
                              judge_values,
                              QStringLiteral("has the line \"%1\", which the unique had"),
                              QStringLiteral("has \"%1\", a value the unique had"));
        std::vector<Finding> findings = std::move(judged.findings);
        // A flag Path of Building writes as a line is a line the copy has.
        if (reply.corrupted.value_or(false)) {
            judged.words.insert(ModLine::Read(u"Corrupted").words);
        }
        if (reply.duplicated.value_or(false)) {
            judged.words.insert(ModLine::Read(u"Mirrored").words);
        }

        // A line in other words than the dataset's may be the one that
        // seems to lack; a copy that shows a text the game no longer goes
        // by is not described by any one form; and a mutated line stands in
        // the place of one of the unique's own.
        if (findings.empty() && !explicits.isEmpty() && judged.whole && !judged.updated
            && section("mutatedMods").isEmpty()) {
            if (auto missing = MissingLine(judged, known_explicits, forms)) {
                findings.push_back(std::move(*missing));
            }
        }

        // A corruption puts an implicit of its own in the place of the
        // unique's, and a synthesised unique has others; either can read as
        // an implicit the unique once had.
        if (!reply.corrupted.value_or(false) && !reply.synthesised.value_or(false)) {
            const QString reason = QStringLiteral("has the implicit \"%1\", which the unique had");
            Judged implicits = Judge(section("implicitMods"),
                                     KnownLines(unique.implicits, forms),
                                     judge_values && !ScalesImplicits(explicits),
                                     reason,
                                     reason);
            std::ranges::move(implicits.findings, std::back_inserter(findings));
        }

        // The base type, where only retired forms were on it. A change of
        // base type never reached the copies there were.
        for (const LegacyReference::Base &base : unique.bases) {
            if ((base.name != reply.baseType) || base.variants.empty()) {
                continue;
            }
            QString before;
            bool today = false;
            for (const Form &form : forms) {
                if (!Among(base.variants, form.variant)) {
                    continue;
                }
                today = today || form.retired_in.isEmpty();
                before = Later(before, form.retired_in);
            }
            if (!today && !before.isEmpty()) {
                findings.push_back(
                    {QStringLiteral("is on the base type %1, which the unique had").arg(base.name),
                     before});
            }
        }
        return findings;
    }

    // Whether every implicit the unique has today is one its base has today,
    // range and all. Many are not, by design (String of Servitude, The
    // Eternal Struggle), and one without an implicit says nothing.
    bool HasTheImplicitsOf(const BaseImplicits &base, const Unique &unique)
    {
        bool any = false;
        for (const Known &entry : KnownLines(unique.implicits, FormsOf(unique))) {
            if (entry.today) {
                any = true;
                if (!IsImplicitOf(base, entry.line->text)) {
                    return false;
                }
            }
        }
        return any;
    }

    // A change to a base type's implicit is not a change Path of Building
    // writes down for each unique on the base: Heartbound Loop has the Cast
    // Speed a Moonstone Ring has today, and nothing says it had maximum
    // Energy Shield. Where a unique's implicit is its base's own, a copy
    // keeps its old one as any item of the base does (#838).
    std::optional<QString> OldImplicitOfItsBase(const LegacySubject &subject,
                                                const std::vector<const Unique *> &uniques)
    {
        if (ScalesImplicits(SectionOf(subject, "explicitMods"))) {
            return std::nullopt;
        }
        const auto base = BaseImplicitsToday(subject);
        if (!base || !std::ranges::all_of(uniques, [&](const Unique *unique) {
                return HasTheImplicitsOf(*base, *unique);
            })) {
            return std::nullopt;
        }
        return OldBaseImplicit(subject, *base);
    }

} // namespace

// A unique in a form it had before some version of the game and does not
// have today: a line the unique no longer has, a value outside today's
// range, a line of today it lacks, an old implicit, or an old base type.
// The legacy reference dataset has the forms, from Path of Building, and
// which of their lines the patch notes say were changed on the copies there
// were. The implicits a base has today are the game data's.
//
// Judged line by line (ruled 2026-12-24, #842): a Divine Orb rolls an old
// copy's values within today's ranges and leaves it its lines, so a divined
// copy is no form whole. And only on what is known: a unique the dataset
// does not have, a line it does not have and a value that fits today's
// range all say nothing.
std::optional<QString> UniqueVariantLegacy(const LegacySubject &subject)
{
    // A relic holds the values the unique first had, by design, and a foil
    // of today is the item of today; the frame does not say which.
    const poe::Item &reply = subject.reply;
    if ((reply.frameType != poe::FrameType::Unique) || reply.isRelic.value_or(false)) {
        return std::nullopt;
    }
    const QString name = UniqueNameOf(subject);
    if (name.isEmpty()) {
        return std::nullopt;
    }
    // A name on several base types is several uniques (Grand Spectrum):
    // the one on the item's, or any where none is.
    auto uniques = subject.game_data.legacy_reference().UniquesNamed(name);
    const auto on_base = [&](const Unique *unique) {
        return std::ranges::any_of(unique->bases, [&](const LegacyReference::Base &base) {
            return base.name == reply.baseType;
        });
    };
    if (std::ranges::any_of(uniques, on_base)) {
        std::erase_if(uniques, [&](const Unique *unique) { return !on_base(unique); });
    }
    // Where the dataset has the name more than once on a base type
    // (Precursor's Emblem), a copy that is one of them as it is today is
    // no old variant.
    std::vector<Finding> findings;
    for (const Unique *unique : uniques) {
        std::vector<Finding> found = FindingsOf(subject, *unique);
        if (found.empty()) {
            return OldImplicitOfItsBase(subject, uniques);
        }
        if (findings.empty()) {
            findings = std::move(found);
        }
    }
    if (findings.empty()) {
        return std::nullopt;
    }
    QString reason = QStringLiteral("%1 before %2")
                         .arg(findings.front().reason, findings.front().before);
    if (const auto more = findings.size() - 1; more > 0) {
        reason += QStringLiteral(", and %1 more such %2")
                      .arg(more)
                      .arg((more == 1) ? QLatin1String("line") : QLatin1String("lines"));
    }
    return reason;
}
