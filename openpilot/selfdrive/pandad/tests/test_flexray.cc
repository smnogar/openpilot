#include <cstring>
#include <initializer_list>

#include "common/tests/native_test.h"
#include "openpilot/cereal/messaging/messaging.h"
#include "selfdrive/pandad/flexray.h"

// CRCs from pico-flexray/src/flexray_frame.c
const std::vector<uint8_t> RECORD = {
  0x19, 0x00, 0x01,  // length, source
  0x20, 0x48, 0x11, 0xC6, 0x55,  // header
  0x10, 0x1D, 0x2A, 0x37, 0x44, 0x51, 0x5E, 0x6B,  // payload
  0x78, 0x85, 0x92, 0x9F, 0xAC, 0xB9, 0xC6, 0xD3,
  0xEE, 0x20, 0x97,  // frame crc
};
const std::string RECORD_DAT = {
  '\x15', '\x10', '\x1D', '\x2A', '\x37', '\x44', '\x51', '\x5E', '\x6B',
  '\x78', '\x85', '\x92', '\x9F', '\xAC', '\xB9', '\xC6', '\xD3',
};

static void check_record(const can_frame &frame) {
  CHECK(frame.address == 0x48);
  CHECK(frame.src == 5);
  CHECK(frame.dat == RECORD_DAT);
}

static void test_unpack() {
  // every chunk size, so that records are split at every offset
  std::vector<uint8_t> stream;
  for (int i = 0; i < 5; i++) stream.insert(stream.end(), RECORD.begin(), RECORD.end());

  for (size_t chunk = 1; chunk <= stream.size(); chunk++) {
    std::vector<can_frame> frames;
    std::vector<uint8_t> buf(stream.size() + FLEXRAY_MAX_RECORD);
    uint32_t size = 0;
    for (size_t pos = 0; pos < stream.size(); pos += chunk) {
      const size_t n = std::min(chunk, stream.size() - pos);
      memcpy(&buf[size], &stream[pos], n);
      size += n;
      flexray_unpack(buf.data(), size, frames);
    }
    CHECK(size == 0);
    CHECK(frames.size() == 5);
    for (const auto &frame : frames) check_record(frame);
  }
}

static void test_unpack_corrupt() {
  // no single corrupt byte gets a bad frame through, or costs more than the next frame
  for (size_t i = 0; i < RECORD.size(); i++) {
    if (i == 2) continue;  // the source isn't covered by a CRC
    std::vector<uint8_t> stream;
    for (int j = 0; j < 20; j++) stream.insert(stream.end(), RECORD.begin(), RECORD.end());
    stream[i] ^= 0x5A;

    std::vector<can_frame> frames;
    uint32_t size = stream.size();
    flexray_unpack(stream.data(), size, frames);
    CHECK(size < FLEXRAY_MAX_RECORD);
    CHECK(frames.size() >= 1);
    CHECK(frames.size() < 20);
    for (const auto &frame : frames) check_record(frame);
  }
}

static void test_pack() {
  const std::vector<uint8_t> dat = {0x01, 0x10, 0x32, 0x54, 0x76, 0x98};

  MessageBuilder msg;
  auto can = msg.initEvent().initSendcan(6);
  int i = 0;
  for (int src : {5, 0, 3, 8, 128, 5}) {
    can[i].setAddress(i == 5 ? 0x148 : 0x48);
    can[i].setSrc(src);
    can[i++].setDat(kj::arrayPtr(dat.data(), dat.size()));
  }

  // only the FlexRay buses go out, one transfer each
  std::vector<std::vector<uint8_t>> writes;
  flexray_pack(can.asReader(), [&](uint8_t *data, size_t size) { writes.emplace_back(data, data + size); });
  CHECK(writes.size() == 2);
  CHECK((writes[0] == std::vector<uint8_t>{0x90, 0x48, 0x00, 0x01, 0x06, 0x00, 0xBC, 0x10, 0x32, 0x54, 0x76, 0x98}));
  CHECK(writes[1][1] == 0x48 && writes[1][2] == 0x01);
}

static void test_pack_size_limits() {
  for (size_t len : {0U, 1U, 2U, FLEXRAY_MAX_PAYLOAD + 1, FLEXRAY_MAX_PAYLOAD + 2}) {
    const std::vector<uint8_t> dat(len, 0xAA);
    MessageBuilder msg;
    auto can = msg.initEvent().initSendcan(1);
    can[0].setAddress(0x48);
    can[0].setSrc(5);
    can[0].setDat(kj::arrayPtr(dat.data(), dat.size()));

    size_t writes = 0;
    flexray_pack(can.asReader(), [&](uint8_t *data, size_t size) {
      writes++;
      CHECK(size == 6 + len);
    });
    CHECK(writes == ((len >= 2 && len <= FLEXRAY_MAX_PAYLOAD + 1) ? 1 : 0));
  }
}

int main() {
  return run_native_test([] {
    test_unpack();
    test_unpack_corrupt();
    test_pack();
    test_pack_size_limits();
  });
}
