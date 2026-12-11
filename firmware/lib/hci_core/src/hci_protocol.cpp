#include "hci_protocol.h"

namespace hci {
namespace {

void put16(uint8_t* p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFF);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
}

void put32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFF);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xFF);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xFF);
}

uint16_t get16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t get32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

}  // namespace

uint16_t crc16Ccitt(const uint8_t* data, size_t len) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint16_t>(data[i]) << 8;
        for (int bit = 0; bit < 8; ++bit) {
            if (crc & 0x8000) {
                crc = static_cast<uint16_t>((crc << 1) ^ 0x1021);
            } else {
                crc = static_cast<uint16_t>(crc << 1);
            }
        }
    }
    return crc;
}

size_t encodeFrame(const Frame& frame, uint8_t* out, size_t cap) {
    if (out == nullptr || cap < kFrameSize) {
        return 0;
    }
    put16(out + 0, kFrameMagic);
    out[2] = kFrameVersion;
    out[3] = static_cast<uint8_t>(frame.type);
    out[4] = frame.src;
    out[5] = frame.dst;
    put16(out + 6, frame.seq);
    put16(out + 8, static_cast<uint16_t>(frame.data1));
    put16(out + 10, static_cast<uint16_t>(frame.data2));
    put32(out + 12, frame.uptime_s);
    put32(out + 16, frame.epoch);
    put16(out + kFrameCrcOffset, crc16Ccitt(out, kFrameCrcOffset));
    return kFrameSize;
}

bool decodeFrame(const uint8_t* data, size_t len, Frame& out) {
    if (data == nullptr || len != kFrameSize) {
        return false;
    }
    if (get16(data + 0) != kFrameMagic || data[2] != kFrameVersion) {
        return false;
    }
    const uint16_t expected = get16(data + kFrameCrcOffset);
    if (crc16Ccitt(data, kFrameCrcOffset) != expected) {
        return false;
    }
    out.magic = kFrameMagic;
    out.version = kFrameVersion;
    out.type = static_cast<PacketType>(data[3]);
    out.src = data[4];
    out.dst = data[5];
    out.seq = get16(data + 6);
    out.data1 = static_cast<int16_t>(get16(data + 8));
    out.data2 = static_cast<int16_t>(get16(data + 10));
    out.uptime_s = get32(data + 12);
    out.epoch = get32(data + 16);
    out.crc = expected;
    return true;
}

const char* packetTypeName(PacketType type) {
    switch (type) {
        case PacketType::Discovery:
            return "DSC";
        case PacketType::Count:
            return "CNT";
        case PacketType::Reset:
            return "RST";
        case PacketType::AckDiscovery:
            return "ACK_DSC";
        case PacketType::AckCount:
            return "ACK_CNT";
        case PacketType::AckReset:
            return "ACK_RST";
        case PacketType::BirdieTelemetry:
            return "BIRDIE";
        case PacketType::TempoTelemetry:
            return "TEMPO";
        case PacketType::Heartbeat:
            return "HEARTBEAT";
    }
    return "UNKNOWN";
}

bool isAck(PacketType type) {
    return type == PacketType::AckDiscovery || type == PacketType::AckCount ||
           type == PacketType::AckReset;
}

}  // namespace hci
