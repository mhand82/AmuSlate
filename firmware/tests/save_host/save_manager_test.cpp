#include "save_manager.h"
#include <LittleFS.h>

#include <cassert>
#include <cstdio>

namespace {
constexpr char GAME[] = "connect_four";
constexpr char CURRENT[] = "/saves/connect_four.json";
constexpr char PREVIOUS[] = "/saves/connect_four.json.bak";
constexpr char STAGING[] = "/saves/connect_four.json.next";
constexpr char LEGACY_TEMPORARY[] = "/saves/connect_four.json.tmp";

bool saveAt(int ply) {
    JsonDocument state;
    state["version"] = 1;
    state["ply"] = ply;
    return AmuslateSave::saveGame(GAME, state);
}

int loadPly() {
    JsonDocument state;
    assert(AmuslateSave::loadGame(GAME, state));
    assert(state["version"] == 1);
    return state["ply"].as<int>();
}

void corruptPrimary() {
    auto& data = LittleFS.files.at(CURRENT);
    const auto position = data.find("ply\":");
    assert(position != std::string::npos);
    data[position + 5] = '9';
}

void commitsAndRecoversPrevious() {
    assert(saveAt(1) && saveAt(2));
    assert(loadPly() == 2);

    // Existing firmware stops after the JSON value and can read a new save.
    JsonDocument legacyReader;
    assert(!deserializeJson(legacyReader, LittleFS.files.at(CURRENT)));
    assert(legacyReader["ply"] == 2);

    // A syntactically valid edit must fail the checkpoint checksum.
    corruptPrimary();
    assert(loadPly() == 1);
    assert(saveAt(3) && loadPly() == 3);

    // A torn footer cannot silently downgrade a record to an unchecked save.
    LittleFS.files.at(CURRENT).pop_back();
    assert(loadPly() == 1);
    assert(saveAt(4) && loadPly() == 4);
}

void retainsCommittedStateOnFailures() {
    LittleFS.writeBudget = 10;
    assert(!saveAt(5) && loadPly() == 4);
    LittleFS.writeBudget = FakeLittleFS::unlimited;

    LittleFS.rejectRenameFrom = CURRENT;
    assert(!saveAt(5) && loadPly() == 4);
    LittleFS.rejectRenameFrom = STAGING;
    assert(!saveAt(5));
    assert(!LittleFS.exists(CURRENT) && LittleFS.exists(PREVIOUS) && LittleFS.exists(STAGING));
    assert(loadPly() == 4);

    // A second interrupted write still leaves the last acknowledged state.
    assert(!saveAt(6) && loadPly() == 4);
    LittleFS.rejectRenameFrom.clear();
    assert(saveAt(6) && loadPly() == 6);

    LittleFS.rejectReadFrom = CURRENT;
    assert(!saveAt(7));
    LittleFS.rejectReadFrom.clear();
    assert(loadPly() == 6);

    JsonDocument malformed;
    malformed["bad"] = serialized("{oops");
    assert(!AmuslateSave::saveGame(GAME, malformed) && loadPly() == 6);
    JsonDocument oversized;
    oversized["large"] = std::string(16384, 'x');
    assert(!AmuslateSave::saveGame(GAME, oversized) && loadPly() == 6);
}

void migratesLegacyAndDeletesAllCopies() {
    assert(AmuslateSave::deleteSave(GAME) && !AmuslateSave::hasSave(GAME));
    LittleFS.files[LEGACY_TEMPORARY] = "{\"version\":1,\"ply\":2}";
    assert(loadPly() == 2);
    LittleFS.rejectRenameFrom = STAGING;
    assert(!saveAt(3) && loadPly() == 2);
    LittleFS.rejectRenameFrom.clear();
    assert(saveAt(3) && loadPly() == 3);
    LittleFS.rejectRemoval = PREVIOUS;
    assert(!AmuslateSave::deleteSave(GAME) && loadPly() == 3);
    LittleFS.rejectRemoval.clear();
    assert(AmuslateSave::deleteSave(GAME) && !AmuslateSave::hasSave(GAME));
    assert(AmuslateSave::deleteSave(GAME));
    assert(!LittleFS.exists(LEGACY_TEMPORARY) && !LittleFS.exists(STAGING));

    LittleFS.files[CURRENT] = "{\"version\":1,\"ply\":7}";
    assert(loadPly() == 7);
    assert(saveAt(8) && loadPly() == 8);
    corruptPrimary();
    assert(loadPly() == 7);
}

void boundsSavePaths() {
    JsonDocument state;
    assert(!AmuslateSave::saveGame("../other", state));
    assert(!AmuslateSave::saveGame("game.with.period", state));
    const auto maxSlug = std::string(35, 'a');
    const auto tooLong = maxSlug + 'b';
    assert(AmuslateSave::saveGame(maxSlug.c_str(), state));
    assert(AmuslateSave::hasSave(maxSlug.c_str()));
    assert(!AmuslateSave::saveGame(tooLong.c_str(), state));
    assert(!AmuslateSave::deleteSave(tooLong.c_str()));
    assert(AmuslateSave::hasSave(maxSlug.c_str()));
}
} // namespace

int main() {
    assert(AmuslateSave::begin() && !LittleFS.formatRequested);
    commitsAndRecoversPrevious();
    retainsCommittedStateOnFailures();
    migratesLegacyAndDeletesAllCopies();
    boundsSavePaths();
    puts("SAVE_HOST_PASSED: CRC validation, truncated writes, interrupted replacement, legacy recovery, bounded paths and deletion");
}
