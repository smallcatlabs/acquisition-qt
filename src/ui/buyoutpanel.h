// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>
#include <QWidget>

#include <functional>
#include <optional>
#include <vector>

#include "applybuyout.h"
// The whole types (PriceTargets and PriceEdit are in applybuyout.h), not
// declarations: moc records the metatype of an argument of committed() only
// for a type it sees complete (#299 split the moc unit that used to see it).
#include "buyout.h"
#include "buyoutmanager.h"

class ListChoiceComboBox;
class QLineEdit;

// The price editor under the item list: the buyout type, currency and value
// controls. The window shows it the rows a price is for (its targets); the
// panel reads what it displays from those targets itself, and emits
// committed() with them, so it can only display prices of its targets, read
// after any commit, and an edit can only reach rows it was shown.
//
// Of each field it shows what the targets have (#638): the value every row
// has, nothing where no row has one, and "(mixed)" where the rows differ.
// What the user enters (a type or a currency chosen from its list, text
// typed in the value box) is shown in its place, and is all that is sent: a
// field the user did not enter is no part of the edit, and each row keeps
// its own (ComposePrice). So nothing one row shows is written to another.
//
// What is entered is held until it is sent, to the targets shown when it was
// entered and to no others. It is sent exactly when: the user presses Enter;
// the user chooses a type or currency; the panel is shown different targets;
// or finishEditing() is called (the window closing, a manual shop update, a
// clipboard copy). Being shown the same targets again, as a refresh does
// when it re-adopts the selection, leaves it untouched. Nothing else sends:
// not focus, not window activation, not a redraw.
//
// Sent, it is no longer entered, unless a target was left out for a field it
// lacks: then it stays shown, and goes again, whole, with the next thing
// entered, until every target has taken it or other targets are shown.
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
    // Shows `targets`: what was entered for other targets is sent to them
    // (or, when it cannot be, dropped with a notice) first; then what the
    // targets have is read and shown. The controls take an edit when one
    // target can be priced in Acquisition: a target cannot be when the game
    // set its price or the item cannot be listed. With no such target, and
    // with no targets, nothing is editable.
    void showTargets(const PriceTargets &targets);
    // Sends what was entered now (the window closing, a manual shop update,
    // a clipboard copy). What cannot be sent stays entered, and the status
    // line says why.
    void finishEditing();

signals:
    // The fields the user entered, for these targets.
    void committed(const PriceTargets &targets, const PriceEdit &edit);
    // Something the status line should say: why nothing was sent.
    void notice(const QString &text);

private:
    // What the user entered that is still to be sent, or to be sent again.
    // A field is set only by its control's signal for the user: activated()
    // of a list, textEdited() of the value box.
    struct Entered
    {
        std::optional<Buyout::BuyoutType> type;
        std::optional<Currency> currency;
        std::optional<QString> text;

        bool empty() const { return !type && !currency && !text; }
    };
    enum class Trigger { Enter, Choice, Finish };

    // The price in force of each target, read now.
    std::vector<EffectivePrice> targetPrices() const;
    // Reads m_held, and with it the currency last used.
    void readHeld();
    // Shows the state: what each control reads, whether it takes an edit,
    // and whether the value box is marked as holding no price.
    void render();
    // Sends what is entered: emits committed() with it for the targets,
    // unless it is not an edit (text that is no price) or no target could
    // take it, which the status line then says, except of a first step.
    // What was entered is dropped here once every target that can be priced
    // has taken it, and otherwise only when showTargets() drops it.
    void commit(Trigger trigger);
    // Says why an edit that no target could take was not sent: `lack` is
    // the first field the targets lack.
    void sayWhatIsMissing(PriceRefusal lack, Trigger trigger);

    ListChoiceComboBox *m_type;
    ListChoiceComboBox *m_currency;
    QLineEdit *m_value;
    PriceLookup m_lookup;

    // The rows a price is for, in no order.
    PriceTargets m_targets;
    // What they have, field by field, over those that can be priced: read
    // in showTargets(), when something is sent, and after it.
    HeldPrice m_held;
    // What the user entered for them.
    Entered m_entered;
    // The currency last used: the one the user last chose, or the one the
    // rows last shown were all priced in. Rows with no price show it, and a
    // price entered for them is in it.
    Currency m_last_currency;
};
