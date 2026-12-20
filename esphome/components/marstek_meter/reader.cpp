#include "reader.h"

#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <utility>

#include "esphome/components/ct002/protocol.h"

namespace esphome {
namespace marstek_meter {

namespace {

// A reply carries 24 fields (28 with the energy registers); the phase powers
// are fields 5-7 (0-based 4-6) and the per-bucket battery counts 9-12.
// Mirrors _MIN_RESPONSE_FIELDS, _PHASE_FIELDS and _COUNT_FIELDS.
constexpr size_t MIN_RESPONSE_FIELDS = 24;
constexpr size_t PHASE_FIRST = 4;
constexpr size_t COUNT_FIRST = 8;
constexpr size_t COUNT_LAST = 11;

std::string lower(std::string s) {
  for (auto &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

bool starts_with(const std::string &s, const char *prefix) {
  return s.rfind(prefix, 0) == 0;
}

// Python's int(): optional surrounding whitespace and sign, then digits only.
// A garbled field must not read as a fresh 0 W.
bool parse_int_strict(const std::string &text, long *out) {
  size_t begin = 0;
  size_t end = text.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
  while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
  if (begin == end) return false;
  const std::string trimmed = text.substr(begin, end - begin);
  size_t digits = (trimmed[0] == '-' || trimmed[0] == '+') ? 1 : 0;
  if (digits == trimmed.size()) return false;
  for (size_t i = digits; i < trimmed.size(); ++i) {
    if (!std::isdigit(static_cast<unsigned char>(trimmed[i]))) return false;
  }
  errno = 0;
  const long value = std::strtol(trimmed.c_str(), nullptr, 10);
  if (errno == ERANGE) return false;
  *out = value;
  return true;
}

// protocol.py parse_int: the integer a field denotes, or 0.
long parse_int_or_zero(const std::string &text) {
  long value = 0;
  return parse_int_strict(text, &value) ? value : 0;
}

}  // namespace

std::string normalize_mac(const std::string &raw) {
  std::string out;
  for (const char c : raw) {
    if (c == ':' || c == '-' || std::isspace(static_cast<unsigned char>(c))) continue;
    out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
  }
  return out;
}

std::string reader_mac_for(const uint8_t mac[6]) {
  char buf[13];
  std::snprintf(buf, sizeof(buf), "%s%02x%02x%02x", ct002::READER_MAC_PREFIX, mac[3], mac[4],
                mac[5]);
  return buf;
}

Reader::Reader(std::string reader_mac, const std::string &ct_mac, std::string ct_type,
               const std::vector<std::string> &own_ct_macs)
    : reader_mac_(lower(std::move(reader_mac))),
      ct_mac_(normalize_mac(ct_mac)),
      ct_type_(std::move(ct_type)) {
  this->set_own_ct_macs(own_ct_macs);
}

void Reader::set_own_ct_macs(const std::vector<std::string> &macs) {
  this->own_ct_macs_.clear();
  for (const auto &mac : macs) {
    const std::string normalized = normalize_mac(mac);
    if (!normalized.empty()) this->own_ct_macs_.push_back(normalized);
  }
}

bool Reader::is_own_ct_mac(const std::string &mac) const {
  const std::string normalized = normalize_mac(mac);
  if (normalized.empty()) return false;
  for (const auto &own : this->own_ct_macs_) {
    if (own == normalized) return true;
  }
  return false;
}

std::vector<uint8_t> Reader::build_request() {
  std::string type = this->ct_type_;
  if (type.empty()) {
    type = CT_TYPES[this->attempt_ % CT_TYPE_COUNT];
    ++this->attempt_;
  }
  return ct002::build_payload({READER_DEVICE_TYPE, this->reader_mac_, type,
                               this->ct_mac_.empty() ? WILDCARD_CT_MAC : this->ct_mac_, "0",
                               "0", "0"});
}

bool Reader::is_emulated_(const std::string &ct_mac) const {
  // A real CT always names its own MAC, never the wildcard; an emulator
  // without CT_MAC echoes whatever MAC the request named.
  return ct_mac == WILDCARD_CT_MAC || starts_with(ct_mac, MANAGED_MAC_PREFIX) ||
         this->is_own_ct_mac(ct_mac);
}

ReplyOutcome Reader::handle_reply(const uint8_t *data, size_t len) {
  this->just_found_ = false;
  const auto parsed = ct002::parse_request(data, len);
  if (!parsed.has_value() || parsed->size() < MIN_RESPONSE_FIELDS) return ReplyOutcome::INVALID;
  const auto &fields = *parsed;
  const std::string ct_mac = normalize_mac(fields[1]);
  if (lower(fields[3]) != this->reader_mac_) return ReplyOutcome::NOT_FOR_US;
  if (this->is_emulated_(ct_mac)) return ReplyOutcome::EMULATED;
  if (!this->ct_mac_.empty() && ct_mac != this->ct_mac_) return ReplyOutcome::OTHER_CT;

  std::array<float, 3> phases{};
  for (size_t i = 0; i < 3; ++i) {
    long value = 0;
    if (!parse_int_strict(fields[PHASE_FIRST + i], &value)) return ReplyOutcome::GARBLED;
    phases[i] = static_cast<float>(value);
  }

  this->just_found_ = this->ct_mac_.empty() || this->ct_type_.empty();
  this->ct_mac_ = ct_mac;
  this->ct_type_ = fields[0];
  long count = 0;
  for (size_t i = COUNT_FIRST; i <= COUNT_LAST; ++i) count += parse_int_or_zero(fields[i]);
  this->other_batteries_ = count > 0 ? static_cast<uint32_t>(count) : 0;
  this->phases_ = phases;
  return ReplyOutcome::READING;
}

}  // namespace marstek_meter
}  // namespace esphome
