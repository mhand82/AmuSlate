#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

// ============================================================================
// Amuslate Supabase Client (ESP32-WROOM-32D / ArduinoJson v7)
// Targets: public.players, public.rooms, and rpc/submit_turn
// ============================================================================

struct RoomSnapshot {
    bool valid = false;
    char roomId[37] = {0};
    char roomCode[7] = {0};
    char game[16] = {0};
    char status[16] = {0};
    char hostPlayerId[37] = {0};
    char guestPlayerId[37] = {0};
    char currentTurnPlayerId[37] = {0};
    int turnNumber = 0;
    JsonDocument boardState;
};

struct TurnResult {
    bool ok = false;
    int turnNumber = 0;
    char status[16] = {0};
    char errorMsg[64] = {0};
};

class AmuslateSupabaseClient {
public:
    // Legacy prototype transport. A trusted project root CA is required to use it.
    AmuslateSupabaseClient(const char* projectUrl, const char* anonKey, const char* deviceId,
                           const char* rootCaPem = nullptr);

    // Registers or updates the device profile in public.players and returns player UUID
    bool registerPlayer(const char* displayName, char* outPlayerId, size_t outLen);

    // Creates a new room in public.rooms with a generated 6-char room code
    bool createRoom(const char* gameSlug,
                    const char* hostPlayerId,
                    const JsonDocument& initialBoardState,
                    const JsonDocument& roomConfig,
                    char* outRoomCode,
                    size_t outCodeLen);

    // Joins an existing 'waiting' room as guest and sets status to 'active'
    bool joinRoom(const char* roomCode, const char* guestPlayerId);

    // Polls current room metadata and board_state (ideal on wake from deep sleep)
    bool fetchRoom(const char* roomCode, RoomSnapshot& outSnapshot);

    // Atomically submits a move and advances turn state via public.submit_turn RPC
    bool submitTurn(const char* roomCode,
                    int expectedTurn,
                    const JsonDocument& movePayload,
                    const JsonDocument& nextBoardState,
                    bool isGameOver,
                    const char* winnerDeviceId,
                    TurnResult& outResult);

private:
    const char* _projectUrl;
    const char* _anonKey;
    const char* _deviceId;
    const char* _rootCaPem;

    bool sendRestRequest(const char* method,
                         const String& pathAndQuery,
                         const String& body,
                         int& httpCode,
                         String& responseBody);

    void generateRoomCodeCandidate(char* outCode);
};
