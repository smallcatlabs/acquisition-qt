// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "itemlegacy/rules.h"

#include "gamedata.h"
#include "itemlegacy/names.h"
#include "legacyreference.h"

// A unique whose name was changed for new copies while the copies there
// were kept theirs: Bloodboil is Winterweave and Iron Heart is The Iron
// Fortress since 3.17.0, "existing items are unaffected". A copy under the
// old name is from before. The legacy reference dataset has the names, from
// the patch notes; a rename that reached every copy left none to find.
std::optional<QString> RenamedUniqueLegacy(const LegacySubject &subject)
{
    const QString name = UniqueNameOf(subject);
    if (name.isEmpty()) {
        return std::nullopt;
    }
    const auto *note = subject.game_data.legacy_reference().UniqueNoteNamed(name);
    if (!note || note->renamed_to.isEmpty()) {
        return std::nullopt;
    }
    if (note->since.isEmpty()) {
        return QStringLiteral("has a name the unique no longer has; it is now %1")
            .arg(note->renamed_to);
    }
    return QStringLiteral("has the name it had before %1; the unique is now %2")
        .arg(note->since, note->renamed_to);
}
