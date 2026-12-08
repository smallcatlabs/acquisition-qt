// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>
#include <QWidget>

#include <functional>
#include <optional>

#include "applybuyout.h"
// The whole types (PriceTargets and PriceEdit are in applybuyout.h), not
// declarations: moc records the metatype of an argument of committed() only
// for a type it sees complete (#299 split the moc unit that used to see it).
#include "buyout.h"
#include "buyoutmanager.h"

class FittedComboBox;
class QLineEdit;

// The price editor under the item list: the buyout type, currency and value
// controls. The window shows it the rows a price is for (its targets); the
// panel reads the price it displays from those targets itself, and emits
// committed() with them, so it can only display a price of its targets,
// read after any commit, and a price can only reach rows it was shown.
//
// What the user enters (a type or a currency chosen from its list, text
// typed in the value box) is held until it is committed, to the targets
// shown when it was entered and to no others. It is committed exactly when:
// the user presses Enter; the user chooses a type or currency; the panel is
// shown different targets; or finishEditing() is called (the window closing,
// a manual shop update, a clipboard copy). Being shown the same targets
// again, as a refresh does when it re-adopts the selection, leaves it
// untouched. Nothing else commits: not focus, not window activation, not a
// redraw.
//
// The panel's state is the four values below its controls. Everything the
// controls show is worked out from them, in render(), and nothing is read
// back from a control: a control tells the panel what the user entered
// through its signal, and is told what to show.
class BuyoutPanel : public QWidget
{
    Q_OBJECT
public:
    // Reads a target's price in force and where it comes from.
    using PriceLookup = std::function<EffectivePrice(const PriceTarget &)>;

    explicit BuyoutPanel(QWidget *parent = nullptr);

    void setPriceLookup(PriceLookup lookup);
    // Shows `targets`: what was entered for other targets is committed (or,
    // when it cannot be, dropped with a notice) first; then the price of the
    // first target that can be priced in Acquisition is read and shown. A
    // target cannot be when the game set its price or the item cannot be
    // listed. With no target that can be, the first target's price is shown
    // and nothing is editable, as with no targets.
    void showTargets(const PriceTargets &targets);
    // Commits what was entered now (the window closing, a manual shop
    // update, a clipboard copy). What cannot be committed stays entered, and
    // the status line says why.
    void finishEditing();

signals:
    void committed(const PriceTargets &targets, const PriceEdit &edit);
    // Something the status line should say: why a price was not committed.
    void notice(const QString &text);

private:
    // What the user entered that no commit has taken yet. A field is set
    // only by its control's signal for the user: activated() of a list,
    // textEdited() of the value box.
    struct Entered
    {
        std::optional<Buyout::BuyoutType> type;
        std::optional<Currency> currency;
        std::optional<QString> text;

        bool empty() const { return !type && !currency && !text; }
    };
    enum class Trigger { Enter, Choice, Finish };

    // Reads m_held from the price of the target shown, now.
    void readHeld();
    // Shows the state: what each control reads, whether it takes an edit,
    // and whether the value box is marked as holding no price.
    void render();
    // Emits committed() with the price entered, each field over what the
    // target has, and returns true, or says why it cannot (no number, not a number, no
    // currency, a currency that is no longer offered) and returns false.
    // What was entered is taken only here, on success, or when
    // showTargets() drops it.
    bool commit(Trigger trigger);

    // The type the box reads by an entry: the one entered, else the
    // target's if the list offers it.
    std::optional<Buyout::BuyoutType> shownType() const;
    // The currency the box reads, by an entry if the list offers it: the
    // one entered, else the target's, else, for a target with no price, the
    // one last used.
    Currency shownCurrency() const;
    // The text the value box reads: the one typed, else the target's amount.
    QString shownText() const;

    FittedComboBox *m_type;
    FittedComboBox *m_currency;
    QLineEdit *m_value;
    PriceLookup m_lookup;

    // The rows a price is for.
    PriceTargets m_targets;
    // What they have, read in showTargets() and after each commit.
    HeldPrice m_held;
    // What the user entered for them.
    Entered m_entered;
    // The currency the currency box last read by an entry, which a target
    // with no price shows.
    Currency m_last_currency;
};
