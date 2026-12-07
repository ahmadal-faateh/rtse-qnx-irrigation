#include <unistd.h>
#include <sys/dispatch.h>
#include "edge.h"

constexpr double SNAPSHOT_HOLD_MS = 5.0;

static bool publish(int coid, IrrigMsg &m) {
    m.crc = msg_crc(m);
    uint64_t timeout_ns = 200000000ULL;
    TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY, nullptr,
                 &timeout_ns, nullptr);
    IrrigReply reply;
    return MsgSend(coid, &m, sizeof m, &reply, sizeof reply) != -1;
}

void *snapshot_thread(void *) {
    int coid = -1, cycle = 0;
    uint32_t seq = 0;
    while (g_running) {
        usleep(1000000);
        SensorRecord hist[HISTORY];

        ring_lock();
        trace_mark("L_lock_acquired");
        const int n = ring_copy_latest(hist);
        if (++cycle % 2 == 0) stress_trigger();
        burn_cpu_ms(SNAPSHOT_HOLD_MS);
        trace_mark("L_unlock");
        ring_unlock();

        heartbeat(TASK_SNAPSHOT);
        if (n == 0) continue;

        IrrigMsg m{};
        m.type = IRRIG_MSG_TYPE;
        m.token = TOKEN_CONTROLLER;
        if (coid == -1) {
            coid = name_open(BROKER_NAME, 0);
            if (coid == -1) continue;
            m.kind = MSG_REGISTER;
            m.seq = ++seq;
            publish(coid, m);
        }
        m.kind = MSG_TELEMETRY;
        m.seq = ++seq;
        m.data = {hist[0].moisture, hist[0].temperature, hist[0].humidity, hist[0].tank_level,
                  g_pump_on ? 1u : 0u, g_tank_pump_on ? 1u : 0u};
        if (!publish(coid, m)) {
            name_close(coid);
            coid = -1;
        }
    }
    if (coid != -1) name_close(coid);
    return nullptr;
}
