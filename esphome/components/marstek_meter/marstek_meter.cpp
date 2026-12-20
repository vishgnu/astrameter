#include "marstek_meter.h"

#include <cerrno>
#include <cmath>
#include <cstdio>

#include "esphome/components/network/util.h"
#include "esphome/core/hal.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome {
namespace marstek_meter {

static const char *const TAG = "marstek_meter";

// How often to repeat the "no reply" warning while the CT stays silent.
// Mirrors _SILENCE_WARNING_SECONDS.
static constexpr uint32_t SILENCE_WARNING_MS = 60000;

void MarstekMeterComponent::setup() {
  uint8_t mac[6]{};
  get_mac_address_raw(mac);
  this->reader_ = std::make_unique<Reader>(reader_mac_for(mac), this->ct_mac_, this->ct_type_,
                                           std::vector<std::string>{});
  this->refresh_own_ct_macs_();
  if (this->reader_->is_own_ct_mac(this->ct_mac_)) {
    ESP_LOGE(TAG, "mac %s is also the CT MAC of this device's emulated CT; give the emulated CT "
                  "a MAC of its own",
             this->ct_mac_.c_str());
    this->mark_failed();
    return;
  }

  this->socket_ = socket::socket_ip(SOCK_DGRAM, IPPROTO_UDP);
  if (this->socket_ == nullptr) {
    ESP_LOGE(TAG, "Could not allocate a UDP socket");
    this->mark_failed();
    return;
  }
  if (this->socket_->setblocking(false) < 0) {
    ESP_LOGW(TAG, "Could not put the UDP socket into non-blocking mode");
  }
  this->silent_since_ms_ = millis();
}

void MarstekMeterComponent::refresh_own_ct_macs_() {
  if (this->ct002_ == nullptr || this->reader_ == nullptr) return;
  std::vector<std::string> own;
  if (!this->ct002_->ct_mac().empty()) own.push_back(this->ct002_->ct_mac());
  if (!this->ct002_->app_mac().empty()) own.push_back(this->ct002_->app_mac());
  this->reader_->set_own_ct_macs(own);
}

bool MarstekMeterComponent::is_own_address_() const {
#ifdef USE_HOST
  // The host test platform runs on a PC whose fake CT is on loopback, and its
  // IPAddress has no is_set(); the guard is for a real board.
  return false;
#else
  char buf[network::IP_ADDRESS_BUFFER_SIZE];
  for (const auto &addr : network::get_ip_addresses()) {
    if (addr.is_set() && this->ip_ == addr.str_to(buf)) return true;
  }
  return false;
#endif
}

void MarstekMeterComponent::update() {
  if (this->socket_ == nullptr || !network::is_connected()) return;
  if (this->is_own_address_()) {
    if (!this->refused_own_address_) {
      ESP_LOGE(TAG, "ip %s is this device; it must be the address of a real Marstek CT",
               this->ip_.c_str());
      this->refused_own_address_ = true;
    }
    return;
  }
  this->refresh_own_ct_macs_();
  const std::vector<uint8_t> request = this->reader_->build_request();
  struct sockaddr_storage to{};
  const socklen_t to_len = socket::set_sockaddr(reinterpret_cast<struct sockaddr *>(&to),
                                                sizeof(to), this->ip_, this->port_);
  if (to_len == 0) return;
  if (this->socket_->sendto(request.data(), request.size(), 0,
                            reinterpret_cast<struct sockaddr *>(&to), to_len) < 0) {
    ESP_LOGD(TAG, "Could not send to %s: errno=%d", this->ip_.c_str(), errno);
  }
  this->check_silence_();
}

void MarstekMeterComponent::loop() {
  if (this->socket_ == nullptr) return;
  for (int i = 0; i < 8; ++i) {
    uint8_t buf[256];
    struct sockaddr_storage from{};
    socklen_t from_len = sizeof(from);
    const ssize_t n = this->socket_->recvfrom(buf, sizeof(buf),
                                              reinterpret_cast<struct sockaddr *>(&from), &from_len);
    if (n <= 0) break;
    if (from.ss_family != AF_INET) continue;
    const auto *sin = reinterpret_cast<const struct sockaddr_in *>(&from);
    const auto *octets = reinterpret_cast<const uint8_t *>(&sin->sin_addr);
    char ip_str[16];
    std::snprintf(ip_str, sizeof(ip_str), "%u.%u.%u.%u", octets[0], octets[1], octets[2],
                  octets[3]);
    // Only the CT itself: anything else answering on this port is not it.
    if (this->ip_ != ip_str) continue;
    this->handle_datagram_(buf, static_cast<size_t>(n));
  }
  if (this->had_reply_ && !this->stale_published_ &&
      millis() - this->last_reply_ms_ > this->max_age_ms_) {
    // ct002 never counts NaN as a reading, so its own max_sensor_age ages the
    // last value out and the batteries are not steered on a stale one.
    ESP_LOGW(TAG, "No reply from the CT at %s for over %u s", this->ip_.c_str(),
             static_cast<unsigned>(this->max_age_ms_ / 1000));
    this->publish_({NAN, NAN, NAN});
    this->stale_published_ = true;
  }
}

void MarstekMeterComponent::handle_datagram_(const uint8_t *data, size_t len) {
  switch (this->reader_->handle_reply(data, len)) {
    case ReplyOutcome::INVALID:
      ESP_LOGD(TAG, "Dropping an invalid reply from %s", this->ip_.c_str());
      return;
    case ReplyOutcome::NOT_FOR_US:
      return;
    case ReplyOutcome::EMULATED:
      if (!this->refused_emulator_) {
        ESP_LOGE(TAG, "%s answered as an AstraMeter emulator, not a real CT. Refusing its "
                      "readings.",
                 this->ip_.c_str());
        this->refused_emulator_ = true;
      }
      return;
    case ReplyOutcome::OTHER_CT:
      ESP_LOGD(TAG, "Ignoring a reply from another CT at %s", this->ip_.c_str());
      return;
    case ReplyOutcome::GARBLED:
      ESP_LOGD(TAG, "Ignoring a reply with garbled phase powers from %s", this->ip_.c_str());
      return;
    case ReplyOutcome::READING:
      break;
  }
  if (this->reader_->just_found()) {
    ESP_LOGI(TAG, "Found %s CT %s at %s", this->reader_->ct_type().c_str(),
             this->reader_->ct_mac().c_str(), this->ip_.c_str());
  }
  const uint32_t others = this->reader_->other_batteries();
  if (others != 0 && this->paired_elsewhere_ == 0) {
    ESP_LOGW(TAG, "%u battery/batteries still use the real CT at %s directly. Pair them with "
                  "this device's CT instead, or both will steer them.",
             static_cast<unsigned>(others), this->ip_.c_str());
  }
  this->paired_elsewhere_ = others;
  this->last_reply_ms_ = millis();
  this->silent_since_ms_ = this->last_reply_ms_;
  this->had_reply_ = true;
  this->stale_published_ = false;
  this->publish_(this->reader_->phases());
}

void MarstekMeterComponent::publish_(const std::array<float, 3> &phases) {
  for (size_t i = 0; i < 3; ++i) {
    if (this->phase_sensors_[i] != nullptr) this->phase_sensors_[i]->publish_state(phases[i]);
  }
  if (this->power_sensor_ != nullptr) {
    this->power_sensor_->publish_state(phases[0] + phases[1] + phases[2]);
  }
}

void MarstekMeterComponent::check_silence_() {
  const uint32_t now = millis();
  if (now - this->silent_since_ms_ < SILENCE_WARNING_MS) return;
  if (this->had_reply_ && now - this->last_reply_ms_ < SILENCE_WARNING_MS) return;
  const bool pinned = !this->ct_mac_.empty() || !this->ct_type_.empty();
  ESP_LOGW(TAG, "No reply from %s for %u s. Check that ip is the CT's address%s.",
           this->ip_.c_str(), static_cast<unsigned>((now - this->silent_since_ms_) / 1000),
           pinned ? " and mac/ct_type match it" : "");
  this->silent_since_ms_ = now;
}

void MarstekMeterComponent::dump_config() {
  ESP_LOGCONFIG(TAG, "Marstek meter:");
  ESP_LOGCONFIG(TAG, "  CT: %s:%u", this->ip_.c_str(), this->port_);
  ESP_LOGCONFIG(TAG, "  CT MAC: %s", this->ct_mac_.empty() ? "(learned)" : this->ct_mac_.c_str());
  ESP_LOGCONFIG(TAG, "  CT Type: %s", this->ct_type_.empty() ? "(detected)" : this->ct_type_.c_str());
  if (this->reader_ != nullptr) {
    ESP_LOGCONFIG(TAG, "  Reader MAC: %s", this->reader_->reader_mac().c_str());
  }
  ESP_LOGCONFIG(TAG, "  Max Age: %u ms", static_cast<unsigned>(this->max_age_ms_));
  LOG_UPDATE_INTERVAL(this);
  LOG_SENSOR("  ", "Power", this->power_sensor_);
  LOG_SENSOR("  ", "Power L1", this->phase_sensors_[0]);
  LOG_SENSOR("  ", "Power L2", this->phase_sensors_[1]);
  LOG_SENSOR("  ", "Power L3", this->phase_sensors_[2]);
}

}  // namespace marstek_meter
}  // namespace esphome
