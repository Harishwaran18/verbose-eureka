#pragma once

#include <stddef.h>
#include <stdint.h>

namespace hci {

constexpr uint16_t kFrameMagic = 0x4843;  // 'H','C'
constexpr uint8_t kFrameVersion = 2;
constexpr size_t kFrameSize = 22;
constexpr size_t kFrameCrcOffset = 20;

enum class PacketType : uint8_t {
    Discovery = 1,
    Count = 2,
    Reset = 3,
    AckDiscovery = 4,
    AckCount = 5,
    AckReset = 6,
    BirdieTelemetry = 7,
    TempoTelemetry = 8,
    Heartbeat = 9,
};

// Wire order (little endian):
//   0  u16 magic      2  u8 version   3  u8 type
//   4  u8  src        5  u8 dst       6  u16 seq
//   8  i16 data1     10  i16 data2   12  u32 uptime_s
//  16  u32 epoch     20  u16 crc16 (over bytes 0..19)
struct Frame {
    uint16_t magic = kFrameMagic;
    uint8_t version = kFrameVersion;
    PacketType type = PacketType::Heartbeat;
    uint8_t src = 0;
    uint8_t dst = 0xFF;
    uint16_t seq = 0;
    int16_t data1 = 0;
    int16_t data2 = 0;
    uint32_t uptime_s = 0;
    uint32_t epoch = 0;
    uint16_t crc = 0;
};

uint16_t crc16Ccitt(const uint8_t* data, size_t len);
size_t encodeFrame(const Frame& frame, uint8_t* out, size_t cap);
bool decodeFrame(const uint8_t* data, size_t len, Frame& out);
const char* packetTypeName(PacketType type);
bool isAck(PacketType type);

}  // namespace hci
