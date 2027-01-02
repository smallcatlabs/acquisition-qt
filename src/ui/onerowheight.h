// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2027 Tom Holz

#pragma once

class QTreeView;

// Gives the rows of `tree` one height, and tells the tree so.
//
// A tree that scrolls by pixel, as every tree does under the macOS style,
// needs the height of all its rows to place its scroll bar. Unless it knows
// them to be one height it asks every cell of every row after each change:
// 1.3 s for a filter, a sort or a refresh reply over 36,000 rows. Told so, it
// measures its first row.
//
// The rows are not one height by themselves. A tab's cell has a check box, an
// item's has room for an icon, and the row above the items of By Item has
// neither. The tree also measures its first row over the columns from the
// first in view to the last only. So every cell is made to ask for at least
// what the tallest kind of cell asks. No row is cut, whichever row is first
// and whichever columns are in view.
void giveRowsOneHeight(QTreeView &tree);
