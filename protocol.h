#pragma once
#include <stddef.h>
#include <stdint.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>
#include <sys/siginfo.h>

#define BROKER_NAME "irrig_broker"

constexpr uint16_t IRRIG_MSG_TYPE = _IO_MAX + 1;

constexpr uint32_t TOKEN_CONTROLLER = 0xC0271201u;
constexpr uint32_t TOKEN_TELEMETRY  = 0x7E1E0002u;

enum MsgKind : uint32_t {
    MSG_REGISTER = 1,
    MSG_TELEMETRY,
    MSG_ACT_CMD,
    MSG_SUBSCRIBE,
    MSG_FETCH
};

struct Reading {
    float moisture, temperature, humidity, tank_level;
    uint32_t pump_on, tank_pump_on;
};

struct IrrigMsg {
    uint16_t type;
    uint16_t reserved;
    uint32_t kind;
    uint32_t token;
    uint32_t seq;
    Reading data;
    uint32_t crc;
    struct sigevent event;
};

struct IrrigReply {
    uint32_t seq;
    Reading data;
    uint32_t accepted, rejected;
};

inline uint32_t crc32_of(const void *buf, size_t len) {
    const uint8_t *p = static_cast<const uint8_t *>(buf);
    uint32_t crc = 0xFFFFFFFFu;
    while (len--) {
        crc ^= *p++;
        for (int i = 0; i < 8; ++i) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

inline uint32_t msg_crc(const IrrigMsg &m) { return crc32_of(&m, offsetof(IrrigMsg, crc)); }
