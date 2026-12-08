// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include "ui/fittedcombobox.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStyle>
#include <QStyleOptionComboBox>
#include <QStyledItemDelegate>

FittedComboBox::FittedComboBox(QWidget *parent)
    : QComboBox(parent)
{}

void FittedComboBox::setUnlistedTexts(const QStringList &texts)
{
    m_unlisted = texts;
    updateGeometry();
}

QSize FittedComboBox::sizeHint() const
{
    return withRoomForUnlistedTexts(QComboBox::sizeHint());
}

QSize FittedComboBox::minimumSizeHint() const
{
    return withRoomForUnlistedTexts(QComboBox::minimumSizeHint());
}

QSize FittedComboBox::withRoomForUnlistedTexts(QSize hint) const
{
    // As wide as QComboBox takes a text to be for its own hint, and as it
    // is drawn.
    const QFontMetrics metrics = fontMetrics();
    int text = 0;
    for (const QString &unlisted : m_unlisted) {
        text = qMax(text, metrics.horizontalAdvance(unlisted));
        text = qMax(text, metrics.boundingRect(unlisted).width());
    }
    if (text == 0) {
        return hint;
    }
    // The width the style gives a closed box whose text is that wide, as
    // QComboBox works out its own hint from its widest entry.
    QStyleOptionComboBox option;
    initStyleOption(&option);
    const QSize needed = style()->sizeFromContents(QStyle::CT_ComboBox,
                                                   &option,
                                                   QSize(text, metrics.height()),
                                                   this);
    return QSize(qMax(hint.width(), needed.width()), hint.height());
}

void FittedComboBox::showPopup()
{
    // Under a style sheet Qt's menu-style list draws its entries some 30 px
    // in and leaves that out of the width it asks for, so it is replaced by
    // a plain list, which asks for the width it draws in. Without one the
    // style's own list is kept.
    if (!qApp->styleSheet().isEmpty() && !m_plain) {
        m_plain = new QStyledItemDelegate(this);
        setItemDelegate(m_plain);
    }
    QAbstractItemView *list = view();
    int width = list->sizeHintForColumn(0) + 2 * list->frameWidth();
    if (count() > maxVisibleItems()) {
        width += list->verticalScrollBar()->sizeHint().width();
    }
    list->setMinimumWidth(width);
    QComboBox::showPopup();
}

ListChoiceComboBox::ListChoiceComboBox(QWidget *parent)
    : FittedComboBox(parent)
{
    // The list is the frame QComboBox puts its view in, a class Qt keeps to
    // itself. It emits itemSelected() when an entry is clicked in it, or
    // Enter is pressed on one, and for nothing else; QComboBox makes its
    // activated() of that, and of every other route to an entry. The
    // signal is connected by name. Should a Qt lack it, Qt warns here, no
    // choice is heard and the box changes nothing, which the tests of a
    // choice in the open list show (tst_buyoutpanel).
    connect(view()->parentWidget(),
            SIGNAL(itemSelected(QModelIndex)),
            this,
            SLOT(listChose(QModelIndex)));
    // Whatever else makes an entry current is undone.
    connect(this, &QComboBox::currentIndexChanged, this, &ListChoiceComboBox::putBack);
}

void ListChoiceComboBox::showEntry(int entry, const QString &unlisted)
{
    m_entry = entry;
    m_text = unlisted;
    putBack();
}

void ListChoiceComboBox::putBack()
{
    if ((currentIndex() == m_entry) && (placeholderText() == m_text)) {
        return;
    }
    // The steps between are nobody's news, this box's included.
    const QSignalBlocker quiet(this);
    // First an entry, then the text: a QComboBox that loses its placeholder
    // text with no entry current makes its first one current.
    setCurrentIndex(qMax(m_entry, 0));
    setPlaceholderText(m_text);
    setCurrentIndex(m_entry);
}

void ListChoiceComboBox::listChose(const QModelIndex &entry)
{
    // QComboBox has made it current, or is about to: either way the box is
    // put back, and what the choice makes it show is the owner's to say.
    emit chosenInList(entry.row());
}

void ListChoiceComboBox::keyPressEvent(QKeyEvent *event)
{
    // The keys with which QComboBox goes to another entry: the six that
    // move, and a character typed, which it searches the entries for.
    bool opens = false;
    switch (event->key()) {
    case Qt::Key_Up:
    case Qt::Key_Down:
    case Qt::Key_PageUp:
    case Qt::Key_PageDown:
    case Qt::Key_Home:
    case Qt::Key_End:
        opens = true;
        break;
    default: {
        const QString text = event->text();
        opens = !text.isEmpty() && text.front().isPrint()
                && !(event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier));
        break;
    }
    }
    if (!opens) {
        FittedComboBox::keyPressEvent(event);
        return;
    }
    if (!view()->isVisible()) {
        showPopup();
    }
    event->accept();
}
