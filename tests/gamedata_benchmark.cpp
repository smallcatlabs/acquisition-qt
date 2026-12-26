// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

// What reading the game data costs at start (#551): the time RePoE spends
// between the last file's arrival and the login dialog's game data, which
// is RePoE::FinishUpdate reading the files from disk and GameData::Build
// parsing them, on the main thread. Since #551 that includes mods.min.json,
// 23 MB.
//
// Not a test, and not part of the default build (--target
// gamedata_benchmark): run by hand in a Release build, on a directory of the
// RePoE files laid out as the application keeps them: a download of the files
// made for the purpose, or the `repoe` directory of a temporary data
// directory the application was started on with --data-dir. Never the real
// data directory (AGENTS.md).
//
//   ./gamedata_benchmark <repoe-dir>
//   ./gamedata_benchmark <repoe-dir> --runs 9
//
// It reads and builds twice over: with the four files the application read
// before #551, then with the mods too, so the difference is what the mods cost.
// The first is this build without the mods file, not the build of before
// #551. The two differ in one thing: each base item's domain is now read and
// kept, a short string for each entry. Nothing else of the affixes is built
// without the mods: no table, and no index of the stat translations, which
// the sides do not read.
// Each is the median of the runs; a run reads every file again, from the
// page cache after the first. The peak memory (ru_maxrss) is the process's
// after each of the two, in that order, so the second less the first is the
// most the mods add while they are parsed. That is not what they keep, since
// the parsed file is dropped when Build returns: what a built game data
// holds is the heap in use while one is alive, less the heap before, which
// is printed where the C library counts it (glibc).

#include <QByteArray>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>

#include <sys/resource.h>

// mallinfo2 is glibc's, from 2.33. The version is asked only where glibc is:
// elsewhere (macOS) __GLIBC_PREREQ is not a macro, and a condition that
// names it does not preprocess, whatever stands before it. The Qt headers
// above have included a C library header, which is what defines __GLIBC__.
#ifdef __GLIBC__
#if __GLIBC_PREREQ(2, 33)
#define ACQ_BENCHMARK_HAS_MALLINFO2
#include <malloc.h>
#endif
#endif

#include <algorithm>
#include <cstdio>
#include <memory>
#include <optional>
#include <vector>

#include "affixtable.h"
#include "gamedata.h"

namespace {

    QByteArray readFile(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            qFatal("cannot read %s", qPrintable(path));
        }
        return file.readAll();
    }

    double toMs(qint64 nanoseconds)
    {
        return static_cast<double>(nanoseconds) / 1e6;
    }

    qint64 median(std::vector<qint64> values)
    {
        std::ranges::sort(values);
        return values[values.size() / 2];
    }

    // The process's peak resident size so far, in megabytes. ru_maxrss is
    // kilobytes on Linux and bytes on macOS.
    double peakMegabytes()
    {
        struct rusage usage{};
        getrusage(RUSAGE_SELF, &usage);
#ifdef __APPLE__
        return static_cast<double>(usage.ru_maxrss) / (1024.0 * 1024.0);
#else
        return static_cast<double>(usage.ru_maxrss) / 1024.0;
#endif
    }

    // The heap in use, in megabytes: what malloc has handed out and not
    // got back, in its arenas and in mappings of its own. Nothing where the
    // C library does not say.
    std::optional<double> heapMegabytes()
    {
#ifdef ACQ_BENCHMARK_HAS_MALLINFO2
        const struct mallinfo2 info = mallinfo2();
        return static_cast<double>(info.uordblks + info.hblkhd) / (1024.0 * 1024.0);
#else
        return std::nullopt;
#endif
    }

    struct Timing
    {
        std::vector<qint64> read;
        std::vector<qint64> build;
        std::vector<qint64> total;
    };

    // Read the files as RePoE::FinishUpdate does, and build.
    std::shared_ptr<const GameData> readAndBuild(const QDir &dir, bool with_mods, Timing &timing)
    {
        QElapsedTimer clock;
        clock.start();
        GameDataFiles files{
            .item_classes = readFile(dir.filePath("item_classes.min.json")),
            .base_items = readFile(dir.filePath("base_items.min.json")),
            .stat_translations = {readFile(dir.filePath("stat_translations.min.json")),
                                  readFile(dir.filePath("stat_translations/necropolis.min.json"))},
        };
        if (with_mods) {
            files.mods = readFile(dir.filePath("mods.min.json"));
        }
        const qint64 read = clock.nsecsElapsed();
        auto data = GameData::Build(files);
        const qint64 total = clock.nsecsElapsed();
        timing.read.push_back(read);
        timing.build.push_back(total - read);
        timing.total.push_back(total);
        return data;
    }

    void report(const char *name, const Timing &timing)
    {
        std::printf("  %-34s read %8.1f ms   build %8.1f ms   total %8.1f ms\n",
                    name,
                    toMs(median(timing.read)),
                    toMs(median(timing.build)),
                    toMs(median(timing.total)));
    }

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCommandLineParser parser;
    parser.addPositionalArgument("repoe-dir", "A directory of the RePoE files.");
    const QCommandLineOption runs_option("runs", "How many times each is read and built.", "n", "5");
    parser.addOption(runs_option);
    parser.addHelpOption();
    parser.process(app);
    if (parser.positionalArguments().size() != 1) {
        std::fprintf(stderr, "usage: gamedata_benchmark <repoe-dir> [--runs <n>]\n");
        return 2;
    }
    const QDir dir(parser.positionalArguments().first());
    const int runs = std::max(1, parser.value(runs_option).toInt());

    const double peak_at_start = peakMegabytes();
    const std::optional<double> heap_at_start = heapMegabytes();

    Timing without;
    std::shared_ptr<const GameData> data;
    for (int run = 0; run < runs; ++run) {
        // Its error names the file left out, and is not printed.
        data.reset();
        data = readAndBuild(dir, false, without);
    }
    const double peak_without = peakMegabytes();
    const std::optional<double> heap_without = heapMegabytes();

    Timing with;
    AffixSide side = AffixSide::Undecided;
    for (int run = 0; run < runs; ++run) {
        data.reset();
        data = readAndBuild(dir, true, with);
        for (const QString &error : data->errors()) {
            std::fprintf(stderr, "%s\n", qPrintable(error));
        }
        if (!data->errors().isEmpty()) {
            return 1;
        }
        // One lookup, printed below. With the whole game data Intelligence
        // on a ring is a suffix; an excerpt may not know the ring, and no
        // side is an answer like any other.
        side = data->SideOf(data->ClassOf("Gold Ring", std::nullopt, std::nullopt),
                            "+21 to Intelligence");
    }
    const double peak_with = peakMegabytes();
    const std::optional<double> heap_with = heapMegabytes();

    std::printf("game data version %s, %d run(s) each, medians, Qt %s\n",
                readFile(dir.filePath("version.txt")).trimmed().constData(),
                runs,
                qVersion());
    std::printf("  mods.min.json is %.1f MB\n",
                static_cast<double>(QFileInfo(dir.filePath("mods.min.json")).size()) / 1e6);
    std::printf("  \"+21 to Intelligence\" on a Gold Ring: %s\n",
                side == AffixSide::Prefix   ? "prefix"
                : side == AffixSide::Suffix ? "suffix"
                                            : "no side");
    report("the four files, no mods", without);
    report("the four files and the mods", with);
    std::printf("  %-34s %8.1f ms\n",
                "the mods add",
                toMs(median(with.total)) - toMs(median(without.total)));
    std::printf("  peak memory (ru_maxrss): %.0f MB at start, %.0f MB after the four files, "
                "%.0f MB after the mods too\n",
                peak_at_start,
                peak_without,
                peak_with);
    if (heap_at_start && heap_without && heap_with) {
        std::printf("  a built game data holds: %.1f MB of the four files, %.1f MB with the mods\n",
                    *heap_without - *heap_at_start,
                    *heap_with - *heap_at_start);
    }
    return 0;
}
