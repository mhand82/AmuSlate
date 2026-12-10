#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

namespace AmuslateHttps {

enum class Outcome { Response, InvalidRequest, Unavailable };

Outcome postJson(const char* origin, const char* path, const char* publicApiKey,
                 const char* rootCaPem, const char* humanBearer,
                 const JsonDocument& request, int& httpStatus, JsonDocument& payload,
                 const char* checkinToken = nullptr);

} // namespace AmuslateHttps
