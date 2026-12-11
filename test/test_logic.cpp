// 在电脑上测试不依赖硬件的逻辑：卡号解析和队列状态机。
// 运行：test/run.sh

#include <stdio.h>
#include <string.h>

#include "CardId.h"
#include "QueueManager.h"
#include "TUnion.h"
#include "TapGate.h"
#include "config.h"

static int g_failed = 0;

#define CHECK(cond)                                                    \
  do {                                                                 \
    if (!(cond)) {                                                     \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);           \
      ++g_failed;                                                      \
    }                                                                  \
  } while (0)

static CardId cardWithTail(uint8_t b8, uint8_t b9, uint8_t b7 = 0x70) {
  uint8_t n[kCardNumberBytes] = {0x03, 0x10, 0x51, 0x70, 0x01, 0x01, 0x70, b7, b8, b9};
  return makeCardId(n, 0x1122334455667788ULL);
}

// 取自公开资料里一次 SELECT 钱包应用的响应，卡号末 6 位替换为 123456。
static const uint8_t kSampleResp[] = {
    0x6F, 0x31, 0x84, 0x08, 0xA0, 0x00, 0x00, 0x06, 0x32, 0x01, 0x01, 0x05, 0xA5, 0x25, 0x9F,
    0x08, 0x01, 0x02, 0x9F, 0x0C, 0x1E, 0x01, 0x01, 0x10, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x02,
    0x01, 0x03, 0x10, 0x51, 0x70, 0x01, 0x01, 0x70, 0x12, 0x34, 0x56, 0x20, 0x19, 0x04, 0x15,
    0x20, 0x40, 0x12, 0x31, 0x00, 0x00, 0x90, 0x00};

static void testParse() {
  uint8_t num[kCardNumberBytes];
  CHECK(tunion::parseCardNumber(kSampleResp, sizeof(kSampleResp), num));
  const uint8_t want[kCardNumberBytes] = {0x03, 0x10, 0x51, 0x70, 0x01, 0x01, 0x70, 0x12, 0x34, 0x56};
  CHECK(memcmp(num, want, sizeof(want)) == 0);

  CardId id = makeCardId(num, 1);
  CHECK(strcmp(id.tail, "123456") == 0);

  uint8_t bad[sizeof(kSampleResp)];
  memcpy(bad, kSampleResp, sizeof(bad));
  bad[sizeof(bad) - 2] = 0x6A;
  bad[sizeof(bad) - 1] = 0x82;
  CHECK(!tunion::parseCardNumber(bad, sizeof(bad), num));

  CHECK(!tunion::parseCardNumber(kSampleResp, 10, num));
  CHECK(!tunion::parseCardNumber(kSampleResp, 0, num));

  uint8_t zero[sizeof(kSampleResp)];
  memcpy(zero, kSampleResp, sizeof(zero));
  memset(zero + 31, 0x00, kCardNumberBytes);
  CHECK(!tunion::parseCardNumber(zero, sizeof(zero), num));

  for (size_t cut = 0; cut < sizeof(kSampleResp); ++cut) {
    tunion::parseCardNumber(kSampleResp, cut, num);
  }
}

static void testCardId() {
  CardId a = cardWithTail(0x12, 0x34);
  CardId b = cardWithTail(0x12, 0x35);
  CHECK(a.hash != b.hash);

  uint8_t n[kCardNumberBytes] = {0x03, 0x10, 0x51, 0x70, 0x01, 0x01, 0x70, 0x70, 0x12, 0x34};
  CHECK(makeCardId(n, 1).hash != makeCardId(n, 2).hash);
  CHECK(makeCardId(n, 1).hash == makeCardId(n, 1).hash);

  // 散列算法固定下来：改了它，升级固件后闪存里旧队列的卡都会认不出来。
  const uint8_t m[kCardNumberBytes] = {0x03, 0x10, 0x51, 0x70, 0x01, 0x01, 0x70, 0x12, 0x34, 0x56};
  CHECK(makeCardId(m, 0x1122334455667788ULL).hash == 0x978693c8f57d31abULL);
}

static void testUidCardId() {
  const uint8_t uid7[] = {0x04, 0xA1, 0xB2, 0xC3, 0xD4, 0xE5, 0xF6};
  CardId a = makeUidCardId(uid7, sizeof(uid7), 1);
  CHECK(strcmp(a.tail, "D4E5F6") == 0);
  CHECK(makeUidCardId(uid7, sizeof(uid7), 1).hash == a.hash);
  CHECK(makeUidCardId(uid7, sizeof(uid7), 2).hash != a.hash);

  // 长度不同的 UID 即使前缀相同也是不同的卡。
  CHECK(makeUidCardId(uid7, 4, 1).hash != a.hash);

  // 短 UID 的显示末尾前面补 0。
  const uint8_t uid2[] = {0xAB, 0xCD};
  CHECK(strcmp(makeUidCardId(uid2, 2, 1).tail, "00ABCD") == 0);

  // 10 字节的 UID 和 10 字节的卡号字节完全相同，散列也不能相同。
  const uint8_t same[kCardNumberBytes] = {0x03, 0x10, 0x51, 0x70, 0x01, 0x01, 0x70, 0x12, 0x34, 0x56};
  CHECK(makeUidCardId(same, sizeof(same), 1).hash != makeCardId(same, 1).hash);
}

static void testFixedUid() {
  const uint8_t random4[] = {0x08, 0x12, 0x34, 0x56};
  const uint8_t fixed4[] = {0x5A, 0x12, 0x34, 0x56};
  const uint8_t seven[] = {0x08, 1, 2, 3, 4, 5, 6};
  const uint8_t ten[] = {0x08, 1, 2, 3, 4, 5, 6, 7, 8, 9};
  CHECK(!isFixedUid(random4, 4));
  CHECK(isFixedUid(fixed4, 4));
  CHECK(isFixedUid(seven, 7));
  CHECK(isFixedUid(ten, 10));
  CHECK(!isFixedUid(fixed4, 0));
  CHECK(!isFixedUid(fixed4, 3));
}

static void testGateHoldsWhileCardStays() {
  TapGate g(3, 1000);
  CHECK(g.accepts(1, 0));
  g.onHandled(1);
  CHECK(g.waitingForRemoval());
  CHECK(!g.accepts(2, 0));

  // 卡一直贴着，多久都不放行。
  for (uint32_t t = 0; t < 60000; t += 100) {
    CHECK(!g.observe(true, t));
  }
  CHECK(g.waitingForRemoval());

  // 断续读不到不够 3 次，不算拿开。
  CHECK(!g.observe(false, 60000));
  CHECK(!g.observe(false, 60100));
  CHECK(!g.observe(true, 60200));
  CHECK(!g.observe(false, 60300));
  CHECK(!g.observe(false, 60400));
  CHECK(g.observe(false, 60500));
  CHECK(!g.waitingForRemoval());
}

static void testGateCooldown() {
  TapGate g(1, 1000);
  g.onHandled(7);
  CHECK(g.observe(false, 5000));

  // 同一张卡在冷却时间内被忽略，别的卡不受影响。
  CHECK(!g.accepts(7, 5500));
  CHECK(g.accepts(8, 5500));

  // 被忽略的那次拿开后，冷却时间仍从第一次拿开算。
  g.onIgnored();
  CHECK(g.observe(false, 5800));
  CHECK(!g.accepts(7, 5900));
  CHECK(g.accepts(7, 6000));
}

static void testGateUnsupportedCard() {
  TapGate g(2, 1000);
  g.onIgnored();
  CHECK(g.waitingForRemoval());
  CHECK(!g.observe(false, 0));
  CHECK(g.observe(false, 100));
  CHECK(g.accepts(1, 100));
}

static void testPairWindow() {
  QueueManager q(5000);
  const CardId a{1, "123456"};
  const CardId b{2, "123456"};
  const CardId c{3, "993456"};
  auto joined = q.handleTap(a, 1000);
  CHECK(joined.outcome == TapOutcome::Joined && joined.startsWindow && q.canPair());
  q.restartPendingTimer(1500);
  const auto paired = q.handleTap(b, 2000);
  CHECK(paired.outcome == TapOutcome::Paired && !paired.startsWindow && q.size() == 2);
  CHECK(q.partnerIndex(0) == 1 && q.partnerIndex(1) == 0);
  CHECK(q.isPending(0) && q.isPending(1) && q.ticket(0) != q.ticket(1));
  CHECK(q.labelLength(0) == 6 && q.labelLength(1) == 6);
  CHECK(q.handleTap(c, 3000).outcome == TapOutcome::PairWindowFull && q.size() == 2);

  const auto left = q.handleTap(a, 3500);
  CHECK(left.outcome == TapOutcome::Left && left.ticket == joined.ticket);
  CHECK(left.otherTicket == paired.ticket && q.ticket(0) == paired.ticket);
  CHECK(q.partnerIndex(0) == -1 && !q.canPair() && q.isPending(0));
  CHECK(q.handleTap(c, 4000).outcome == TapOutcome::PairWindowFull);
  CHECK(q.handleTap(b, 6500).outcome == TapOutcome::Left && q.size() == 0);
  CHECK(!q.hasPending());
}

static void testExistingPairAndExpiry() {
  QueueManager q(5000);
  const auto a = cardWithTail(0x11, 0x11);
  const auto b = cardWithTail(0x22, 0x22);
  const auto c = cardWithTail(0x33, 0x33);
  q.handleTap(a, 0);
  q.handleTap(b, 6000);
  q.handleTap(c, 12000);
  CHECK(q.handleTap(a, 18000).outcome == TapOutcome::ConfirmLeave);
  CHECK(q.handleTap(c, 19000).outcome == TapOutcome::Paired);
  CHECK(q.at(0).hash == a.hash && q.at(1).hash == c.hash && q.at(2).hash == b.hash);
  CHECK(q.handleTap(b, 19100).outcome == TapOutcome::PairWindowFull);
  CHECK(q.expirePending(23001));
  CHECK(q.partnerIndex(0) == 1 && !q.hasPending());
  CHECK(q.handleTap(c, 24000).startsWindow && q.isPending(1) && !q.isPending(0));
  CHECK(q.handleTap(a, 24500).outcome == TapOutcome::ConfirmLeave && q.isPending(0));
  CHECK(q.handleTap(a, 25000).outcome == TapOutcome::Left);
  CHECK(q.partnerIndex(0) == -1 && q.at(0).hash == c.hash);
  CHECK(q.expirePending(29001) && q.size() == 2);
  CHECK(q.handleTap(c, 30000).outcome == TapOutcome::ConfirmLeave && q.canPair());
  CHECK(q.handleTap(c, 31000).outcome == TapOutcome::Left && q.size() == 1);
}

static void testUnarmedSurvivor() {
  QueueManager q(5000);
  CardId a{1, "001111"}, b{2, "002222"}, c{3, "003333"};
  q.handleTap(a, 0);
  q.handleTap(b, 1000);
  q.handleTap(a, 6000);
  CHECK(q.handleTap(a, 6500).outcome == TapOutcome::Left);
  CHECK(!q.isPending(0) && !q.canPair());
  CHECK(q.handleTap(b, 7000).outcome == TapOutcome::ConfirmLeave && q.isPending(0));
  CHECK(q.handleTap(c, 7100).outcome == TapOutcome::PairWindowFull);
  CHECK(q.handleTap(b, 7200).outcome == TapOutcome::Left && q.size() == 0);
}

static void testHeldCardAcrossExpiry() {
  QueueManager q(5000);
  TapGate gate(config::kRemovalMisses, config::kSameCardCooldownMs);
  const auto a = cardWithTail(0x11, 0x11);
  CHECK(gate.accepts(a.hash, 0));
  q.handleTap(a, 0);
  gate.onHandled(a.hash);
  for (uint32_t t = 100; t <= 7000; t += 100) {
    gate.observe(true, t);
    q.expirePending(t);
    CHECK(!gate.accepts(a.hash, t));
  }
  CHECK(q.size() == 1 && !q.hasPending());
  for (uint32_t t = 7100; t <= 7300; t += 100) gate.observe(false, t);
  CHECK(gate.accepts(a.hash, 7300));
  CHECK(q.handleTap(a, 7300).outcome == TapOutcome::ConfirmLeave);
}

static void testTimeWrap() {
  QueueManager q(5000);
  const auto a = cardWithTail(0x11, 0x11);
  q.handleTap(a, 0xFFFFFF00u);
  CHECK(q.handleTap(a, 0x00000100u).outcome == TapOutcome::Left);
}

static void testFull() {
  QueueManager q(5000);
  for (size_t i = 0; i < kMaxQueue; ++i) {
    CHECK(q.handleTap(cardWithTail(i, 0x01), i * 6000).outcome == TapOutcome::Joined);
  }
  CHECK(q.handleTap(cardWithTail(0xEE, 0xEE), kMaxQueue * 6000).outcome == TapOutcome::QueueFull);
  CHECK(q.handleTap(cardWithTail(0, 0x01), kMaxQueue * 6000 + 1).outcome == TapOutcome::ConfirmLeave);
  CHECK(q.handleTap(cardWithTail(23, 0x01), kMaxQueue * 6000 + 2).outcome == TapOutcome::Paired);
  CHECK(q.size() == kMaxQueue);
}

static void testButtons() {
  QueueManager q(5000);
  CHECK(!q.removeHead() && !q.clear());
  const auto a = cardWithTail(0x11, 0x11);
  const auto b = cardWithTail(0x22, 0x22);
  q.handleTap(a, 0);
  q.handleTap(b, 1000);
  CHECK(q.removeHead() && !q.hasPending());
  CHECK(q.size() == 1 && q.at(0).hash == b.hash && q.partnerIndex(0) == -1);
  CHECK(q.clear() && !q.hasPending() && q.size() == 0);
}

static void testMachineInviteAndEnd() {
  QueueManager q(5000, 2);
  const CardId a{1, "123456"}, b{2, "123456"}, c{3, "005555"}, d{4, "006666"};
  const auto joined = q.handleTap(a, 0);
  CHECK(joined.machine == 1);
  CHECK(q.handleTap(c, 6000).machine == 2);
  CHECK(q.handleTap(b, 12000).machine == 0);
  CHECK(q.handleTap(a, 18000).machine == 1);
  CHECK(q.handleTap(c, 18100).outcome == TapOutcome::AlreadyPlaying);
  const auto paired = q.handleTap(b, 19000);
  CHECK(paired.outcome == TapOutcome::Paired && paired.machine == 1);
  CHECK(q.at(0).hash == a.hash && q.at(1).hash == b.hash && q.at(2).hash == c.hash);
  CHECK(q.machineFor(0) == 1 && q.machineFor(1) == 1 && q.machineFor(2) == 2);
  CHECK(q.handleTap(d, 19500).outcome == TapOutcome::PairWindowFull);
  const auto left = q.handleTap(b, 20000);
  CHECK(left.outcome == TapOutcome::RoundEnded && left.machine == 1);
  CHECK(left.ticket == paired.ticket && left.otherTicket == joined.ticket);
  CHECK(q.size() == 1 && q.at(0).hash == c.hash && q.machineFor(0) == 2);
  CHECK(!q.hasPending());
  CHECK(q.handleTap(d, 21000).machine == 1);
  CHECK(q.at(1).hash == d.hash && q.partnerIndex(1) == -1);
}

static void testMachineInviteFromAnotherWaitingPair() {
  QueueManager q(5000, 1);
  const CardId a{1, "001111"}, b{2, "002222"}, c{3, "003333"}, d{4, "004444"};
  q.handleTap(a, 0);
  q.handleTap(b, 6000);
  CHECK(q.handleTap(c, 7000).outcome == TapOutcome::Paired);
  q.handleTap(a, 12000);
  CHECK(q.expirePending(17001) && q.partnerIndex(0) == -1);
  q.handleTap(a, 18000);
  CHECK(q.handleTap(c, 19000).machine == 1);
  CHECK(q.at(1).hash == c.hash && q.at(2).hash == b.hash && q.partnerIndex(2) == -1);
  q.handleTap(a, 24000);
  CHECK(q.handleTap(c, 24100).outcome == TapOutcome::ConfirmLeave);
  CHECK(q.handleTap(c, 24200).outcome == TapOutcome::RoundEnded);
  CHECK(q.size() == 1 && q.at(0).hash == b.hash && q.machineFor(0) == 1);
  CHECK(q.handleTap(d, 25000).outcome == TapOutcome::Joined && q.machineFor(1) == 0);
  CHECK(q.partnerIndex(0) == -1);
}

static void testNewCardInvitedAndAdminEnd() {
  QueueManager q(5000, 1);
  const CardId a{1, "001111"}, b{2, "002222"}, next{3, "003333"};
  q.handleTap(a, 0);
  CHECK(q.handleTap(b, 1000).outcome == TapOutcome::Paired && q.machineFor(1) == 1);
  q.handleTap(next, 6000);
  CHECK(q.machineFor(2) == 0);
  CHECK(q.removeHead());
  CHECK(q.size() == 1 && q.at(0).hash == next.hash && q.machineFor(0) == 1);
}

static void testBeepCounts() {
  CHECK(config::kBeepsTap == 1);
  CHECK(config::kBeepsStep == 1);
  CHECK(config::kBeepsDelete == 2);
  CHECK(config::kBeepsError == 3);
  CHECK(config::kBeepOnMs > 0);
  CHECK(config::kBeepGapMs > 0);
}

static void testSerialize() {
  QueueManager q(5000);
  CardId a = cardWithTail(0x11, 0x11);
  CardId b = cardWithTail(0x22, 0x22);
  q.handleTap(a, 0);
  q.handleTap(b, 0);

  uint8_t buf[QueueManager::kMaxSerializedBytes];
  size_t n = q.serialize(buf, sizeof(buf));
  CHECK(n > 0);
  CHECK(q.serialize(buf, 2) == 0);

  QueueManager r(5000);
  CHECK(r.deserialize(buf, n));
  CHECK(r.size() == 2);
  CHECK(r.at(0).hash == a.hash && r.at(1).hash == b.hash);
  CHECK(strcmp(r.at(1).tail, b.tail) == 0);
  CHECK(r.partnerIndex(0) == 1 && r.partnerIndex(1) == 0 && !r.hasPending());
  CHECK(r.ticket(0) == q.ticket(0) && r.ticket(1) == q.ticket(1));
  // Q1 did not store ticket numbers or pairing.
  uint8_t legacy[3 + 2 * (8 + kTailDigits)] = {'Q', '1', 2};
  memcpy(legacy + 3, buf + 3, 8 + kTailDigits);
  memcpy(legacy + 3 + 8 + kTailDigits, buf + 3 + 8 + kTailDigits + 1, 8 + kTailDigits);
  CHECK(r.deserialize(legacy, sizeof(legacy)));
  CHECK(r.at(1).hash == b.hash && r.partnerIndex(0) == -1 && r.ticket(1) == 2);

  QueueManager bad(5000);
  bad.handleTap(a, 0);
  CHECK(!bad.deserialize(buf, n - 1));
  buf[0] = 'X';
  CHECK(!bad.deserialize(buf, n));
  CHECK(bad.size() == 1);
}

int main() {
  testParse();
  testCardId();
  testUidCardId();
  testFixedUid();
  testGateHoldsWhileCardStays();
  testGateCooldown();
  testGateUnsupportedCard();
  testPairWindow();
  testExistingPairAndExpiry();
  testUnarmedSurvivor();
  testHeldCardAcrossExpiry();
  testTimeWrap();
  testFull();
  testButtons();
  testMachineInviteAndEnd();
  testMachineInviteFromAnotherWaitingPair();
  testNewCardInvitedAndAdminEnd();
  testBeepCounts();
  testSerialize();

  if (g_failed == 0) {
    printf("all tests passed\n");
    return 0;
  }
  printf("%d check(s) failed\n", g_failed);
  return 1;
}
