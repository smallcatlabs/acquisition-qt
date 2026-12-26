// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#pragma once

#include <QString>
#include <QWidget>

#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "applybuyout.h"
// The whole types (PriceTargets and PriceEdit are in applybuyout.h), not
// declarations: moc records the metatype of an argument of committed() only for
// a type it sees complete.
#include "buyout.h"
#include "buyoutmanager.h"

class MenuChoiceButton;
class QLineEdit;

// The price editor under the item list: the buyout type, currency and value
// controls. The window shows it the rows a price is for (its targets); the
// panel reads what it displays from those targets itself, and sends an edit
// with them (committed()), so it can only display prices of its targets,
// read after any write, and an edit can only reach rows it was shown.
//
// Of each field it shows what the targets have (#638): the value every row
// has, nothing where no row has one, and "(mixed)" where the rows differ.
// What the user enters (a type or a currency chosen in its menu, text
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
// What the edit does to the targets is not for the panel to say. It asks
// for the plan of it (PricePlan), the one the writer writes, and goes by
// that: an edit that is only a first step is not sent yet, and one that is
// sent is no longer entered unless the plan leaves a target that more of a
// price would have it take, one that lacks a field the edit did not supply
// (PricePlan::LeavesRowsToComplete). Then it stays shown, and goes again, whole, when the
// user chooses a type or currency or presses Enter, which is what can make
// that target take it. It does not go again for being shown other targets
// or for finishEditing(): nothing was entered since it went, and it would
// write the same rows and report the same rows left. Other targets drop it.
//
// The panel's state is the five values below its controls. Everything the
// controls show is worked out from them, in render(), and nothing is read
// back from a control: a control tells the panel what the user entered
// through its signal, and is told what to show.
class BuyoutPanel : public QWidget
{
    Q_OBJECT
public:
    // Reads a target's price in force and where it comes from.
    using PriceLookup = std::function<EffectivePrice(const PriceTarget &)>;
    // Says what an edit would do to the targets, and writes nothing: the
    // plan the writer makes for them, and then writes, when it is sent.
    // The currency is the one last used (committed()).
    using PricePlanner
        = std::function<PricePlan(const PriceTargets &, const PriceEdit &, const Currency &)>;

    explicit BuyoutPanel(QWidget *parent = nullptr);

    // The entries of the currency menu, in order: the name an entry reads,
    // and the currency's tag.
    static std::vector<std::pair<QString, QString>> currencyEntries();

    void setPriceLookup(PriceLookup lookup);
    // Without a planner every edit is sent, and dropped once sent.
    void setPricePlanner(PricePlanner planner);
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
    // An edit to write: the fields the user entered, for these targets.
    // `last_used` is the currency last used, which the user did not enter
    // and is no part of the edit: the writer gives it to targets that have
    // no currency, as they are when it writes (PlanPriceEdit).
    // The panel reads what it shows once the signal has returned.
    void committed(const PriceTargets &targets, const PriceEdit &edit, const Currency &last_used);
    // Something the status line should say: why nothing was sent.
    void notice(const QString &text);

private:
    // What the user entered that is still to be sent, or to be sent again.
    // A field is set only by its control's signal for the user: chosen()
    // of a menu button, textEdited() of the value box.
    struct Entered
    {
        std::optional<Buyout::BuyoutType> type;
        std::optional<Currency> currency;
        std::optional<QString> text;

        bool empty() const { return !type && !currency && !text; }
        bool operator==(const Entered &other) const = default;
    };
    enum class Trigger { Enter, Choice, Finish };

    // The price in force of each target, read now.
    std::vector<EffectivePrice> targetPrices() const;
    // Reads m_held from the targets' prices, which it returns. The only
    // place m_last_currency is set: to the currency last used, before the
    // held price it is worked out from is replaced.
    std::vector<EffectivePrice> readHeld();
    // The currency last used: the one entered, while one is entered; else
    // the one the targets all have, which is none when the menu does not
    // offer it; else, for targets that differ or have none, the one kept
    // from before (m_last_currency). Rows with no currency show it.
    Currency currencyLastUsed() const;
    // Forgets what was entered, and that it was sent.
    void dropEntered();
    // Shows the state: what each control reads, whether it takes an edit,
    // and whether the value box is marked as holding no price.
    void render();
    // Sends what is entered, for the targets, unless it is not an edit
    // (text that is no price) or its plan says there is nothing to send yet
    // (PricePlan::NothingToSendYet), which the status line then says,
    // except of a first step. What was entered is dropped here unless the
    // plan leaves a target that more of a price would have it take, and
    // otherwise only when showTargets() drops it.
    void commit(Trigger trigger);
    // Says why an edit was not sent: the first field the targets lack, and
    // of the target that lacks it, as the plan has them (PricePlan::lack).
    void sayWhatIsMissing(const PricePlan &plan, Trigger trigger);

    MenuChoiceButton *m_type;
    MenuChoiceButton *m_currency;
    QLineEdit *m_value;
    PriceLookup m_lookup;
    PricePlanner m_planner;

    // The rows a price is for, in no order.
    PriceTargets m_targets;
    // What they have, field by field, over those that can be priced: read
    // in showTargets() and after something is sent. It is what the controls
    // show. Nothing about an edit is decided from it: the targets may have
    // changed since, and the plan is made for them as they are.
    HeldPrice m_held;
    // What the user entered for them.
    Entered m_entered;
    // What of it has gone to them as it is: all of it, when it was sent and
    // a target was left that more of a price would have it take; else
    // nothing. So what is
    // entered and not sent yet is m_entered where it differs from this.
    Entered m_sent;
    // The currency last used as readHeld() last kept it, for when neither
    // what is entered nor what the targets have says (currencyLastUsed()).
    Currency m_last_currency;
};
