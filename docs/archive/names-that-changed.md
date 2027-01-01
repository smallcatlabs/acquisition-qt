# Names that changed

Status: a record. For a reader who meets an old name where nothing can be
rewritten: an issue, a pull request, a commit message, a recorded output.
The documents of this repository name classes and functions as the code
does now, so nothing here is needed to read them.

## Every function became camelCase (#1030)

The first letter of a function's name was lowered:
`RefreshWorker::FinishUpdate` is `RefreshWorker::finishUpdate`. A snake_case
function became camelCase: `Item::text_mods` is `Item::textMods`. These
eleven are the names that rule does not give:

| Old name | New name | File |
|---|---|---|
| `BuyoutManager::Import` | `BuyoutManager::importBuyouts` | `src/buyoutmanager.h` |
| `CurrencyTable::Default` | `CurrencyTable::defaultTable` | `src/currency.h` |
| `Item::DPS` | `Item::dps` | `src/item.h` |
| `Item::sockets_cnt` | `Item::socketCount` | `src/item.h` |
| `Item::links_cnt` | `Item::linkCount` | `src/item.h` |
| `OAuthUrlOf` | `oauthUrlOf` | `src/poe/poe_utils.cpp` |
| `CurrencyDialog::Update` | `CurrencyDialog::updateValues` | `src/ui/currencydialog.h` |
| `CopyForPathOfBuilding` | `copyItemForPathOfBuilding` | `src/ui/itemdetailspanel.h` |
| `MainWindow::OnShowPOESESSID` | `MainWindow::onShowPoesessid` | `src/ui/mainwindow.h` |
| `Result` | `resultMessage` | `src/util/mcpprotocol.cpp` |
| `to_qstring` | `toQString` | `src/util/spdlog_qt.h` |

Two data members of `Item` followed their getters: `m_links_cnt` is
`m_link_count`, and `m_sockets_cnt` is `m_socket_count`. No other variable,
data member or field was renamed.

## Earlier renames

| Old name | New name | File |
|---|---|---|
| `ItemsManagerWorker` | `RefreshWorker` | `src/refreshworker.*` |
| `RateLimitManager` | `PolicyPump` | `src/ratelimit/policypump.*`, `tests/tst_policypump.cpp` |
| `ItemsManager::PropagateTabBuyouts` | `ItemsManager::recomputeRefreshLocks` | `src/itemsmanager.*` |

A file, a test suite or a log prefix named after a class changed with it.

The third row is more than a rename. `PropagateTabBuyouts` copied a tab's
price onto the tab's items and recomputed the refresh locks. The copying
was taken out, and what was left was named for what it still does.

## What the older documents still have

The frozen specs, the other design documents, the findings register and
this directory were given the new names with #1030. Three things in them
are as they were written:

- A file or a suite cited under its old name, often with a line number of
  that day: `itemsmanagerworker.cpp:451`, `ratelimitmanager.cpp`,
  `tst_ratelimitmanager`. The table above says where the code is now.
- A function named by one ordinary word with nothing to qualify it
  (`Update`, `Seed`). A capitalized word alone was left wherever it could be
  English.
- `network-redesign-reviews.md`, where it says when the name of
  `RateLimitManager` would be chosen.
- `PropagateTabBuyouts`, wherever a sentence says what it did: the
  function that copied a tab's price is gone, and the name of the one
  that is left would make those sentences say what was never true of it.
