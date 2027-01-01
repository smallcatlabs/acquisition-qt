// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2020 testpushpleaseignore <elnino2k10@gmail.com>

#include "influence.h"

#include <QIcon>
#include <QImage>
#include <QPainter>

QString influenceSymbolPath(Item::INFLUENCE_TYPES influence)
{
    switch (influence) {
    case Item::SHAPER:
        return QStringLiteral("art:symbols/ShaperSymbol.png");
    case Item::ELDER:
        return QStringLiteral("art:symbols/ElderSymbol.png");
    case Item::CRUSADER:
        return QStringLiteral("art:symbols/CrusaderSymbol.png");
    case Item::REDEEMER:
        return QStringLiteral("art:symbols/RedeemerSymbol.png");
    case Item::HUNTER:
        return QStringLiteral("art:symbols/HunterSymbol.png");
    case Item::WARLORD:
        return QStringLiteral("art:symbols/WarlordSymbol.png");
    case Item::SYNTHESISED:
        return QStringLiteral("art:symbols/SynthesisedSymbol.png");
    case Item::FRACTURED:
        return QStringLiteral("art:symbols/FracturedSymbol.png");
    case Item::SEARING_EXARCH:
        return QStringLiteral("art:symbols/SearingExarchSymbol.png");
    case Item::EATER_OF_WORLDS:
        return QStringLiteral("art:symbols/EaterOfWorldsSymbol.png");
    case Item::NONE:
        break;
    }
    return {};
}

QIcon combineInflunceIcons(const QIcon &leftIcon, const QIcon &rightIcon)
{
    const int width = 54;
    const int height = 27;

    QPixmap layered(width, height);
    layered.fill(Qt::transparent);
    QPainter layered_painter(&layered);

    layered_painter.drawPixmap(0, 0, leftIcon.pixmap(27, 27));
    layered_painter.drawPixmap(27, 0, rightIcon.pixmap(27, 27));

    return QIcon(layered);
}
