#include "amuslate/h2_move_sync.h"
#include "amuslate/h2_move_request.h"
#include "amuslate/h2_json_reader.h"
#include "amuslate/h2_memory_diagnostics.h"

#include <ArduinoJson.h>
#include <algorithm>

namespace amuslate {

Status H2MoveSync::sendNext(const std::string& match) {
    const auto account = session_.verifiedAccount();
    return account.empty() ? Status::AuthRequired : sendNext(account, match);
}

std::optional<Status> H2MoveSync::poll(const std::string& match, uint32_t nowMs) {
    const auto account = session_.verifiedAccount();
    if (account.empty()) {
        scheduledAccount_.clear();
        return Status::AuthRequired;
    }
    if (!isH2CanonicalUuid(match)) return Status::BadArg;
    if (account != scheduledAccount_ || match != scheduledMatch_) {
        scheduledAccount_ = account;
        scheduledMatch_ = match;
        delayMs_ = 0;
        retryMs_ = 1000;
    }
    if (nowMs - lastAttemptMs_ < delayMs_) return std::nullopt;
    lastAttemptMs_ = nowMs;
    const auto status = sendNext(account, match);
    if (status == Status::IoFail || status == Status::Corrupted || status == Status::NotMounted) {
        delayMs_ = retryMs_;
        retryMs_ = std::min(retryMs_ * 2, uint32_t{30000});
    } else {
        retryMs_ = 1000;
        delayMs_ = status == Status::Ok ? 250 : 2000;
    }
    return status;
}

Status H2MoveSync::sendNext(const std::string& actor, const std::string& match) {
    [[maybe_unused]] const H2MemoryDiagnostics memory("move_sync");
    if (&kernel_.session_ != &session_ || !session_.canAccess(actor) ||
        session_.isGuestSession() || session_.credentialSize_ == 0) return Status::AuthRequired;
    if (kernel_.repo_.isOtaFrozen()) return Status::OtaFreeze;
    if (!isH2CanonicalUuid(match)) return Status::BadArg;
    if (kernel_.repo_.journalState() != JournalState::None || !kernel_.repo_.isMounted()) {
        const auto recovered = kernel_.recoverActiveJournal(actor);
        if (recovered != Status::Ok) return recovered;
    }
    AckInfo ack;
    uint16_t nextSeat = 0;
    int32_t expected = 0;
    std::string response;
    int httpStatus;
    {
        OutboxItem item;
        const auto status = kernel_.nextPendingMove(actor, match, item);
        if (status != Status::Ok) return status;
        if (!readH2MoveRequestSeat(item, nextSeat)) return Status::BadArg;
        expected = item.expectedVersion;
        ack.ownerAccountId = item.ownerAccountId;
        ack.matchId = item.matchId;
        ack.actionId = item.actionId;
        if (!session_.canAccess(actor)) return Status::AuthRequired;
        httpStatus = transport_.submitMove({session_.credential_.data(), session_.credentialSize_},
                                           item.payloadJson, response);
    }
    const auto access = kernel_.accessStatus(actor);
    if (access != Status::Ok) return access;
    if (httpStatus == 401) return Status::AuthRequired;
    if (httpStatus != 200 && httpStatus != 400 && httpStatus != 403 && httpStatus != 500) {
        return Status::IoFail;
    }
    if (response.empty() || response.size() > kResponseLimit ||
        response.find('\0') != response.npos) {
        return httpStatus == 403 ? Status::AuthRequired : Status::IoFail;
    }

    ArduinoJson::JsonDocument reply;
    H2JsonReader input{response};
    if (deserializeJson(reply, input) || !reply.is<ArduinoJson::JsonObjectConst>() || !input.atEnd()) {
        return httpStatus == 403 ? Status::AuthRequired : Status::Corrupted;
    }
    if (httpStatus == 200) {
        if (reply["match_id"] != ack.matchId || reply["action_id"] != ack.actionId ||
            !reply["version"].is<int32_t>() || !reply["active_seat"].is<uint16_t>()) {
            return Status::Corrupted;
        }
        ack.serverVersion = reply["version"].as<int32_t>();
        ack.activeSeat = reply["active_seat"].as<uint16_t>();
        if (ack.serverVersion != int64_t{expected} + 1 || ack.activeSeat != nextSeat) {
            return Status::BadVersion;
        }
        ack.accepted = true;
        return kernel_.repo_.applyAck(actor, ack, nullptr);
    }
    int32_t error = 0;
    Status result = Status::IoFail;
    // Persist only the reviewed PostgREST status and SQLSTATE pairs. A gateway
    // response such as HTTP 429 or an expired bearer must leave the move queued.
    if (httpStatus == 500 && reply["code"] == "40001") {
        error = 40001;
        result = Status::BadVersion;
    } else if (httpStatus == 403 && reply["code"] == "42501") {
        error = 42501;
        result = Status::AuthRequired;
    } else if (httpStatus == 400 && reply["code"] == "22023") {
        error = 22023;
        result = Status::BadArg;
    } else {
        return httpStatus == 403 ? Status::AuthRequired : Status::IoFail;
    }
    const auto saved = kernel_.repo_.markOutboxState(actor, ack.actionId, OutboxState::StaleConflict, error);
    return saved == Status::Ok ? result : saved;
}

}  // namespace amuslate
