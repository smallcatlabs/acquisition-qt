// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2023 Tom Holz
// Decisions: network-redesign

#pragma once

#include <QCoroTask>

#include <chrono>
#include <deque>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <stop_token>

#include <QFuture>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

#include "ratelimit/fetcherror.h"
#include "ratelimit/gate.h"
#include "ratelimit/ratelimitedrequest.h"
#include "ratelimit/scheduler.h"

class NetworkCapture;
class NetworkManager;
class PolicyPump;
class RateLimitPolicy;
// The generated moc file registers signals/slots that take a RateLimitPolicy,
// so it needs the full type, not the forward declaration (GCC 16
// -Wsfinae-incomplete, issue #217).
Q_MOC_INCLUDE("ratelimit/ratelimitpolicy.h")

// The hub (D4): which policy each endpoint belongs to, endpoint setup by a HEAD
// request, the gate, and capture. Every endpoint the hub knows is in exactly
// one state, Unknown -> Probing -> Established, and any setup failure returns
// it to Unknown under a cooldown. The first submission for an unknown endpoint
// parks and sends the HEAD without blocking (F5); submissions that arrive
// during setup park behind it in order. A setup failure completes the parked
// requests with FetchError values; it never ends the application.
class RateLimiter : public QObject
{
    Q_OBJECT

public:
    // Create a rate limiter. The scheduler is injectable for tests; by
    // default the hub runs on its own precise timers.
    explicit RateLimiter(NetworkManager &network_manager, RateLimit::Scheduler *scheduler = nullptr);

    ~RateLimiter();

    // Submit a request and get the future its outcome arrives on (D1): body
    // bytes on success, a FetchError value otherwise. The token is the
    // caller's cancellation channel (D2); callers with no abort story pass a
    // default, never-stopped one. Virtual so tests can substitute an offline
    // fake (tests/fakenetwork.h).
    //
    // A submission that breaks a rule the hub depends on is refused, in
    // every build: one that arrives on a thread other than the hub's, or at
    // a hub that does not live on the application's main thread (F5), or
    // whose request carries no transfer timeout (F60; the facade sets it,
    // network-redesign D7). A refusal is logged at error, parks and sends
    // nothing, and its future is finished with an Internal error.
    //
    // The future may already be finished when it is returned (a refusal, or
    // the cooldown fail-fast path), which is safe: a continuation attached
    // to a finished future still runs.
    virtual QFuture<RateLimit::FetchOutcome> submitFuture(const QString &endpoint,
                                                          QNetworkRequest network_request,
                                                          std::stop_token token = {});

    // Start recording every rate-limited exchange to a JSONL capture file
    // (see docs/design/network-ground-truth.md). Call before the first
    // submission so no pump is created without the capture hook.
    void enableCapture(const QString &file_path);

signals:
    // Emitted when one of the policy pumps has signalled a policy update.
    void policyUpdate(const RateLimitPolicy &policy);

    // Emitted when a request has been added to a queue. Parked traffic is
    // labelled by endpoint until the endpoint is established, then by
    // policy name.
    void queueUpdate(const QString &policy_name, int queued_requests);

    // The soonest-ending pause of a second or more, in whole seconds rounded
    // up, once a second while one lasts; then 0 (with no policy name) once
    // when none is left.
    void paused(int seconds, const QString &policy_name);

private: // reactions to signals
    // Received from the status timer, each second while it runs.
    void sendStatusUpdate();

    // Received from individual policy pumps.
    void onPolicyUpdated(const RateLimitPolicy &policy);

    // Received from individual policy pumps.
    void onQueueUpdated(const QString &policy_name, int queued_requests);

    // Received from individual policy pumps: starts the status timer.
    void onPumpPaused();

    // Received from individual policy pumps.
    void onViolation(const QString &policy_name);

private:
    // The test-only seam into the hub, as for the worker: only named a
    // friend here and defined in a test-only header
    // (tests/ratelimitertestaccess.h).
    friend class RateLimiterTestAccess;

    // An entry parked while its endpoint is Probing. The hub owns the entry
    // (and therefore its promise) until setup resolves and it is either
    // forwarded to a pump or completed here.
    //
    // A parked entry whose token stops is pruned: the callback fires
    // synchronously inside request_stop(), so it only schedules the prune on
    // the scheduler — the same queued-resume discipline the gate and the
    // sleep primitive use, so request_stop() returns before anything is
    // completed or destroyed. Cancellation never installs a cooldown and
    // never abandons the probe: the HEAD continues and teaches the topology
    // even when every entry behind it is gone (D4).
    // std::stop_callback is neither movable nor copyable, so it is held
    // indirectly — the parked deque has to stay movable for erase().
    using PruneCallback = std::stop_callback<std::function<void()>>;

    struct ParkedEntry
    {
        std::unique_ptr<RateLimitedRequest> entry;
        std::unique_ptr<PruneCallback> prune;
    };

    // What a setup failure leaves behind: the fail-fast window and the
    // failure's shape, replayed to submissions arriving inside it.
    struct SetupFailure
    {
        std::chrono::milliseconds cooldown_until;
        RateLimit::FetchError::Kind kind;
        QNetworkReply::NetworkError error;
        int http_status;
        QString message;
    };

    // The setup coroutine for one endpoint: acquire the gate's exclusive
    // HEAD permit, probe, then establish or fail. Its body is catch-all
    // wrapped (no exception escapes a root coroutine).
    QCoro::Task<> probeEndpoint(QString endpoint, QNetworkRequest request);

    // Classify a landed HEAD reply and transition the endpoint.
    void processHeadResponse(const QString &endpoint,
                             const QNetworkRequest &request,
                             QNetworkReply *reply);

    // Probing -> Established: create-or-join the pump by policy name,
    // update it from the HEAD reply, and forward the parked entries in
    // submission order. A HEAD 429's hold (a deadline on the scheduler's
    // clock) is applied first (D4).
    void establishEndpoint(const QString &endpoint,
                           QNetworkReply *head_reply,
                           const QString &policy_name,
                           std::optional<std::chrono::milliseconds> hold_until);

    // Probing -> Unknown under a cooldown: fail every parked entry with the
    // FetchError the failure's shape describes.
    void failSetup(const QString &endpoint, SetupFailure failure);

    // Complete a parked entry with the setup failure's FetchError.
    void completeWithFailure(RateLimitedRequest &entry, const SetupFailure &failure);

    // Park an entry behind an in-flight (or about to be fired) HEAD probe,
    // installing its cancellation prune.
    void parkEntry(const QString &endpoint, std::unique_ptr<RateLimitedRequest> entry);

    // Drop a parked entry whose token stopped, completing it Canceled.
    // Scheduled, never called from inside request_stop().
    void pruneParkedEntry(const QString &endpoint, unsigned long id);

    // Log extra details about the HEAD request and replies
    void logSetupReply(const QNetworkRequest &request, const QNetworkReply *reply);

    // Get or create the policy pump for the given endpoint.
    PolicyPump &getPump(const QString &endpoint, const QString &policy_name);

    // This function is passed to individual pumps via a bound
    // function so they can send network requests without having
    // to know anything about OAuth.
    QNetworkReply *sendRequest(const QNetworkRequest &network_request);

    // Reference to the Application's network access manager.
    NetworkManager &m_network_manager;

    // The clock/timer driving the gate and the pumps: the injected one, or
    // the owned production scheduler. Declared before everything that
    // references it.
    RateLimit::TimerScheduler m_own_scheduler;
    RateLimit::Scheduler &m_scheduler;

    // The layer-1 gate (D5): every send the pumps and the setup path
    // dispatch acquires it. Declared before the pumps so it outlives
    // them.
    RateLimit::Gate m_gate{m_scheduler};

    // Research instrument shared by all policy pumps; null unless
    // capture is enabled.
    std::unique_ptr<NetworkCapture> m_capture;

    // The once-a-second status timer: a pause starts it and its end stops it.
    QTimer m_update_timer{this};

    // Whether the last Paused emitted reported a pause, so that its end is
    // reported once.
    bool m_reporting_pause{false};

    // Probing endpoints and their parked entries, in submission order.
    std::map<QString, std::deque<ParkedEntry>> m_probing;

    // Endpoints under a setup-failure cooldown (D4): submissions inside
    // the window fail fast with the recorded failure, no probe sent.
    std::map<QString, SetupFailure> m_cooldowns;

    std::list<std::unique_ptr<PolicyPump>> m_pumps;
    std::map<QString, PolicyPump *> m_pump_by_policy;
    std::map<QString, PolicyPump *> m_pump_by_endpoint;

    unsigned int m_violation_count{0};

    // Probe task handles (owned, never fire-and-forget). Completed handles are
    // swept when a new probe starts; a live handle is never destroyed
    // mid-session. Declared LAST so they destruct FIRST, before any member a
    // detached frame could observe.
    std::list<QCoro::Task<>> m_probe_tasks;
};
