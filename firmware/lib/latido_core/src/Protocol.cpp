#include "Protocol.h"

#include "FlatJson.h"
#include "TextFold.h"

namespace latido {

namespace {
bool setErr(std::string* err, const char* msg) {
  if (err) *err = msg;
  return false;
}
bool isDeviceRole(Role r) { return r == Role::Papa || r == Role::Hijo; }
}  // namespace

const char* roleName(Role r) {
  switch (r) {
    case Role::Papa: return "papa";
    case Role::Hijo: return "hijo";
    case Role::Relay: return "relay";
    default: return "unknown";
  }
}

Role parseRole(const std::string& s) {
  if (s == "papa") return Role::Papa;
  if (s == "hijo") return Role::Hijo;
  if (s == "relay") return Role::Relay;
  return Role::Unknown;
}

Role peerOf(Role r) {
  if (r == Role::Papa) return Role::Hijo;
  if (r == Role::Hijo) return Role::Papa;
  return Role::Unknown;
}

const char* kindName(Kind k) {
  switch (k) {
    case Kind::Heart: return "heart";
    case Kind::Text: return "text";
    default: return "voice";
  }
}

const char* ackStateName(AckState s) {
  switch (s) {
    case AckState::Relayed: return "relayed";
    case AckState::Delivered: return "delivered";
    default: return "seen";
  }
}

namespace {
const char* const kCallActions[11] = {"ring", "accept", "decline", "end", "talk", "listen",
                                      "floor_ok", "floor_busy", "taken", "offline", "busy"};
}

const char* callActionName(CallAction a) { return kCallActions[static_cast<int>(a)]; }

bool isValidId(const std::string& id) {
  if (id.empty() || id.size() > 24) return false;
  for (char c : id) {
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '_' || c == '-';
    if (!ok) return false;
  }
  return true;
}

bool decodeFrame(const std::string& json, Frame& out, std::string* err) {
  FlatJson j;
  if (!j.parse(json)) return setErr(err, "bad json");
  out = Frame();

  int64_t v = 0;
  if (!j.getInt("v", v) || v != kProtocolVersion) return setErr(err, "bad version");
  std::string t, s;
  if (!j.getString("t", t)) return setErr(err, "missing t");

  if (t == "msg") {
    out.type = FrameType::Msg;
    if (!j.getString("id", out.id) || !isValidId(out.id)) return setErr(err, "bad id");
    if (!j.getString("from", s) || !isDeviceRole(out.from = parseRole(s))) return setErr(err, "bad from");
    if (!j.getString("to", s) || !isDeviceRole(out.to = parseRole(s))) return setErr(err, "bad to");
    if (out.from == out.to) return setErr(err, "from == to");
    if (!j.getString("kind", s)) return setErr(err, "missing kind");
    if (s == "heart") {
      out.kind = Kind::Heart;
      int64_t lvl = 0;
      if (!j.getInt("lvl", lvl) || lvl < 1 || lvl > 3) return setErr(err, "bad lvl");
      out.lvl = static_cast<int>(lvl);
    } else if (s == "text") {
      out.kind = Kind::Text;
      if (!j.getString("txt", out.txt) || out.txt.empty()) return setErr(err, "missing txt");
      if (out.txt.size() > kMaxTextBytes) return setErr(err, "txt too long");
      if (!utf8Valid(out.txt)) return setErr(err, "txt not utf-8");
    } else if (s == "voice") {
      out.kind = Kind::Voice;
      if (!j.getString("blob", out.blob) || !isValidId(out.blob)) return setErr(err, "bad blob");
      int64_t ms = 0;
      if (!j.getInt("ms", ms) || ms < kMinVoiceMs || ms > kMaxVoiceMs) return setErr(err, "bad ms");
      out.ms = static_cast<int>(ms);
      if (j.has("src")) {
        if (!j.getString("src", s) || (s != "mic" && s != "tts")) return setErr(err, "bad src");
        out.tts = (s == "tts");
      }
    } else {
      return setErr(err, "bad kind");
    }
    if (j.has("ts") && (!j.getInt("ts", out.ts) || out.ts < 0)) return setErr(err, "bad ts");
    return true;
  }

  if (t == "ack") {
    out.type = FrameType::Ack;
    if (!j.getString("id", out.id) || !isValidId(out.id)) return setErr(err, "bad id");
    if (!j.getString("state", s)) return setErr(err, "missing state");
    if (s == "relayed") out.state = AckState::Relayed;
    else if (s == "delivered") out.state = AckState::Delivered;
    else if (s == "seen") out.state = AckState::Seen;
    else return setErr(err, "bad state");
    if (j.has("from")) {
      if (!j.getString("from", s) || (out.from = parseRole(s)) == Role::Unknown) return setErr(err, "bad from");
    }
    if (j.has("to")) {
      if (!j.getString("to", s) || !isDeviceRole(out.to = parseRole(s))) return setErr(err, "bad to");
    }
    return true;
  }

  if (t == "presence") {
    out.type = FrameType::Presence;
    if (!j.getString("role", s) || !isDeviceRole(out.role = parseRole(s))) return setErr(err, "bad role");
    if (!j.getBool("online", out.online)) return setErr(err, "bad online");
    if (j.has("seen") && !j.getInt("seen", out.seen)) return setErr(err, "bad seen");
    return true;
  }

  if (t == "hello") {
    out.type = FrameType::Hello;
    if (!j.getString("from", s) || !isDeviceRole(out.from = parseRole(s))) return setErr(err, "bad from");
    if (j.has("fw") && (!j.getString("fw", out.fw) || out.fw.size() > 16)) return setErr(err, "bad fw");
    return true;
  }

  if (t == "cfg") {
    out.type = FrameType::Cfg;
    if (!j.getBool("ai", out.ai)) return setErr(err, "bad ai");
    if (j.has("bond") && !j.getBool("bond", out.bond)) return setErr(err, "bad bond");
    if (j.has("ai_name")) {
      if (!j.getString("ai_name", out.aiName) || out.aiName.empty() || out.aiName.size() > 16 ||
          !utf8Valid(out.aiName))
        return setErr(err, "bad ai_name");
    }
    return true;
  }

  if (t == "wifi") {
    out.type = FrameType::Wifi;
    if (!j.getString("ssid", out.ssid) || out.ssid.empty() || out.ssid.size() > 32) return setErr(err, "bad ssid");
    if (!j.getString("pass", out.pass) || out.pass.size() > 64) return setErr(err, "bad pass");
    return true;
  }

  if (t == "bond") {
    out.type = FrameType::Bond;
    int64_t n;
    const char* keys[4] = {"fuel", "pos", "trips", "gifts"};
    int* dst[4] = {&out.fuel, &out.pos, &out.trips, &out.gifts};
    for (int i = 0; i < 4; ++i) {
      if (!j.getInt(keys[i], n) || n < 0 || n > 1000000) return setErr(err, "bad bond number");
      *dst[i] = static_cast<int>(n);
    }
    if (out.fuel > 100 || out.pos > 1000) return setErr(err, "out of range");
    if (!j.getBool("waiting", out.waiting)) return setErr(err, "bad waiting");
    if (!j.getString("mode", s)) return setErr(err, "bad mode");
    if (s == "normal") out.mode = BondMode::Normal;
    else if (s == "visit") out.mode = BondMode::Visit;
    else if (s == "paused") out.mode = BondMode::Paused;
    else return setErr(err, "bad mode");
    return true;
  }

  if (t == "coupon") {
    out.type = FrameType::Coupon;
    if (!j.getString("id", out.id) || !isValidId(out.id)) return setErr(err, "bad id");
    if (!j.getString("title", out.title) || out.title.empty() || out.title.size() > 64 || !utf8Valid(out.title))
      return setErr(err, "bad title");
    if (!j.getString("tag", s) || (s != "papa" && s != "abuela")) return setErr(err, "bad tag");
    out.tagAbuela = s == "abuela";
    if (!j.getString("tier", s)) return setErr(err, "bad tier");
    if (s == "common") out.tier = 0;
    else if (s == "special") out.tier = 1;
    else if (s == "rare") out.tier = 2;
    else return setErr(err, "bad tier");
    if (!j.getString("state", s)) return setErr(err, "bad state");
    if (s == "new") out.couponState = CouponState::New;
    else if (s == "wallet") out.couponState = CouponState::Wallet;
    else if (s == "pending") out.couponState = CouponState::Pending;
    else if (s == "used") out.couponState = CouponState::Used;
    else if (s == "removed") out.couponState = CouponState::Removed;
    else return setErr(err, "bad state");
    if (j.has("note") && (!j.getString("note", out.note) || out.note.size() > 80 || !utf8Valid(out.note)))
      return setErr(err, "bad note");
    return true;
  }

  if (t == "call") {
    out.type = FrameType::Call;
    if (!j.getString("id", out.id) || !isValidId(out.id)) return setErr(err, "bad id");
    if (!j.getString("action", s)) return setErr(err, "bad action");
    bool found = false;
    for (int i = 0; i < 11; ++i)
      if (s == kCallActions[i]) { out.action = static_cast<CallAction>(i); found = true; }
    if (!found) return setErr(err, "bad action");
    if (j.has("from") && (!j.getString("from", s) || !isDeviceRole(out.from = parseRole(s)))) return setErr(err, "bad from");
    if (j.has("reason") && (!j.getString("reason", out.reason) || out.reason.size() > 24)) return setErr(err, "bad reason");
    return true;
  }

  if (t == "redeem") {
    out.type = FrameType::Redeem;
    if (!j.getString("id", out.id) || !isValidId(out.id)) return setErr(err, "bad id");
    return true;
  }

  return setErr(err, "unknown t");
}

std::string encodeFrame(const Frame& f) {
  JsonWriter w;
  w.num("v", kProtocolVersion);
  switch (f.type) {
    case FrameType::Msg:
      w.str("t", "msg").str("id", f.id).str("from", roleName(f.from)).str("to", roleName(f.to));
      w.str("kind", kindName(f.kind));
      if (f.kind == Kind::Heart) w.num("lvl", f.lvl);
      if (f.kind == Kind::Text) w.str("txt", f.txt);
      if (f.kind == Kind::Voice) {
        w.str("blob", f.blob).num("ms", f.ms);
        if (f.tts) w.str("src", "tts");
      }
      if (f.ts > 0) w.num("ts", f.ts);
      break;
    case FrameType::Ack:
      w.str("t", "ack").str("id", f.id).str("state", ackStateName(f.state));
      if (f.from != Role::Unknown) w.str("from", roleName(f.from));
      if (f.to != Role::Unknown) w.str("to", roleName(f.to));
      break;
    case FrameType::Presence:
      w.str("t", "presence").str("role", roleName(f.role)).boolean("online", f.online);
      if (f.seen > 0) w.num("seen", f.seen);
      break;
    case FrameType::Hello:
      w.str("t", "hello").str("from", roleName(f.from));
      if (!f.fw.empty()) w.str("fw", f.fw);
      break;
    case FrameType::Cfg:
      w.str("t", "cfg").boolean("ai", f.ai);
      if (!f.aiName.empty()) w.str("ai_name", f.aiName);
      w.boolean("bond", f.bond);
      break;
    case FrameType::Wifi:
      w.str("t", "wifi").str("ssid", f.ssid).str("pass", f.pass);
      break;
    case FrameType::Bond: {
      const char* mode = f.mode == BondMode::Visit ? "visit" : (f.mode == BondMode::Paused ? "paused" : "normal");
      w.str("t", "bond").num("fuel", f.fuel).num("pos", f.pos).num("trips", f.trips).boolean("waiting", f.waiting);
      w.str("mode", mode).num("gifts", f.gifts);
      break;
    }
    case FrameType::Coupon: {
      static const char* tiers[3] = {"common", "special", "rare"};
      static const char* states[5] = {"new", "wallet", "pending", "used", "removed"};
      w.str("t", "coupon").str("id", f.id).str("title", f.title).str("tag", f.tagAbuela ? "abuela" : "papa");
      w.str("tier", tiers[f.tier < 0 || f.tier > 2 ? 0 : f.tier]).str("state", states[static_cast<int>(f.couponState)]);
      if (!f.note.empty()) w.str("note", f.note);
      break;
    }
    case FrameType::Redeem:
      w.str("t", "redeem").str("id", f.id);
      break;
    case FrameType::Call:
      w.str("t", "call").str("id", f.id).str("action", callActionName(f.action));
      if (f.from != Role::Unknown) w.str("from", roleName(f.from));
      if (!f.reason.empty()) w.str("reason", f.reason);
      break;
  }
  return w.done();
}

}  // namespace latido
