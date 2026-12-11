#pragma once

#include <stddef.h>
#include <stdint.h>

#include "hci_config.h"

namespace hci {

constexpr uint16_t kBucketsPerDay =
    (HCI_RECORD_END_HOUR - HCI_RECORD_START_HOUR) * 60 * 60 / HCI_BUCKET_SECONDS;
constexpr uint16_t kLogBuckets = kBucketsPerDay * HCI_LOG_DAYS;
constexpr uint16_t kLogBytes = kLogBuckets / 2;

// Flash-backed ring of 30-second trigger buckets.
//
// Each bucket is saturated at 15 and packed two per byte, exactly like the
// 2005 triggerTimeArray. dumpLegacy() therefore emits the same "low high |"
// pairs that the original Birdy Manager printed over RS-232.
class TriggerLog {
  public:
    bool begin(const char* path = "/birdie_log.bin");
    bool recordBucket(uint8_t count);
    void clear();
    bool save();

    uint32_t recordedBuckets() const { return total_buckets_; }
    uint32_t firstBucketIndex() const { return first_bucket_; }
    uint16_t packedBytes() const { return count_bytes_; }
    bool dirty() const { return dirty_; }
    uint32_t epochOfBucket(uint16_t index) const {
        return (first_bucket_ + index) * HCI_BUCKET_SECONDS;
    }

    size_t dumpLegacy(char* out, size_t cap) const;
    size_t dumpCsv(char* out, size_t cap) const;

  private:
    uint8_t byteAt(uint16_t index) const;

    uint8_t data_[kLogBytes] = {0};
    uint32_t first_bucket_ = 0;
    uint32_t total_buckets_ = 0;
    uint16_t head_ = 0;
    uint16_t count_bytes_ = 0;
    const char* path_ = nullptr;
    bool dirty_ = false;
};

}  // namespace hci
