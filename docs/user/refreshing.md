# Refreshing

Acquisition shows what it fetched last. A *refresh* asks Path of Exile for
your stash tabs and characters again. Nothing is fetched until you ask: after
a login the window shows the items stored from the last session, and after a
first login it is empty until you refresh. The one exception is **Auto refresh
checked tabs**: if you left it ticked, its timer starts again with each login
and refreshes without being asked.

## Refreshing items

The **Tabs** menu:

| Item | What it does |
|---|---|
| Fetch tabs list | Downloads the list of stash tabs and characters only, without their contents |
| Refresh checked tabs | Downloads the tabs and characters whose [check box](searching.md#refresh-check-boxes) in the item list is ticked |
| Refresh all tabs | Downloads everything |
| Auto refresh checked tabs | Checkable, and off until you tick it; repeats *Refresh checked tabs* on a timer, silently skipping a turn while a refresh is running or items are still loading |
| Auto refresh interval... | Sets that timer in minutes, from 1 to 1440 (a day); it is 30 until you change it, and the box opens on the current value |
| Get map stashes / Get unique stashes | Checkable; also download the sub-tabs of Map and Unique stash tabs |

Right-click one or more tabs in the item list and choose **Refresh Selected** to
update just those. Refresh Selected on a folder updates the ticked tabs shown
under it in the current search.

A session of Path of Exile 2 has characters only, so its **Tabs** menu has
neither **Get map stashes** nor **Get unique stashes** (see
[Path of Exile 2](getting-started.md#path-of-exile-2)).

### What a refresh fetches besides what you asked

- **Tabs with a price.** A tab that has a price, or holds a priced item,
  counts as ticked in **Refresh checked tabs** whatever its check box says, so
  that its prices stay current (see
  [Tabs that are always refreshed](pricing.md#tabs-that-are-always-refreshed)).
- **Folders.** During **Refresh checked tabs** Acquisition also requests a
  folder itself, whenever at least one of the folder's tabs is ticked.
- **Map and Unique sub-tabs.** With **Get map stashes** or **Get unique
  stashes** off, refreshing a Map or Unique stash tab keeps the sub-tabs of it
  that Acquisition had saved, as they were when last downloaded. To update
  their items, turn the option on before you refresh; that takes one request
  for each sub-tab, which can take hours for a large tab. A sub-tab that is
  gone from the game is removed either way.

### One refresh at a time

Acquisition runs one refresh at a time. While one is running, **Fetch tabs
list**, **Refresh checked tabs**, **Refresh all tabs** and **Refresh Selected**
are greyed out, until it has ended or failed. A refresh you start while
Acquisition is still loading the stored items after login is not lost: a
message says *This items worker is still initializing, but an update request
has been queued.*, and the refresh starts when the load has ended.

The refresh replaces the items in the window tab by tab as downloads finish.

### What the status bar says

The status bar begins with what Acquisition is doing, *Initializing*, *Busy*
or *Ready*, and goes on with the detail: *Busy: Received 3/12 stash
tabs and 1/2 character locations* while a refresh runs, *Ready: Received 12
stash tabs* when it has ended.

A refresh that would download nothing does not start. The status bar says why,
and an [automatic shop update](forum-shop.md#publishing) does not run:

| Status bar | When |
|---|---|
| *Nothing refreshed: no tab is checked for refresh* | **Refresh checked tabs**, or the timer, with no tab ticked |
| *Nothing refreshed: the selected tabs are no longer listed* | **Refresh Selected** on tabs the game no longer lists. Refresh all tabs or fetch the tabs list to update the list |
| *Nothing refreshed: no tabs are known yet; refresh all tabs first* | **Refresh checked tabs** before any tab is known |

If a refresh fails, the status bar reads *Update failed:* followed by the
reason. The tabs that arrived before the failure keep their new contents.

| Reason | Meaning |
|---|---|
| *the server did not answer in time* | Path of Exile did not answer a request within its time limit |
| *network error (...)* | The connection failed; the name in brackets is the network library's |
| *the server answered HTTP 503*, or another number | Path of Exile answered with an error |
| *Path of Exile rejected the login (HTTP 401)* | The login had expired or was withdrawn; Acquisition renews it by itself (see [While you are logged in](settings-and-troubleshooting.md#while-you-are-logged-in)) |
| *rate limited by the server* | Path of Exile refused the request as one too many: see [Rate limiting](#rate-limiting) |
| *the server's reply could not be read*, *the server's rate-limit headers could not be read* | Path of Exile answered in a form this version does not understand; the log has the detail |
| *an internal error occurred; see the log* | A defect in Acquisition; please [report it](settings-and-troubleshooting.md#getting-help) with the log |

## Rate limiting

The Path of Exile API limits how fast Acquisition may fetch. Acquisition reads the
limits the API sends back and paces itself, so a large account simply takes a
while. Nothing here needs configuring; it exists so you can see why a refresh
is paused.

The status bar button reads **Rate Limit Status** normally, or *Rate limited
for N seconds*, in bold red, while a wait of a second or more is under way,
and returns to **Rate Limit Status** when the wait ends or the refresh is
stopped. Clicking it opens the **Rate Limit Status Window**. It lists each
policy and its rules with their queue, hits against the limit, period, timeout
and status, and under the table says *Paused for N seconds due to* the policy
that asks for the wait, and *Not rate limited* once a wait has ended. Before
the first wait of a run it says *Rate limit status: UNKNOWN*.

Other tools on the same account share these limits. When the API reports a
full limit, whoever filled it, Acquisition waits one full period from that
report before it sends another request. A request that gets no answer counts
as used, because the server may have counted it. So after a lost connection
the next request can have to wait, for the list of characters up to almost 5
minutes.

## From a script or an AI agent

[Local control](local-control.md) can start a refresh and follow it: its tools
`refresh` and `menu` do what **Refresh Selected** and the first three entries
of the **Tabs** menu do, `check` ticks and clears the check boxes, and `status` says
whether a refresh is running and how the last one ended.
