# Security

## Supported versions

I support the latest release only. Fixes ship in the next release; I
do not backport them. If you run an older one, update before you
report.

## What I protect

- **Your sign-in.** Acquisition keeps it in its data directory, which
  the [user guide](docs/user/getting-started.md#where-your-data-lives)
  describes. A flaw that lets it leave that directory (in the log, a
  crash report, a forum post or any request to anyone but Grinding Gear
  Games) is the report I most want, and so is one that exposes your
  POESESSID.
- **The project's relationship with GGG**: its OAuth registration and
  its standing under their rate limits.

## Reporting a vulnerability

Report it privately, through GitHub's private vulnerability reporting
on this repository: the **Security** tab, then **Report a
vulnerability**. Please do not open a public issue for it.
