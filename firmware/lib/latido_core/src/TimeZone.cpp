#include "TimeZone.h"

#include <cctype>

namespace latido {
namespace {

struct Rule {        // Mm.w.d/time
  int month = 0;     // 1..12, 0 = none
  int week = 1;      // 1..5 (5 = last)
  int wday = 0;      // 0 = Sunday
  int32_t time = 7200;  // seconds after local midnight
};

struct Zone {
  int32_t stdOffset = 0;  // local = UTC + offset (seconds; POSIX signs are inverted)
  int32_t dstOffset = 0;
  bool hasDst = false;
  Rule start, end;
};

bool skipName(const char*& p) {
  if (*p == '<') {
    while (*p && *p != '>') ++p;
    if (*p != '>') return false;
    ++p;
    return true;
  }
  const char* b = p;
  while (std::isalpha(static_cast<unsigned char>(*p))) ++p;
  return p - b >= 3;
}

bool num(const char*& p, int& out) {
  if (!std::isdigit(static_cast<unsigned char>(*p))) return false;
  out = 0;
  while (std::isdigit(static_cast<unsigned char>(*p))) out = out * 10 + (*p++ - '0');
  return true;
}

// [+-]hh[:mm[:ss]] -> seconds
bool parseClock(const char*& p, int32_t& out) {
  int sign = 1;
  if (*p == '+' || *p == '-') sign = *p++ == '-' ? -1 : 1;
  int h = 0, m = 0, s = 0;
  if (!num(p, h)) return false;
  if (*p == ':') { ++p; if (!num(p, m)) return false; }
  if (*p == ':') { ++p; if (!num(p, s)) return false; }
  out = sign * (h * 3600 + m * 60 + s);
  return true;
}

bool rule(const char*& p, Rule& r) {
  if (*p != 'M') return false;
  ++p;
  if (!num(p, r.month) || *p++ != '.' || !num(p, r.week) || *p++ != '.' || !num(p, r.wday)) return false;
  if (r.month < 1 || r.month > 12 || r.week < 1 || r.week > 5 || r.wday < 0 || r.wday > 6) return false;
  if (*p == '/') { ++p; if (!parseClock(p, r.time)) return false; }
  return true;
}

Zone parse(const char* tz) {
  Zone z;
  if (!tz) return z;
  const char* p = tz;
  int32_t off = 0;
  if (!skipName(p) || !parseClock(p, off)) return z;
  z.stdOffset = -off;
  z.dstOffset = z.stdOffset + 3600;
  if (!*p) return z;
  if (!skipName(p)) return z;
  if (*p && *p != ',') {
    if (!parseClock(p, off)) return z;
    z.dstOffset = -off;
  }
  if (*p++ != ',' || !rule(p, z.start) || *p++ != ',' || !rule(p, z.end)) return z;
  z.hasDst = true;
  return z;
}

// Days since 1970-01-01 for a civil date (Howard Hinnant's algorithm).
int64_t daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const int64_t yoe = y - era * 400;
  const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

int yearOf(int64_t days) {
  days += 719468;
  const int64_t era = (days >= 0 ? days : days - 146096) / 146097;
  const int64_t doe = days - era * 146097;
  const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int64_t mp = (5 * doy + 2) / 153;
  const int m = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
  return static_cast<int>(yoe + era * 400 + (m <= 2));
}

int64_t floorDiv(int64_t a, int64_t b) { return a / b - ((a % b != 0) && ((a < 0) != (b < 0))); }

// Local seconds (since epoch, in the zone's local clock) at which a rule fires in `year`.
int64_t ruleLocal(const Rule& r, int year) {
  int64_t first = daysFromCivil(year, r.month, 1);
  int firstWday = static_cast<int>(((first % 7) + 7 + 4) % 7);  // 1970-01-01 was a Thursday
  int64_t day = first + (r.wday - firstWday + 7) % 7 + 7 * (r.week - 1);
  int nextMonthYear = r.month == 12 ? year + 1 : year;
  int64_t monthEnd = daysFromCivil(nextMonthYear, r.month == 12 ? 1 : r.month + 1, 1);
  while (day >= monthEnd) day -= 7;  // week 5 = last
  return day * 86400 + r.time;
}

}  // namespace

int32_t localUtcOffset(int64_t t, const char* posixTz) {
  Zone z = parse(posixTz);
  if (!z.hasDst) return z.stdOffset;
  int year = yearOf(floorDiv(t + z.stdOffset, 86400));
  int64_t start = ruleLocal(z.start, year) - z.stdOffset;  // DST starts on standard time
  int64_t end = ruleLocal(z.end, year) - z.dstOffset;      // and ends on daylight time
  bool dst = start < end ? (t >= start && t < end) : (t >= start || t < end);  // southern zones wrap
  return dst ? z.dstOffset : z.stdOffset;
}

int localMinuteOfDay(int64_t t, const char* posixTz) {
  if (t <= 0) return -1;
  int64_t local = t + localUtcOffset(t, posixTz);
  int64_t sec = local - floorDiv(local, 86400) * 86400;
  return static_cast<int>(sec / 60);
}

}  // namespace latido
