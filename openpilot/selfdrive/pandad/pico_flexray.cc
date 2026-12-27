#include "selfdrive/pandad/pico_flexray.h"

#include <cassert>

#include <libusb-1.0/libusb.h>

#include "common/swaglog.h"
#include "common/util.h"

const std::string PICO_SERIAL_PREFIX = "picoflex";
const uint8_t ENDPOINT_IN = 0x81;
const uint8_t ENDPOINT_OUT = 0x03;

// The FlexRay cycle is 5 ms, so a healthy gateway never gets close to the read timeout. It keeps
// a silent bus from stalling pandad.
const unsigned int READ_TIMEOUT = 20;   // ms
const unsigned int WRITE_TIMEOUT = 5;   // ms, a late steering command is worthless
const unsigned int CONTROL_TIMEOUT = 100;  // ms
const int MAX_READ_ERRORS = 10;

static libusb_context *usb_context() {
  static libusb_context *ctx = [] {
    libusb_context *c = nullptr;
    int err = libusb_init(&c);
    if (err != 0) {
      LOGE("libusb initialization failed: %s", libusb_strerror((libusb_error)err));
    }
    return err == 0 ? c : nullptr;
  }();
  return ctx;
}

// opens the first gateway found
static libusb_device_handle *open_pico(std::string &serial) {
  if (!usb_context()) return nullptr;

  libusb_device **devices = nullptr;
  const ssize_t count = libusb_get_device_list(usb_context(), &devices);

  libusb_device_handle *ret = nullptr;
  for (ssize_t i = 0; i < count && !ret; i++) {
    libusb_device_descriptor desc;
    if (libusb_get_device_descriptor(devices[i], &desc) != 0 || desc.idVendor != 0x3801 || desc.idProduct != 0xddcc) {
      continue;
    }

    libusb_device_handle *handle = nullptr;
    if (int err = libusb_open(devices[i], &handle); err != 0) {
      LOGE_100("failed to open USB device: %s", libusb_strerror((libusb_error)err));
      continue;
    }

    unsigned char buf[64] = {};
    const int len = libusb_get_string_descriptor_ascii(handle, desc.iSerialNumber, buf, sizeof(buf));
    serial.assign((char *)buf, std::max(len, 0));
    if (util::starts_with(serial, PICO_SERIAL_PREFIX)) {
      ret = handle;
    } else {
      libusb_close(handle);
    }
  }

  if (devices) libusb_free_device_list(devices, 1);
  return ret;
}

bool PicoFlexray::present() {
  std::string serial;
  libusb_device_handle *handle = open_pico(serial);
  if (handle) libusb_close(handle);
  return handle != nullptr;
}

std::unique_ptr<PicoFlexray> PicoFlexray::connect() {
  std::string serial;
  libusb_device_handle *handle = open_pico(serial);
  if (!handle) return nullptr;

  if (libusb_kernel_driver_active(handle, 0) == 1) {
    libusb_detach_kernel_driver(handle, 0);
  }

  int err = libusb_set_configuration(handle, 1);
  if (err == 0) err = libusb_claim_interface(handle, 0);
  if (err != 0) {
    LOGE("failed to claim %s: %s", serial.c_str(), libusb_strerror((libusb_error)err));
    libusb_close(handle);
    return nullptr;
  }

  // drop frames queued before we connected
  libusb_control_transfer(handle, LIBUSB_ENDPOINT_OUT | LIBUSB_REQUEST_TYPE_VENDOR | LIBUSB_RECIPIENT_DEVICE, 0xc0, 0, 0, nullptr, 0, CONTROL_TIMEOUT);

  LOGW("connected to %s over USB", serial.c_str());
  return std::unique_ptr<PicoFlexray>(new PicoFlexray(handle, serial));
}

PicoFlexray::~PicoFlexray() {
  libusb_release_interface(handle_, 0);
  libusb_close(handle_);
}

void PicoFlexray::handle_error(int err, const char *func) {
  LOGE_100("%s: USB error in %s: %s", serial_.c_str(), func, libusb_strerror((libusb_error)err));
  if (err == LIBUSB_ERROR_NO_DEVICE) {
    connected_ = false;
  }
}

void PicoFlexray::can_send(const capnp::List<cereal::CanData>::Reader &can_data_list) {
  flexray_pack(can_data_list, [this](uint8_t *data, size_t size) {
    if (!connected_) return;

    int transferred = 0;
    int err = libusb_bulk_transfer(handle_, ENDPOINT_OUT, data, size, &transferred, WRITE_TIMEOUT);
    if (err != 0) {
      handle_error(err, __func__);
    }
  });
}

bool PicoFlexray::can_receive(std::vector<can_frame> &out_vec) {
  if (!connected_) return false;

  assert(receive_buffer_size_ + RECV_SIZE <= sizeof(receive_buffer_));

  int transferred = 0;
  int err = libusb_bulk_transfer(handle_, ENDPOINT_IN, &receive_buffer_[receive_buffer_size_], RECV_SIZE, &transferred, READ_TIMEOUT);
  const bool ok = err == 0 || err == LIBUSB_ERROR_TIMEOUT;  // a timeout can still return data
  if (ok) {
    read_errors_ = 0;
  } else {
    handle_error(err, __func__);
    if (++read_errors_ >= MAX_READ_ERRORS) {
      LOGE("%s: too many read errors, reconnecting", serial_.c_str());
      connected_ = false;
    }
  }

  receive_buffer_size_ += transferred;
  flexray_unpack(receive_buffer_, receive_buffer_size_, out_vec);
  return ok;
}
