// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2014 Ilya Zhuravlev

#include "shop.h"

#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSet>
#include <QTextDocument>
#include <QTextDocumentFragment>
#include <QUrl>

#include <chrono>
#include <expected>
#include <map>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

#include "appsettings.h"
#include "buyoutmanager.h"
#include "datastore/leaguesettings.h"
#include "item.h"
#include "itemsmanager.h"
#include "poe/poeapiclient.h"
#include "poe/realm.h"
#include "poe/types/website/webstashtab.h"
#include "ratelimit/scheduler.h"
#include "replytimeout.h"
#include "shoprender.h"
#include "util/json_readers.h"
#include "util/networkmanager.h"
#include "util/programstate.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

namespace {

    constexpr const char *kPoeEditThread = "https://www.pathofexile.com/forum/edit-thread/";

    // POSTs per thread before the submission fails. Each one follows a
    // freshly fetched edit page.
    constexpr int kMaxAttemptsPerThread = 3;

    // The longest wait the forum may ask for that a submission holds out
    // for; a longer one fails the submission and tells the user.
    constexpr int kMaxRateLimitWaitSeconds = 60;

    // A POST sent too soon after its edit page was served comes back with an
    // expired security token.
    constexpr std::chrono::milliseconds kEditToPostDelay{500};

    // A forum page is read by its structure, never by a list of known
    // messages (#362). There are three kinds:
    //
    //  - The edit form (a <form> holding the "content" box). As the answer
    //    to a POST it means the post was not saved, and the forum's reasons
    //    are the items of the lists inside the form: on the captured pages
    //    a plain <ul> after the content box. Nothing outside the form is
    //    ever read as a message: the rest of the page has navigation lists
    //    and the user's own posts (#315).
    //  - A notice: a page with no edit form whose heading (the
    //    layoutBoxTitle <h1>) is followed by a sentence, such as "Login
    //    Required" or "Permission Denied".
    //  - Anything else, the thread's own page among them.
    struct ForumPage
    {
        bool has_edit_form{false};
        // The forum's messages beside the form, as it wrote them.
        QStringList messages;
        // A page without the form: its heading and the sentence under it.
        QString heading;
        QString sentence;
    };

    const auto kHtmlOptions = QRegularExpression::CaseInsensitiveOption
                              | QRegularExpression::DotMatchesEverythingOption;
    const QRegularExpression kFormRegex(R"regex(<form\b[^>]*>(.*?)</form>)regex", kHtmlOptions);
    const QRegularExpression kListRegex(R"regex(<ul\b[^>]*>(.*?)</ul>)regex", kHtmlOptions);
    const QRegularExpression kListItemRegex(R"regex(<li\b[^>]*>(.*?)</li>)regex", kHtmlOptions);
    const QRegularExpression kHeadingRegex(
        R"regex(<h1\b[^>]*\blayoutBoxTitle\b[^>]*>(.*?)</h1>(.*))regex", kHtmlOptions);
    const QRegularExpression kSentenceRegex(R"regex(<(h3|p)\b[^>]*>(.*?)</\1>)regex", kHtmlOptions);

    QString plainText(const QString &html)
    {
        return QTextDocumentFragment::fromHtml(html).toPlainText().simplified();
    }

    ForumPage readPage(const QByteArray &body)
    {
        const QString page = QString::fromUtf8(body);
        ForumPage result;
        QRegularExpressionMatchIterator forms = kFormRegex.globalMatch(page);
        while (forms.hasNext()) {
            const QString form = forms.next().captured(1);
            if (!form.contains("name=\"content\"")) {
                continue;
            }
            result.has_edit_form = true;
            QRegularExpressionMatchIterator lists = kListRegex.globalMatch(form);
            while (lists.hasNext()) {
                QRegularExpressionMatchIterator items = kListItemRegex.globalMatch(
                    lists.next().captured(1));
                while (items.hasNext()) {
                    const QString message = plainText(items.next().captured(1));
                    if (!message.isEmpty()) {
                        result.messages.append(message);
                    }
                }
            }
            return result;
        }
        const QRegularExpressionMatch heading = kHeadingRegex.match(page);
        if (heading.hasMatch()) {
            result.heading = plainText(heading.captured(1));
            result.sentence = plainText(kSentenceRegex.match(heading.captured(2)).captured(2));
        }
        return result;
    }

    // The one thing read out of a message: how long the forum asks the
    // poster to wait ("Rate limiting active. You must wait 30 seconds.").
    const QRegularExpression kWaitRegex(R"regex(\bwait (\d+) seconds?\b)regex",
                                        QRegularExpression::CaseInsensitiveOption);

    // What a forum reply carried, read once.
    struct ForumReply
    {
        int status{0};
        QNetworkReply::NetworkError error{QNetworkReply::NoError};
        QString error_string;
        QByteArray body;
    };

    ForumReply readReply(QNetworkReply &reply)
    {
        return {reply.attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
                reply.error(),
                reply.errorString(),
                reply.readAll()};
    }

    // The forum answers a request without a session with a notice headed
    // "Login Required" (captured, #362). No other notice says anything
    // about the session: "Permission Denied" is what a logged-in account
    // gets for a thread it did not start.
    bool isLoginRequired(const ForumPage &page)
    {
        return !page.has_edit_form
               && page.heading.compare("Login Required", Qt::CaseInsensitive) == 0;
    }

    // A notice in the forum's own words, for the user.
    QString quote(const ForumPage &page)
    {
        return page.sentence.isEmpty() ? QString("\"%1\"").arg(page.heading)
                                       : QString("\"%1: %2\"").arg(page.heading, page.sentence);
    }

    using Cause = Shop::Failure::Cause;

    Shop::Failure error(Cause cause, const QString &message)
    {
        return {Shop::Failure::Kind::Error, cause, message};
    }

    Shop::Failure sessionRejected(const QString &reason)
    {
        return {Shop::Failure::Kind::SessionRejected, Cause::Session, reason};
    }

    // The legacy stash index from its reply: the first ten characters of a
    // tab's id to the tab's number (T24), or why it could not be read.
    std::expected<std::map<QString, unsigned int>, Shop::Failure> readStashIndex(
        const std::expected<poe::WebStashListWrapper, RateLimit::FetchError> &result)
    {
        // Every failure the network can produce arrives as one value, already
        // classified below the facade.
        if (!result) {
            const auto &error = result.error();
            if (error.kind == RateLimit::FetchError::Kind::Canceled) {
                return std::unexpected(Shop::Failure{Shop::Failure::Kind::Canceled,
                                                     Cause::Canceled,
                                                     "the stash index request was canceled"});
            }
            if (error.kind == RateLimit::FetchError::Kind::Http
                && (error.http_status == 401 || error.http_status == 403)) {
                return std::unexpected(
                    sessionRejected("the legacy stash index returned HTTP 401/403"));
            }
            return std::unexpected(
                ::error(Cause::StashIndex,
                        QString("Acquisition could not read your stash tab list from "
                                "pathofexile.com (%1: %2).")
                            .arg(RateLimit::toString(error.kind), error.message)));
        }
        if (!result->tabs) {
            return std::unexpected(
                error(Cause::StashIndex,
                      "The stash tab list from pathofexile.com had no tabs in it."));
        }
        const auto &tabs = result->tabs.value();
        spdlog::debug("Shop: received legacy tabs list, there are {} tabs", tabs.size());
        std::map<QString, unsigned int> index;
        for (const auto &tab : tabs) {
            index[tab.id.first(10)] = tab.i;
        }
        return index;
    }

    // What separates two pages of a copied shop (#278).
    constexpr const char *kCopyPageSeparator = "\n\n-------- next page --------\n\n";

    // The edit form a POST needs: the title (HTML-escaped, as the page
    // carries it) and the CSRF token.
    struct EditForm
    {
        QString title;
        QString hash;
    };

    // The forum's CSRF token: the value of the form field named "hash".
    QString getCsrfToken(const QByteArray &page)
    {
        // As of October 2023, the CSRF token can appear in one of two ways:
        //  name="hash" value="..."
        //	or
        //	name="hash" class="input-error" value="..."
        //
        // clang-format off
        static const QString expr = QString(R"regex(
		name="hash"
		\s+
		(?:
			class=".*?"
			\s+
		)?
		value="(.*?)")regex").simplified();
        // clang-format on
        static const QRegularExpression re(expr,
                                           QRegularExpression::CaseInsensitiveOption
                                               | QRegularExpression::MultilineOption
                                               | QRegularExpression::DotMatchesEverythingOption
                                               | QRegularExpression::ExtendedPatternSyntaxOption);
        const QRegularExpressionMatch match = re.match(page);
        return match.captured(1);
    }

    // The text between the first `left` and the next `right` after it; empty
    // when the page does not have both.
    QString findTextBetween(const QString &page, const QString &left, const QString &right)
    {
        const qsizetype before = page.indexOf(left);
        if (before < 0) {
            return {};
        }
        const qsizetype first = before + left.size();
        const qsizetype last = page.indexOf(right, first);
        return (last < 0) ? QString() : page.sliced(first, last - first);
    }

    std::variant<EditForm, Shop::Failure> parseEditPage(const ForumReply &reply,
                                                        const QString &thread)
    {
        const ForumPage page = readPage(reply.body);
        if (reply.status == 401 || reply.status == 403 || isLoginRequired(page)) {
            return sessionRejected("the forum edit page rejected the POESESSID");
        }
        if (reply.error != QNetworkReply::NoError) {
            if (reply.status == 0) {
                // No HTTP response at all: nothing is known about the thread.
                return error(Cause::Unreachable,
                             QString("pathofexile.com did not answer (%1).").arg(reply.error_string));
            }
            if (reply.status >= 500) {
                return error(Cause::SiteError,
                             QString("pathofexile.com answered with an error (HTTP %1). Try again "
                                     "later.")
                                 .arg(reply.status));
            }
            return error(Cause::ThreadNotEditable,
                         QString("The forum would not open thread %1 for editing (HTTP %2). "
                                 "Check the thread number.")
                             .arg(thread)
                             .arg(reply.status));
        }
        if (!page.has_edit_form && !page.heading.isEmpty()) {
            return error(Cause::ThreadNotEditable,
                         QString("The forum would not open thread %1 for editing. It said: %2\n\n"
                                 "Check the thread number, and that the thread was started by "
                                 "the account the POESESSID belongs to.")
                             .arg(thread, quote(page)));
        }
        EditForm form;
        form.hash = getCsrfToken(reply.body);
        form.title = findTextBetween(QString::fromUtf8(reply.body),
                                     "<input type=\"text\" name=\"title\" id=\"title\" "
                                     "onkeypress=\"return&#x20;event.keyCode&#x21;&#x3D;13\" "
                                     "value=\"",
                                     "\">");
        if (form.hash.isEmpty() || form.title.isEmpty()) {
            return error(Cause::ThreadNotEditable,
                         QString("The forum's page for thread %1 had no edit form. Check the "
                                 "thread number, that the thread was started by the account the "
                                 "POESESSID belongs to, and that the POESESSID is still logged in.")
                             .arg(thread));
        }
        return form;
    }

    QString decodeHtml(const QString &entity)
    {
        QTextDocument text;
        text.setHtml(entity);
        return text.toPlainText();
    }

    // An application/x-www-form-urlencoded body: each key and value
    // percent-encoded as UTF-8, joined with '=' and '&'.
    QByteArray encodeForm(const std::vector<std::pair<QString, QString>> &fields)
    {
        // application/x-www-form-urlencoded: every byte of the UTF-8 text that
        // is not unreserved is percent-encoded, '+' and '%' included, so the
        // receiver's form decoder gives back exactly the text sent. QUrlQuery
        // cannot do this: it never encodes '+' (which a form decoder reads as a
        // space) and takes a valid "%41" in its input as already encoded.
        QByteArray body;
        for (const auto &[key, value] : fields) {
            if (!body.isEmpty()) {
                body += '&';
            }
            body += QUrl::toPercentEncoding(key) + '=' + QUrl::toPercentEncoding(value);
        }
        return body;
    }

    struct Posted
    {};

    // The forum asked for the POST to be made again after `seconds`.
    struct RetryAfter
    {
        int seconds{0};
        QString reason;
    };

    // The forum's answer neither confirmed the post nor refused it (#527): it
    // may have been saved. The shop goes on as for a failure, so the next
    // update posts again, and the user is told what is known.
    struct NotConfirmed
    {
        Cause cause{Cause::Unreachable};
        QString reason;
    };

    using PostOutcome = std::variant<Posted, RetryAfter, NotConfirmed, Shop::Failure>;

    PostOutcome classifyPostReply(const ForumReply &reply, const QString &thread)
    {
        if (reply.status == 401 || reply.status == 403) {
            return sessionRejected("the forum rejected the POST");
        }
        const ForumPage page = readPage(reply.body);
        if (reply.error != QNetworkReply::NoError) {
            // Only the forum's own answer says a post was not saved. No
            // answer, a server-side error without the forum's page (a
            // gateway may have passed the post on and never heard back), or
            // a success whose reply was cut off: the post may have been
            // saved.
            if (reply.status == 0) {
                return NotConfirmed{Cause::Unreachable,
                                    QString("The forum did not answer (%1).")
                                        .arg(reply.error_string)};
            }
            if (!page.has_edit_form && (reply.status >= 500)) {
                return NotConfirmed{Cause::SiteError,
                                    QString("pathofexile.com answered the post with an error "
                                            "(HTTP %1).")
                                        .arg(reply.status)};
            }
            if (!page.has_edit_form && (reply.status >= 200) && (reply.status < 300)) {
                return NotConfirmed{Cause::Unreachable,
                                    QString("The forum's answer to the post was cut off (%1).")
                                        .arg(reply.error_string)};
            }
            return error(Cause::PostRefused,
                         QString("The forum refused the post (HTTP %1).").arg(reply.status));
        }
        if (isLoginRequired(page)) {
            return sessionRejected("the forum answered the POST with its login page");
        }

        // The edit form again: the post was not saved. The forum's own
        // words are passed on as they are; the only thing read from them is
        // a wait, which is honoured.
        if (page.has_edit_form) {
            if (page.messages.isEmpty()) {
                return error(Cause::ForumError,
                             QString("The forum did not save the post for thread %1 and gave no "
                                     "reason.")
                                 .arg(thread));
            }
            const QString said = page.messages.join(" ");
            const int seconds = kWaitRegex.match(said).captured(1).toInt();
            if (seconds > 0) {
                return RetryAfter{seconds, said};
            }
            return error(Cause::ForumError,
                         QString("The forum did not save the post for thread %1. It said: \"%2\"")
                             .arg(thread, said));
        }

        // A saved edit answers with the thread's own page, which links to
        // view-thread/<id> (written "&#x2F;" in the breadcrumb). A notice,
        // an empty reply, or any other page does not say either way. A
        // notice such as "Permission Denied" is a refusal, but its heading
        // is built as a thread page's is, so only its words could tell them
        // apart, and pages are read by structure (#362). It is left not
        // confirmed, quoted as the forum wrote it: it answers the POST only
        // when the edit page just before it did not, and the next update
        // reads the edit page first, which says what is wrong (#527).
        const QRegularExpression thread_link(
            QString(R"regex(view-thread(?:/|&#x2F;)%1(?![0-9]))regex")
                .arg(QRegularExpression::escape(thread)));
        if (thread_link.match(QString::fromUtf8(reply.body)).hasMatch()) {
            return Posted{};
        }
        if (!page.heading.isEmpty()) {
            return NotConfirmed{Cause::UnexpectedPage,
                                QString("The forum answered the post for thread %1 with a page "
                                        "Acquisition did not expect. It said: %2")
                                    .arg(thread, quote(page))};
        }
        return NotConfirmed{Cause::UnexpectedPage,
                            QString("The forum answered the post for thread %1 with a page "
                                    "Acquisition did not expect.")
                                .arg(thread)};
    }

    // The first thread a list holds more than once, or an empty string.
    // Each thread is given a page, so a thread listed twice would be posted
    // and then overwritten (#526). Ids are compared as written: the forum
    // treats a leading zero as part of the id, so 0123 is not 123.
    QString repeatedThread(const QStringList &threads)
    {
        QSet<QString> seen;
        for (const QString &thread : threads) {
            if (seen.contains(thread)) {
                return thread;
            }
            seen.insert(thread);
        }
        return {};
    }

} // namespace

Shop::Shop(AppSettings &settings,
           const SessionIdentity &identity,
           NetworkManager &network_manager,
           PoeApiClient &api,
           RateLimit::Scheduler &scheduler,
           LeagueSettings &league_settings,
           ItemsManager &items_manager,
           BuyoutManager &buyout_manager)
    : m_settings(settings)
    , m_identity(identity)
    , m_network_manager(network_manager)
    , m_api(api)
    , m_scheduler(scheduler)
    , m_league_settings(league_settings)
    , m_items_manager(items_manager)
    , m_buyout_manager(buyout_manager)
{
    spdlog::debug("Shop: initializing");
    // SkipEmptyParts: an empty or missing "shop" key must load as no
    // threads, or the no-threads warning in SubmitShopToForum is
    // unreachable (F45).
    m_threads = m_league_settings.shopThreads().split(";", Qt::SkipEmptyParts);
    m_auto_update = m_settings.shopAutoupdate.get();
    m_shop_template = m_league_settings.shopTemplate();
    if (m_shop_template.isEmpty()) {
        m_shop_template = kShopTemplateItems;
    }
    m_last_hash = m_league_settings.shopHash();
    m_last_post = readShopPost(m_league_settings.shopLastPost());
    m_earlier_session_post = describeEarlierPost(m_last_post);
    if (std::holds_alternative<UnreadableShopPost>(m_last_post)) {
        spdlog::warn("Shop: the record of the last post could not be read, so the next update "
                     "is not compared with it");
    }
}

void Shop::setThread(const QStringList &threads)
{
    if (m_active_job) {
        spdlog::warn("Shop: cannot set shop threads: shop is still updating");
        return;
    }
    spdlog::debug("Shop: setting {} thread(s) to {}", threads.size(), threads.join(";"));
    if (const QString repeated = repeatedThread(threads); !repeated.isEmpty()) {
        spdlog::warn("Shop: not setting the shop threads: thread {} is listed more than once",
                     repeated);
        emit userWarning(QString("Thread %1 is listed more than once, so your forum shop "
                                 "threads have been left as they were."
                                 "\n\n"
                                 "List each thread once.")
                             .arg(repeated));
        return;
    }
    // The hash of what was posted is emptied with the threads, in the same
    // write, so the next update posts to the new threads (#295).
    if (!m_league_settings.setShopThreads(threads.join(";"))) {
        spdlog::warn("Shop: the shop threads could not be saved; they stay {}", m_threads.join(";"));
        emit userWarning("Your forum shop threads could not be saved, so they are left as they "
                         "were. Check the log file for details.");
        return;
    }
    m_threads = threads;
    m_last_hash.clear();
    dropWaitingCapture();
}

void Shop::setAutoUpdate(bool update)
{
    spdlog::debug("Shop: setting autoupdate to {}", update);
    const bool changed = (update != m_auto_update);
    m_auto_update = update;
    m_settings.shopAutoupdate.set(update);
    // Disabling automation drops the waiting automatic capture (M2 D8):
    // the active job finishes normally, but no new automatic job may start
    // after the user turned automation off.
    if (!update && m_waiting_capture) {
        spdlog::debug("Shop: dropping the waiting automatic capture — auto-update disabled");
        m_waiting_capture.reset();
    }
    if (changed) {
        emit autoUpdateChanged(update);
    }
}

void Shop::setShopTemplate(const QString &shop_template)
{
    spdlog::debug("Shop: setting template to {}", shop_template);
    if (!m_league_settings.setShopTemplate(shop_template)) {
        spdlog::warn("Shop: the shop template could not be saved; it stays as it was");
        emit userWarning("Your shop template could not be saved, so it is left as it was. "
                         "Check the log file for details.");
        return;
    }
    m_shop_template = shop_template;
    dropWaitingCapture();
    if (!shop_template.contains(kShopTemplateItems)) {
        emit userWarning("Your shop template does not contain [items], so no items will be "
                         "posted to your forum shop."
                         "\n\n"
                         "Add [items] where the list of items should go, using the "
                         "Shop --> 'Edit Shop Template' menu item.");
    }
}

void Shop::onRefreshFinished(const RefreshOutcome &outcome)
{
    if (!m_auto_update) {
        return;
    }
    // Automatic updates are one setting for every session. This session may
    // have nothing to post: its realm serves no stashes (#643).
    if (!poe::realmServes(m_identity.realm(), poe::RealmService::Stashes)) {
        return;
    }
    // The gate (M2 D8): automatic submission requires a CLEAN completed
    // refresh. A failed refresh posts nothing; a completed-with-skips refresh
    // posts nothing either — the skipped sources' published items are stale,
    // and auto-posting them would present them to buyers as fresh.
    const auto *completed = std::get_if<CompletedRefresh>(&outcome);
    if (!completed) {
        spdlog::debug("Shop: no automatic submission — the refresh failed");
        return;
    }
    if (!completed->skipped.empty()) {
        // The refresh was not clean, so it never becomes eligible — but an
        // already-waiting clean capture is still the newest clean published
        // state and survives untouched.
        spdlog::warn("Shop: no automatic submission — {} sources were skipped this refresh",
                     completed->skipped.size());
        return;
    }
    spdlog::trace("Shop::OnRefreshFinished() submitting shops");
    submitAutomaticShop();
}

void Shop::warn(Notice notice, bool automatic, const QString &message, int detail)
{
    // A manual request is always told and never uses up an automatic
    // notice; an automatic one is told the first time only.
    if (!automatic || m_warned.insert({notice, detail}).second) {
        emit userWarning(message);
    }
}

void Shop::warnIfTemplateHasNoItems(bool automatic)
{
    if (m_shop_template.contains(kShopTemplateItems)) {
        return;
    }
    spdlog::warn("Shop: the template has no [items], so the post will list no items");
    warn(Notice::TemplateWithoutItems,
         automatic,
         "Your shop template does not contain [items], so your forum shop is being "
         "updated without any items."
         "\n\n"
         "Add [items] where the list of items should go, using the "
         "Shop --> 'Edit Shop Template' menu item, and update the shop again.");
}

void Shop::record(ShopUpdate update, const ShopPost *posted)
{
    update.time = QDateTime::currentDateTime();
    spdlog::info("{}", shopUpdateSummary(update));
    if (spdlog::should_log(spdlog::level::debug)) {
        for (const QString &line : shopUpdateChangeLines(update)) {
            spdlog::debug("Shop update: {}", line);
        }
    }
    if (posted && spdlog::should_log(spdlog::level::trace)) {
        for (const auto &item : posted->items) {
            spdlog::trace("Shop update: {}", postedItemLine(item));
        }
    }
    m_updates.push_back(std::move(update));
    emit updateRecorded(m_updates.back());
}

void Shop::recordRefusal(bool automatic, const QString &reason)
{
    ShopUpdate update;
    update.trigger = automatic ? ShopUpdate::Trigger::Automatic : ShopUpdate::Trigger::ByHand;
    update.outcome = ShopUpdate::Outcome::Refused;
    update.reason = reason;
    record(std::move(update));
}

bool Shop::remember(const ShopJob &job)
{
    if (!m_league_settings.setShopPost(job.rendered.hash, writeShopPost(job.post))) {
        spdlog::warn("Shop: the hash and the items of the posted shop could not be saved, so the "
                     "next update posts it again");
        return false;
    }
    m_last_post = job.post;
    m_last_hash = job.rendered.hash;
    return true;
}

bool Shop::readyToPost(bool automatic)
{
    if (!m_buyout_manager.buyoutsLoaded()) {
        spdlog::error("Shop: not submitting the shop because the buyouts did not load.");
        recordRefusal(automatic, "your prices could not be loaded");
        warn(Notice::BuyoutsNotLoaded,
             automatic,
             "Acquisition could not load your prices, so your forum shop was not "
             "updated. Your shop threads have been left as they are."
             "\n\n"
             "Check the log file for details.");
        return false;
    }
    if (m_threads.empty()) {
        spdlog::error("Shop: cannot submit shops because shop threads are not set.");
        recordRefusal(automatic, "no forum threads are set");
        warn(Notice::NoThreads,
             automatic,
             "No forum threads have been set."
             "\n\n"
             "Use the Shop --> 'Forum shop thread...' menu item.");
        return false;
    }
    if (const QString repeated = repeatedThread(m_threads); !repeated.isEmpty()) {
        spdlog::error("Shop: cannot submit shops because thread {} is listed more than once",
                      repeated);
        recordRefusal(automatic, QString("thread %1 is listed more than once").arg(repeated));
        warn(Notice::RepeatedThread,
             automatic,
             QString("Thread %1 is listed more than once in your forum shop threads, so your "
                     "forum shop was not updated."
                     "\n\n"
                     "Use the Shop --> 'Forum shop thread...' menu item to list each "
                     "thread once.")
                 .arg(repeated));
        return false;
    }
    if (m_settings.sessionId.get().isEmpty()) {
        spdlog::error("Shop: cannot submit a shop because the POESESSID is not set");
        recordRefusal(automatic, "no POESESSID is set");
        warn(Notice::NoSession,
             automatic,
             "Cannot update forum shop threads because POESESSID has not been set."
             "\n\n"
             "Use the Shop --> 'Update shop POESESSID' menu item."
             "\n\n"
             "This is required even if you have logged in with OAuth, because the "
             "forums do not support OAuth.");
        return false;
    }
    return true;
}

void Shop::submitAutomaticShop()
{
    if (!readyToPost(true)) {
        return;
    }
    warnIfTemplateHasNoItems(true);

    // Automatic admission captures BEFORE applying the busy policy (M2 D8):
    // while a job is active, the newest clean capture becomes — or replaces —
    // the single waiting automatic capture, so the pipeline converges to the
    // newest clean snapshot instead of posting every clean refresh generation.
    auto job = captureJob(false);
    job->automatic = true;
    job->update.trigger = ShopUpdate::Trigger::Automatic;
    if (m_active_job) {
        spdlog::debug("Shop: a submission is active; holding the newest clean capture");
        m_waiting_capture = std::move(job);
        return;
    }
    m_active_job = std::move(job);
    updateStashIndex();
}

void Shop::submitShopToForum(bool force)
{
    spdlog::debug("Shop: submitting shop(s) to forums with force = {}", force);
    if (!readyToPost(false)) {
        return;
    }
    if (m_active_job) {
        spdlog::warn("Shop: cannot submit shops because the last update is not finished.");
        recordRefusal(false, "an update is already running");
        warn(Notice::Busy,
             false,
             "Your forum shop is already being updated. Try again when that update has "
             "finished.");
        return;
    }

    warnIfTemplateHasNoItems(false);

    // The complete submission input is captured by value here, at request time
    // (M2 D8): an update legally started after this point can stream deltas
    // into the published state, and this job must never read them. Only the
    // legacy stash index is still missing; it is applied to the job when it
    // arrives.
    m_active_job = captureJob(force);

    updateStashIndex();
}

ShopRenderInput Shop::captureInput(HeldBack &held_back) const
{
    ShopRenderInput input;
    input.shop_template = m_shop_template;
    input.realm = m_identity.realm();
    input.league = m_identity.league();
    std::vector<ItemInTwoTabs> in_two_tabs;
    for (const auto &[item, bo] :
         m_buyout_manager.postablePrices(m_items_manager.items(), &in_two_tabs)) {
        input.items.push_back({item->prettyName(), item->location(), bo, item->id()});
    }
    for (const auto &[item, locations] : in_two_tabs) {
        // By the header the item tree shows, whose number tells two tabs of
        // one label apart; PostedLocation, which the last post is stored
        // with, has the label alone. Two sub-tabs of a map or unique tab
        // share a header. In a map, so that a state that lasts gives the
        // same line each time.
        std::map<QString, int> copies;
        for (const ItemLocation &location : locations) {
            ++copies[(location.type() == ItemLocationType::STASH) ? "tab " + location.getHeader()
                                                                  : postedLocation(location)];
        }
        QStringList places;
        for (const auto &[place, count] : copies) {
            places << (count == 1 ? place : QString("%1 places in %2").arg(count).arg(place));
        }
        held_back.in_two_tabs << QString("\"%1\" (%2)").arg(item->prettyName(), places.join("; "));
    }
    held_back.in_two_tabs.sort();
    for (const auto &item : m_items_manager.items()) {
        if (m_buyout_manager.noteWithholds(*item)) {
            ++held_back.do_not_index;
        }
    }
    return input;
}

void Shop::logInTwoTabs(const QStringList &in_two_tabs, bool automatic)
{
    for (const QString &line : in_two_tabs) {
        if (!automatic || !m_in_two_tabs.contains(line)) {
            spdlog::warn("Shop: not listing {}: it is in more than one place. It was probably "
                         "moved, and the tab or character it left deleted in the game, with no "
                         "refresh completed since. Refresh the tab or character it is in now, "
                         "then update the shop again.",
                         line);
        }
    }
    m_in_two_tabs = in_two_tabs;
}

std::unique_ptr<Shop::ShopJob> Shop::captureJob(bool force) const
{
    auto job = std::make_unique<ShopJob>();
    job->input = captureInput(job->held_back);
    job->threads = m_threads;
    job->force = force;
    return job;
}

void Shop::updateStashIndex()
{
    spdlog::debug("Shop: updating the stash index");

    const QString &account = m_identity.account();

    // Context-bound: the continuation is tied to this Shop, so it never runs
    // against a destroyed one. Shop stays callback-style, with no coroutines.
    m_api.getLegacyStashIndex(account, m_active_job->input.realm, m_active_job->input.league)
        .then(this,
              [this](const std::expected<poe::WebStashListWrapper, RateLimit::FetchError> &result) {
                  onStashIndexReceived(result);
              });
}

void Shop::onStashIndexReceived(
    const std::expected<poe::WebStashListWrapper, RateLimit::FetchError> &result)
{
    auto index = readStashIndex(result);
    if (!index) {
        failActiveJob(index.error());
        return;
    }
    // The index is job-local transport state: it completes the job's capture
    // and is never shared with a later job.
    m_active_job->input.tab_index = std::move(*index);
    onStashIndexUpdated();
}

void Shop::dropWaitingCapture()
{
    // An output-affecting local edit drops the waiting automatic capture (M2
    // D8): draining a pre-edit capture after the user's edit would post data
    // older than their intent while telling them the shop updated. The active
    // job's immutable capture is deliberately unaffected.
    if (m_waiting_capture) {
        spdlog::debug("Shop: dropping the waiting automatic capture — the shop input changed");
        m_waiting_capture.reset();
    }
}

void Shop::completeActiveJob()
{
    // The success terminal exit (M2 D8), the unchanged-hash no-post included.
    // Drain the newest waiting automatic capture, converging to the newest
    // clean snapshot.
    m_active_job.reset();
    if (m_waiting_capture) {
        spdlog::debug("Shop: starting the waiting automatic submission");
        m_active_job = std::move(m_waiting_capture);
        updateStashIndex();
    }
}

void Shop::failActiveJob(const Failure &failure)
{
    // The failure terminal exit (M2 D8), whatever kind of failure it is:
    // drain nothing and discard the waiting capture, leaving the input
    // revision dirty — the next clean automatic request or manual request
    // recaptures the latest published state instead of retrying a possibly
    // stale snapshot or hammering an auth/network failure.
    const bool automatic = m_active_job && m_active_job->automatic;
    // A thread whose post the forum neither confirmed nor refused (#527).
    const QString unconfirmed = m_active_job ? m_active_job->update.unconfirmed_thread : QString();
    std::optional<ShopUpdate> update;
    if (m_active_job) {
        // What it was to post is not what the threads hold: only the
        // outcome and how far it got are recorded.
        update.emplace();
        update->trigger = m_active_job->update.trigger;
        update->outcome = ShopUpdate::Outcome::Failed;
        update->reason = failure.message;
        update->threads = m_active_job->requests_completed;
        update->threads_total = m_active_job->threads.size();
        update->unconfirmed_thread = unconfirmed;
        if (failure.kind == Failure::Kind::SessionRejected) {
            update->reason = "Path of Exile rejected the POESESSID (" + failure.message + ")";
        }
    }
    m_active_job.reset();
    if (m_waiting_capture) {
        spdlog::debug("Shop: discarding the waiting automatic capture after a failed submission");
        m_waiting_capture.reset();
    }

    switch (failure.kind) {
    case Failure::Kind::Canceled:
        spdlog::debug("Shop: the submission was canceled: {}", failure.message);
        emit statusUpdate(ProgramState::Ready, "Forum shop update canceled");
        break;
    case Failure::Kind::SessionRejected:
        emit statusUpdate(ProgramState::Ready,
                          "Forum shop not updated: Path of Exile rejected the POESESSID");
        rejectPoeSession(failure.message);
        break;
    case Failure::Kind::Error:
        if (!unconfirmed.isEmpty()) {
            spdlog::error("Shop: the forum shop update was not confirmed; the post to thread {} "
                          "may have been saved: {}",
                          unconfirmed,
                          failure.message);
            emit statusUpdate(ProgramState::Ready,
                              "Forum shop update not confirmed: " + failure.message);
            warn(Notice::PostNotConfirmed,
                 automatic,
                 QString("Acquisition could not confirm that your forum shop was updated.\n\n%1"
                         "\n\nThe post to thread %2 may have been saved. Please update the shop "
                         "again later.")
                     .arg(failure.message, unconfirmed),
                 static_cast<int>(failure.cause));
            break;
        }
        spdlog::error("Shop: the forum shop was not updated: {}", failure.message);
        emit statusUpdate(ProgramState::Ready, "Forum shop not updated: " + failure.message);
        warn(Notice::SubmissionFailed,
             automatic,
             "Your forum shop was not updated.\n\n" + failure.message,
             static_cast<int>(failure.cause));
        break;
    }
    if (update) {
        record(std::move(*update));
    }
}

void Shop::rejectPoeSession(const QString &reason)
{
    // The reason names the reply that rejected it, never the POESESSID.
    spdlog::warn("Shop: rejecting POESESSID: {}", reason);
    setAutoUpdate(false);
    emit poeSessionRejected();
    warn(Notice::SessionRejected,
         false,
         "Path of Exile rejected the saved POESESSID. Acquisition has "
         "cleared it and disabled automatic forum updates as a precaution.\n\n"
         "Normal stash and character updates are unaffected.");
}

void Shop::onStashIndexUpdated()
{
    ShopJob &job = *m_active_job;
    spdlog::debug("Shop: updating {} forum shop threads", job.threads.size());

    // Every submission renders from its capture (M2 D8).
    job.rendered = renderShop(job.input);
    for (const auto &item : job.rendered.unlinked) {
        spdlog::error("Shop: cannot determine tab index for {} in {}",
                      item.pretty_name,
                      item.location.getHeader());
    }
    // An item that cannot be linked is not posted (#521). As with the
    // shortfall below, the user hears of it even when nothing needs
    // posting: every time by hand, once per session automatically.
    job.update.left_out_unlinked = job.rendered.unlinked.size();
    if (!job.rendered.unlinked.empty()) {
        warn(Notice::ItemsWithoutTabNumber,
             job.automatic,
             QString("%1 priced item(s) were left out of your forum shop because their tab is "
                     "not in pathofexile.com's list of your tabs, so they cannot be linked."
                     "\n\n"
                     "The log file names them.")
                 .arg(job.rendered.unlinked.size()));
    }

    job.update.left_out_two_tabs = job.held_back.in_two_tabs.size();
    job.update.left_out_do_not_index = job.held_back.do_not_index;
    logInTwoTabs(job.held_back.in_two_tabs, job.automatic);

    // More pages than threads (#253): the pages that fit are posted and the
    // rest are not. Checked before the unchanged-hash exit, so the user
    // hears about a standing shortfall even when nothing needs posting:
    // every time for a manual request, once per session for automatic ones.
    if (job.threads.size() < job.rendered.pages.size()) {
        const qsizetype missing = job.rendered.pages.size() - job.threads.size();
        spdlog::warn("Shop: need {} more shops defined to fit all your items.", missing);
        warn(Notice::PageShortfall,
             job.automatic,
             QString("Your forum shop needs %1 more thread(s) to list all of your "
                     "priced items. Only the first %2 page(s) are posted."
                     "\n\n"
                     "Use the Shop --> 'Forum shop thread...' menu item to add "
                     "threads.")
                 .arg(missing)
                 .arg(job.threads.size()));
    }

    // The update's record: what the post lists, against the last post.
    job.post = postOfRenderedShop(job.rendered, job.threads.size(), 0);
    job.update.listed = job.post.items.size();
    job.update.threads_total = job.threads.size();
    job.update.left_out_no_thread = job.rendered.listed.size() - job.post.items.size();
    job.update.earlier = describeEarlierPost(m_last_post);

    // Don't resubmit the shop if the data hasn't changed. The no-post case
    // is a SUCCESS terminal exit (M2 D8): it drains the waiting capture.
    if ((m_last_hash == job.rendered.hash) && !job.force) {
        spdlog::trace("Shop: skipping update because the shop hash has not changed");
        // The history reports changes to the shop as posted, and this
        // would post the same text: nothing changed. The remembered post is
        // what a confirmed post listed, and is left as it is even when an
        // item took another's slot at its price: the forum resolved the
        // slot when it saved the post (T7), so the swap is reported when a
        // post next goes out. The one post remembered without being seen is
        // this one when nothing of the last post is remembered (posted by a
        // version before #521, or its record cannot be read): the threads
        // hold the shop with this hash, and these items are taken as it,
        // with no time. A post seen to be made always has one.
        job.update.outcome = ShopUpdate::Outcome::Unchanged;
        if (!std::holds_alternative<ShopPost>(m_last_post)) {
            job.post.posted_at = std::nullopt;
            remember(job);
        }
        record(job.update);
        completeActiveJob();
        return;
    }

    // Compared only when it is to be posted: an unchanged shop lists no
    // changes, and a large one need not be compared at every refresh.
    if (const auto *last = std::get_if<ShopPost>(&m_last_post)) {
        job.update.changes = compareShopPosts(*last, job.post);
    }
    job.requests_completed = 0;
    job.attempts = 0;
    submitSingleShop();
}

void Shop::submitSingleShop()
{
    ShopJob &job = *m_active_job;

    // Finish when all threads have been updated. The persisted hash is the
    // job's own rendered hash — the successful-completion terminal exit.
    if (job.requests_completed >= job.threads.size()) {
        spdlog::debug("Shop: updated {} threads", job.threads.size());
        emit statusUpdate(ProgramState::Ready, "Shop threads updated");
        // It is now the last post.
        job.post.posted_at = QDateTime::currentSecsSinceEpoch();
        // Not saved, the forum still holds this post: the session compares
        // with it, and its hash is not known to be stored, so the next
        // update posts again (#524), and tries the save again.
        if (!remember(job)) {
            job.update.unsaved = true;
            m_last_post = job.post;
            m_last_hash.clear();
        }
        job.update.outcome = ShopUpdate::Outcome::Posted;
        job.update.threads = job.threads.size();
        record(job.update, &job.post);
        completeActiveJob();
        return;
    }

    const QString &thread = job.threads[job.requests_completed];
    spdlog::debug("Shop: updating shop thread # {}: {}", job.requests_completed + 1, thread);
    emit statusUpdate(ProgramState::Ready,
                      QString("Sending your shops to the forum, %1/%2")
                          .arg(job.requests_completed)
                          .arg(job.threads.size()));

    // First get the edit-thread page, for its CSRF token and title.
    QNetworkRequest request(QUrl(kPoeEditThread + thread));
    request.setRawHeader("Cache-Control", "max-age=0");
    request.setTransferTimeout(kEditThreadTimeout);
    QNetworkReply *reply = m_network_manager.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() { onEditPageFinished(reply); });
}

void Shop::onEditPageFinished(QNetworkReply *reply)
{
    reply->deleteLater();
    if (!m_active_job) {
        spdlog::warn("Shop: ignoring an edit page reply because no submission job is active");
        return;
    }
    const ShopJob &job = *m_active_job;
    auto page = parseEditPage(readReply(*reply), job.threads[job.requests_completed]);
    if (const auto *failure = std::get_if<Failure>(&page)) {
        failActiveJob(*failure);
        return;
    }
    const EditForm form = std::get<EditForm>(std::move(page));
    const ShopJob *posting = m_active_job.get();
    m_scheduler.callAt(m_scheduler.now() + kEditToPostDelay, this, [this, posting, form]() {
        if (m_active_job.get() == posting) {
            submitNextShop(form.title, form.hash);
        }
    });
}

void Shop::submitNextShop(const QString &title, const QString &hash)
{
    ShopJob &job = *m_active_job;
    ++job.attempts;
    spdlog::debug("Shop: posting thread # {}, attempt {}", job.requests_completed + 1, job.attempts);

    const QString content = job.requests_completed < job.rendered.pages.size()
                                ? job.rendered.pages[job.requests_completed]
                                : "Empty";
    const QByteArray data = encodeForm({{"title", decodeHtml(title)},
                                        {"content", content},
                                        {"notify_owner", "0"},
                                        {"hash", hash},
                                        {"post_submit", "Submit"}});
    QNetworkRequest request(QUrl(kPoeEditThread + job.threads[job.requests_completed]));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    request.setRawHeader("Cache-Control", "max-age=0");
    request.setTransferTimeout(kEditThreadTimeout);

    QNetworkReply *reply = m_network_manager.post(request, data);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() { onShopSubmitted(reply); });
}

void Shop::onShopSubmitted(QNetworkReply *reply)
{
    reply->deleteLater();
    if (!m_active_job) {
        spdlog::warn("Shop: ignoring a submission reply because no job is active");
        return;
    }
    ShopJob &job = *m_active_job;
    const ForumReply answer = readReply(*reply);
    const auto outcome = classifyPostReply(answer, job.threads[job.requests_completed]);

    if (const auto *failure = std::get_if<Failure>(&outcome)) {
        failActiveJob(*failure);
        return;
    }

    if (const auto *unknown = std::get_if<NotConfirmed>(&outcome)) {
        // The post may have been saved: the record names the thread rather
        // than count it either way, and the user is told so. The last
        // confirmed post stays the last post, but its hash is forgotten for
        // this session, as for a post that could not be saved: the forum
        // may hold this post, so the next update posts again even if the
        // shop is back to the confirmed one. An edit replaces the thread's
        // content, so posting it twice does no harm.
        job.update.unconfirmed_thread = job.threads[job.requests_completed];
        m_last_hash.clear();
        // The answer in HTTP terms, for whoever reads the log.
        QString answered = (answer.status == 0) ? QString("no HTTP answer")
                                                : QString("HTTP %1").arg(answer.status);
        if (answer.error != QNetworkReply::NoError) {
            answered += QString(" (%1)").arg(answer.error_string);
        }
        if (const ForumPage page = readPage(answer.body); !page.heading.isEmpty()) {
            answered += QString(", page \"%1\"").arg(page.heading);
        }
        spdlog::warn("Shop: the POST to thread {} was not confirmed: {}",
                     job.update.unconfirmed_thread,
                     answered);
        failActiveJob(error(unknown->cause, unknown->reason));
        return;
    }

    if (const auto *retry = std::get_if<RetryAfter>(&outcome)) {
        spdlog::warn("Shop: the forum asked for a retry: {}", retry->reason);
        if (retry->seconds > kMaxRateLimitWaitSeconds) {
            failActiveJob(error(Cause::RateLimited,
                                QString("The forum asks you to wait %1 seconds before posting "
                                        "again. Update the shop after that.")
                                    .arg(retry->seconds)));
            return;
        }
        if (job.attempts >= kMaxAttemptsPerThread) {
            failActiveJob(error(Cause::RetriesExhausted,
                                QString("The forum did not accept the post for thread %1 after %2 "
                                        "attempts. Its last answer was: %3")
                                    .arg(job.threads[job.requests_completed])
                                    .arg(job.attempts)
                                    .arg(retry->reason)));
            return;
        }
        // The wait is the forum's own, plus a second of margin.
        const std::chrono::milliseconds delay = std::chrono::seconds(retry->seconds + 1);
        const ShopJob *retrying = &job;
        m_scheduler.callAt(m_scheduler.now() + delay, this, [this, retrying]() {
            if (m_active_job.get() == retrying) {
                submitSingleShop();
            }
        });
        return;
    }

    ++job.requests_completed;
    job.attempts = 0;
    submitSingleShop();
}

void Shop::copyToClipboard()
{
    // Rendered on demand from the published state (#278), apart from any
    // submission: it needs no threads, posts nothing and never writes
    // shop_hash. A stash item's link carries its tab's number, which only
    // the legacy stash index gives, and that needs the POESESSID (N21). So
    // without one nothing is copied: a copy without its stash items would
    // look like the whole shop.
    if (!m_buyout_manager.buyoutsLoaded()) {
        spdlog::error("Shop: not copying the shop because the buyouts did not load.");
        emit statusUpdate(ProgramState::Ready, "Shop not copied: your prices did not load");
        warn(Notice::BuyoutsNotLoaded,
             false,
             "Acquisition could not load your prices, so your shop was not copied."
             "\n\n"
             "Check the log file for details.");
        return;
    }
    if (m_settings.sessionId.get().isEmpty()) {
        spdlog::error("Shop: cannot copy the shop because the POESESSID is not set");
        emit statusUpdate(ProgramState::Ready, "Shop not copied: no POESESSID");
        warn(Notice::NoSession,
             false,
             "Cannot copy your shop because POESESSID has not been set."
             "\n\n"
             "Use the Shop --> 'Update shop POESESSID' menu item."
             "\n\n"
             "This is required even if you have logged in with OAuth, because the "
             "stash tab numbers your shop links to are only available with a POESESSID.");
        return;
    }

    emit statusUpdate(ProgramState::Busy, "Copying the shop: reading your stash tab list");
    HeldBack held_back;
    const ShopRenderInput input = captureInput(held_back);
    // Context-bound: the continuation never runs against a destroyed Shop.
    m_api.getLegacyStashIndex(m_identity.account(), input.realm, input.league)
        .then(this,
              [this, input, held_back](
                  const std::expected<poe::WebStashListWrapper, RateLimit::FetchError> &result) {
                  onCopyIndexReceived(result, input, held_back);
              });
}

void Shop::onCopyIndexReceived(
    const std::expected<poe::WebStashListWrapper, RateLimit::FetchError> &result,
    ShopRenderInput input,
    const HeldBack &held_back)
{
    auto index = readStashIndex(result);
    if (!index) {
        const Failure &failure = index.error();
        switch (failure.kind) {
        case Failure::Kind::Canceled:
            emit statusUpdate(ProgramState::Ready, "Shop not copied: the request was canceled");
            break;
        case Failure::Kind::SessionRejected:
            emit statusUpdate(ProgramState::Ready,
                              "Shop not copied: Path of Exile rejected the POESESSID");
            rejectPoeSession(failure.message);
            break;
        case Failure::Kind::Error:
            spdlog::error("Shop: the shop was not copied: {}", failure.message);
            emit statusUpdate(ProgramState::Ready, "Shop not copied: " + failure.message);
            warn(Notice::SubmissionFailed,
                 false,
                 "Your shop was not copied.\n\n" + failure.message,
                 static_cast<int>(failure.cause));
            break;
        }
        return;
    }
    input.tab_index = std::move(*index);
    const RenderedShop rendered = renderShop(input);
    for (const auto &item : rendered.unlinked) {
        spdlog::error("Shop: cannot determine tab index for {} in {}",
                      item.pretty_name,
                      item.location.getHeader());
    }
    logInTwoTabs(held_back.in_two_tabs, false);
    // Items left out because their tab is not in the stash tab list, because
    // they are in two tabs, or because the game marks them.
    QString left_out = rendered.unlinked.empty()
                           ? QString()
                           : QString("; %1 item(s) left out, their tab is not in your stash "
                                     "tab list")
                                 .arg(rendered.unlinked.size());
    if (!held_back.in_two_tabs.isEmpty()) {
        left_out += QString("; %1 item(s) left out, they are in more than one tab (the log names "
                            "them)")
                        .arg(held_back.in_two_tabs.size());
    }
    if (held_back.do_not_index > 0) {
        left_out += QString("; %1 priced item(s) left out, marked \"Do not index\" in the game")
                        .arg(held_back.do_not_index);
    }
    if (rendered.pages.isEmpty()) {
        emit statusUpdate(ProgramState::Ready,
                          left_out.isEmpty() ? "Shop not copied: nothing is priced"
                                             : "Shop not copied" + left_out);
        return;
    }
    QGuiApplication::clipboard()->setText(rendered.pages.join(kCopyPageSeparator));
    const qsizetype pages = rendered.pages.size();
    emit statusUpdate(ProgramState::Ready,
                      QString("Shop copied to the clipboard: %1 %2")
                              .arg(pages)
                              .arg(pages == 1 ? "page" : "pages")
                          + left_out);
}
