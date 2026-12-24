// SPDX-License-Identifier: GPL-3.0-or-later

// The scenario runner (docs/design/scenario-harness.md): one compiled
// interpreter for scenarios written as text files. It reads a file, hands
// each line to the driver (appdriver.h), which does it on the real
// Application, and compares what a checkpoint shows with what the file
// expects. A prototype, beside the suites it could come to replace.
//
//   acq_tests scenario <file.scenario> [--trace[=<directory>]] [--update]
//   acq_tests scenario <directory>     runs each file of it, a process each
//
// A file is read a line at a time. A line does something (`select Viper
// Suit`), or is a checkpoint (`check tree`) followed by the lines it expects,
// each after a `|`. Lines that begin with `#` are comments. tests/scenarios
// has the files and README.md there the words.
//
// A plain run prints one line, PASS or FAIL, and for a failure the line of
// the file and the first lines that differ. --trace (or ACQ_SCENARIO_TRACE)
// prints every step with what the window shows after it, every request and
// every line logged, and saves a picture of the window after each step when
// a directory is named. --update (or ACQ_UPDATE_GOLDEN, as for tst_golden)
// rewrites the expected lines of the file with what is shown now.
//
// One file per process, as for every scenario that builds a session
// (appfixture.h says why): the runner refuses more than one.

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QTest>

#include <cstdio>

#include "appdriver.h"
#include "testsuite.h"
#include "transcriptchanges.h"

namespace {

    struct Options
    {
        bool trace = false;
        QString trace_dir; // pictures go here, when named
        bool update = false;
        // For the process that goes on after a `restart`: the line to go on
        // from, counted in lines that do something, and the data directory
        // the process before it left.
        qsizetype from = 0;
        QString data;
        // To start that process: this one's suite name and flags.
        QString suite;
        QStringList flags;
    };

    // One line of the file that does something: where it is, and for a
    // checkpoint the lines the file expects.
    struct Step
    {
        qsizetype line = 0; // counted from 0
        QString text;
        bool check = false;
        QStringList expected = {};
        QStringList shown = {}; // what an update writes in their place
    };

    // The lines that differ, the file's as "-" and the window's as "+".
    QString difference(const QStringList &expected, const QStringList &shown)
    {
        QStringList changes = viewTranscriptChanges(expected, shown, {});
        const qsizetype count = changes.size();
        if (count > 12) {
            changes = changes.first(12);
            changes << QString("... and %1 more lines").arg(count - 12);
        }
        return "(- the file, + now)\n" + changes.join('\n');
    }

    class Scenario
    {
    public:
        Scenario(const QString &path, const Options &options)
            : m_path(path)
            , m_options(options)
        {}

        // Runs the file. Empty when it passed; otherwise what to print.
        QString run()
        {
            QFile file(m_path);
            if (!file.open(QIODevice::ReadOnly)) {
                return "cannot read " + m_path;
            }
            m_lines = QString::fromUtf8(file.readAll()).split('\n');
            file.close();
            for (qsizetype i = 0; i < m_lines.size(); ++i) {
                const QString text = m_lines[i].trimmed();
                if (text.startsWith('|')) {
                    if (m_steps.empty() || !m_steps.back().check) {
                        return at(i, text, "expected lines follow a check");
                    }
                    m_steps.back().expected << text.mid(text.startsWith("| ") ? 2 : 1);
                } else if (!text.isEmpty() && !text.startsWith('#')) {
                    m_steps.push_back(
                        {.line = i, .text = text, .check = (text.section(' ', 0, 0) == "check")});
                }
            }
            for (Step &step : m_steps) {
                step.shown = step.expected;
            }

            // After a `restart`, the driver starts over what the process
            // before this one left, and is told what that process ran.
            AppDriver driver({.handed_on = m_options.data,
                              .said = m_options.trace ? &Scenario::printLog : nullptr});
            const qsizetype from = std::min(m_options.from, qsizetype(m_steps.size()));
            for (qsizetype i = 0; i < from; ++i) {
                driver.before(m_steps[i].text);
            }
            for (qsizetype i = from; i < qsizetype(m_steps.size()); ++i) {
                Step &step = m_steps[i];
                if (m_options.trace) {
                    std::fprintf(stderr,
                                 "%4lld  %s\n",
                                 qlonglong(step.line + 1),
                                 qPrintable(step.text));
                }
                const AppDriver::Answer answer = driver.line(step.text);
                QString problem = answer.problem;
                if (problem.isEmpty() && step.check) {
                    // What varies from run to run is shown in a trace and
                    // expected by no file.
                    step.shown = answer.varies ? QStringList() : *answer.shown;
                    if (answer.varies && !step.expected.isEmpty() && !m_options.update) {
                        problem = "what this shows is not the same at every run: a file "
                                  "cannot expect it";
                    } else if (!m_options.update && (step.shown != step.expected)) {
                        problem = difference(step.expected, step.shown);
                    }
                }
                if (m_options.trace) {
                    trace(driver, step);
                }
                if (!answer.handed_on.isEmpty()) {
                    if (problem.isEmpty()) {
                        problem = restart(i, answer.handed_on);
                    }
                    // If no new process took it.
                    QDir(answer.handed_on).removeRecursively();
                    if (m_handed_on) {
                        return {};
                    }
                }
                if (!problem.isEmpty()) {
                    return at(step.line, step.text, problem);
                }
            }
            const QString problem = driver.end().problem;
            if (!problem.isEmpty()) {
                return at(m_lines.size() - 1, "the end", problem);
            }
            return m_options.update ? rewrite() : QString();
        }

        // The verdict of the process that went on after a `restart`, which
        // has printed it.
        std::optional<int> handedOn() const { return m_handed_on; }

    private:
        QString at(qsizetype line, const QString &text, const QString &problem) const
        {
            return QString("%1:%2: %3\n%4").arg(m_path).arg(line + 1).arg(text, problem);
        }

        // `restart`: a process holds one session, so this one's part ends
        // here, and a new one goes on with the file over the data directory
        // the driver left.
        QString restart(qsizetype index, const QString &data)
        {
            const QString problem = m_options.update ? rewrite() : QString();
            if (problem.isEmpty()) {
                m_handed_on = QProcess::execute(QCoreApplication::applicationFilePath(),
                                                QStringList{m_options.suite,
                                                            m_path,
                                                            QString("--from=%1").arg(index + 1),
                                                            "--data=" + data}
                                                    + m_options.flags);
            }
            return problem;
        }

        // --- the other modes ---

        static void printLog(const QString &line)
        {
            std::fprintf(stderr, "      log: %s\n", qPrintable(line));
        }

        // After one line: every request it made, and the status bar and the
        // tree where the line changed them; and a picture, where a directory
        // was named for them.
        void trace(AppDriver &driver, const Step &step) const
        {
            for (const QString &line : driver.news()) {
                std::fprintf(stderr, "      %s\n", qPrintable(line));
            }
            const QImage picture = m_options.trace_dir.isEmpty() ? QImage() : driver.picture();
            if (!picture.isNull()) {
                QString name = QString("%1-%2").arg(step.line + 1, 3, 10, QChar('0')).arg(step.text);
                name.replace(QRegularExpression("[^A-Za-z0-9_.-]"), "_");
                // A directory for each file, so that a run of many files
                // (ACQ_SCENARIO_TRACE under ctest) keeps them apart.
                const QDir pictures(
                    QDir(m_options.trace_dir).filePath(QFileInfo(m_path).completeBaseName()));
                QDir().mkpath(pictures.path());
                picture.save(pictures.filePath(name.first(qMin(name.size(), 60)) + ".png"));
            }
        }

        // The file again, with what each checkpoint showed in place of what
        // it expected.
        QString rewrite() const
        {
            QStringList lines;
            auto step = m_steps.begin();
            for (qsizetype i = 0; i < m_lines.size(); ++i) {
                if (m_lines[i].trimmed().startsWith('|')) {
                    continue;
                }
                lines << m_lines[i];
                if ((step != m_steps.end()) && (step->line == i)) {
                    for (const QString &shown : step->shown) {
                        lines << QString("  | " + shown).trimmed().prepend("  ");
                    }
                    ++step;
                }
            }
            if (lines == m_lines) {
                return {};
            }
            QFile file(m_path);
            if (!file.open(QIODevice::WriteOnly) || (file.write(lines.join('\n').toUtf8()) < 0)) {
                return "cannot write " + m_path;
            }
            std::fprintf(stderr, "rewritten: %s\n", qPrintable(m_path));
            return {};
        }

        const QString m_path;
        const Options m_options;
        QStringList m_lines;
        std::vector<Step> m_steps;
        std::optional<int> m_handed_on;
    };

    int scenarioMain(const char *name, int argc, char **argv)
    {
        QTEST_MAIN_SETUP()
        QCoreApplication::setApplicationName(QString::fromUtf8(name));
        QTEST_SET_MAIN_SOURCE_PATH

        Options options;
        QString target;
        QStringList flags;
        const QString trace = qEnvironmentVariable("ACQ_SCENARIO_TRACE");
        for (const QString &argument :
             QCoreApplication::arguments().mid(1)
                 + QStringList{trace.isEmpty() ? QString() : "--trace=" + trace,
                               qEnvironmentVariableIsEmpty("ACQ_UPDATE_GOLDEN") ? QString()
                                                                                : "--update"}) {
            if (argument == "--update") {
                options.update = true;
            } else if (argument.startsWith("--from=") || argument.startsWith("--data=")) {
                if (argument.startsWith("--from=")) {
                    options.from = argument.mid(7).toLongLong();
                } else {
                    options.data = argument.mid(7);
                }
                continue;
            } else if (argument.startsWith("--trace")) {
                options.trace = true;
                const QString value = argument.section('=', 1);
                options.trace_dir = (value == "1") ? QString() : value;
            } else {
                target = argument.isEmpty() ? target : argument;
                continue;
            }
            flags << argument;
        }
        options.suite = QString::fromUtf8(name);
        options.flags = flags;
        if (!options.data.isEmpty() && !AppDriver::isHandedOn(options.data)) {
            std::fprintf(stderr,
                         "acq_tests %s: --data is for the process a `restart` starts, and %s is "
                         "not a directory one left\n",
                         name,
                         qPrintable(options.data));
            return 2;
        }
        if (target.isEmpty() || target.startsWith('-')) {
            std::fprintf(stderr,
                         "Usage: acq_tests %s <file.scenario | directory> [--trace[=<directory>]] "
                         "[--update]\n",
                         name);
            return 2;
        }

        if (QFileInfo(target).isDir()) {
            // A process for each file, one after another.
            int failed = 0;
            const QStringList files = QDir(target).entryList({"*.scenario"},
                                                             QDir::Files,
                                                             QDir::Name);
            for (const QString &file : files) {
                failed += (QProcess::execute(QCoreApplication::applicationFilePath(),
                                             QStringList{name, QDir(target).filePath(file)} + flags)
                           != 0);
            }
            std::fprintf(stderr, "%d of %lld scenarios failed\n", failed, qlonglong(files.size()));
            return (failed || files.isEmpty()) ? 1 : 0;
        }

        QElapsedTimer clock;
        clock.start();
        QString problem;
        {
            Scenario scenario(target, options);
            problem = scenario.run();
            if (scenario.handedOn()) {
                return *scenario.handedOn();
            }
        }
        if (problem.isEmpty()) {
            std::fprintf(stderr,
                         "PASS  %s (%lld ms)\n",
                         qPrintable(target),
                         qlonglong(clock.elapsed()));
            return 0;
        }
        std::fprintf(stderr,
                     "FAIL  %s\n%s --trace prints every step, --update takes what is shown now.\n",
                     qPrintable(problem),
                     options.trace ? "" : "Run it again by hand (tests/scenarios/README.md):");
        return 1;
    }

    const acq_test::Registrar registrar(__FILE__, scenarioMain, true);

} // namespace
