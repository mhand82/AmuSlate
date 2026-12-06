#include "amuslate/h2_move_sync.h"
#include "amuslate/h2_move_request.h"

#include <ArduinoJson.h>
#include <sstream>

namespace amuslate {

Status H2MoveSync::sendNext(const std::string& actor, const std::string& match) {
    if (&kernel_.session_ != &session_ || !session_.canAccess(actor) ||
        session_.isGuestSession() || session_.credentialSize_ == 0) return Status::AuthRequired;
    if (kernel_.repo_.isOtaFrozen()) return Status::OtaFreeze;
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
    if (httpStatus != 200 && (httpStatus < 400 || httpStatus > 500)) return Status::IoFail;
    const auto access = kernel_.accessStatus(actor);
    if (access != Status::Ok) return access;
    if (response.empty() || response.size() > kResponseLimit ||
        response.find('\0') != response.npos) {
        return httpStatus == 401 || httpStatus == 403 ? Status::AuthRequired : Status::IoFail;
    }

    ArduinoJson::JsonDocument reply;
    std::istringstream input(response);
    if (deserializeJson(reply, input) || !reply.is<ArduinoJson::JsonObjectConst>() ||
        (input >> std::ws).peek() != std::char_traits<char>::eof()) {
        return Status::Corrupted;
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
    if (reply["code"] == "40001") {
        error = 40001;
        result = Status::BadVersion;
    } else if (httpStatus < 500 && reply["code"] == "42501") {
        error = 42501;
        result = Status::AuthRequired;
    } else if (httpStatus < 500 && reply["code"] == "22023") {
        error = 22023;
        result = Status::BadArg;
    } else {
        return httpStatus == 401 || httpStatus == 403 ? Status::AuthRequired : Status::IoFail;
    }
    const auto saved = kernel_.repo_.markOutboxState(actor, ack.actionId, OutboxState::StaleConflict, error);
    return saved == Status::Ok ? result : saved;
}

}  // namespace amuslate
