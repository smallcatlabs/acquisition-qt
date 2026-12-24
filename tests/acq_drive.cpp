// SPDX-License-Identifier: GPL-3.0-or-later

// acq_drive: the application in its sandbox, driven a line at a time by a
// person or an agent (docs/design/scenario-harness.md; tests/scenarios/README.md
// has the words). Not a test.
//
//   acq_drive [--record <file>] [--show]
//
// It reads lines of the scenario language from standard input, does each on
// the real Application when it arrives (appdriver.h: a temporary data
// directory, the network answered from tests/fixtures/scenes, nothing real
// contacted) and prints what a scenario file would hold: the line, and after
// a `check <what>` what is shown, each line after a `|`. So the transcript of
// a session is a scenario file, and `acq_tests scenario <transcript>` runs
// it. A line that cannot be done is printed as a comment with the reason, and
// the session goes on. `help` lists the words; `picture <file.png>` saves the
// window. --record writes the transcript to a file as well; --show puts the
// windows on the screen, where they are otherwise drawn off it.
//
// Two processes. A process holds one user session (appfixture.h says why),
// and `restart` ends it, so the application lives in a second process that
// this one starts (--worker), talks to over its standard input and output,
// and starts again over the same data directory at a `restart`. This process
// has no application and no event loop to keep turning: it blocks on its
// input. The application's process reads its input on a thread, which hands
// each line to the event loop, so the application goes on running between
// lines.

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>

#include <cstdio>
#include <deque>
#include <iostream>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "appdriver.h"

namespace {

    // Ends an answer of the application's process, followed by how the
    // request went: done, broken (done, and a rule is broken), refused,
    // restart <directory>. No line of a transcript begins with it.
    constexpr char kAnswered = '\x1e';

    // Requests that are not lines of the language begin with this.
    constexpr char kRequest = '!';

    // What a `check` shows, as a scenario file holds it (scenario.cpp writes
    // the same at an update).
    QString expected(const QString &shown)
    {
        return shown.isEmpty() ? QString("  |") : "  | " + shown;
    }

    QStringList trouble(const QString &problem)
    {
        QStringList lines;
        for (const QString &line : problem.split('\n', Qt::SkipEmptyParts)) {
            lines << "# ! " + line;
        }
        return lines;
    }

    // --- the application's process ---

    void answer(AppDriver &driver, const QString &request)
    {
        QStringList out;
        QString how = "done";
        if (request.startsWith("!before ")) {
            driver.before(request.mid(8));
        } else if (request.startsWith("!picture ")) {
            const QImage picture = driver.picture();
            if (picture.isNull() || !picture.save(request.mid(9), "PNG")) {
                out << (picture.isNull() ? "# ! there is no window yet: `start` comes first"
                                         : "# ! cannot write " + request.mid(9));
                how = "refused";
            }
        } else if (request == "!end") {
            const QString problem = driver.end().problem;
            for (const QString &line : problem.split('\n', Qt::SkipEmptyParts)) {
                out << "# ! at the end: " + line;
            }
            how = problem.isEmpty() ? "done" : "broken";
        } else {
            const AppDriver::Answer answer = driver.line(request);
            out << (answer.done ? request : "# not done: " + request.trimmed());
            for (const QString &shown : answer.shown.value_or(QStringList())) {
                out << expected(shown);
            }
            out << trouble(answer.problem);
            how = !answer.handed_on.isEmpty() ? "restart " + answer.handed_on
                  : !answer.done              ? "refused"
                  : answer.problem.isEmpty()  ? "done"
                                              : "broken";
        }
        out << kAnswered + how;
        const QByteArray bytes = out.join('\n').toUtf8() + '\n';
        std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout);
        std::fflush(stdout);
    }

    int worker(int &argc, char **argv, const QString &data)
    {
        QApplication app(argc, argv);
        QApplication::setQuitOnLastWindowClosed(false);
        AppDriver driver({.handed_on = data});

        // The reader thread puts each line here and wakes the event loop; an
        // empty entry is the end of the input. One request is answered at a
        // time, though answering one runs the event loop itself.
        std::mutex mutex;
        std::deque<std::optional<std::string>> requests;
        bool answering = false;
        const auto next = [&] {
            if (std::exchange(answering, true)) {
                return;
            }
            while (true) {
                std::optional<std::string> request;
                {
                    const std::lock_guard lock(mutex);
                    if (requests.empty()) {
                        break;
                    }
                    request = std::move(requests.front());
                    requests.pop_front();
                }
                if (!request) {
                    // Not quit(): that asks the windows first, and the main
                    // window may say no. The driver ends the application.
                    QCoreApplication::exit(0);
                    break;
                }
                answer(driver, QString::fromStdString(*request));
            }
            answering = false;
        };
        std::thread reader([&] {
            std::string line;
            bool more = true;
            while (more) {
                more = bool(std::getline(std::cin, line));
                if (more && !line.empty() && (line.back() == '\r')) {
                    line.pop_back();
                }
                {
                    const std::lock_guard lock(mutex);
                    requests.push_back(more ? std::optional(line) : std::nullopt);
                }
                QMetaObject::invokeMethod(&app, next, Qt::QueuedConnection);
            }
        });
        const int code = QApplication::exec();
        reader.join();
        return code;
    }

    // --- this process ---

    // The application's process, started when first asked something, and
    // again over the same data directory at a `restart`.
    class Sandbox
    {
    public:
        explicit Sandbox(bool show)
            : m_show(show)
        {}
        ~Sandbox() { stop(); }

        struct Reply
        {
            QStringList lines;
            QString how; // done, broken, refused; or gone: the process stopped
        };

        // A line of the language.
        Reply line(const QString &text)
        {
            Reply reply = ask(text);
            if (reply.how.startsWith("restart ")) {
                const QString data = reply.how.mid(8);
                const QStringList done = m_done + QStringList{text};
                stop();
                if (!start(data)) {
                    QDir(data).removeRecursively();
                    return {{"# ! cannot start the application again"}, "gone"};
                }
                for (const QString &before : done) {
                    (void) ask("!before " + before);
                }
                m_done = done;
                reply.how = "done";
            } else if ((reply.how == "done") || (reply.how == "broken")) {
                m_done << text;
            }
            return reply;
        }

        // A request of this file's own: !picture <path>, !end.
        Reply ask(const QString &request)
        {
            if (!m_worker && !start({})) {
                return {{"# ! cannot start the application"}, "gone"};
            }
            m_worker->write(request.toUtf8() + '\n');
            Reply reply;
            while (true) {
                while (!m_worker->canReadLine()) {
                    // Long enough for any line: the driver gives up on its
                    // own waits after half a minute.
                    if (!m_worker->waitForReadyRead(300000)) {
                        const QString gone
                            = QString(
                                  "# ! the application stopped (%1); the next line starts a new "
                                  "sandbox")
                                  .arg(m_worker->errorString());
                        m_worker->kill();
                        stop();
                        reply.lines << gone;
                        reply.how = "gone";
                        return reply;
                    }
                }
                QString line = QString::fromUtf8(m_worker->readLine());
                while (line.endsWith('\n') || line.endsWith('\r')) {
                    line.chop(1);
                }
                if (line.startsWith(kAnswered)) {
                    reply.how = line.mid(1);
                    return reply;
                }
                reply.lines << line;
            }
        }

        // Ends the application; the next request starts a new sandbox.
        void stop()
        {
            if (m_worker) {
                m_worker->closeWriteChannel();
                if (!m_worker->waitForFinished(30000)) {
                    m_worker->kill();
                    m_worker->waitForFinished(5000);
                }
                m_worker.reset();
            }
            m_done.clear();
        }

    private:
        bool start(const QString &data)
        {
            QStringList arguments{"--worker"};
            if (!data.isEmpty()) {
                arguments << "--data=" + data;
            }
            if (m_show) {
                arguments << "--show";
            }
            m_worker = std::make_unique<QProcess>();
            // What the application's process says of itself, a fatal message
            // above all, goes where this one's does.
            m_worker->setProcessChannelMode(QProcess::ForwardedErrorChannel);
            m_worker->start(QCoreApplication::applicationFilePath(), arguments);
            if (!m_worker->waitForStarted(30000)) {
                m_worker.reset();
                return false;
            }
            return true;
        }

        const bool m_show;
        std::unique_ptr<QProcess> m_worker;
        QStringList m_done; // the lines the application has done, for a `restart`
    };

    // The words, as comment lines: from the tables the driver dispatches on.
    QStringList help()
    {
        QStringList lines{"# Lines that do something:"};
        for (const AppDriver::Word &word : AppDriver::words()) {
            lines << QString("#   %1 - %2").arg(word.form, word.meaning);
        }
        lines << "# What `check <what>` shows:";
        for (const AppDriver::Word &thing : AppDriver::things()) {
            lines << QString("#   %1 - %2").arg(thing.form, thing.meaning);
        }
        lines << "# Here only: help; picture <file.png>, which saves the window."
              << "# A line that begins with # is a comment. A typical beginning:"
              << "#   start, login, expand all, check tree";
        return lines;
    }

    // What somebody types, a line at a time, and the transcript it makes.
    class Session
    {
    public:
        explicit Session(bool show)
            : m_sandbox(show)
        {}

        // The lines of the transcript that one typed line makes.
        QStringList type(const QString &typed)
        {
            const QString text = typed.trimmed();
            if (text.startsWith('|')) {
                // The expected lines of a scenario file that is piped in:
                // what is shown now is printed in their place.
                return {};
            }
            if (text.isEmpty() || text.startsWith('#')) {
                return {typed};
            }
            if (text == "help") {
                return help();
            }
            if (text.startsWith(kRequest) || text.contains(kAnswered)) {
                return refused(text, "no such word; `help` lists them");
            }
            if (text.section(' ', 0, 0) == "picture") {
                const QString file = text.section(' ', 1).trimmed();
                if (file.isEmpty()) {
                    return refused(text, "it is written: picture <file.png>");
                }
                const Sandbox::Reply reply = m_sandbox.ask("!picture "
                                                           + QFileInfo(file).absoluteFilePath());
                m_troubles += (reply.how != "done");
                return QStringList{"# " + text} + reply.lines;
            }
            const Sandbox::Reply reply = m_sandbox.line(typed);
            m_troubles += (reply.how != "done");
            m_started = (reply.how != "gone");
            return (m_started ? QStringList() : QStringList{"# not done: " + text}) + reply.lines;
        }

        // The end of the session: the rules of an end.
        QStringList finish()
        {
            if (!m_started) {
                return {};
            }
            const Sandbox::Reply reply = m_sandbox.ask("!end");
            m_troubles += (reply.how != "done");
            m_sandbox.stop();
            m_started = false;
            return reply.lines;
        }

        // How many lines were not done, or broke a rule.
        int troubles() const { return m_troubles; }

    private:
        QStringList refused(const QString &text, const QString &why)
        {
            ++m_troubles;
            return {"# not done: " + text, "# ! " + why};
        }

        Sandbox m_sandbox;
        bool m_started = false;
        int m_troubles = 0;
    };

    int session(const QString &record, bool show)
    {
        QFile file(record);
        if (!record.isEmpty() && !file.open(QIODevice::WriteOnly)) {
            std::fprintf(stderr, "acq_drive: cannot write %s\n", qPrintable(record));
            return 2;
        }
        // A transcript that is not all written is said, once, and is the
        // session's verdict: it may be the reproduction of something.
        bool lost = false;
        const auto print = [&](const QStringList &lines) {
            for (const QString &line : lines) {
                const QByteArray bytes = line.toUtf8() + '\n';
                std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout);
                if (file.isOpen() && !lost) {
                    lost = (file.write(bytes) != bytes.size()) || !file.flush();
                    if (lost) {
                        std::fprintf(stderr,
                                     "acq_drive: cannot write %s: %s\n",
                                     qPrintable(record),
                                     qPrintable(file.errorString()));
                    }
                }
            }
            std::fflush(stdout);
        };
        std::fprintf(stderr,
                     "acq_drive: the application in a sandbox; nothing real is contacted. Type a "
                     "line (`help` lists them); end the input to leave.\n");
        Session session(show);
        std::string typed;
        while (std::getline(std::cin, typed)) {
            if (!typed.empty() && (typed.back() == '\r')) {
                typed.pop_back();
            }
            print(session.type(QString::fromStdString(typed)));
        }
        print(session.finish());
        return lost ? 2 : (session.troubles() > 0) ? 1 : 0;
    }

} // namespace

int main(int argc, char *argv[])
{
    bool as_worker = false;
    bool show = false;
    QString data;
    QString record;
    for (int i = 1; i < argc; ++i) {
        const QString argument = QString::fromLocal8Bit(argv[i]);
        if (argument == "--worker") {
            as_worker = true;
        } else if (argument == "--show") {
            show = true;
        } else if (argument.startsWith("--data=")) {
            data = argument.mid(7);
        } else if (argument.startsWith("--record=")) {
            record = argument.mid(9);
        } else if ((argument == "--record") && (i + 1 < argc)) {
            record = QString::fromLocal8Bit(argv[++i]);
        } else {
            std::fprintf(stderr,
                         "Usage: acq_drive [--record <file>] [--show]\n"
                         "Reads lines of the scenario language from standard input and does each "
                         "on the\napplication in a sandbox; prints the transcript, which is a "
                         "scenario file.\n`help` on the input lists the words "
                         "(tests/scenarios/README.md).\n");
            return 2;
        }
    }
    if (as_worker) {
        // Off the screen unless asked: an agent's session opens no window on
        // somebody's desktop, and which window has the focus is not then the
        // desktop's to say.
        if (!show && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
            qputenv("QT_QPA_PLATFORM", "offscreen");
        }
        return worker(argc, argv, data);
    }
    const QCoreApplication app(argc, argv);
    return session(record, show);
}
