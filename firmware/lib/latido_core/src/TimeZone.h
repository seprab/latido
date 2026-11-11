// Local time from a POSIX TZ string, without touching the process environment.
//
// main.cpp used to flip setenv("TZ") between the two zones every 10 s. newlib's
// setenv leaks the old entry whenever the new value is longer than the current
// one, which drained ~16 KB/hour of internal RAM until TLS handshakes failed and
// the device could no longer reconnect. This is a pure replacement.
//
// Supported: "STDoffset" and "STDoffsetDST[offset],Mm.w.d[/time],Mm.w.d[/time]",
// with names either alphabetic ("EST") or quoted ("<-05>"). Anything else is
// parsed as far as possible; an unparsable string means UTC.
#pragma once

#include <cstdint>

namespace latido {

// Minute of the local day (0..1439) for a UTC epoch in seconds, or -1 if epoch <= 0.
int localMinuteOfDay(int64_t epochUtc, const char* posixTz);

// Offset of local time from UTC in seconds (e.g. -18000 for UTC-5) at that instant.
int32_t localUtcOffset(int64_t epochUtc, const char* posixTz);

}  // namespace latido
