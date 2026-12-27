#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "selfdrive/pandad/flexray.h"

struct libusb_device_handle;

// pico-flexray gateway on USB, see pico-flexray/. It enumerates as a panda with a "picoflex"
// serial, but it isn't one: it has no safety model, no heartbeat and a constant health packet.
class PicoFlexray {
public:
  static bool present();
  static std::unique_ptr<PicoFlexray> connect();  // nullptr if there is none, or it can't be opened
  ~PicoFlexray();

  bool connected() const { return connected_; }
  void can_send(const capnp::List<cereal::CanData>::Reader &can_data_list);
  bool can_receive(std::vector<can_frame> &out_vec);  // false if frames were lost

private:
  PicoFlexray(libusb_device_handle *handle, const std::string &serial) : handle_(handle), serial_(serial) {}
  void handle_error(int err, const char *func);

  libusb_device_handle *handle_;
  std::string serial_;
  std::atomic<bool> connected_ = true;
  int read_errors_ = 0;

  uint8_t receive_buffer_[RECV_SIZE + FLEXRAY_MAX_RECORD];
  uint32_t receive_buffer_size_ = 0;
};
