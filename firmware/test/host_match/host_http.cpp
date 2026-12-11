#include "HTTPClient.h"
#include <algorithm>
#include <climits>

bool loseResponse = false;

bool HTTPClient::begin(const WiFiClientSecure& tls, const String& target) {
    if (!tls.ca || target.rfind(std::string(testOrigin) + "/", 0) != 0) return false;
    url = target;
    ca = tls.ca;
    return true;
}

void HTTPClient::addHeader(const char* name, const std::string& value) {
    headers = curl_slist_append(headers, (std::string(name) + ": " + value).c_str());
}

namespace {
size_t receive(char* bytes, size_t size, size_t count, void* context) {
    auto& response = *static_cast<std::string*>(context);
    size_t length = size * count;
    if (length > 65536 - response.size()) return 0;
    response.append(bytes, length);
    return length;
}
}

int HTTPClient::POST(const String& body) {
    if (redirects != HTTPC_DISABLE_FOLLOW_REDIRECTS || connectMs <= 0 || timeoutMs <= 0) return -1;
    CURL* curl = curl_easy_init();
    if (!curl) return -1;
    curl_blob trust{ca.data(), ca.size(), CURL_BLOB_NOCOPY};
    curl_easy_setopt(curl, CURLOPT_CAINFO_BLOB, &trust);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_NOPROXY, "*");
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, receive);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, static_cast<long>(connectMs));
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, static_cast<long>(timeoutMs));
    const CURLcode transfer = curl_easy_perform(curl);
    long status = 0;
    curl_off_t length = -1;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_getinfo(curl, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &length);
    contentLength = length <= INT_MAX ? static_cast<int>(length) : INT_MAX;
    curl_easy_cleanup(curl);
    return transfer != CURLE_OK || (loseResponse && status == 200) ? -1 : static_cast<int>(status);
}

int HTTPClient::writeToStream(Stream* stream) const {
    size_t offset = 0;
    while (offset < response.size()) {
        const size_t count = std::min<size_t>(1024, response.size() - offset);
        if (stream->write(reinterpret_cast<const uint8_t*>(response.data() + offset), count) != count) return -1;
        offset += count;
    }
    return static_cast<int>(offset);
}
