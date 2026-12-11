#include "hci_log.h"

#include <Arduino.h>
#include <LittleFS.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace hci {
namespace {

constexpr uint32_t kLogMagic = 0x474F4C42;  // 'BLOG'
constexpr uint16_t kLogVersion = 1;

struct __attribute__((packed)) LogHeader {
    uint32_t magic;
    uint16_t version;
    uint16_t bytes;
    uint32_t first_bucket;
    uint32_t total_buckets;
    uint16_t head;
    uint16_t count_bytes;
};

// Appends like snprintf but never overruns, returning the number of bytes
// actually written.
size_t appendf(char* out, size_t cap, size_t used, const char* fmt, ...) {
    if (used >= cap) {
        return used;
    }
    va_list args;
    va_start(args, fmt);
    const int n = vsnprintf(out + used, cap - used, fmt, args);
    va_end(args);
    if (n < 0) {
        return used;
    }
    const size_t added = static_cast<size_t>(n);
    return (used + added < cap) ? used + added : cap - 1;
}

}  // namespace

bool TriggerLog::begin(const char* path) {
    path_ = path;
    if (!LittleFS.begin(true)) {
        return false;
    }

    File file = LittleFS.open(path_, "r");
    if (!file) {
        clear();
        return true;
    }

    LogHeader header{};
    const size_t header_read =
        file.read(reinterpret_cast<uint8_t*>(&header), sizeof(header));
    if (header_read != sizeof(header) || header.magic != kLogMagic ||
        header.version != kLogVersion || header.bytes != kLogBytes) {
        file.close();
        clear();
        return true;
    }

    if (file.read(data_, kLogBytes) != kLogBytes) {
        file.close();
        clear();
        return true;
    }
    file.close();

    first_bucket_ = header.first_bucket;
    total_buckets_ = header.total_buckets;
    head_ = header.head % kLogBytes;
    count_bytes_ = header.count_bytes > kLogBytes ? kLogBytes : header.count_bytes;
    dirty_ = false;
    return true;
}

bool TriggerLog::recordBucket(uint8_t count) {
    const uint8_t value = count > kBucketMax ? kBucketMax : count;
    const uint32_t bucket_index = first_bucket_ + total_buckets_;
    const uint16_t slot = static_cast<uint16_t>((bucket_index / 2) % kLogBytes);
    const bool high_nibble = (bucket_index & 1U) != 0;

    if (high_nibble) {
        data_[slot] = static_cast<uint8_t>((data_[slot] & 0x0F) | (value << 4));
    } else if (count_bytes_ < kLogBytes) {
        data_[slot] = value;
        ++count_bytes_;
    } else {
        // Ring is full: this slot is the oldest byte. Overwrite it and move
        // the window forward by one byte (two buckets).
        data_[slot] = value;
        head_ = static_cast<uint16_t>((head_ + 1) % kLogBytes);
        first_bucket_ += 2;
    }

    ++total_buckets_;
    dirty_ = true;
    return true;
}

void TriggerLog::clear() {
    memset(data_, 0, sizeof(data_));
    first_bucket_ = 0;
    total_buckets_ = 0;
    head_ = 0;
    count_bytes_ = 0;
    dirty_ = true;
    save();
}

bool TriggerLog::save() {
    if (path_ == nullptr) {
        return false;
    }
    File file = LittleFS.open(path_, "w");
    if (!file) {
        return false;
    }
    const LogHeader header{kLogMagic, kLogVersion, kLogBytes, first_bucket_,
                           total_buckets_, head_, count_bytes_};
    const bool ok = file.write(reinterpret_cast<const uint8_t*>(&header), sizeof(header)) ==
                        sizeof(header) &&
                    file.write(data_, kLogBytes) == kLogBytes;
    file.close();
    dirty_ = !ok;
    return ok;
}

uint8_t TriggerLog::byteAt(uint16_t index) const {
    return data_[(head_ + index) % kLogBytes];
}

size_t TriggerLog::dumpLegacy(char* out, size_t cap) const {
    if (out == nullptr || cap == 0) {
        return 0;
    }
    out[0] = '\0';
    size_t used = 0;
    for (uint16_t i = 0; i < count_bytes_; ++i) {
        const uint8_t packed = byteAt(i);
        used = appendf(out, cap, used, "%02u %02u | ", packed & 0x0F,
                       static_cast<unsigned>((packed >> 4) & 0x0F));
        if ((i + 1) % 5 == 0) {
            used = appendf(out, cap, used, "\r\n");
        }
    }
    return used;
}

size_t TriggerLog::dumpCsv(char* out, size_t cap) const {
    if (out == nullptr || cap == 0) {
        return 0;
    }
    out[0] = '\0';
    size_t used = appendf(out, cap, 0, "bucket,epoch,count\r\n");

    uint32_t buckets = static_cast<uint32_t>(count_bytes_) * 2U;
    if ((total_buckets_ & 1U) != 0 && buckets > 0) {
        --buckets;  // the final high nibble has not been written yet
    }
    for (uint32_t i = 0; i < buckets; ++i) {
        const uint8_t packed = byteAt(static_cast<uint16_t>(i / 2));
        const uint8_t value = (i & 1U) ? static_cast<uint8_t>((packed >> 4) & 0x0F)
                                       : static_cast<uint8_t>(packed & 0x0F);
        const uint32_t bucket_index = first_bucket_ + i;
        used = appendf(out, cap, used, "%lu,%lu,%u\r\n",
                       static_cast<unsigned long>(bucket_index),
                       static_cast<unsigned long>(bucket_index * HCI_BUCKET_SECONDS),
                       static_cast<unsigned>(value));
    }
    return used;
}

}  // namespace hci
