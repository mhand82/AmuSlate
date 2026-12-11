// Host integration boundary for the unmodified firmware client. Use only the loopback test services.
#include "authoritative_match_client.h"
#include "supabase_https.h"
#include <curl/curl.h>
#include <iostream>

namespace {
bool loseResponse = false;
std::string responseCode;

size_t appendResponse(char* bytes, size_t size, size_t count, void* context) {
    auto& response = *static_cast<std::string*>(context);
    if (response.size() + size * count > 65536) return 0;
    response.append(bytes, size * count);
    return size * count;
}
}

AmuslateHttps::Outcome AmuslateHttps::postJson(const char*, const char* path, const char*,
        const char*, const char* bearer, const JsonDocument& body, int& status,
        JsonDocument& payload, const char* deviceToken) {
    const std::string rpcPath(path);
    std::string url;
    if (rpcPath.rfind("/rest/v1/rpc/", 0) == 0 && bearer)
        url = "http://127.0.0.1:3106" + rpcPath.substr(8);
    else if (rpcPath == "/functions/v1/device-pairing" || rpcPath == "/functions/v1/device-check-in")
        url = "http://127.0.0.1:3107" + rpcPath;
    else return Outcome::InvalidRequest;
    std::string request, response;
    serializeJson(body, request);
    CURL* curl = curl_easy_init();
    if (!curl) return Outcome::Unavailable;
    curl_slist* headers = curl_slist_append(nullptr, "Content-Type: application/json");
    if (bearer) headers = curl_slist_append(headers, (std::string("Authorization: Bearer ") + bearer).c_str());
    if (deviceToken) headers = curl_slist_append(headers, (std::string("x-device-token: ") + deviceToken).c_str());
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_NOPROXY, "*");
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, request.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, appendResponse);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 8L);
    const CURLcode transfer = curl_easy_perform(curl);
    long httpStatus = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpStatus);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    if (transfer != CURLE_OK || (loseResponse && httpStatus == 200)) return Outcome::Unavailable;
    status = static_cast<int>(httpStatus);
    if (deserializeJson(payload, response)) return Outcome::Unavailable;
    if (status >= 400) responseCode = payload["code"] | "";
    return Outcome::Response;
}

int runDeviceSession(bool& loseResponse);

int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--device") return runDeviceSession(loseResponse);
    JsonDocument input;
    if (deserializeJson(input, std::cin)) return 1;
    MatchSession session{input["account"].as<const char*>(), input["bearer"].as<const char*>()};
    const char* match = input["match"].as<const char*>();
    const std::string operation = input["operation"].as<std::string>();
    AuthoritativeMatchClient client("http://127.0.0.1:3106", "fixture", "");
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
    output["responseCode"] = responseCode;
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
