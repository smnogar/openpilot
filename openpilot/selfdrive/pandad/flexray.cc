#include "selfdrive/pandad/flexray.h"

#include <array>
#include <cstring>

// the header CRC covers the last 2 indicator bits (sync, startup), the frame ID and the payload length
static uint32_t header_crc(const uint8_t *header) {
  const uint32_t bits = ((header[0] & 0x1FU) << 15) | (header[1] << 7) | (header[2] >> 1);

  uint32_t crc = 0x1A;
  for (int i = 19; i >= 0; i--) {
    const bool feedback = ((bits >> i) ^ (crc >> 10)) & 1U;
    crc = (crc << 1) ^ (feedback ? 0x385U : 0U);
  }
  return crc & 0x7FFU;
}

// CRC-24 over the header and payload
static uint32_t frame_crc(const uint8_t *data, size_t len) {
  static const auto table = [] {
    std::array<uint32_t, 256> t{};
    for (uint32_t i = 0; i < t.size(); i++) {
      uint32_t c = i << 16;
      for (int j = 0; j < 8; j++) {
        c = (c << 1) ^ ((c & 0x800000U) ? 0x5D6DCBU : 0U);
      }
      t[i] = c & 0xFFFFFFU;
    }
    return t;
  }();

  uint32_t crc = 0xFEDCBA;  // channel A
  for (size_t i = 0; i < len; i++) {
    crc = ((crc << 8) ^ table[((crc >> 16) ^ data[i]) & 0xFFU]) & 0xFFFFFFU;
  }
  return crc;
}

// CRC-8 SAE J1850, the gateway drops overrides that don't match
static uint8_t override_crc(const uint8_t *data, size_t len) {
  uint8_t crc = 0xF1;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (int j = 0; j < 8; j++) {
      crc = (crc << 1) ^ ((crc & 0x80U) ? 0x1DU : 0U);
    }
  }
  return crc;
}

void flexray_pack(const capnp::List<cereal::CanData>::Reader &can_data_list, std::function<void(uint8_t *, size_t)> write_func) {
  // one override per transfer: [0x90] [frame ID:2] [cycle base:1] [length:2] [crc8:1] [payload:N]
  uint8_t buf[7 + FLEXRAY_MAX_PAYLOAD];

  for (const auto &cmsg : can_data_list) {
    const auto dat = cmsg.getDat();
    const int bus = cmsg.getSrc();
    if (bus < FLEXRAY_BUS_OFFSET || bus >= FLEXRAY_BUS_OFFSET + PANDA_BUS_OFFSET || dat.size() < 2 || dat.size() > FLEXRAY_MAX_PAYLOAD + 1) {
      continue;
    }

    const uint16_t frame_id = cmsg.getAddress() & 0x7FFU;
    buf[0] = 0x90;
    buf[1] = frame_id & 0xFFU;
    buf[2] = frame_id >> 8;
    buf[3] = dat[0];
    buf[4] = dat.size() & 0xFFU;
    buf[5] = dat.size() >> 8;
    buf[6] = override_crc(dat.begin() + 1, dat.size() - 1);
    memcpy(&buf[7], dat.begin() + 1, dat.size() - 1);
    write_func(buf, 6 + dat.size());
  }
}

void flexray_unpack(uint8_t *data, uint32_t &size, std::vector<can_frame> &out_vec) {
  uint32_t pos = 0;
  while (pos + 2 <= size) {
    const uint32_t body_len = data[pos] | (data[pos + 1] << 8);
    if (body_len < 1 + 5 + 3 || body_len + 2 > FLEXRAY_MAX_RECORD) {
      pos++;  // not a record, resync
      continue;
    }
    if (pos + 2 + body_len > size) {
      break;  // wait for the rest
    }

    const uint8_t source = data[pos + 2];
    const uint8_t *header = &data[pos + 3];
    const uint8_t *payload = &header[5];
    const uint32_t payload_len = body_len - (1 + 5 + 3);
    if (payload_len != (header[2] >> 1) * 2U) {
      pos++;
      continue;
    }

    const uint8_t *crc = &payload[payload_len];
    const uint32_t header_crc_rx = ((header[2] & 1U) << 10) | (header[3] << 2) | (header[4] >> 6);
    const uint32_t frame_crc_rx = (crc[0] << 16) | (crc[1] << 8) | crc[2];
    if (header_crc(header) == header_crc_rx && frame_crc(header, 5 + payload_len) == frame_crc_rx) {
      can_frame &frame = out_vec.emplace_back();
      frame.address = ((header[0] & 0x7U) << 8) | header[1];
      frame.src = source + FLEXRAY_BUS_OFFSET;
      frame.dat.assign(1, (char)(header[4] & 0x3FU));
      frame.dat.append((const char *)payload, payload_len);
    }
    pos += 2 + body_len;
  }

  memmove(data, &data[pos], size - pos);
  size -= pos;
}
