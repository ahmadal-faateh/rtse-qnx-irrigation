#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/dispatch.h>
#include "protocol.h"

enum Role { ROLE_NONE = 0, ROLE_CONTROLLER, ROLE_TELEMETRY };

struct Client {
    bool used;
    int scoid;
    Role role;
    uint32_t last_seq;
    bool subscribed;
    rcvid_t rcvid;
    struct sigevent event;
};
constexpr int MAX_CLIENTS = 8;
static Client clients[MAX_CLIENTS];
static Reading latest;
static uint32_t latest_seq, accepted, rejected;

static Client *find(int scoid) {
    for (auto &c : clients)
        if (c.used && c.scoid == scoid) return &c;
    return nullptr;
}

static Role role_of(uint32_t token) {
    if (token == TOKEN_CONTROLLER) return ROLE_CONTROLLER;
    if (token == TOKEN_TELEMETRY) return ROLE_TELEMETRY;
    return ROLE_NONE;
}

static bool allowed(Role r, uint32_t kind) {
    if (r == ROLE_CONTROLLER)
        return kind == MSG_REGISTER || kind == MSG_TELEMETRY || kind == MSG_ACT_CMD;
    if (r == ROLE_TELEMETRY)
        return kind == MSG_REGISTER || kind == MSG_SUBSCRIBE || kind == MSG_FETCH;
    return false;
}

static void reject(rcvid_t rcvid, int err, const char *why) {
    ++rejected;
    printf("[broker] REJECTED: %s (total rejected %u)\n", why, rejected);
    MsgError(rcvid, err);
}

static void handle(rcvid_t rcvid, const IrrigMsg &m, const struct _msg_info &info) {
    const Role role = role_of(m.token);
    if (role == ROLE_NONE) return reject(rcvid, EACCES, "unknown token");
    if (m.crc != msg_crc(m)) return reject(rcvid, EBADMSG, "CRC mismatch (tampered)");
    if (!allowed(role, m.kind)) return reject(rcvid, EPERM, "not allowed by policy");

    Client *c = find(info.scoid);
    if (!c && m.kind == MSG_REGISTER) {
        for (auto &slot : clients)
            if (!slot.used) {
                slot = Client{};
                slot.used = true;
                slot.scoid = info.scoid;
                slot.role = role;
                c = &slot;
                break;
            }
    }
    if (!c) return reject(rcvid, EACCES, "client not registered");
    if (c->role != role) return reject(rcvid, EACCES, "token does not match registration");
    if (m.seq <= c->last_seq) return reject(rcvid, EINVAL, "stale sequence number (replay)");
    c->last_seq = m.seq;
    ++accepted;

    if (m.kind == MSG_TELEMETRY) {
        latest = m.data;
        latest_seq = m.seq;
    } else if (m.kind == MSG_SUBSCRIBE) {
        c->event = m.event;
        c->rcvid = rcvid;
        c->subscribed = true;
    }
    IrrigReply reply{};
    reply.seq = latest_seq;
    reply.data = latest;
    reply.accepted = accepted;
    reply.rejected = rejected;
    MsgReply(rcvid, EOK, &reply, sizeof reply);

    if (m.kind == MSG_TELEMETRY)
        for (auto &s : clients)
            if (s.used && s.subscribed && MsgDeliverEvent(s.rcvid, &s.event) == -1)
                perror("[broker] MsgDeliverEvent");
}

int main() {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    name_attach_t *att = name_attach(nullptr, BROKER_NAME, 0);
    if (!att) {
        perror("[broker] name_attach");
        return 1;
    }
    printf("[broker] ready as '%s'\n", BROKER_NAME);

    union {
        struct _pulse pulse;
        uint16_t type;
        IrrigMsg msg;
    } rx;

    while (true) {
        struct _msg_info info;
        const rcvid_t rcvid = MsgReceive(att->chid, &rx, sizeof rx, &info);
        if (rcvid == -1) continue;

        if (rcvid == 0) {
            if (rx.pulse.code == _PULSE_CODE_DISCONNECT) {
                if (Client *c = find(rx.pulse.scoid)) {
                    printf("[broker] client disconnected, state cleaned up (role %d)\n", c->role);
                    c->used = false;
                }
                ConnectDetach(rx.pulse.scoid);
            } else if (rx.pulse.code == _PULSE_CODE_UNBLOCK) {
                MsgError(rx.pulse.value.sival_int, EINTR);
            }
            continue;
        }
        if (rx.type == _IO_CONNECT) {
            MsgReply(rcvid, EOK, nullptr, 0);
            continue;
        }
        if (rx.type != IRRIG_MSG_TYPE) {
            MsgError(rcvid, ENOSYS);
            continue;
        }
        if (info.msglen < (ssize_t)sizeof(IrrigMsg)) {
            reject(rcvid, EBADMSG, "short message");
            continue;
        }
        handle(rcvid, rx.msg, info);
    }
}
