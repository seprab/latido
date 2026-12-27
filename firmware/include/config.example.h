// Copy this file to include/config.h and fill in the tokens.
// config.h is git-ignored so your secrets never end up in the repo.
#pragma once

#define LATIDO_HOST "latido.ponderly.co"

// TLS. Start with 1 to bring the device up quickly; then run
//   python3 tools/make_ca_bundle.py path/to/cacert.pem
// which writes include/ca_roots.h, and switch this to 0.
#define LATIDO_TLS_INSECURE 1

// POSIX time zones
#define TZ_MONTREAL "EST5EDT,M3.2.0,M11.1.0"
#define TZ_BOGOTA "<-05>5"

#if defined(LATIDO_ROLE_PAPA)
  #define LATIDO_ROLE latido::Role::Papa
  #define LATIDO_TOKEN "paste TOKEN_PAPA here"
  #define LATIDO_PEER_NAME "Nico"  // your kid's name, shown on your screen (placeholder)
  #define LATIDO_TZ TZ_MONTREAL
  #define LATIDO_PEER_TZ TZ_BOGOTA
  #define LATIDO_QUIET_START (23 * 60)
  #define LATIDO_QUIET_END (6 * 60 + 30)
#else
  #define LATIDO_ROLE latido::Role::Hijo
  #define LATIDO_TOKEN "paste TOKEN_HIJO here"
  #define LATIDO_PEER_NAME "Papá"
  #define LATIDO_TZ TZ_BOGOTA
  #define LATIDO_PEER_TZ TZ_MONTREAL
  #define LATIDO_QUIET_START (20 * 60 + 30)
  #define LATIDO_QUIET_END (6 * 60 + 30)
#endif
