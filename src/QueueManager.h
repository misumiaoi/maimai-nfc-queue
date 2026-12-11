#pragma once

#include <stddef.h>
#include <stdint.h>

#include "CardId.h"

constexpr size_t kMaxQueue = 24;
using Entry = CardId;

enum class TapOutcome {
  Joined,
  QueueFull,
  ConfirmLeave,
  Paired,
  PairWindowFull,
  AlreadyPlaying,
  Left,
  RoundEnded,
};

struct TapResult {
  TapResult(TapOutcome outcome, int position = 0, uint8_t ticket = 0, uint8_t otherTicket = 0,
            bool startsWindow = false, uint8_t machine = 0)
      : outcome(outcome), position(position), ticket(ticket), otherTicket(otherTicket),
        startsWindow(startsWindow), machine(machine) {}

  TapOutcome outcome;
  int position;         ///< 被刷卡的当前或原位置，从 1 开始；无位置时为 0。
  uint8_t ticket;       ///< 被刷卡的队列票号。
  uint8_t otherTicket;  ///< 拼机搭档或退队后留下的玩家票号；无搭档时为 0。
  bool startsWindow;    ///< 仅在打开新窗口时，提示上屏后重置计时起点。
  uint8_t machine;      ///< 涉及的机台号；等待队列事件为 0。
};

/** 队列和刷卡窗口，不依赖硬件。调用方负责确认每次刷卡之间卡片已拿开。 */
class QueueManager {
 public:
  explicit QueueManager(uint32_t confirmWindowMs, uint8_t machineCount = 0)
      : confirmWindowMs_(confirmWindowMs),
        machineCount_(machineCount > kMaxQueue ? kMaxQueue : machineCount) {}

  TapResult handleTap(const CardId& id, uint32_t nowMs);
  bool expirePending(uint32_t nowMs);
  void restartPendingTimer(uint32_t nowMs);

  bool removeHead();
  bool clear();

  size_t size() const { return count_; }
  const Entry& at(size_t i) const { return entries_[i].card; }
  uint8_t ticket(size_t i) const { return entries_[i].ticket; }
  int partnerIndex(size_t i) const;
  uint8_t machineFor(size_t i) const;

  bool hasPending() const { return window_.first != 0; }
  bool canPair() const { return hasPending() && !window_.second && !window_.leaveOnly; }
  bool isPending(size_t i) const;

  /** 默认显示后 4 位，重号时最多扩到 6 位；同尾号还可用票号区分。 */
  size_t labelLength(size_t i) const;
  void label(size_t i, char* out) const;

  /** 待确认窗口不写入闪存；可读取早期 Q1 队列。 */
  size_t serialize(uint8_t* buf, size_t cap) const;
  bool deserialize(const uint8_t* buf, size_t len);

  static constexpr size_t kMaxSerializedBytes = 3 + kMaxQueue * (8 + kTailDigits + 1);

 private:
  struct QueueEntry {
    Entry card;
    uint8_t ticket;
    bool pairedWithNext;
  };

  struct TapWindow {
    uint32_t since = 0;
    uint8_t first = 0;
    uint8_t second = 0;
    bool firstArmed = false;
    bool secondArmed = false;
    bool leaveOnly = false;
  };

  int indexOf(uint64_t hash) const;
  int indexOfTicket(uint8_t ticket) const;
  size_t append(const Entry& card);
  void removeAt(size_t index);
  void endMachine(uint8_t machine);
  void fillMachines();
  void pairEntries(size_t a, size_t b);
  void openWindow(size_t index, uint32_t nowMs);

  QueueEntry entries_[kMaxQueue]{};
  size_t count_ = 0;
  uint32_t confirmWindowMs_;
  uint8_t machineCount_;
  uint8_t machineTickets_[kMaxQueue]{};
  TapWindow window_;
};
