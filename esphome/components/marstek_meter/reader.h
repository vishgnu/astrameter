#pragma once

// The protocol side of reading a real Marstek CT (CT002, CT003): the request
// the reader sends and what it makes of each reply. No ESPHome dependencies,
// so the host gtests drive it directly. Mirrors the parts of
// src/astrameter/powermeter/marstek_meter.py that do not touch the socket.
//
// The CT answers any battery MAC without pairing, as long as the request names
// the CT's own type and either its MAC or the wildcard MAC. A request with
// phase "0", power 0 and participate 0 is counted in no bucket, so batteries
// still using the CT see no extra reporter.

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace esphome {
namespace marstek_meter {

// The CT's UDP port. Mirrors CT_PORT.
inline constexpr uint16_t CT_PORT = 12345;

// CT types tried in turn until the CT answers one: a CT silently ignores a
// request naming another type. The original CT002, the newer CT002
// (TPM2-100CT) and the CT003. Mirrors CT_TYPES.
inline constexpr const char *CT_TYPES[] = {"HME-4", "TPM2-0", "HME-3"};
inline constexpr size_t CT_TYPE_COUNT = 3;

// The battery type the reader announces; the CT only echoes it back, and
// every CT type answers this one. Mirrors READER_DEVICE_TYPE.
inline constexpr const char *READER_DEVICE_TYPE = "VNSE3-0";

// What a battery names while it has no CT bound. Mirrors WILDCARD_CT_MAC.
inline constexpr const char *WILDCARD_CT_MAC = "000000000000";

// The MAC prefix of the CTs AstraMeter registers in the Marstek cloud.
// Mirrors MANAGED_MAC_PREFIX in src/astrameter/marstek_api.py.
inline constexpr const char *MANAGED_MAC_PREFIX = "02b250";

// A CT MAC as the CT names it: lowercase hex, no separators. Mirrors
// normalize_ct_mac in src/astrameter/ct002/ct002.py.
std::string normalize_mac(const std::string &raw);

// This device's reader MAC: READER_MAC_PREFIX plus the last three bytes of
// its own MAC, so it is stable across reboots (the CT reuses its slot) and
// differs per device. Mirrors default_reader_mac.
std::string reader_mac_for(const uint8_t mac[6]);

// What one datagram turned out to be.
enum class ReplyOutcome {
  INVALID,      // not a well-formed reply
  NOT_FOR_US,   // a reply to another battery
  EMULATED,     // an AstraMeter emulator answered, not a real CT
  OTHER_CT,     // a different CT than the configured one
  GARBLED,      // a phase power that is not an integer
  READING,      // phase powers taken
};

class Reader {
 public:
  // `ct_mac` and `ct_type` may be empty: the reader then sends the wildcard
  // MAC and cycles through CT_TYPES, and learns both from the first reply.
  // `own_ct_macs` are the MACs this device's own emulator answers as.
  Reader(std::string reader_mac, const std::string &ct_mac, std::string ct_type,
         const std::vector<std::string> &own_ct_macs);

  // The next poll: an unassigned, idle battery that does not participate.
  std::vector<uint8_t> build_request();

  ReplyOutcome handle_reply(const uint8_t *data, size_t len);

  // Valid after a READING.
  const std::array<float, 3> &phases() const { return this->phases_; }
  // How many batteries the CT reported still using it directly, after the
  // last READING. The reader itself is counted in no bucket.
  uint32_t other_batteries() const { return this->other_batteries_; }
  // True only on the READING that first identified the CT.
  bool just_found() const { return this->just_found_; }

  const std::string &reader_mac() const { return this->reader_mac_; }
  const std::string &ct_mac() const { return this->ct_mac_; }
  const std::string &ct_type() const { return this->ct_type_; }
  // Whether `mac` is a CT MAC this device's own emulator answers as.
  bool is_own_ct_mac(const std::string &mac) const;
  void set_own_ct_macs(const std::vector<std::string> &macs);

 private:
  bool is_emulated_(const std::string &ct_mac) const;

  std::string reader_mac_;
  std::string ct_mac_;
  std::string ct_type_;
  std::vector<std::string> own_ct_macs_;
  size_t attempt_{0};
  std::array<float, 3> phases_{0.0f, 0.0f, 0.0f};
  uint32_t other_batteries_{0};
  bool just_found_{false};
};

}  // namespace marstek_meter
}  // namespace esphome
