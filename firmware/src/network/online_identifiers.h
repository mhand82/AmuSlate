#pragma once

#include <stddef.h>
#include <stdint.h>

namespace AmuslateIdentifiers {

bool isUuid(const char* value);
bool isLowerHex(const char* value, size_t digits);
void createUuid(char (&value)[37]);
void randomHex(char* destination, size_t bytes);
bool sha256Hex(const char* value, char (&digest)[65]);

} // namespace AmuslateIdentifiers
