#pragma once
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <initializer_list>
#include <string.h>

struct RemoteCommand {
  char id[33];
  char boot[17];
  uint32_t revision;
  uint32_t deadline;
  bool clear;
};

inline bool remoteHex(const char* value, size_t length) {
  if (strlen(value) != length) return false;
  for (size_t i = 0; i < length; ++i) {
    if (!isxdigit(static_cast<unsigned char>(value[i]))) return false;
  }
  return true;
}

/** Bounded ASCII frame. Boot/revision and device-clock deadline prevent stale replay. */
inline bool parseRemoteCommand(const char* line, RemoteCommand& out) {
  char id[33], boot[17], action[16], rev[11], ttl[11], extra;
  if (sscanf(line, "MQCMD %32s %16s %10s %10s %15s %c",
             id, boot, rev, ttl, action, &extra) != 5) return false;
  for (const char* number : {rev, ttl}) {
    if (!*number) return false;
    for (const char* p = number; *p; ++p) {
      if (*p < '0' || *p > '9') return false;
    }
  }
  const uint64_t revision = strtoull(rev, nullptr, 10);
  const uint64_t deadline = strtoull(ttl, nullptr, 10);
  if (!remoteHex(id, 32) || !remoteHex(boot, 16) ||
      revision > UINT32_MAX || deadline > UINT32_MAX) return false;
  if (strcmp(action, "clear") != 0 && strcmp(action, "remove_head") != 0) return false;
  strcpy(out.id, id);
  strcpy(out.boot, boot);
  out.revision = static_cast<uint32_t>(revision);
  out.deadline = static_cast<uint32_t>(deadline);
  out.clear = strcmp(action, "clear") == 0;
  return true;
}

inline const char* remoteRejection(const RemoteCommand& cmd, const char* boot,
                                   uint32_t revision, uint32_t now) {
  if (strcmp(cmd.boot, boot) != 0 || cmd.revision != revision) return "stale_queue";
  // Compare across millis() wrap. A valid deadline must be within five seconds.
  const uint32_t remaining = cmd.deadline - now;
  if (remaining == 0 || remaining > 5000) return "expired";
  return nullptr;
}
