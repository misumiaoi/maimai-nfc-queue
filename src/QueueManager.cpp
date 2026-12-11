#include "QueueManager.h"

#include <string.h>

namespace {

constexpr uint8_t kMagic0 = 'Q';
constexpr uint8_t kLegacyMagic = '1';
constexpr uint8_t kPairingMagic = 'P';
constexpr uint8_t kPairFlag = 0x80;
constexpr size_t kLegacyEntryBytes = 8 + kTailDigits;
static_assert(kMaxQueue < kPairFlag, "queue tickets must fit below the pair flag");

}  // namespace

int QueueManager::indexOf(uint64_t hash) const {
  for (size_t i = 0; i < count_; ++i) {
    if (at(i).hash == hash) return static_cast<int>(i);
  }
  return -1;
}

size_t QueueManager::append(const Entry& card) {
  bool used[kMaxQueue + 1]{};
  for (size_t i = 0; i < count_; ++i) used[ticket(i)] = true;
  uint8_t freeTicket = 1;
  while (used[freeTicket]) ++freeTicket;
  entries_[count_] = {card, freeTicket, false};
  return count_++;
}

int QueueManager::partnerIndex(size_t i) const {
  if (entries_[i].pairedWithNext) return static_cast<int>(i + 1);
  if (i > 0 && entries_[i - 1].pairedWithNext) return static_cast<int>(i - 1);
  return -1;
}

size_t QueueManager::playingCount(size_t machines) const {
  size_t i = 0;
  while (i < count_ && machines > 0) {
    i += entries_[i].pairedWithNext ? 2 : 1;
    --machines;
  }
  return i;
}

void QueueManager::removeAt(size_t index) {
  if (index > 0) entries_[index - 1].pairedWithNext = false;
  for (size_t i = index; i + 1 < count_; ++i) entries_[i] = entries_[i + 1];
  entries_[--count_] = {};
}

/** 合组放在两人的较前位置，其他玩家保持相对顺序。 */
void QueueManager::pairEntries(size_t a, size_t b) {
  const size_t first = a < b ? a : b;
  const size_t second = a < b ? b : a;
  const QueueEntry partner = entries_[second];
  for (size_t i = second; i > first + 1; --i) entries_[i] = entries_[i - 1];
  entries_[first + 1] = partner;
  entries_[first].pairedWithNext = true;
}

void QueueManager::openWindow(size_t index, uint32_t nowMs) {
  const int partner = partnerIndex(index);
  window_ = {};
  window_.since = nowMs;
  window_.first = ticket(index);
  window_.firstArmed = true;
  if (partner >= 0) window_.second = ticket(partner);
}

TapResult QueueManager::handleTap(const CardId& id, uint32_t nowMs) {
  expirePending(nowMs);
  int index = indexOf(id.hash);
  if (!hasPending()) {
    if (index >= 0) {
      openWindow(index, nowMs);
      return {TapOutcome::ConfirmLeave, index + 1, window_.first, window_.second, true};
    }
    if (count_ == kMaxQueue) return {TapOutcome::QueueFull};
    index = static_cast<int>(append(id));
    openWindow(index, nowMs);
    return {TapOutcome::Joined, index + 1, window_.first, 0, true};
  }

  const uint8_t current = index >= 0 ? ticket(index) : 0;
  if (current && (current == window_.first || current == window_.second)) {
    const bool isFirst = current == window_.first;
    bool& armed = isFirst ? window_.firstArmed : window_.secondArmed;
    const uint8_t survivor = isFirst ? window_.second : window_.first;
    if (!armed) {
      armed = true;
      return {TapOutcome::ConfirmLeave, index + 1, current, survivor};
    }
    const bool survivorArmed = isFirst ? window_.secondArmed : window_.firstArmed;
    removeAt(index);
    if (survivor) {
      window_.first = survivor;
      window_.firstArmed = survivorArmed;
      window_.second = 0;
      window_.secondArmed = false;
      window_.leaveOnly = true;
    } else {
      window_ = {};
    }
    return {TapOutcome::Left, index + 1, current, survivor};
  }

  if (!canPair() || (index >= 0 && partnerIndex(index) >= 0)) {
    return {TapOutcome::PairWindowFull};
  }
  if (index < 0) {
    if (count_ == kMaxQueue) return {TapOutcome::QueueFull};
    index = static_cast<int>(append(id));
  }
  size_t first = 0;
  while (ticket(first) != window_.first) ++first;
  window_.second = ticket(index);
  window_.secondArmed = true;
  pairEntries(first, index);
  return {TapOutcome::Paired, indexOf(id.hash) + 1, window_.second, window_.first};
}

bool QueueManager::expirePending(uint32_t nowMs) {
  if (!hasPending() || (nowMs - window_.since) <= confirmWindowMs_) return false;
  window_ = {};
  return true;
}

void QueueManager::restartPendingTimer(uint32_t nowMs) {
  if (hasPending()) window_.since = nowMs;
}

bool QueueManager::clear() {
  const bool hadEntries = count_ > 0;
  count_ = 0;
  window_ = {};
  return hadEntries;
}

bool QueueManager::removeHead() {
  if (count_ == 0) return false;
  removeAt(0);
  window_ = {};
  return true;
}

bool QueueManager::isPending(size_t i) const {
  return (ticket(i) == window_.first && window_.firstArmed) ||
         (ticket(i) == window_.second && window_.secondArmed);
}

size_t QueueManager::labelLength(size_t i) const {
  for (size_t len = 4; len < kTailDigits; ++len) {
    bool unique = true;
    for (size_t j = 0; j < count_ && unique; ++j) {
      if (j == i) continue;
      if (strncmp(at(j).tail + kTailDigits - len, at(i).tail + kTailDigits - len, len) == 0) {
        unique = false;
      }
    }
    if (unique) return len;
  }
  return kTailDigits;
}

void QueueManager::label(size_t i, char* out) const {
  const size_t len = labelLength(i);
  memcpy(out, at(i).tail + kTailDigits - len, len);
  out[len] = '\0';
}

size_t QueueManager::serialize(uint8_t* buf, size_t cap) const {
  const size_t need = 3 + count_ * (kLegacyEntryBytes + 1);
  if (cap < need) return 0;

  buf[0] = kMagic0;
  buf[1] = kPairingMagic;
  buf[2] = static_cast<uint8_t>(count_);
  uint8_t* p = buf + 3;
  for (size_t i = 0; i < count_; ++i) {
    for (int b = 0; b < 8; ++b) *p++ = static_cast<uint8_t>(at(i).hash >> (8 * b));
    memcpy(p, at(i).tail, kTailDigits);
    p += kTailDigits;
    *p++ = ticket(i) | (entries_[i].pairedWithNext ? kPairFlag : 0);
  }
  return need;
}

bool QueueManager::deserialize(const uint8_t* buf, size_t len) {
  if (len < 3 || buf[0] != kMagic0 || (buf[1] != kLegacyMagic && buf[1] != kPairingMagic)) {
    return false;
  }
  const bool legacy = buf[1] == kLegacyMagic;
  const size_t n = buf[2];
  if (n > kMaxQueue || len != 3 + n * (kLegacyEntryBytes + (legacy ? 0 : 1))) return false;

  QueueEntry loaded[kMaxQueue]{};
  bool used[kMaxQueue + 1]{};
  const uint8_t* p = buf + 3;
  for (size_t i = 0; i < n; ++i) {
    for (int b = 0; b < 8; ++b) loaded[i].card.hash |= static_cast<uint64_t>(*p++) << (8 * b);
    for (size_t j = 0; j < i; ++j) {
      if (loaded[j].card.hash == loaded[i].card.hash) return false;
    }
    memcpy(loaded[i].card.tail, p, kTailDigits);
    p += kTailDigits;
    const uint8_t tag = legacy ? static_cast<uint8_t>(i + 1) : *p++;
    const uint8_t number = tag & (kPairFlag - 1);
    const bool paired = tag & kPairFlag;
    if (!number || number > kMaxQueue || used[number]) return false;
    if (paired && (i + 1 == n || (i > 0 && loaded[i - 1].pairedWithNext))) return false;
    loaded[i].ticket = number;
    loaded[i].pairedWithNext = paired;
    used[number] = true;
  }

  memcpy(entries_, loaded, sizeof(entries_));
  count_ = n;
  window_ = {};
  return true;
}
