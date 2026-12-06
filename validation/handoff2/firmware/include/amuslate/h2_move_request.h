#pragma once

#include "amuslate/h2_types.h"

namespace amuslate {

// Creates the exact JSON body for the reviewed six-argument submit_move RPC.
Status makeH2MoveRequest(const Checkpoint& checkpoint, std::string_view actionId,
                         int32_t expectedVersion, uint64_t nowSec, OutboxItem& out);
bool readH2MoveRequestSeat(const OutboxItem& item, uint16_t& seat);

}  // namespace amuslate
