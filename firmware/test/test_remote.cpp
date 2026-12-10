#include <assert.h>
#include <stdio.h>
#include "RemoteCommand.h"

int main() {
  RemoteCommand c{};
  const char* valid = "MQCMD 0123456789abcdef0123456789abcdef 0123456789abcdef 7 6000 remove_head";
  assert(parseRemoteCommand(valid, c));
  assert(!c.clear && c.revision == 7);
  assert(!remoteRejection(c, "0123456789abcdef", 7, 1000));
  assert(!remoteRejection(c, "0123456789abcdef", 7, 5999));
  assert(remoteRejection(c, "0123456789abcdef", 7, 6000));
  assert(remoteRejection(c, "0123456789abcdef", 8, 2000));
  assert(remoteRejection(c, "ffffffffffffffff", 7, 2000));
  assert(!parseRemoteCommand("MQCMD bad short 7 6000 clear", c));
  assert(!parseRemoteCommand("MQCMD 0123456789abcdef0123456789abcdef 0123456789abcdef 7 6000 unknown", c));
  assert(!parseRemoteCommand("MQCMD 0123456789abcdef0123456789abcdef 0123456789abcdef 7 6000 clear extra", c));
  assert(!parseRemoteCommand("MQCMD 0123456789abcdef0123456789abcdef 0123456789abcdef 4294967296 6000 clear", c));
  assert(parseRemoteCommand("MQCMD 0123456789abcdef0123456789abcdef 0123456789abcdef 7 100 clear", c));
  assert(c.clear);
  assert(!remoteRejection(c, "0123456789abcdef", 7, 0xFFFFFF00u));
  assert(remoteRejection(c, "0123456789abcdef", 7, 101));
  puts("remote protocol tests passed");
}
