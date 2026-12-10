#include <Arduino.h>
#include <stdio.h>
#include <esp_system.h>
#include <string.h>
#include "RemoteCommand.h"

#include "CardId.h"
#include "CardReader.h"
#include "QueueDisplay.h"
#include "QueueManager.h"
#include "QueueStorage.h"
#include "TapGate.h"
#include "config.h"

namespace {

QueueManager g_queue(config::kConfirmWindowMs);
QueueStorage g_storage;
QueueDisplay g_display;
CardReader g_reader;
TapGate g_gate(config::kRemovalMisses, config::kSameCardCooldownMs);
uint64_t g_salt = 0;
bool g_ready = false;
uint32_t g_revision = 0;
char g_boot[17];
uint32_t g_lastStateMs = 0;
char g_lastCommand[33] = "";
const char* g_lastStatus = "rejected";
const char* g_lastReason = "";

void emitState() {
  Serial.printf("MQ {\"type\":\"state\",\"boot\":\"%s\",\"revision\":%lu,\"uptime_ms\":%lu,\"ready\":%s,\"entries\":[",
                g_boot, static_cast<unsigned long>(g_revision),
                static_cast<unsigned long>(millis()), g_ready ? "true" : "false");
  for (size_t i = 0; i < g_queue.size(); ++i) {
    char label[kTailDigits + 1];
    g_queue.label(i, label);
    if (i) Serial.print(',');
    Serial.printf("\"%s\"", label);
  }
  Serial.println("]}");
  g_lastStateMs = millis();
}

bool persistChange(const QueueManager& previous) {
  if (!g_storage.save(g_queue)) {
    g_queue = previous;
    g_ready = false;
    g_display.showFatal("STORAGE ERROR");
    emitState();
    return false;
  }
  ++g_revision;
  emitState();
  return true;
}

void emitAck(const char* id, const char* status, const char* reason) {
  Serial.printf("MQ {\"type\":\"ack\",\"id\":\"%s\",\"status\":\"%s\",\"reason\":\"%s\"}\n",
                id, status, reason);
}

void handleRemote(const char* line) {
  RemoteCommand cmd{};
  if (!parseRemoteCommand(line, cmd)) return;
  // Retransmission of the latest command returns its outcome without applying twice.
  if (strcmp(cmd.id, g_lastCommand) == 0) {
    emitState();
    emitAck(cmd.id, g_lastStatus, g_lastReason);
    return;
  }
  const char* reason = remoteRejection(cmd, g_boot, g_revision, millis());
  if (!reason && !g_ready) reason = "device_not_ready";
  if (!reason && g_queue.hasPending()) reason = "confirmation_in_progress";
  if (!reason && g_queue.size() == 0) reason = "queue_empty";
  bool success = false;
  if (!reason) {
    const QueueManager previous = g_queue;
    if (cmd.clear) g_queue.clear();
    else g_queue.removeHead();
    success = persistChange(previous);
    if (!success) reason = "storage_error";
    else g_display.render(g_queue, cmd.clear ? "QUEUE CLEARED" : "HEAD REMOVED");
  }
  strcpy(g_lastCommand, cmd.id);
  g_lastStatus = success ? "succeeded" : "rejected";
  g_lastReason = reason ? reason : "";
  emitState();
  emitAck(cmd.id, g_lastStatus, g_lastReason);
}

void pollRemote() {
  static char line[128];
  static size_t length = 0;
  static bool overflow = false;
  // Bound work per loop so serial traffic cannot starve the reader.
  for (int read = 0; read < 128 && Serial.available(); ++read) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\n') {
      if (!overflow) {
        line[length] = '\0';
        handleRemote(line);
      }
      length = 0;
      overflow = false;
    } else if (c != '\r') {
      if (length + 1 < sizeof(line)) line[length++] = c;
      else overflow = true;
    }
  }
}

/**
 * 处理一次刷卡：更新队列、保存、刷新屏幕。
 *
 * @param id 刷卡的身份。
 */
void onCard(const CardId& id) {
  const QueueManager previous = g_queue;
  const TapResult r = g_queue.handleTap(id, millis());

  char message[32];
  switch (r.outcome) {
    case TapOutcome::Joined:
      snprintf(message, sizeof(message), "JOINED #%d", r.position);
      break;
    case TapOutcome::QueueFull:
      snprintf(message, sizeof(message), "QUEUE FULL");
      break;
    case TapOutcome::ConfirmLeave:
      snprintf(message, sizeof(message), "#%d: TAP AGAIN TO LEAVE", r.position);
      break;
    case TapOutcome::Left:
      snprintf(message, sizeof(message), "LEFT #%d", r.position);
      break;
  }

  if (r.outcome == TapOutcome::Joined || r.outcome == TapOutcome::Left) {
    if (!persistChange(previous)) return;
  }
  g_display.render(g_queue, message);

  // 墨水屏刷新要 1 到 4 秒，确认窗口从提示真正显示出来时开始算。
  if (r.outcome == TapOutcome::ConfirmLeave) {
    g_queue.restartPendingTimer(millis());
  }
}

/** 处理一次轮询结果。处理过的卡在拿开之前不会再被处理。 */
void onRead(const CardReadResult& r) {
  CardId id{};
  switch (r.status) {
    case ReadStatus::NoCard:
      return;
    case ReadStatus::Unsupported:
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
      if (g_queue.size() > 0) g_display.render(g_queue, "RELEASE: CLEAR ALL");
    } else if (action == Action::None && held >= config::kSkipHoldMs) {
      action = Action::Skip;
      if (g_queue.size() > 0) g_display.render(g_queue, "RELEASE: REMOVE #1");
    }
    delay(20);
  }

  const QueueManager previous = g_queue;
  bool changed = false;
  const char* message = nullptr;
  if (action == Action::Clear) {
    changed = g_queue.clear();
    message = "QUEUE CLEARED";
  } else if (action == Action::Skip) {
    changed = g_queue.removeHead();
    message = "HEAD REMOVED";
  }
  if (changed) {
    if (!persistChange(previous)) return;
    g_display.render(g_queue, message);
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  setCpuFrequencyMhz(config::kCpuMhz);
  pinMode(config::kPinSkipButton, INPUT_PULLUP);

  snprintf(g_boot, sizeof(g_boot), "%08lx%08lx",
           static_cast<unsigned long>(esp_random()), static_cast<unsigned long>(esp_random()));
  g_display.begin();
  if (!g_storage.begin() || !g_storage.loadOrCreateSalt(g_salt) || !g_storage.load(g_queue)) {
    g_display.showFatal("STORAGE ERROR");
    emitState();
    return;
  }
  if (!g_reader.begin()) {
    g_display.showFatal("PN532 NOT FOUND");
    emitState();
    return;
  }
  g_display.render(g_queue, nullptr);
  g_ready = true;
  emitState();
}

void loop() {
  if (!g_ready) {
    pollRemote();
    if (millis() - g_lastStateMs >= 1000) emitState();
    delay(10);
    return;
  }
  if (g_gate.waitingForRemoval()) {
    g_gate.observe(g_reader.isCardPresent(), millis());
  } else {
    onRead(g_reader.poll());
  }

  if (g_queue.expirePending(millis())) {
    g_display.render(g_queue, nullptr);
  }
  if (g_ready) pollButton();
  pollRemote();
  if (millis() - g_lastStateMs >= 1000) emitState();
}
