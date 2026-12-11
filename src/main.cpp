#include <Arduino.h>
#include <stdio.h>

#include "Buzzer.h"
#include "CardId.h"
#include "CardReader.h"
#include "QueueDisplay.h"
#include "QueueManager.h"
#include "QueueStorage.h"
#include "TapGate.h"
#include "config.h"

namespace {

QueueManager g_queue(config::kConfirmWindowMs, config::kMachineCount);
QueueStorage g_storage;
QueueDisplay g_display;
CardReader g_reader;
Buzzer g_buzzer;
TapGate g_gate(config::kRemovalMisses, config::kSameCardCooldownMs);
uint64_t g_salt = 0;

/**
 * 处理一次刷卡：更新队列、保存、刷新屏幕。
 *
 * 鸣叫在刷新屏幕之前，不用等墨水屏画完才知道这次刷卡的结果。
 *
 * @param id 刷卡的身份。
 */
void onCard(const CardId& id) {
  const QueueManager before = g_queue;
  const TapResult r = g_queue.handleTap(id, millis());
  const bool queueChanged = r.outcome == TapOutcome::Joined || r.outcome == TapOutcome::Paired ||
                            r.outcome == TapOutcome::Left || r.outcome == TapOutcome::RoundEnded;
  if (queueChanged && !g_storage.save(g_queue)) {
    g_queue = before;
    g_buzzer.beep(config::kBeepsError);
    g_display.render(g_queue, "STORAGE ERROR");
    return;
  }

  char message[32];
  switch (r.outcome) {
    case TapOutcome::Joined:
      snprintf(message, sizeof(message), "@%02u JOIN: RE-TAP / PAIR", static_cast<unsigned>(r.ticket));
      break;
    case TapOutcome::QueueFull:
      snprintf(message, sizeof(message), "QUEUE FULL");
      break;
    case TapOutcome::ConfirmLeave:
      snprintf(message, sizeof(message), "@%02u: %s", static_cast<unsigned>(r.ticket),
               r.machine ? (g_queue.canPair() ? "RE-TAP END / INVITE" : "RE-TAP TO END ROUND")
                         : (g_queue.canPair() ? "RE-TAP / PAIR" : "RE-TAP TO LEAVE"));
      break;
    case TapOutcome::Paired:
      if (r.machine) {
        snprintf(message, sizeof(message), "M%u DUO @%02u + @%02u", static_cast<unsigned>(r.machine),
                 static_cast<unsigned>(r.otherTicket), static_cast<unsigned>(r.ticket));
      } else {
        snprintf(message, sizeof(message), "PAIR @%02u + @%02u",
                 static_cast<unsigned>(r.otherTicket), static_cast<unsigned>(r.ticket));
      }
      break;
    case TapOutcome::PairWindowFull:
      snprintf(message, sizeof(message), "CARD REJECTED: WAIT");
      break;
    case TapOutcome::AlreadyPlaying:
      snprintf(message, sizeof(message), "CARD ALREADY PLAYING");
      break;
    case TapOutcome::Left:
      if (r.otherTicket) {
        snprintf(message, sizeof(message), "@%02u LEFT; @%02u SOLO",
                 static_cast<unsigned>(r.ticket), static_cast<unsigned>(r.otherTicket));
      } else {
        snprintf(message, sizeof(message), "@%02u LEFT", static_cast<unsigned>(r.ticket));
      }
      break;
    case TapOutcome::RoundEnded:
      if (r.otherTicket) {
        snprintf(message, sizeof(message), "M%u END @%02u + @%02u", static_cast<unsigned>(r.machine),
                 static_cast<unsigned>(r.ticket), static_cast<unsigned>(r.otherTicket));
      } else {
        snprintf(message, sizeof(message), "M%u END @%02u", static_cast<unsigned>(r.machine),
                 static_cast<unsigned>(r.ticket));
      }
      break;
  }

  const bool rejected = r.outcome == TapOutcome::QueueFull || r.outcome == TapOutcome::PairWindowFull ||
                        r.outcome == TapOutcome::AlreadyPlaying;
  g_buzzer.beep(rejected ? config::kBeepsError : config::kBeepsTap);
  g_display.render(g_queue, message);

  // 只在首次提示上屏后开始计时，后续拼机或退队沿用原窗口。
  if (r.startsWindow) g_queue.restartPendingTimer(millis());
}

/** 处理一次轮询结果。处理过的卡在拿开之前不会再被处理。 */
void onRead(const CardReadResult& r) {
  CardId id{};
  switch (r.status) {
    case ReadStatus::NoCard:
      return;
    case ReadStatus::Unsupported:
      g_buzzer.beep(config::kBeepsError);
      g_display.render(g_queue, "UNSUPPORTED CARD");
      g_gate.onIgnored();
      return;
    case ReadStatus::Transit:
      id = makeCardId(r.number, g_salt);
      break;
    case ReadStatus::FixedUid:
      id = makeUidCardId(r.uid, r.uidLen, g_salt);
      break;
  }

  if (!g_gate.accepts(id.hash, millis())) {
    g_gate.onIgnored();
    return;
  }
  onCard(id);
  g_gate.onHandled(id.hash);
}

/**
 * 检查管理按钮。按住 config::kSkipHoldMs 后松开移除队首，
 * 按住 config::kClearHoldMs 后松开清空队列。到达每个时长时屏幕会提示松开后的效果。
 *
 * 队列非空时，到达每个时长短鸣一声（操作的一步）。松开后成功移除队首短鸣两声，
 * 成功清空短鸣一声。鸣叫在刷新屏幕之前。
 *
 * 按下后会阻塞到松开，松开前读卡器不工作。
 */
void pollButton() {
  if (digitalRead(config::kPinSkipButton) != LOW) return;

  enum class Action { None, Skip, Clear };
  Action action = Action::None;
  const uint32_t start = millis();

  while (digitalRead(config::kPinSkipButton) == LOW) {
    const uint32_t held = millis() - start;
    if (action != Action::Clear && held >= config::kClearHoldMs) {
      action = Action::Clear;
      if (g_queue.size() > 0) {
        g_buzzer.beep(config::kBeepsStep);
        g_display.render(g_queue, "RELEASE: CLEAR ALL");
      }
    } else if (action == Action::None && held >= config::kSkipHoldMs) {
      action = Action::Skip;
      if (g_queue.size() > 0) {
        g_buzzer.beep(config::kBeepsStep);
        g_display.render(g_queue, "RELEASE: END HEAD GROUP");
      }
    }
    delay(20);
  }

  const QueueManager before = g_queue;
  bool changed = false;
  const char* message = nullptr;
  if (action == Action::Clear) {
    changed = g_queue.clear();
    message = "QUEUE CLEARED";
  } else if (action == Action::Skip) {
    changed = g_queue.removeHead();
    message = "HEAD GROUP ENDED";
  }
  if (changed) {
    if (!g_storage.save(g_queue)) {
      g_queue = before;
      g_buzzer.beep(config::kBeepsError);
      g_display.render(g_queue, "STORAGE ERROR");
      return;
    }
    if (action == Action::Skip) {
      g_buzzer.beep(config::kBeepsDelete);
    } else {
      g_buzzer.beep(config::kBeepsStep);
    }
    g_display.render(g_queue, message);
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  setCpuFrequencyMhz(config::kCpuMhz);
  pinMode(config::kPinSkipButton, INPUT_PULLUP);
  g_buzzer.begin();

  g_storage.begin();
  g_salt = g_storage.loadOrCreateSalt();
  g_storage.load(g_queue);

  g_display.begin();
  if (!g_reader.begin()) {
    g_buzzer.beep(config::kBeepsError);
    g_display.showFatal("PN532 NOT FOUND");
    while (true) delay(1000);
  }
  g_display.render(g_queue, nullptr);
}

void loop() {
  if (g_gate.waitingForRemoval()) {
    g_gate.observe(g_reader.isCardPresent(), millis());
  } else {
    onRead(g_reader.poll());
  }

  if (g_queue.expirePending(millis())) {
    g_display.render(g_queue, nullptr);
  }
  pollButton();
}
