#include "QueueStorage.h"

#include <esp_system.h>
#include <nvs.h>

namespace {
nvs_handle_t storage;
constexpr char kKeyQueue[] = "queue";
constexpr char kKeySalt[] = "salt";
}  // namespace

bool QueueStorage::begin() {
  return nvs_open("mai-queue", NVS_READWRITE, &storage) == ESP_OK;
}

bool QueueStorage::loadOrCreateSalt(uint64_t& salt) {
  const esp_err_t result = nvs_get_u64(storage, kKeySalt, &salt);
  if (result == ESP_OK) return salt != 0;
  if (result != ESP_ERR_NVS_NOT_FOUND) return false;

  // 已有队列或读失败时不能生成新盐，否则旧卡将无法与队列匹配。
  size_t length = 0;
  if (nvs_get_blob(storage, kKeyQueue, nullptr, &length) != ESP_ERR_NVS_NOT_FOUND) return false;
  const uint64_t random = (static_cast<uint64_t>(esp_random()) << 32) | esp_random();
  salt = random ? random : 1;
  return nvs_set_u64(storage, kKeySalt, salt) == ESP_OK && nvs_commit(storage) == ESP_OK;
}

bool QueueStorage::load(QueueManager& queue) {
  uint8_t buf[QueueManager::kMaxSerializedBytes];
  size_t length = sizeof(buf);
  const esp_err_t result = nvs_get_blob(storage, kKeyQueue, buf, &length);
  if (result == ESP_ERR_NVS_NOT_FOUND) return true;
  return result == ESP_OK && queue.deserialize(buf, length);
}

bool QueueStorage::save(const QueueManager& queue) {
  uint8_t buf[QueueManager::kMaxSerializedBytes];
  const size_t length = queue.serialize(buf, sizeof(buf));
  return length && nvs_set_blob(storage, kKeyQueue, buf, length) == ESP_OK &&
         nvs_commit(storage) == ESP_OK;
}
