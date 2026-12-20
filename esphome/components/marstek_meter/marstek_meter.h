#pragma once

// A real Marstek CT (CT002, CT003) read over its own UDP protocol: polls the
// CT the way a battery does and publishes the measured phase powers as
// sensors that ct002's power_sensor_l1..l3 can read. The ESPHome counterpart
// of src/astrameter/powermeter/marstek_meter.py; reader.h holds the protocol.
//
// It never reads an AstraMeter emulator, least of all this device's own: the
// reading would be derived from the reading. So it polls one address only,
// never one of this device's own, takes replies only from it, and refuses a
// reply naming an emulated CT's MAC. The emulator in turn drops every request
// whose battery MAC carries READER_MAC_PREFIX.

#include <cstdint>
#include <memory>
#include <string>

#include "esphome/components/ct002/ct002.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/socket/socket.h"
#include "esphome/core/component.h"

#include "reader.h"

namespace esphome {
namespace marstek_meter {

class MarstekMeterComponent : public PollingComponent {
 public:
  void set_ip(const std::string &ip) { this->ip_ = ip; }
  void set_port(uint16_t port) { this->port_ = port; }
  void set_ct_mac(const std::string &mac) { this->ct_mac_ = mac; }
  void set_ct_type(const std::string &type) { this->ct_type_ = type; }
  void set_max_age_ms(uint32_t ms) { this->max_age_ms_ = ms; }
  void set_ct002(ct002::CT002Component *ct002) { this->ct002_ = ct002; }
  void set_power_sensor(sensor::Sensor *s) { this->power_sensor_ = s; }
  void set_power_l1_sensor(sensor::Sensor *s) { this->phase_sensors_[0] = s; }
  void set_power_l2_sensor(sensor::Sensor *s) { this->phase_sensors_[1] = s; }
  void set_power_l3_sensor(sensor::Sensor *s) { this->phase_sensors_[2] = s; }

  void setup() override;
  void update() override;
  void loop() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::AFTER_CONNECTION; }

 protected:
  // The MACs this device's emulator answers as, refreshed before each poll:
  // a registered or Bluetooth MAC may only be known after setup.
  void refresh_own_ct_macs_();
  // Whether ip_ is an address of this device.
  bool is_own_address_() const;
  void handle_datagram_(const uint8_t *data, size_t len);
  void publish_(const std::array<float, 3> &phases);
  void check_silence_();

  std::string ip_;
  uint16_t port_{CT_PORT};
  std::string ct_mac_;
  std::string ct_type_;
  uint32_t max_age_ms_{10000};
  ct002::CT002Component *ct002_{nullptr};
  sensor::Sensor *power_sensor_{nullptr};
  sensor::Sensor *phase_sensors_[3]{nullptr, nullptr, nullptr};

  std::unique_ptr<socket::Socket> socket_;
  std::unique_ptr<Reader> reader_;
  bool refused_own_address_{false};
  bool refused_emulator_{false};
  uint32_t paired_elsewhere_{0};
  uint32_t last_reply_ms_{0};
  bool had_reply_{false};
  bool stale_published_{false};
  // When the CT was last heard from, or polling started; the silence warning
  // repeats from here.
  uint32_t silent_since_ms_{0};
};

}  // namespace marstek_meter
}  // namespace esphome
