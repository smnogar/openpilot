#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "selfdrive/pandad/panda.h"

// Wire format between openpilot and the pico-flexray gateway. FlexRay frames are carried
// in can/sendcan: address is the frame ID, and dat is the cycle count followed by the payload.

#define FLEXRAY_MAX_PAYLOAD 254U
#define FLEXRAY_BUS_OFFSET 4  // buses 0-3 are the internal panda

// device to host: [body length:2] [source:1] [header:5] [payload:N] [frame crc:3]
#define FLEXRAY_MAX_RECORD (2U + 1U + 5U + FLEXRAY_MAX_PAYLOAD + 3U)

void flexray_pack(const capnp::List<cereal::CanData>::Reader &can_data_list, std::function<void(uint8_t *, size_t)> write_func);

// consumes complete records and moves a trailing partial one to the start of data
void flexray_unpack(uint8_t *data, uint32_t &size, std::vector<can_frame> &out_vec);
