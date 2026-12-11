// Latido wire protocol v1 (see docs/PROTOCOL.md).
// Every frame is one flat JSON object sent as a WebSocket text message.
#pragma once

#include <cstdint>
#include <string>

namespace latido {

static const int kProtocolVersion = 1;
static const size_t kMaxTextBytes = 160;
static const int kMinVoiceMs = 300;
static const int kMaxVoiceMs = 60000;

enum class Role : uint8_t { Papa, Hijo, Relay, Unknown };
enum class FrameType : uint8_t { Msg, Ack, Presence, Hello, Cfg, Wifi, Bond, Coupon, Redeem, Call };
enum class Kind : uint8_t { Heart, Text, Voice };
enum class AckState : uint8_t { Relayed, Delivered, Seen };
enum class BondMode : uint8_t { Normal, Visit, Paused };
enum class CouponState : uint8_t { New, Wallet, Pending, Used, Removed };  // Removed: Papá took it back
enum class CallAction : uint8_t { Ring, Accept, Decline, End, Talk, Listen, FloorOk, FloorBusy, Taken, Offline, Busy };
const char* callActionName(CallAction a);

const char* roleName(Role r);
Role parseRole(const std::string& s);
Role peerOf(Role r);
const char* kindName(Kind k);
const char* ackStateName(AckState s);
bool isValidId(const std::string& id);

struct Frame {
  FrameType type = FrameType::Msg;
  std::string id;
  Role from = Role::Unknown;
  Role to = Role::Unknown;
  // msg
  Kind kind = Kind::Heart;
  int lvl = 0;
  std::string txt;
  std::string blob;  // voice: audio object id at the relay
  int ms = 0;        // voice: duration
  bool tts = false;  // voice: typed by Papá and spoken by the server
  int64_t ts = 0;
  // ack
  AckState state = AckState::Relayed;
  // presence
  Role role = Role::Unknown;
  bool online = false;
  int64_t seen = 0;
  // hello
  std::string fw;
  // cfg (relay -> device)
  bool ai = false;
  std::string aiName;
  bool bond = true;  // cfg: rocket feature on
  // wifi (relay -> device)
  std::string ssid;
  std::string pass;
  // bond (relay -> device): the shared rocket
  int fuel = 0, pos = 0, trips = 0, gifts = 0;
  bool waiting = false;
  BondMode mode = BondMode::Normal;
  // coupon (relay -> device); redeem (device -> relay) uses `id`
  std::string title;
  bool tagAbuela = false;  // tag "abuela" (else "papa")
  int tier = 0;            // 0 common, 1 special, 2 rare
  CouponState couponState = CouponState::Wallet;
  std::string note;
  // call: id, action, optional from (side) and reason
  CallAction action = CallAction::Ring;
  std::string reason;
};

bool decodeFrame(const std::string& json, Frame& out, std::string* err = nullptr);
std::string encodeFrame(const Frame& f);

}  // namespace latido
