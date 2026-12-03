// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz

#include <QTest>

#include <string>

#include <spdlog/spdlog.h>

#include "logcapture.h"
#include "testsuite.h"

// LogCapture (logcapture.h): what a test sees of the application's log, and
// what it leaves behind in spdlog when it goes.
class LogCaptureTest : public QObject
{
    Q_OBJECT

private slots:
    void linesAtTheFloorAndAboveAreCapturedWithTheirLevel();
    void takeGivesTheLinesSinceTheLastTake();
    void theObserverIsCalledBeforeTheLogCallReturns();
    void aCaptureEndsWithThePreviousLoggerBackAndItsOwnGone();
    void capturesNest();
};

void LogCaptureTest::linesAtTheFloorAndAboveAreCapturedWithTheirLevel()
{
    const LogCapture capture(spdlog::level::warn);
    spdlog::trace("a trace line");
    spdlog::debug("a debug line");
    spdlog::info("an info line");
    spdlog::warn("a warning about {}", 3);
    spdlog::error("an error");
    spdlog::critical("a critical line");

    QCOMPARE(LogCapture::withLevels(capture.lines()),
             (QStringList{"[warning] a warning about 3",
                          "[error] an error",
                          "[critical] a critical line"}));
    QCOMPARE(int(capture.lines().front().level), int(spdlog::level::warn));
    QCOMPARE(capture.lines().front().text, QString("a warning about 3"));

    // Without a floor, every level.
    const LogCapture everything;
    spdlog::trace("a trace line");
    spdlog::info("an info line");
    QCOMPARE(LogCapture::withLevels(everything.lines()),
             (QStringList{"[trace] a trace line", "[info] an info line"}));
}

void LogCaptureTest::takeGivesTheLinesSinceTheLastTake()
{
    LogCapture capture;
    QVERIFY(capture.take().empty());
    spdlog::info("one");
    spdlog::info("two");
    QCOMPARE(LogCapture::withLevels(capture.take()), (QStringList{"[info] one", "[info] two"}));
    QVERIFY(capture.take().empty());
    spdlog::warn("three");
    QCOMPARE(LogCapture::withLevels(capture.take()), (QStringList{"[warning] three"}));
    // lines() still holds them all.
    QCOMPARE(LogCapture::withLevels(capture.lines()),
             (QStringList{"[info] one", "[info] two", "[warning] three"}));
}

void LogCaptureTest::theObserverIsCalledBeforeTheLogCallReturns()
{
    int step = 0;
    QStringList seen;
    const LogCapture capture(spdlog::level::warn, [&step, &seen](const LogCapture::Line &line) {
        seen << QString("at step %1: %2").arg(step).arg(line.withLevel());
    });
    step = 1;
    spdlog::warn("first");
    step = 2;
    spdlog::info("below the floor");
    spdlog::error("second");
    step = 3;

    QCOMPARE(seen, (QStringList{"at step 1: [warning] first", "at step 2: [error] second"}));
    QCOMPARE(LogCapture::withLevels(capture.lines()),
             (QStringList{"[warning] first", "[error] second"}));
}

// spdlog keeps a logger that was the default one registered under its name
// after another takes its place. A capture that left its logger there would
// leave one more for every capture made, each holding a sink that writes to
// an object that is gone.
void LogCaptureTest::aCaptureEndsWithThePreviousLoggerBackAndItsOwnGone()
{
    const auto previous = spdlog::default_logger();
    QVERIFY(previous);
    const auto sinks = previous->sinks();
    std::string name;
    {
        const LogCapture capture;
        QVERIFY(spdlog::default_logger() != previous);
        name = spdlog::default_logger()->name();
        QVERIFY(spdlog::get(name) == spdlog::default_logger());
    }
    QVERIFY(spdlog::default_logger() == previous);
    QVERIFY2(spdlog::get(name) == nullptr, name.c_str());
    // F42: the logger it stood in for has the sinks it had.
    QVERIFY(previous->sinks() == sinks);
}

void LogCaptureTest::capturesNest()
{
    const auto previous = spdlog::default_logger();
    std::string outer_name;
    std::string inner_name;
    {
        const LogCapture outer;
        outer_name = spdlog::default_logger()->name();
        spdlog::info("to the outer capture");
        {
            const LogCapture inner;
            inner_name = spdlog::default_logger()->name();
            QVERIFY(inner_name != outer_name);
            spdlog::info("to the inner capture");
            QCOMPARE(LogCapture::withLevels(inner.lines()),
                     (QStringList{"[info] to the inner capture"}));
        }
        // The outer capture is the default logger again, and still registered.
        QCOMPARE(spdlog::default_logger()->name(), outer_name);
        QVERIFY(spdlog::get(outer_name) == spdlog::default_logger());
        QVERIFY2(spdlog::get(inner_name) == nullptr, inner_name.c_str());
        spdlog::info("to the outer capture again");
        QCOMPARE(LogCapture::withLevels(outer.lines()),
                 (QStringList{"[info] to the outer capture", "[info] to the outer capture again"}));
    }
    QVERIFY(spdlog::default_logger() == previous);
    QVERIFY2(spdlog::get(outer_name) == nullptr, outer_name.c_str());
}

ACQ_TEST_GUILESS_MAIN(LogCaptureTest)
#include "tst_logcapture.moc"
