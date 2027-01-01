// SPDX-License-Identifier: GPL-3.0-or-later

// acq_drive: the application in its sandbox, driven a line at a time by a
// person or an agent (docs/design/scenario-harness.md; tests/scenarios/README.md
// has the words). Not a test.
//
//   acq_drive [--record <file>] [--show]
//   acq_drive --mcp [--show]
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
// windows on the screen, where they are otherwise drawn off it. --mcp is
// the same for an agent's client: a Model Context Protocol server on
// standard input and output, whose tools take lines and give transcripts
// ("the MCP server", below).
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
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>

#include <cstdio>
#include <deque>
#include <iostream>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "appdriver.h"
#include "util/mcpprotocol.h"
#include "version_defines.h"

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
            // What is not the same at every run is said in comments: a
            // transcript that expected it would not run green again.
            const QString mark = answer.varies ? "# " : "";
            out << (answer.done ? mark + request : "# not done: " + request.trimmed());
            for (const QString &shown : answer.shown.value_or(QStringList())) {
                out << mark + expected(shown);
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
        // `files`: a line may name a file to write (`picture <file.png>`).
        // Somebody at a terminal may; an agent's client is given the
        // picture instead, and names no path.
        Session(bool show, bool files)
            : m_sandbox(show)
            , m_files(files)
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
                if (!m_files) {
                    return refused(text,
                                   "no line writes a file here: acquisition_screenshot gives "
                                   "the picture");
                }
                if (file.isEmpty()) {
                    return refused(text, "it is written: picture <file.png>");
                }
                return QStringList{"# " + text} + picture(file);
            }
            const Sandbox::Reply reply = m_sandbox.line(typed);
            m_troubles += (reply.how != "done");
            m_started = (reply.how != "gone");
            return (m_started ? QStringList() : QStringList{"# not done: " + text}) + reply.lines;
        }

        // Saves the window to a file; what went wrong, as comment lines.
        QStringList picture(const QString &file)
        {
            const Sandbox::Reply reply = m_sandbox.ask("!picture "
                                                       + QFileInfo(file).absoluteFilePath());
            m_troubles += (reply.how != "done");
            return reply.lines;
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
        const bool m_files;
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
        Session session(show, true);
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

    // --- the MCP server (--mcp) ---
    //
    // The Model Context Protocol over standard input and output
    // (util/mcpprotocol.h has the protocol, and what of it is left out). The
    // revision keeps no state for a connection, so a sandbox is named in
    // every call that means one.

    // Each sandbox is a process with the whole application in it.
    constexpr int kSandboxes = 4;

    const char *const kInstructions
        = "Drives Acquisition, a desktop application (C++, Qt Widgets) for Path of Exile stash "
          "and forum-shop management, in a sandbox, for developing and testing the application "
          "itself. The real application runs, drawn off the screen, over a temporary data "
          "directory; the network is answered from recorded replies of one account (league "
          "Hardcore, three stash tabs with a few items); time is the sandbox's own. Nothing "
          "real is contacted, and no real account or data directory is touched. Begin with "
          "acquisition_do: {\"sandbox\": \"a\", \"lines\": \"start\\nlogin\\nexpand all\\ncheck "
          "rows\"}.";

    const char *const kSandboxMeaning
        = "The name of a sandbox, of your choosing (\"a\"). acquisition_do starts a fresh "
          "sandbox the first time it is given a name; the sandbox then lives until "
          "acquisition_reset names it or the server ends. Use the same name to go on with one, "
          "another name for a second application beside it (at most four at once).";

    class McpServer
    {
    public:
        explicit McpServer(bool show)
            : m_show(show)
        {}

        // The protocol over this server's tools.
        mcp::Protocol protocol()
        {
            std::vector<mcp::Tool> listed;
            for (const Tool &tool : tools()) {
                QJsonObject properties;
                QJsonArray required;
                for (const Argument &argument : tool.arguments) {
                    properties.insert(argument.name,
                                      QJsonObject{{"type", "string"},
                                                  {"description", argument.meaning}});
                    required << argument.name;
                }
                QJsonObject schema{{"type", "object"}, {"additionalProperties", false}};
                if (!properties.isEmpty()) {
                    schema.insert("properties", properties);
                    schema.insert("required", required);
                }
                listed.push_back({tool.name, tool.title, tool.description, schema});
            }
            return mcp::Protocol({"acq_drive",
                                  "Acquisition sandbox driver",
                                  APP_VERSION_STRING,
                                  kInstructions},
                                 std::move(listed),
                                 // Answered before it returns: a sandbox is
                                 // spoken to on this thread, a call at a time.
                                 [this](const mcp::Tool &called,
                                        const QJsonObject &arguments,
                                        const mcp::Protocol::Answer &answer) {
                                     for (const Tool &tool : tools()) {
                                         if (called.name == tool.name) {
                                             answer((this->*tool.call)(arguments));
                                             return;
                                         }
                                     }
                                     answer(text("no such tool", true));
                                 });
        }

    private:
        using Called = mcp::Called;

        struct Argument
        {
            const char *name;
            QString meaning;
        };

        struct Tool
        {
            const char *name;
            const char *title;
            QString description;
            std::vector<Argument> arguments; // each a string, each required
            Called (McpServer::*call)(const QJsonObject &arguments);
        };

        // A sandbox by its name: what was typed into it, and the transcript.
        struct Box
        {
            explicit Box(bool show)
                : session(show, false)
            {}
            Session session;
            QStringList transcript;
        };

        static const std::vector<Tool> &tools()
        {
            static const std::vector<Tool> table{
                {"acquisition_do",
                 "Do lines in the Acquisition sandbox",
                 "Does one or more lines of Acquisition's scenario language, in order, on the "
                 "application in a sandbox, and returns the transcript. The sandbox is the real "
                 "application, drawn off the screen, over a temporary data directory, with the "
                 "network answered from recorded replies of one account: nothing real is "
                 "contacted. A line is one thing a user does (`start`, `login`, `select Viper "
                 "Suit`, `type 7 in price`, `press enter`, `menu Update shops`, `refresh Refresh "
                 "all tabs`), one thing the sandbox is told (`empty store`, `serve stash 2 without "
                 "Sol Buckle`), or `check <what>`, which shows one thing. The application has "
                 "settled before the tool answers, so nothing is waited for. In the transcript a "
                 "line that was done is repeated as it is; what a `check` shows follows it, each "
                 "line after `  | `; a line that could not be done is `# not done: <line>` with "
                 "the reason after `# ! `, and the lines after it are still done; a rule the "
                 "application broke on a line (a request nothing answers, an error it logged, a "
                 "secret in its log) follows that line after `# ! `. The result is an error when "
                 "any line was not done or broke a rule. Example: {\"sandbox\": \"a\", \"lines\": "
                 "\"empty store\\nstart\\nlogin\\nrefresh Refresh all tabs\\nexpand all\\ncheck "
                 "rows\"} logs in, fetches the account's stash tabs and shows the item tree. "
                 "acquisition_words lists every line and what it does. A transcript is a scenario "
                 "file: in the repository, tests/scenarios/README.md says how one becomes a test.",
                 {{"sandbox", kSandboxMeaning},
                  {"lines", "The lines, separated by newlines: \"start\\nlogin\\ncheck session\"."}},
                 &McpServer::callDo},
                {"acquisition_look",
                 "Look at the Acquisition sandbox",
                 "Shows one thing of the application in a sandbox, as text, a line each: `rows` "
                 "(the item tree: tabs, items, prices), `status` (the status bar), `prices` (the "
                 "prices stored on disk), `session` (who is logged in, which window is shown), "
                 "`dialogs` (the dialogs that opened since the last look), `api` (the API "
                 "requests made since the last look), `log` (what was logged since the last "
                 "look), and the others acquisition_words lists under `check`. It is the line "
                 "`check <what>` of acquisition_do without the transcript's marks, and like it "
                 "an error when the thing cannot be shown yet or a rule is broken. Besides, "
                 "`transcript` gives everything this sandbox was given so far with what it "
                 "showed, which is a scenario file that reproduces the session. Example: "
                 "{\"sandbox\": \"a\", \"what\": \"rows\"}. The sandbox must have been started "
                 "by acquisition_do.",
                 {{"sandbox", kSandboxMeaning},
                  {"what",
                   "What to show: \"rows\", \"status\", \"row Viper Suit\", \"transcript\"."}},
                 &McpServer::callLook},
                {"acquisition_screenshot",
                 "Picture of the Acquisition window",
                 "Returns a picture (PNG) of the application's window in a sandbox as it is now: "
                 "the main window, or the login window before a login. Use it for what text does "
                 "not show (layout, icons, colours, which widget is there); acquisition_look is "
                 "cheaper for what the window says. An error before the line `start`. Example: "
                 "{\"sandbox\": \"a\"}.",
                 {{"sandbox", kSandboxMeaning}},
                 &McpServer::callScreenshot},
                {"acquisition_words",
                 "The words of the scenario language",
                 "Lists every line acquisition_do understands and everything `check <what>` and "
                 "acquisition_look can show, each with what it does, from the table the driver "
                 "itself works from. Needs no sandbox. Read it once before driving the "
                 "application.",
                 {},
                 &McpServer::callWords},
                {"acquisition_reset",
                 "Throw an Acquisition sandbox away",
                 "Ends the application in a sandbox and removes its data directory; the name is "
                 "free again, and acquisition_do with it starts a fresh sandbox: a new process, "
                 "an untouched data directory, the recorded replies as at the beginning. Use it "
                 "to start over, and when done. A process holds one login, so this (or the line "
                 "`restart`, which keeps the data directory) is also the way to log in again. "
                 "The result is an error, with the sandbox ended all the same, when the end "
                 "found something: a dialog or a browser address that opened and that no look "
                 "showed. Example: {\"sandbox\": \"a\"}.",
                 {{"sandbox", kSandboxMeaning}},
                 &McpServer::callReset},
            };
            return table;
        }

        static Called text(const QString &text, bool failed = false)
        {
            return mcp::text(text, failed);
        }

        // An argument that must be there: a text of one line, not empty.
        static std::optional<QString> one(const QJsonObject &arguments, const char *name)
        {
            const QJsonValue value = arguments.value(name);
            const QString text = value.toString().trimmed();
            if (!value.isString() || text.isEmpty() || text.contains('\n') || (text.size() > 200)) {
                return std::nullopt;
            }
            return text;
        }

        static Called missing(const char *name)
        {
            return text(QString("`%1` is needed: a text of one line").arg(name), true);
        }

        // The sandbox a call names, if there is one.
        Box *box(const QString &name)
        {
            const auto found = m_boxes.find(name);
            return (found == m_boxes.end()) ? nullptr : found->second.get();
        }

        static Called noBox(const QString &name)
        {
            return text(QString("no sandbox is named `%1`: it was never started, was reset, or "
                                "the server was started again. acquisition_do with the name "
                                "starts a fresh one.")
                            .arg(name),
                        true);
        }

        Called callDo(const QJsonObject &arguments)
        {
            const std::optional<QString> name = one(arguments, "sandbox");
            if (!name) {
                return missing("sandbox");
            }
            const QJsonValue lines = arguments.value("lines");
            if (!lines.isString() || lines.toString().trimmed().isEmpty()) {
                return text("`lines` is needed: one or more lines, separated by newlines", true);
            }
            Box *found = box(*name);
            if (!found) {
                if (m_boxes.size() >= size_t(kSandboxes)) {
                    QStringList open;
                    for (const auto &[open_name, open_box] : m_boxes) {
                        open << "`" + open_name + "`";
                    }
                    return text(QString("%1 sandboxes are open already (%2): go on with one of "
                                        "them, or end one with acquisition_reset.")
                                    .arg(kSandboxes)
                                    .arg(open.join(", ")),
                                true);
                }
                found = m_boxes.emplace(*name, std::make_unique<Box>(m_show)).first->second.get();
            }
            const int before = found->session.troubles();
            QStringList transcript;
            for (QString line : lines.toString().split('\n')) {
                if (line.endsWith('\r')) {
                    line.chop(1);
                }
                transcript << found->session.type(line);
            }
            found->transcript << transcript;
            return text(transcript.join('\n'), found->session.troubles() > before);
        }

        Called callLook(const QJsonObject &arguments)
        {
            const std::optional<QString> name = one(arguments, "sandbox");
            const std::optional<QString> what = one(arguments, "what");
            if (!name || !what) {
                return missing(name ? "what" : "sandbox");
            }
            Box *found = box(*name);
            if (!found) {
                return noBox(*name);
            }
            if (*what == "transcript") {
                return text(found->transcript.join('\n'));
            }
            const int before = found->session.troubles();
            const QStringList transcript = found->session.type("check " + *what);
            found->transcript << transcript;
            // Without the transcript's marks: what is shown, and after it
            // what is wrong.
            QStringList shown;
            for (const QString &line : transcript) {
                if (line.startsWith("  |")) {
                    shown << line.mid(4);
                } else if (line.startsWith("#   |")) {
                    shown << line.mid(6);
                }
            }
            if (shown.isEmpty()) {
                shown << "(nothing)";
            }
            for (const QString &line : transcript) {
                if (line.startsWith("# ! ")) {
                    shown << "! " + line.mid(4);
                }
            }
            return text(shown.join('\n'), found->session.troubles() > before);
        }

        Called callScreenshot(const QJsonObject &arguments)
        {
            const std::optional<QString> name = one(arguments, "sandbox");
            if (!name) {
                return missing("sandbox");
            }
            Box *found = box(*name);
            if (!found) {
                return noBox(*name);
            }
            const QString path = m_pictures.filePath("window.png");
            const int before = found->session.troubles();
            const QStringList said = found->session.picture(path);
            QFile file(path);
            if ((found->session.troubles() > before) || !file.open(QIODevice::ReadOnly)) {
                QStringList why;
                for (const QString &line : said) {
                    if (line.startsWith("# ! ")) {
                        why << line.mid(4);
                    }
                }
                return text(why.isEmpty() ? "the picture could not be taken" : why.join('\n'), true);
            }
            const QByteArray png = file.readAll();
            file.close();
            file.remove();
            return {{QJsonObject{{"type", "image"},
                                 {"data", QString::fromLatin1(png.toBase64())},
                                 {"mimeType", "image/png"}}},
                    false};
        }

        Called callWords(const QJsonObject &)
        {
            QStringList lines;
            for (const QString &line : help()) {
                // The CLI's own words are not this server's.
                if (!line.startsWith("# Here only")) {
                    lines << line.mid(2);
                }
            }
            return text(lines.join('\n'));
        }

        Called callReset(const QJsonObject &arguments)
        {
            const std::optional<QString> name = one(arguments, "sandbox");
            if (!name) {
                return missing("sandbox");
            }
            Box *found = box(*name);
            if (!found) {
                return text(QString("no sandbox is named `%1`: there is nothing to end. "
                                    "acquisition_do with the name starts a fresh one.")
                                .arg(*name));
            }
            QStringList said{QString("the sandbox `%1` is ended; acquisition_do with the name "
                                     "starts a fresh one.")
                                 .arg(*name)};
            const int before = found->session.troubles();
            for (const QString &line : found->session.finish()) {
                said << (line.startsWith("# ! ") ? line.mid(4) : line);
            }
            const bool found_something = found->session.troubles() > before;
            m_boxes.erase(*name);
            return text(said.join('\n'), found_something);
        }

        const bool m_show;
        QTemporaryDir m_pictures;
        std::map<QString, std::unique_ptr<Box>> m_boxes;
    };

    int serveMcp(bool show)
    {
        McpServer server(show);
        mcp::Protocol protocol = server.protocol();
        return mcp::serveStandardIo(protocol);
    }

} // namespace

int main(int argc, char *argv[])
{
    bool as_worker = false;
    bool as_mcp = false;
    bool show = false;
    QString data;
    QString record;
    for (int i = 1; i < argc; ++i) {
        const QString argument = QString::fromLocal8Bit(argv[i]);
        if (argument == "--worker") {
            as_worker = true;
        } else if (argument == "--mcp") {
            as_mcp = true;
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
                         "       acq_drive --mcp [--show]\n"
                         "Reads lines of the scenario language from standard input and does each "
                         "on the\napplication in a sandbox; prints the transcript, which is a "
                         "scenario file.\n`help` on the input lists the words "
                         "(tests/scenarios/README.md).\n--mcp: a Model Context Protocol server "
                         "on standard input and output instead.\n");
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
    if (as_mcp) {
        if (!record.isEmpty()) {
            std::fprintf(stderr, "acq_drive: --mcp records nothing; ask it for `transcript`\n");
            return 2;
        }
        return serveMcp(show);
    }
    return session(record, show);
}
