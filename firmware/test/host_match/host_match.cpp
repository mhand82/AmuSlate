// Compile the pinned firmware client and HTTPS transport against the host hardware adapters.
#include "authoritative_match_client.h"
#include "supabase_https.h"
#include "HTTPClient.h"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>

int runDeviceSession(bool& loseResponse, const char* ca);

int main(int argc, char** argv) {
    const char* caPath = std::getenv("AMUSLATE_TEST_CA");
    if (!caPath) return 4;
    std::ifstream caFile(caPath);
    const std::string ca{std::istreambuf_iterator<char>(caFile), std::istreambuf_iterator<char>()};
    if (ca.empty()) return 4;
    if (argc == 2 && std::string(argv[1]) == "--device") return runDeviceSession(loseResponse, ca.c_str());
    JsonDocument input;
    if (deserializeJson(input, std::cin)) return 1;
    if (argc == 2 && std::string(argv[1]) == "--transport") {
        JsonDocument payload;
        int status = 0;
        auto result = AmuslateHttps::postJson(testOrigin, "/fixture/transport", "fixture", ca.c_str(),
                                               nullptr, input, status, payload);
        JsonDocument output;
        output["accepted"] = result == AmuslateHttps::Outcome::Response;
        output["status"] = status;
        serializeJson(output, std::cout);
        return 0;
    }
    MatchSession session{input["account"].as<const char*>(), input["bearer"].as<const char*>()};
    const char* match = input["match"].as<const char*>();
    const std::string operation = input["operation"].as<std::string>();
    if (operation == "messages" || operation == "sendMessage") {
        const bool send = operation == "sendMessage";
        JsonDocument request, payload, output;
        request["p_match_id"] = match;
        if (send) {
            request["p_message_id"] = input["id"];
            request["p_body"] = input["body"];
        } else {
            // Four maximum-length UTF-8 messages fit the firmware's 8 KiB response limit.
            request["p_limit"] = 4;
            request["p_before_created_at"] = input["beforeCreatedAt"];
            request["p_before_id"] = input["beforeId"];
        }
        int status = 0;
        loseResponse = input["loseResponse"] | false;
        const char* path = send ? "/rest/v1/rpc/send_human_match_message" : "/rest/v1/rpc/read_my_match_messages";
        const auto result = AmuslateHttps::postJson(testOrigin, path, "fixture", ca.c_str(),
                                                     session.accessToken, request, status, payload);
        output["accepted"] = result == AmuslateHttps::Outcome::Response && status == 200;
        output["retry"] = result == AmuslateHttps::Outcome::Unavailable;
        output["httpStatus"] = status;
        output["data"] = payload;
        serializeJson(output, std::cout);
        return 0;
    }
    AuthoritativeMatchClient client(testOrigin, "fixture", ca.c_str());
    if (!client.beginOutbox()) return 2;
    MatchRequestResult result;
    if (operation == "snapshot") client.snapshot(session, match, result);
    else if (operation == "discard") {
        JsonDocument output;
        output["cleared"] = client.discardPending(session, match, input["action"].as<const char*>());
        serializeJson(output, std::cout);
        return 0;
    }
    else if (operation == "list") {
        client.list(session, input["beforeCreatedAt"].as<const char*>(),
                    input["beforeMatchId"].as<const char*>(), result);
    } else if (operation == "retry") client.retry(session, match, result);
    else if (operation == "move") {
        loseResponse = input["loseResponse"] | false;
        client.submit(session, match, MatchAction::Move, input["version"], input["column"], result);
    } else if (operation == "start" || operation == "quit" || operation == "cancel") {
        loseResponse = input["loseResponse"] | false;
        const auto kind = operation == "start" ? MatchAction::Start :
                          operation == "quit" ? MatchAction::Quit : MatchAction::Cancel;
        client.submit(session, match, kind, input["version"], -1, result);
    } else return 3;
    JsonDocument output;
    output["httpStatus"] = result.httpStatus;
    output["accepted"] = result.status == MatchRequestStatus::Accepted;
    output["accessDenied"] = result.status == MatchRequestStatus::AccessDenied;
    output["refresh"] = result.status == MatchRequestStatus::RefreshMatch;
    output["rejected"] = result.status == MatchRequestStatus::Rejected;
    output["retry"] = result.status == MatchRequestStatus::RetrySameAction;
    output["cleared"] = result.outboxCleared;
    output["action"] = result.actionId;
    output["data"] = result.payload;
    serializeJson(output, std::cout);
}
