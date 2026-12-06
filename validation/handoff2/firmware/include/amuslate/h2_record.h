#pragma once
#include "h2_types.h"
#include "amuslate_types.h"
namespace amuslate {
bool encodeH2Record(const Checkpoint&, std::string&);
Status decodeH2Record(const std::string&, Checkpoint&);
}
