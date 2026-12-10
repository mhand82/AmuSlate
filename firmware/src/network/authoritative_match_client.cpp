#include "authoritative_match_client.h"

#include <HTTPClient.h>
#include <LittleFS.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_system.h>
#include <mbedtls/base64.h>
#include <memory>

namespace {
constexpr const char* OUTBOX_DIR = "/match-outbox";
constexpr size_t OUTBOX_PATH_BYTES = 100;
constexpr size_t MAX_PENDING_BYTES = 384;
constexpr size_t MAX_RESPONSE_BYTES = 8192;
constexpr uint16_t TIMEOUT_MS = 8000;

enum class PendingStatus { Missing, Loaded, Broken };

struct PendingAction {
    MatchAction kind;
    int32_t version;
    int column;
    char id[37];
};

const char* rpcName(MatchAction kind) {
    switch (kind) {
        case MatchAction::Start: return "start_authoritative_match";
        case MatchAction::Move: return "apply_authoritative_command";
        case MatchAction::Quit: return "quit_authoritative_match";
        case MatchAction::Cancel: return "cancel_authoritative_match";
    }
    return nullptr;
}

bool isUuid(const char* value) {
    if (!value || strlen(value) != 36) return false;
    for (size_t i = 0; i < 36; ++i) {
        const char c = value[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (c != '-') return false;
        } else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
    }
    return true;
}

bool isJwtShape(const char* value) {
    if (!value) return false;
    const size_t length = strnlen(value, 4097);
    if (length == 0 || length > 4096) return false;
    size_t periods = 0;
    size_t segmentLength = 0;
    for (size_t i = 0; i < length; ++i) {
        const char c = value[i];
        if (c == '.') {
            if (segmentLength == 0) return false;
            ++periods;
            segmentLength = 0;
        } else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                   (c >= '0' && c <= '9') || c == '-' || c == '_') {
            ++segmentLength;
        } else {
            return false;
        }
    }
    return periods == 2 && segmentLength > 0;
}

bool hasMatchingSubject(const MatchSession& session) {
    if (!isUuid(session.accountId) || !isJwtShape(session.accessToken)) return false;
    const char* first = strchr(session.accessToken, '.') + 1;
    const char* last = strchr(first, '.');
    const size_t length = last - first;
    if (length % 4 == 1) return false;

    String encoded;
    if (!encoded.reserve(length + 3)) return false;
    for (const char* p = first; p < last; ++p) {
        encoded += *p == '-' ? '+' : *p == '_' ? '/' : *p;
    }
    while (encoded.length() % 4) encoded += '=';
    const size_t capacity = encoded.length() / 4 * 3;
    std::unique_ptr<uint8_t[]> payload(new (std::nothrow) uint8_t[capacity]);
    size_t used = 0;
    if (!payload || mbedtls_base64_decode(payload.get(), capacity, &used,
        reinterpret_cast<const uint8_t*>(encoded.c_str()), encoded.length()) != 0) return false;

    // This is a local consistency check. Supabase verifies the signature.
    JsonDocument filter;
    filter["sub"] = true;
    JsonDocument claims;
    if (deserializeJson(claims, payload.get(), used, DeserializationOption::Filter(filter))) return false;
    return strcmp(claims["sub"] | "", session.accountId) == 0;
}

bool isHttpsOrigin(const char* origin) {
    constexpr char prefix[] = "https://";
    if (!origin || strncmp(origin, prefix, sizeof(prefix) - 1) != 0) return false;
    const char* host = origin + sizeof(prefix) - 1;
    if (!*host) return false;
    for (const char* p = host; *p; ++p) {
        const char c = *p;
        if (c == '/' && p > host && !p[1]) return true;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '.' || c == '-' || c == ':')) return false;
    }
    return true;
}

void createUuid(char (&value)[37]) {
    uint8_t bytes[16];
    esp_fill_random(bytes, sizeof(bytes));
    bytes[6] = (bytes[6] & 0x0f) | 0x40;
    bytes[8] = (bytes[8] & 0x3f) | 0x80;
    constexpr char hex[] = "0123456789abcdef";
    size_t offset = 0;
    for (size_t i = 0; i < sizeof(bytes); ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) value[offset++] = '-';
        value[offset++] = hex[bytes[i] >> 4];
        value[offset++] = hex[bytes[i] & 0x0f];
    }
    value[offset] = '\0';
}

bool validAction(MatchAction action, int32_t version, int column) {
    return rpcName(action) && version >= 1 && version < INT32_MAX &&
           (action == MatchAction::Move ? (column >= 0 && column <= 6) : column == -1);
}

bool makePath(const MatchSession& session, const char* match, char (&path)[OUTBOX_PATH_BYTES]) {
    if (!isUuid(session.accountId) || !isUuid(match)) return false;
    snprintf(path, sizeof(path), "%s/%s_%s.json", OUTBOX_DIR, session.accountId, match);
    return true;
}

PendingStatus load(const char* path, PendingAction& action) {
    if (!LittleFS.exists(path)) return PendingStatus::Missing;
    File file = LittleFS.open(path, FILE_READ);
    if (!file || file.size() == 0 || file.size() > MAX_PENDING_BYTES) return PendingStatus::Broken;

    JsonDocument record;
    if (deserializeJson(record, file, DeserializationOption::NestingLimit(2))) return PendingStatus::Broken;
    const char* id = record["action_id"] | "";
    const char* name = record["rpc"] | "";
    int32_t version = record["expected_version"] | int32_t(0);
    int column = record["column"] | -1;
    if (!isUuid(id)) return PendingStatus::Broken;

    for (MatchAction kind : {MatchAction::Start, MatchAction::Move, MatchAction::Quit, MatchAction::Cancel}) {
        if (strcmp(name, rpcName(kind)) == 0 && validAction(kind, version, column)) {
            action = {kind, version, column, {}};
            strlcpy(action.id, id, sizeof(action.id));
            return PendingStatus::Loaded;
        }
    }
    return PendingStatus::Broken;
}

bool save(const char* path, const PendingAction& action) {
    char temporary[OUTBOX_PATH_BYTES + 4];
    snprintf(temporary, sizeof(temporary), "%s.tmp", path);
    File file = LittleFS.open(temporary, FILE_WRITE);
    if (!file) return false;

    JsonDocument record;
    record["rpc"] = rpcName(action.kind);
    record["action_id"] = action.id;
    record["expected_version"] = action.version;
    if (action.kind == MatchAction::Move) record["column"] = action.column;
    const size_t bytes = measureJson(record);
    const bool written = !record.overflowed() && bytes <= MAX_PENDING_BYTES &&
                         serializeJson(record, file) == bytes;
    file.flush();
    file.close();

    if (!written || !LittleFS.rename(temporary, path)) {
        LittleFS.remove(temporary);
        return false;
    }
    return true;
}

void reset(MatchRequestResult& result) {
    result.status = MatchRequestStatus::InvalidRequest;
    result.httpStatus = 0;
    result.outboxCleared = false;
    result.actionId[0] = '\0';
    result.payload.clear();
}

class ResponseBuffer final : public Stream {
public:
    String body;

    size_t write(uint8_t value) override { return write(&value, 1); }
    size_t write(const uint8_t* data, size_t length) override {
        if (length > MAX_RESPONSE_BYTES - size_t(body.length())) return 0;
        return body.concat(reinterpret_cast<const char*>(data), static_cast<unsigned int>(length))
            ? length : 0;
    }
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
    void flush() override {}
};

MatchRequestStatus classify(int httpStatus, const char* sqlState) {
    if (strcmp(sqlState, "40001") == 0) return MatchRequestStatus::RefreshMatch;
    if (httpStatus == 401) return MatchRequestStatus::NeedsSession;
    if (httpStatus == 403) return MatchRequestStatus::AccessDenied;
    if (strcmp(sqlState, "22023") == 0 || strcmp(sqlState, "55000") == 0) {
        return MatchRequestStatus::Rejected;
    }
    return MatchRequestStatus::RetrySameAction;
}
} // namespace

AuthoritativeMatchClient::AuthoritativeMatchClient(const char* projectOrigin, const char* publicApiKey,
                                                   const char* rootCaPem)
    : _projectOrigin(projectOrigin), _publicApiKey(publicApiKey), _rootCaPem(rootCaPem) {}

bool AuthoritativeMatchClient::beginOutbox() {
    return LittleFS.begin(false) && (LittleFS.exists(OUTBOX_DIR) || LittleFS.mkdir(OUTBOX_DIR));
}

MatchRequestStatus AuthoritativeMatchClient::submit(const MatchSession& session, const char* matchId,
                                                    MatchAction action, int32_t expectedVersion, int column,
                                                    MatchRequestResult& result) {
    reset(result);
    char path[OUTBOX_PATH_BYTES];
    if (!makePath(session, matchId, path) || !validAction(action, expectedVersion, column)) return result.status;

    PendingAction pending;
    switch (load(path, pending)) {
        case PendingStatus::Missing:
            pending = {action, expectedVersion, column, {}};
            createUuid(pending.id);
            if (!save(path, pending)) return result.status = MatchRequestStatus::StorageError;
            break;
        case PendingStatus::Broken:
            return result.status = MatchRequestStatus::StorageError;
        case PendingStatus::Loaded:
            if (pending.kind != action || pending.version != expectedVersion || pending.column != column) {
                strlcpy(result.actionId, pending.id, sizeof(result.actionId));
                return result.status = MatchRequestStatus::PendingAction;
            }
            break;
    }
    return retry(session, matchId, result);
}

MatchRequestStatus AuthoritativeMatchClient::retry(const MatchSession& session, const char* matchId,
                                                   MatchRequestResult& result) {
    reset(result);
    char path[OUTBOX_PATH_BYTES];
    if (!makePath(session, matchId, path)) return result.status;
    PendingAction pending;
    switch (load(path, pending)) {
        case PendingStatus::Missing: return result.status = MatchRequestStatus::NoPendingAction;
        case PendingStatus::Broken: return result.status = MatchRequestStatus::StorageError;
        case PendingStatus::Loaded: break;
    }
    strlcpy(result.actionId, pending.id, sizeof(result.actionId));

    JsonDocument request;
    request["p_match_id"] = matchId;
    request["p_action_id"] = pending.id;
    request["p_expected_version"] = pending.version;
    if (pending.kind == MatchAction::Move) request["p_command"]["column"] = pending.column;
    send(session, rpcName(pending.kind), request, result);
    if (result.status == MatchRequestStatus::Accepted) {
        const char* ackMatch = result.payload["match_id"] | "";
        const char* ackAction = result.payload["action_id"] | "";
        const int32_t ackVersion = result.payload["version"] | int32_t(0);
        if (strcmp(ackMatch, matchId) != 0 || strcmp(ackAction, pending.id) != 0 ||
            ackVersion != pending.version + 1) {
            result.payload.clear();
            result.status = MatchRequestStatus::RetrySameAction;
        } else {
            result.outboxCleared = discardPending(session, matchId, pending.id);
        }
    }
    return result.status;
}

bool AuthoritativeMatchClient::discardPending(const MatchSession& session, const char* matchId,
                                              const char* actionId) {
    char path[OUTBOX_PATH_BYTES];
    if (!makePath(session, matchId, path) || !isUuid(actionId)) return false;
    PendingAction pending;
    return load(path, pending) == PendingStatus::Loaded &&
           strcmp(pending.id, actionId) == 0 && LittleFS.remove(path);
}

MatchRequestStatus AuthoritativeMatchClient::snapshot(const MatchSession& session, const char* matchId,
                                                      MatchRequestResult& result) {
    reset(result);
    if (!isUuid(matchId)) return result.status;
    JsonDocument request;
    request["p_match_id"] = matchId;
    send(session, "get_authoritative_match", request, result);
    if (result.status == MatchRequestStatus::Accepted &&
        (strcmp(result.payload["match_id"] | "", matchId) != 0 || !result.payload["version"].is<int32_t>())) {
        result.payload.clear();
        result.status = MatchRequestStatus::RetrySameAction;
    }
    return result.status;
}

MatchRequestStatus AuthoritativeMatchClient::list(const MatchSession& session, const char* beforeCreatedAt,
                                                  const char* beforeMatchId, MatchRequestResult& result) {
    reset(result);
    if ((beforeCreatedAt == nullptr) != (beforeMatchId == nullptr)) return result.status;
    if (beforeMatchId && (!isUuid(beforeMatchId) || strnlen(beforeCreatedAt, 65) > 64)) return result.status;

    JsonDocument request;
    request["p_limit"] = 10;
    if (beforeMatchId) {
        request["p_before_created_at"] = beforeCreatedAt;
        request["p_before_match_id"] = beforeMatchId;
    }
    send(session, "list_authoritative_matches", request, result);
    if (result.status == MatchRequestStatus::Accepted && !result.payload.is<JsonArray>()) {
        result.payload.clear();
        result.status = MatchRequestStatus::RetrySameAction;
    }
    return result.status;
}

MatchRequestStatus AuthoritativeMatchClient::send(const MatchSession& session, const char* rpc,
                                                  const JsonDocument& request, MatchRequestResult& result) {
    if (!hasMatchingSubject(session)) {
        return result.status = MatchRequestStatus::NeedsSession;
    }
    if (!_publicApiKey || !*_publicApiKey || !_rootCaPem || !*_rootCaPem || !isHttpsOrigin(_projectOrigin) ||
        request.overflowed()) return result.status = MatchRequestStatus::InvalidRequest;
    if (WiFi.status() != WL_CONNECTED) return result.status = MatchRequestStatus::RetrySameAction;

    WiFiClientSecure tls;
    tls.setCACert(_rootCaPem);
    HTTPClient http;
    String url(_projectOrigin);
    if (url.endsWith("/")) url.remove(url.length() - 1);
    url += "/rest/v1/rpc/";
    url += rpc;
    if (!http.begin(tls, url)) return result.status = MatchRequestStatus::RetrySameAction;
    http.setConnectTimeout(TIMEOUT_MS);
    http.setTimeout(TIMEOUT_MS);
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    http.addHeader("apikey", _publicApiKey);
    http.addHeader("Authorization", String("Bearer ") + session.accessToken);
    http.addHeader("Content-Type", "application/json");

    String body;
    if (serializeJson(request, body) != measureJson(request)) return result.status;
    result.httpStatus = http.POST(body);
    ResponseBuffer response;
    const int size = http.getSize();
    const bool received = result.httpStatus > 0 && (size < 0 || size_t(size) <= MAX_RESPONSE_BYTES) &&
                          http.writeToStream(&response) >= 0;
    http.end();

    const bool validJson = received && !deserializeJson(
        result.payload, response.body, DeserializationOption::NestingLimit(12));
    if (validJson && result.httpStatus >= 200 && result.httpStatus < 300) {
        return result.status = MatchRequestStatus::Accepted;
    }

    const char* code = validJson ? (result.payload["code"] | "") : "";
    result.status = classify(result.httpStatus, code);
    result.payload.clear();
    return result.status;
}
