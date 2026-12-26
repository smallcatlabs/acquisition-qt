// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Tom Holz
// Decisions: network-redesign

#include <QTest>

#include <QNetworkReply>
#include <QNetworkRequest>

#include <deque>
#include <string>

#include "fakenetwork.h"
#include "ratelimit/ratelimit.h"
#include "ratelimit/ratelimitpolicy.h"
#include "testsuite.h"
#include "util/spdlog_qt.h" // IWYU pragma: keep

// The total-parse suite (network-redesign spec, D8 and "Testing plan"
// item 3): RateLimitPolicy::Parse either yields a policy whose every
// triplet is three in-range integers, or a description of the first
// grammar failure. The malformed vectors below include the previous
// parser's UB inputs (missing per-rule headers parsed to a [""] list and
// read out of bounds) — they are ordinary test vectors now.

// moc-lexer note (see tst_workerupdate.cpp): declare the Q_OBJECT class
// before any helpers containing string literals with '//' in them.
class RateLimitPolicyTest : public QObject
{
    Q_OBJECT

private slots:
    void parsesSingleRulePolicy();
    void parsesMultiRuleMultiItemPolicy();
    void statusReflectsWorstItem_data();
    void statusReflectsWorstItem();
    void everyStatusHasItsName();
    void malformedHeadersFailToParse_data();
    void malformedHeadersFailToParse();
    void fullLimitIsWaitedOutFromTheLastReply_data();
    void fullLimitIsWaitedOutFromTheLastReply();
    void longestFullLimitOfAnyRuleDecides();
    void clockSetBackDoesNotLengthenTheWait();
    void unreportedRequestsCountAgainstTheLimits_data();
    void unreportedRequestsCountAgainstTheLimits();
};

namespace {

    FakeNetworkReply headerReply(const QList<QNetworkReply::RawHeaderPair> &headers)
    {
        return FakeNetworkReply(QNetworkRequest(QUrl("https://api.example.test/x")),
                                "",
                                QNetworkReply::NoError,
                                nullptr,
                                headers,
                                200);
    }

    FakeNetworkReply accountReply(const QByteArray &limit, const QByteArray &state)
    {
        return headerReply({
            {"X-Rate-Limit-Policy", "test-policy"},
            {"X-Rate-Limit-Rules", "Account"},
            {"X-Rate-Limit-Account", limit},
            {"X-Rate-Limit-Account-State", state},
        });
    }

    RateLimit::Event eventAt(const QDateTime &time)
    {
        RateLimit::Event event{};
        event.request_time = time;
        event.received_time = time;
        event.reply_time = time;
        event.reply_status = 200;
        return event;
    }

    // Event times, as seconds before the newest event, newest first.
    using Ages = QList<int>;

    std::deque<RateLimit::Event> historyOf(const QDateTime &newest, const Ages &ages)
    {
        std::deque<RateLimit::Event> history;
        for (const int age : ages) {
            history.push_back(eventAt(newest.addSecs(-age)));
        }
        return history;
    }

} // namespace

void RateLimitPolicyTest::parsesSingleRulePolicy()
{
    auto reply = headerReply({
        {"X-Rate-Limit-Policy", "test-policy"},
        {"X-Rate-Limit-Rules", "Ip"},
        {"X-Rate-Limit-Ip", "30:60:120"},
        {"X-Rate-Limit-Ip-State", "0:60:0"},
    });
    const auto policy = RateLimitPolicy::Parse(&reply);
    QVERIFY(policy.has_value());
    QCOMPARE(policy->name(), QString("test-policy"));
    QCOMPARE(policy->status(), RateLimit::Status::OK);
    QCOMPARE(policy->maximum_hits(), 30);
    QCOMPARE(policy->rules().size(), size_t(1));
    QCOMPARE(policy->rules()[0].name(), QString("Ip"));
    QCOMPARE(policy->rules()[0].items().size(), size_t(1));
    const auto &item = policy->rules()[0].items()[0];
    QCOMPARE(item.limit().hits(), 30);
    QCOMPARE(item.limit().period(), 60);
    QCOMPARE(item.limit().restriction(), 120);
    QCOMPARE(item.state().hits(), 0);
}

void RateLimitPolicyTest::parsesMultiRuleMultiItemPolicy()
{
    // The real API serves tiered rules like this (see the captured example
    // in tst_networkcapture.cpp).
    auto reply = headerReply({
        {"X-Rate-Limit-Policy", "backend-item-request-limit"},
        {"X-Rate-Limit-Rules", "Account,Ip"},
        {"X-Rate-Limit-Account", "6:4:10"},
        {"X-Rate-Limit-Account-State", "1:4:0"},
        {"X-Rate-Limit-Ip", "9:4:10,180:60:300"},
        {"X-Rate-Limit-Ip-State", "2:4:0,18:60:0"},
    });
    const auto policy = RateLimitPolicy::Parse(&reply);
    QVERIFY(policy.has_value());
    QCOMPARE(policy->rules().size(), size_t(2));
    QCOMPARE(policy->rules()[1].items().size(), size_t(2));
    QCOMPARE(policy->maximum_hits(), 180);
    QCOMPARE(policy->status(), RateLimit::Status::OK);
}

void RateLimitPolicyTest::statusReflectsWorstItem_data()
{
    QTest::addColumn<QByteArray>("state");
    QTest::addColumn<RateLimit::Status>("expected");

    QTest::newRow("ok") << QByteArray("29:60:0") << RateLimit::Status::OK;
    QTest::newRow("borderline") << QByteArray("30:60:0") << RateLimit::Status::BORDERLINE;
    QTest::newRow("violation") << QByteArray("31:60:60") << RateLimit::Status::VIOLATION;
}

void RateLimitPolicyTest::statusReflectsWorstItem()
{
    QFETCH(QByteArray, state);
    QFETCH(RateLimit::Status, expected);

    auto reply = headerReply({
        {"X-Rate-Limit-Policy", "test-policy"},
        {"X-Rate-Limit-Rules", "Ip"},
        {"X-Rate-Limit-Ip", "30:60:120"},
        {"X-Rate-Limit-Ip-State", state},
    });
    const auto policy = RateLimitPolicy::Parse(&reply);
    QVERIFY(policy.has_value());
    QCOMPARE(policy->status(), expected);
}

// The names the reports in the log and the rate limit window give a status.
// The log formats a status by the same names.
void RateLimitPolicyTest::everyStatusHasItsName()
{
    using enum RateLimit::Status;
    QCOMPARE(RateLimit::StatusName(OK), QString("OK"));
    QCOMPARE(RateLimit::StatusName(BORDERLINE), QString("BORDERLINE"));
    QCOMPARE(RateLimit::StatusName(VIOLATION), QString("VIOLATION"));
    QCOMPARE(RateLimit::StatusName(INVALID), QString("INVALID"));
    QCOMPARE(fmt::format("{}", VIOLATION), std::string("VIOLATION"));
}

void RateLimitPolicyTest::malformedHeadersFailToParse_data()
{
    QTest::addColumn<QList<QNetworkReply::RawHeaderPair>>("headers");

    const QByteArray kLimit = "30:60:120";
    const QByteArray kState = "0:60:0";

    QTest::newRow("no-headers-at-all") << QList<QNetworkReply::RawHeaderPair>{};
    QTest::newRow("missing-policy-name") << QList<QNetworkReply::RawHeaderPair>{
        {"X-Rate-Limit-Rules", "Ip"},
        {"X-Rate-Limit-Ip", kLimit},
        {"X-Rate-Limit-Ip-State", kState},
    };
    QTest::newRow("empty-policy-name") << QList<QNetworkReply::RawHeaderPair>{
        {"X-Rate-Limit-Policy", ""},
        {"X-Rate-Limit-Rules", "Ip"},
        {"X-Rate-Limit-Ip", kLimit},
        {"X-Rate-Limit-Ip-State", kState},
    };
    QTest::newRow("missing-rules-list") << QList<QNetworkReply::RawHeaderPair>{
        {"X-Rate-Limit-Policy", "p"},
        {"X-Rate-Limit-Ip", kLimit},
        {"X-Rate-Limit-Ip-State", kState},
    };
    QTest::newRow("empty-rules-list") << QList<QNetworkReply::RawHeaderPair>{
        {"X-Rate-Limit-Policy", "p"},
        {"X-Rate-Limit-Rules", ""},
    };
    QTest::newRow("empty-rule-name") << QList<QNetworkReply::RawHeaderPair>{
        {"X-Rate-Limit-Policy", "p"},
        {"X-Rate-Limit-Rules", "Ip,"},
        {"X-Rate-Limit-Ip", kLimit},
        {"X-Rate-Limit-Ip-State", kState},
    };
    // The previous parser's out-of-bounds input: a named rule with no
    // per-rule headers split to [""] and indexed past the end.
    QTest::newRow("missing-limit-header") << QList<QNetworkReply::RawHeaderPair>{
        {"X-Rate-Limit-Policy", "p"},
        {"X-Rate-Limit-Rules", "Ip"},
        {"X-Rate-Limit-Ip-State", kState},
    };
    QTest::newRow("missing-state-header") << QList<QNetworkReply::RawHeaderPair>{
        {"X-Rate-Limit-Policy", "p"},
        {"X-Rate-Limit-Rules", "Ip"},
        {"X-Rate-Limit-Ip", kLimit},
    };
    QTest::newRow("unequal-list-lengths") << QList<QNetworkReply::RawHeaderPair>{
        {"X-Rate-Limit-Policy", "p"},
        {"X-Rate-Limit-Rules", "Ip"},
        {"X-Rate-Limit-Ip", "30:60:120,60:300:600"},
        {"X-Rate-Limit-Ip-State", kState},
    };
    QTest::newRow("short-triplet") << QList<QNetworkReply::RawHeaderPair>{
        {"X-Rate-Limit-Policy", "p"},
        {"X-Rate-Limit-Rules", "Ip"},
        {"X-Rate-Limit-Ip", "30:60"},
        {"X-Rate-Limit-Ip-State", kState},
    };
    QTest::newRow("long-triplet") << QList<QNetworkReply::RawHeaderPair>{
        {"X-Rate-Limit-Policy", "p"},
        {"X-Rate-Limit-Rules", "Ip"},
        {"X-Rate-Limit-Ip", "30:60:120:5"},
        {"X-Rate-Limit-Ip-State", kState},
    };
    QTest::newRow("non-numeric-field") << QList<QNetworkReply::RawHeaderPair>{
        {"X-Rate-Limit-Policy", "p"},
        {"X-Rate-Limit-Rules", "Ip"},
        {"X-Rate-Limit-Ip", "30:sixty:120"},
        {"X-Rate-Limit-Ip-State", kState},
    };
    // A zero-hit limit is meaningless as a lookback, and a zero to divide by.
    QTest::newRow("zero-hit-limit") << QList<QNetworkReply::RawHeaderPair>{
        {"X-Rate-Limit-Policy", "p"},
        {"X-Rate-Limit-Rules", "Ip"},
        {"X-Rate-Limit-Ip", "0:60:120"},
        {"X-Rate-Limit-Ip-State", kState},
    };
    QTest::newRow("zero-period") << QList<QNetworkReply::RawHeaderPair>{
        {"X-Rate-Limit-Policy", "p"},
        {"X-Rate-Limit-Rules", "Ip"},
        {"X-Rate-Limit-Ip", "30:0:120"},
        {"X-Rate-Limit-Ip-State", "0:0:0"},
    };
    QTest::newRow("negative-state-hits") << QList<QNetworkReply::RawHeaderPair>{
        {"X-Rate-Limit-Policy", "p"},
        {"X-Rate-Limit-Rules", "Ip"},
        {"X-Rate-Limit-Ip", kLimit},
        {"X-Rate-Limit-Ip-State", "-1:60:0"},
    };
    QTest::newRow("negative-restriction") << QList<QNetworkReply::RawHeaderPair>{
        {"X-Rate-Limit-Policy", "p"},
        {"X-Rate-Limit-Rules", "Ip"},
        {"X-Rate-Limit-Ip", "30:60:-1"},
        {"X-Rate-Limit-Ip-State", kState},
    };
    QTest::newRow("mismatched-periods") << QList<QNetworkReply::RawHeaderPair>{
        {"X-Rate-Limit-Policy", "p"},
        {"X-Rate-Limit-Rules", "Ip"},
        {"X-Rate-Limit-Ip", kLimit},
        {"X-Rate-Limit-Ip-State", "0:30:0"},
    };
}

void RateLimitPolicyTest::malformedHeadersFailToParse()
{
    QFETCH(QList<QNetworkReply::RawHeaderPair>, headers);

    auto reply = headerReply(headers);
    const auto policy = RateLimitPolicy::Parse(&reply);
    QVERIFY(!policy.has_value());
    QVERIFY(!policy.error().isEmpty());
}

void RateLimitPolicyTest::fullLimitIsWaitedOutFromTheLastReply_data()
{
    QTest::addColumn<QByteArray>("limit");
    QTest::addColumn<QByteArray>("state");
    QTest::addColumn<Ages>("ages");
    QTest::addColumn<int>("expected_wait_secs");

    // The server counts every client of the account, so a limit can be full
    // when few of the requests in it are ours (#709).
    QTest::newRow("another tool filled most of the limit")
        << QByteArray("10:15:60,30:60:300") << QByteArray("2:15:0,30:60:0") << Ages{0, 302} << 61;

    Ages spread(30, 45);
    spread.front() = 0;
    QTest::newRow("our own requests, spread out")
        << QByteArray("10:15:60,30:60:300") << QByteArray("1:15:0,30:60:0") << spread << 61;

    QTest::newRow("stash, short limit")
        << QByteArray("15:10:60,30:300:300") << QByteArray("15:10:0,15:300:0") << Ages(15, 0) << 11;
    QTest::newRow("stash, long limit")
        << QByteArray("15:10:60,30:300:300") << QByteArray("1:10:0,30:300:0") << Ages(30, 0) << 301;
}

void RateLimitPolicyTest::fullLimitIsWaitedOutFromTheLastReply()
{
    QFETCH(QByteArray, limit);
    QFETCH(QByteArray, state);
    QFETCH(Ages, ages);
    QFETCH(int, expected_wait_secs);

    auto reply = accountReply(limit, state);
    auto policy = RateLimitPolicy::Parse(&reply);
    QVERIFY(policy.has_value());

    // A few seconds old, so that a wait counted from now is told apart.
    const QDateTime last = QDateTime::currentDateTime().addSecs(-3);
    const QDateTime next = policy->GetNextSafeSend(last, historyOf(last, ages), 0);
    QCOMPARE(last.msecsTo(next), qint64(expected_wait_secs) * 1000);
}

void RateLimitPolicyTest::longestFullLimitOfAnyRuleDecides()
{
    // The legacy website's policy: an Ip rule beside the Account rule.
    auto reply = headerReply({
        {"X-Rate-Limit-Policy", "backend-item-request-limit"},
        {"X-Rate-Limit-Rules", "Account,Ip"},
        {"X-Rate-Limit-Account", "30:60:60,100:1800:600"},
        {"X-Rate-Limit-Account-State", "30:60:0,99:1800:0"},
        {"X-Rate-Limit-Ip", "45:60:120,180:1800:600"},
        {"X-Rate-Limit-Ip-State", "30:60:0,180:1800:0"},
    });
    auto policy = RateLimitPolicy::Parse(&reply);
    QVERIFY(policy.has_value());

    const QDateTime last = QDateTime::currentDateTime();
    const QDateTime next = policy->GetNextSafeSend(last, historyOf(last, Ages{0}), 0);
    QCOMPARE(last.msecsTo(next), qint64(1801) * 1000);
}

void RateLimitPolicyTest::clockSetBackDoesNotLengthenTheWait()
{
    // The state was reported before the clock was set back an hour, so its
    // time is ahead of the clock. No request of ours is needed for it: a HEAD
    // can report a full limit too.
    auto reply = accountReply("30:60:300", "30:60:0");
    auto policy = RateLimitPolicy::Parse(&reply);
    QVERIFY(policy.has_value());

    const QDateTime before = QDateTime::currentDateTime();
    const QDateTime next = policy->GetNextSafeSend(before.addSecs(3600), {}, 0);
    const QDateTime after = QDateTime::currentDateTime();
    QCOMPARE_GE(next, before.addSecs(61));
    QCOMPARE_LE(next, after.addSecs(61));
}

void RateLimitPolicyTest::unreportedRequestsCountAgainstTheLimits_data()
{
    QTest::addColumn<QByteArray>("state");
    QTest::addColumn<Ages>("ages");
    QTest::addColumn<int>("reported_secs_ago");
    QTest::addColumn<int>("expected_wait_secs"); // 0 is at once

    // character-list's limits. A request that got no answer may have been
    // counted, so it is added to the state until the state is one period old,
    // and alone after that.
    QTest::newRow("one lost request, after the state has cleared")
        << QByteArray("1:10:0,5:300:0") << Ages{0} << 1000 << 0;
    QTest::newRow("four lost requests leave room for one")
        << QByteArray("1:10:0,5:300:0") << Ages{20, 30, 40, 50} << 1000 << 0;
    QTest::newRow("one lost request fills the short limit")
        << QByteArray("1:10:0,1:300:0") << Ages{0} << 1 << 10;
    QTest::newRow("two lost requests fill the short limit alone")
        << QByteArray("0:10:0,0:300:0") << Ages{2, 5} << 1000 << 6;
    QTest::newRow("five lost requests fill the long limit alone")
        << QByteArray("1:10:0,5:300:0") << Ages{20, 30, 40, 50, 60} << 1000 << 241;
}

void RateLimitPolicyTest::unreportedRequestsCountAgainstTheLimits()
{
    QFETCH(QByteArray, state);
    QFETCH(Ages, ages);
    QFETCH(int, reported_secs_ago);
    QFETCH(int, expected_wait_secs);

    auto reply = accountReply("2:10:60,5:300:300", state);
    auto policy = RateLimitPolicy::Parse(&reply);
    QVERIFY(policy.has_value());

    // Qt warns when a line of the report has no place for its value.
    QTest::failOnWarning();
    const QDateTime before = QDateTime::currentDateTime();
    const QDateTime next = policy->GetNextSafeSend(before.addSecs(-reported_secs_ago),
                                                   historyOf(before, ages),
                                                   ages.size());
    const QDateTime after = QDateTime::currentDateTime();
    QCOMPARE_GE(next, before.addSecs(expected_wait_secs));
    QCOMPARE_LE(next, after.addSecs(expected_wait_secs));
}

ACQ_TEST_GUILESS_MAIN(RateLimitPolicyTest)

#include "tst_ratelimitpolicy.moc"
