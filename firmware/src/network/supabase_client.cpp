#include "supabase_client.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

namespace {
constexpr uint16_t HTTP_TIMEOUT_MS = 8000;
const char* ROOM_CODE_ALPHABET = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"; // Excludes O/0, I/1
}

AmuslateSupabaseClient::AmuslateSupabaseClient(const char* projectUrl,
                                               const char* anonKey,
                                               const char* deviceId,
                                               const char* rootCaPem)
    : _projectUrl(projectUrl), _anonKey(anonKey), _deviceId(deviceId), _rootCaPem(rootCaPem) {}

void AmuslateSupabaseClient::generateRoomCodeCandidate(char* outCode) {
    const size_t alphabetLen = strlen(ROOM_CODE_ALPHABET);
    for (int i = 0; i < 6; ++i) {
        uint32_t r = esp_random();
        outCode[i] = ROOM_CODE_ALPHABET[r % alphabetLen];
    }
    outCode[6] = '\0';
}

bool AmuslateSupabaseClient::sendRestRequest(const char* method,
                                             const String& pathAndQuery,
                                             const String& body,
                                             int& httpCode,
                                             String& responseBody) {
    httpCode = -1;
    responseBody = "";

    if (WiFi.status() != WL_CONNECTED || !_rootCaPem || !*_rootCaPem ||
        !_projectUrl || strncmp(_projectUrl, "https://", 8) != 0) {
        return false;
    }

    WiFiClientSecure client;
    client.setCACert(_rootCaPem);
    client.setTimeout(HTTP_TIMEOUT_MS / 1000);

    HTTPClient http;
    String url = String(_projectUrl) + pathAndQuery;

    if (!http.begin(client, url)) {
        return false;
    }

    http.setTimeout(HTTP_TIMEOUT_MS);
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    http.addHeader("apikey", _anonKey);
    http.addHeader("Authorization", String("Bearer ") + _anonKey);
    http.addHeader("Content-Type", "application/json");
    http.addHeader("Prefer", "return=representation");

    if (strcmp(method, "GET") == 0) {
        httpCode = http.GET();
    } else if (strcmp(method, "POST") == 0) {
        httpCode = http.POST(body);
    } else if (strcmp(method, "PATCH") == 0) {
        httpCode = http.PATCH(body);
    } else {
        http.end();
        return false;
    }

    if (httpCode > 0) {
        responseBody = http.getString();
    }

    http.end();
    return (httpCode >= 200 && httpCode < 300);
}

bool AmuslateSupabaseClient::registerPlayer(const char* displayName,
                                            char* outPlayerId,
                                            size_t outLen) {
    JsonDocument payload;
    payload["device_id"] = _deviceId;
    payload["display_name"] = displayName;
    payload["last_seen_at"] = "now()";

    String body;
    serializeJson(payload, body);

    int code = 0;
    String resp;
    // Upsert by unique device_id column
    if (!sendRestRequest("POST", "/rest/v1/players?on_conflict=device_id", body, code, resp)) {
        return false;
    }

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, resp);
    if (err || !doc.is<JsonArray>() || doc.size() == 0) {
        return false;
    }

    const char* id = doc[0]["id"] | "";
    if (strlen(id) == 0 || strlen(id) >= outLen) {
        return false;
    }

    strlcpy(outPlayerId, id, outLen);
    return true;
}

bool AmuslateSupabaseClient::createRoom(const char* gameSlug,
                                        const char* hostPlayerId,
                                        const JsonDocument& initialBoardState,
                                        const JsonDocument& roomConfig,
                                        char* outRoomCode,
                                        size_t outCodeLen) {
    if (outCodeLen < 7) {
        return false;
    }

    char codeBuf[7] = {0};
    generateRoomCodeCandidate(codeBuf);

    JsonDocument payload;
    payload["room_code"] = codeBuf;
    payload["game"] = gameSlug;
    payload["status"] = "waiting";
    payload["host_player_id"] = hostPlayerId;
    payload["current_turn_player_id"] = hostPlayerId;
    payload["turn_number"] = 1;
    payload["board_state"] = initialBoardState;
    payload["room_config"] = roomConfig;

    String body;
    serializeJson(payload, body);

    int httpCode = 0;
    String resp;
    if (!sendRestRequest("POST", "/rest/v1/rooms", body, httpCode, resp)) {
        return false;
    }

    strlcpy(outRoomCode, codeBuf, outCodeLen);
    return true;
}

bool AmuslateSupabaseClient::joinRoom(const char* roomCode, const char* guestPlayerId) {
    JsonDocument payload;
    payload["guest_player_id"] = guestPlayerId;
    payload["status"] = "active";
    payload["updated_at"] = "now()";

    String body;
    serializeJson(payload, body);

    String query = "/rest/v1/rooms?room_code=eq." + String(roomCode) + "&status=eq.waiting";
    int httpCode = 0;
    String resp;
    if (!sendRestRequest("PATCH", query, body, httpCode, resp)) {
        return false;
    }

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, resp);
    return (!err && doc.is<JsonArray>() && doc.size() > 0);
}

bool AmuslateSupabaseClient::fetchRoom(const char* roomCode, RoomSnapshot& outSnapshot) {
    outSnapshot.valid = false;
    outSnapshot.boardState.clear();

    String query = "/rest/v1/rooms?room_code=eq." + String(roomCode) + "&select=*&limit=1";
    int httpCode = 0;
    String resp;
    if (!sendRestRequest("GET", query, "", httpCode, resp)) {
        return false;
    }

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, resp);
    if (err || !doc.is<JsonArray>() || doc.size() == 0) {
        return false;
    }

    JsonObject row = doc[0].as<JsonObject>();
    strlcpy(outSnapshot.roomId, row["id"] | "", sizeof(outSnapshot.roomId));
    strlcpy(outSnapshot.roomCode, row["room_code"] | "", sizeof(outSnapshot.roomCode));
    strlcpy(outSnapshot.game, row["game"] | "", sizeof(outSnapshot.game));
    strlcpy(outSnapshot.status, row["status"] | "", sizeof(outSnapshot.status));
    strlcpy(outSnapshot.hostPlayerId, row["host_player_id"] | "", sizeof(outSnapshot.hostPlayerId));
    strlcpy(outSnapshot.guestPlayerId, row["guest_player_id"] | "", sizeof(outSnapshot.guestPlayerId));
    strlcpy(outSnapshot.currentTurnPlayerId, row["current_turn_player_id"] | "", sizeof(outSnapshot.currentTurnPlayerId));
    outSnapshot.turnNumber = row["turn_number"] | 0;

    if (!row["board_state"].isNull()) {
        outSnapshot.boardState.set(row["board_state"]);
    }

    outSnapshot.valid = (strlen(outSnapshot.roomCode) > 0);
    return outSnapshot.valid;
}

bool AmuslateSupabaseClient::submitTurn(const char* roomCode,
                                        int expectedTurn,
                                        const JsonDocument& movePayload,
                                        const JsonDocument& nextBoardState,
                                        bool isGameOver,
                                        const char* winnerDeviceId,
                                        TurnResult& outResult) {
    outResult.ok = false;
    outResult.turnNumber = expectedTurn;
    outResult.status[0] = '\0';
    outResult.errorMsg[0] = '\0';

    JsonDocument rpcParams;
    rpcParams["p_room_code"] = roomCode;
    rpcParams["p_device_id"] = _deviceId;
    rpcParams["p_expected_turn"] = expectedTurn;
    rpcParams["p_move_payload"] = movePayload;
    rpcParams["p_next_board_state"] = nextBoardState;
    rpcParams["p_is_game_over"] = isGameOver;
    if (winnerDeviceId && strlen(winnerDeviceId) > 0) {
        rpcParams["p_winner_device_id"] = winnerDeviceId;
    } else {
        rpcParams["p_winner_device_id"] = nullptr;
    }

    String body;
    serializeJson(rpcParams, body);

    int httpCode = 0;
    String resp;
    if (!sendRestRequest("POST", "/rest/v1/rpc/submit_turn", body, httpCode, resp)) {
        JsonDocument errDoc;
        if (!deserializeJson(errDoc, resp) && errDoc["message"].is<const char*>()) {
            strlcpy(outResult.errorMsg, errDoc["message"].as<const char*>(), sizeof(outResult.errorMsg));
        } else {
            strlcpy(outResult.errorMsg, "Network or RPC error", sizeof(outResult.errorMsg));
        }
        return false;
    }

    JsonDocument resDoc;
    DeserializationError err = deserializeJson(resDoc, resp);
    if (err) {
        strlcpy(outResult.errorMsg, "Invalid JSON response", sizeof(outResult.errorMsg));
        return false;
    }

    outResult.ok = resDoc["ok"] | false;
    outResult.turnNumber = resDoc["turn_number"] | expectedTurn;
    strlcpy(outResult.status, resDoc["status"] | "active", sizeof(outResult.status));
    return outResult.ok;
}
