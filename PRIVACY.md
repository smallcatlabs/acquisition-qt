# Acquisition privacy policy

Acquisition runs on your computer and keeps your data there. Its developer runs no server that it talks to. This page says everything Acquisition sends over the network, to whom, and how to stop it.

## Crash reports, sent with Sentry.io

On until you switch it off.

What is sent:

- When Acquisition crashes: where in the program it crashed, with a small part of the program's memory at that moment, the version of Acquisition and of the Qt library, and the name and version of your operating system and the kind of processor. Acquisition adds nothing else to a report: not your account, your items, your prices, your login or your log. Two things can still carry something of yours. Memory at a crash can hold pieces of what the program was working on then, such as the name of an item or of an account. And the report lists the program files that were loaded, with the folders they lie in, which can include your user name on the computer.
- At every start: that Acquisition started, for how long it ran and whether it ended in a crash, with its version. This shows how often a version crashes.
- With both: a random number that Sentry's software makes up for this installation, so that the reports of one installation can be told from those of another. It is kept in the folder sentry-native-db of Acquisition's data directory and says nothing of who you are. Delete the folder and a new number is made.

Who gets it: Sentry (Functional Software, Inc., https://sentry.io), on its servers in the United States, for the developer of Acquisition to read. Like any server, Sentry sees the Internet address a report comes from. Sentry's own privacy policy is at https://sentry.io/privacy/.

How to switch it off:

- On Windows, clear "Report crashes with Sentry.io" when you install Acquisition.
- In Acquisition, on the login window: tick "Show Advanced Options" and clear "Report crashes with Sentry.io".
- From a command line: acquisition --report-crashes off

The choice takes effect at the next start. While it is off the crash reporter is not started and nothing is sent to Sentry. What the crash reporter kept, a report that was waiting to be sent and its random number, lies in the folder sentry-native-db of Acquisition's data directory, which you may delete.

## What Acquisition asks other servers for, to do its work

None of this can be switched off, because it is what the program is for. It is sent to the server named and to nobody else.

- Path of Exile (Grinding Gear Games, pathofexile.com). You log in through your browser on Path of Exile's own page, and Acquisition gets a token that lets it read your account's name, leagues, stash tabs and characters. It asks for those when you refresh. If you set up a forum shop, it posts your shop to the threads you name, with the POESESSID cookie you gave it. It downloads the pictures of your items. Every request names Acquisition and its version, as Grinding Gear Games asks of applications.
- GitHub (github.com). At the start and once a day Acquisition asks for the list of its own releases, to tell you of a new version. After a login it asks for the game data it reads items with, which is kept on GitHub Pages (repoe-fork.github.io). Neither request says anything about you.
- ggpk.exposed, only when you choose "Settings > Download Path of Exile artwork": Acquisition asks this community service for the game's artwork of item tooltips. The requests say nothing about you.
- Imgur (imgur.com), only when you click "Upload to imgur" on an item: the picture of that item's tooltip is uploaded there.

Each of these servers sees the Internet address the request comes from, and has a privacy policy of its own.

Links that Acquisition opens, such as a search on the trade site, open in your browser, which is then the one that talks to that site.

## What stays on your computer

- Your items, prices, searches and settings, your login token and your POESESSID: in Acquisition's data directory.
- The log, log.txt in that directory. It is never sent anywhere. It does not hold your login token or your POESESSID.
- Local control ("Settings > Allow local control", off until you tick it) answers only programs that run as you on this computer, and opens no network port. What such a program does with an answer is its own affair: an AI agent sends what it reads to its provider.

## Questions and changes

Ask at https://github.com/smallcatlabs/acquisition-qt/issues. This policy is a file of Acquisition's source, PRIVACY.md, and its history there shows every change to it.
