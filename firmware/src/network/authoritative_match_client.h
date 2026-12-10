#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

// A verified human Auth session supplies both fields together. Keep the
// bearer token in memory and refresh it through the session provider.
struct MatchSession {
    const char* accountId;
    const char* accessToken;
};

enum class MatchAction { Start, Move, Quit, Cancel };

enum class MatchRequestStatus {
    Accepted,
    RetrySameAction,
    RefreshMatch,
    NeedsSession,
    AccessDenied,
    Rejected,
    PendingAction,
    NoPendingAction,
    StorageError,
    InvalidRequest,
};

struct MatchRequestResult {
    MatchRequestStatus status = MatchRequestStatus::InvalidRequest;
    int httpStatus = 0;
    bool outboxCleared = false;
    char actionId[37] = {};
    JsonDocument payload;
};

// The authoritative online API draft is disabled on hosted deployments.
// Call this adapter from one application task, using a trusted HTTPS origin
// and the corresponding root CA. The adapter leaves offline games alone.
class AuthoritativeMatchClient {
public:
    AuthoritativeMatchClient(const char* projectOrigin, const char* publicApiKey, const char* rootCaPem);

    // Mount without formatting. A failure leaves existing saves on disk.
    bool beginOutbox();

    // Stage one immutable action per account/match before sending it.
    MatchRequestStatus submit(const MatchSession& session, const char* matchId, MatchAction action,
                              int32_t expectedVersion, int column, MatchRequestResult& result);
    MatchRequestStatus retry(const MatchSession& session, const char* matchId, MatchRequestResult& result);

    // Use after an explicit reconciliation decision. Never drops a different
    // action that might have been staged after a previous acknowledgement.
    bool discardPending(const MatchSession& session, const char* matchId, const char* actionId);

    MatchRequestStatus snapshot(const MatchSession& session, const char* matchId, MatchRequestResult& result);
    MatchRequestStatus list(const MatchSession& session, const char* beforeCreatedAt, const char* beforeMatchId,
                            MatchRequestResult& result);

private:
    const char* _projectOrigin;
    const char* _publicApiKey;
    const char* _rootCaPem;

    MatchRequestStatus send(const MatchSession& session, const char* rpc, const JsonDocument& request,
                            MatchRequestResult& result);
};
