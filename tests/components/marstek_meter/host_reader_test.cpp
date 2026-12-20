// The marstek_meter reader's protocol side, against the cases
// src/astrameter/powermeter/marstek_meter_test.py holds the Python reader to.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "esphome/components/ct002/protocol.h"
#include "esphome/components/marstek_meter/reader.h"

using esphome::marstek_meter::CT_TYPES;
using esphome::marstek_meter::READER_DEVICE_TYPE;
using esphome::marstek_meter::Reader;
using esphome::marstek_meter::ReplyOutcome;

namespace {

const std::string READER_MAC = "02a57e123456";
const std::string CT_MAC = "aabbccddeeff";

struct ReplyArgs {
  std::vector<std::string> phases{"100", "-200", "50"};
  std::string ct_type{"HME-4"};
  std::string ct_mac{CT_MAC};
  std::string battery_mac{READER_MAC};
  std::vector<std::string> counts{"0", "0", "0", "0"};
  bool energy{false};
};

std::vector<uint8_t> reply(const ReplyArgs &a = {}) {
  std::vector<std::string> fields{a.ct_type, a.ct_mac, READER_DEVICE_TYPE, a.battery_mac};
  long total = 0;
  for (const auto &p : a.phases) {
    fields.push_back(p);
    total += std::strtol(p.c_str(), nullptr, 10);
  }
  fields.push_back(std::to_string(total));
  for (const auto &c : a.counts) fields.push_back(c);
  fields.push_back("-50");
  fields.push_back("7");
  for (int i = 0; i < 10; ++i) fields.push_back("0");
  if (a.energy) {
    for (const char *e : {"78600", "0", "482600", "0"}) fields.push_back(e);
  }
  return esphome::ct002::build_payload(fields);
}

ReplyOutcome feed(Reader &reader, const std::vector<uint8_t> &data) {
  return reader.handle_reply(data.data(), data.size());
}

std::vector<std::string> request_fields(Reader &reader) {
  const auto bytes = reader.build_request();
  const auto fields = esphome::ct002::parse_request(bytes.data(), bytes.size());
  EXPECT_TRUE(fields.has_value());
  return fields.value_or(std::vector<std::string>{});
}

Reader make(const std::string &mac = "", const std::string &type = "",
            const std::vector<std::string> &own = {}) {
  return Reader(READER_MAC, mac, type, own);
}

}  // namespace

TEST(MarstekMeterReader, RequestIsAnUnassignedIdleBatteryThatDoesNotParticipate) {
  Reader reader = make();
  EXPECT_EQ(request_fields(reader),
            (std::vector<std::string>{READER_DEVICE_TYPE, READER_MAC, "HME-4", "000000000000",
                                      "0", "0", "0"}));
}

TEST(MarstekMeterReader, CyclesThroughCtTypesUntilOneAnswers) {
  Reader reader = make();
  std::vector<std::string> sent;
  for (int i = 0; i < 4; ++i) sent.push_back(request_fields(reader)[2]);
  EXPECT_EQ(sent, (std::vector<std::string>{CT_TYPES[0], CT_TYPES[1], CT_TYPES[2], CT_TYPES[0]}));

  ReplyArgs args;
  args.ct_type = "TPM2-0";
  ASSERT_EQ(feed(reader, reply(args)), ReplyOutcome::READING);
  EXPECT_TRUE(reader.just_found());

  auto fields = request_fields(reader);
  EXPECT_EQ(fields[2], "TPM2-0");
  EXPECT_EQ(fields[3], CT_MAC);
  EXPECT_EQ(request_fields(reader)[2], "TPM2-0");
}

TEST(MarstekMeterReader, ConfiguredTypeAndMacAreSentAsGiven) {
  Reader reader = make("AA:BB:CC:DD:EE:FF", "HME-3");
  auto fields = request_fields(reader);
  EXPECT_EQ(fields[2], "HME-3");
  EXPECT_EQ(fields[3], CT_MAC);
}

TEST(MarstekMeterReader, ReadsThePhasePowers) {
  Reader reader = make();
  ReplyArgs args;
  args.phases = {"120", "-340", "5"};
  args.energy = true;
  ASSERT_EQ(feed(reader, reply(args)), ReplyOutcome::READING);
  EXPECT_FLOAT_EQ(reader.phases()[0], 120.0f);
  EXPECT_FLOAT_EQ(reader.phases()[1], -340.0f);
  EXPECT_FLOAT_EQ(reader.phases()[2], 5.0f);
  // Only the first reply identifies the CT.
  ASSERT_EQ(feed(reader, reply(args)), ReplyOutcome::READING);
  EXPECT_FALSE(reader.just_found());
}

TEST(MarstekMeterReader, IgnoresRepliesForAnotherBattery) {
  Reader reader = make();
  ReplyArgs args;
  args.battery_mac = "112233445566";
  EXPECT_EQ(feed(reader, reply(args)), ReplyOutcome::NOT_FOR_US);
}

TEST(MarstekMeterReader, IgnoresAnotherCtOnceOneIsKnown) {
  Reader reader = make(CT_MAC);
  ReplyArgs other;
  other.ct_mac = "001122334455";
  EXPECT_EQ(feed(reader, reply(other)), ReplyOutcome::OTHER_CT);
  EXPECT_EQ(feed(reader, reply()), ReplyOutcome::READING);
}

TEST(MarstekMeterReader, AGarbledPhasePowerIsNoReading) {
  for (const char *bad : {"", "12a", "1.5"}) {
    Reader reader = make();
    ReplyArgs args;
    args.phases = {"100", bad, "50"};
    EXPECT_EQ(feed(reader, reply(args)), ReplyOutcome::GARBLED) << "phase power '" << bad << "'";
  }
}

TEST(MarstekMeterReader, RefusesRepliesFromAnAstraMeterEmulator) {
  // An emulator without CT_MAC echoes the wildcard; a CT AstraMeter registered
  // in the Marstek cloud; the CT this device's own emulator answers as.
  for (const char *mac : {"000000000000", "02b250123456", "0a0b0c0d0e0f"}) {
    Reader reader = make("", "", {"0A:0B:0C:0D:0E:0F"});
    ReplyArgs args;
    args.ct_mac = mac;
    EXPECT_EQ(feed(reader, reply(args)), ReplyOutcome::EMULATED) << mac;
  }
}

TEST(MarstekMeterReader, OwnCtMacsCanBeLearnedLater) {
  Reader reader = make();
  reader.set_own_ct_macs({"0a0b0c0d0e0f"});
  ReplyArgs args;
  args.ct_mac = "0a0b0c0d0e0f";
  EXPECT_EQ(feed(reader, reply(args)), ReplyOutcome::EMULATED);
  EXPECT_TRUE(reader.is_own_ct_mac("0A-0B-0C-0D-0E-0F"));
  EXPECT_FALSE(reader.is_own_ct_mac(""));
}

TEST(MarstekMeterReader, CountsBatteriesStillOnTheRealCt) {
  Reader reader = make();
  ReplyArgs args;
  args.counts = {"0", "1", "0", "1"};
  ASSERT_EQ(feed(reader, reply(args)), ReplyOutcome::READING);
  EXPECT_EQ(reader.other_batteries(), 2u);
}

TEST(MarstekMeterReader, AShortOrCorruptReplyIsInvalid) {
  Reader reader = make();
  const auto full = reply();
  EXPECT_EQ(reader.handle_reply(full.data(), full.size() / 2), ReplyOutcome::INVALID);
  const auto shorter = esphome::ct002::build_payload({"HME-4", CT_MAC, READER_DEVICE_TYPE,
                                                      READER_MAC, "1", "2", "3"});
  EXPECT_EQ(feed(reader, shorter), ReplyOutcome::INVALID);
}

TEST(MarstekMeterReader, ReaderMacIsTheReservedPrefixAndTheDeviceSuffix) {
  const uint8_t mac[6] = {0x24, 0x0a, 0xc4, 0x12, 0xab, 0x9f};
  EXPECT_EQ(esphome::marstek_meter::reader_mac_for(mac), "02a57e12ab9f");
}

TEST(MarstekMeterReader, NormalizesMacsTheWayTheCtNamesThem) {
  EXPECT_EQ(esphome::marstek_meter::normalize_mac(" AA:BB-CC:dd:EE:ff "), CT_MAC);
}
