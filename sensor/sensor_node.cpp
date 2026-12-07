#include <math.h>
#include <signal.h>
#include <stdlib.h>
#include <unistd.h>
#include "edge.h"

constexpr int SENSOR_PERIOD_MS = 100;
static double wcet_ms = 0.0;
static unsigned samples = 0, anomalies = 0;

static float noise(unsigned *seed, float amplitude) {
    return amplitude * ((rand_r(seed) % 2001) - 1000) / 1000.0f;
}

void *sensor_thread(void *) {
    const int chid = ChannelCreate(_NTO_CHF_PRIVATE | _NTO_CHF_FIXED_PRIORITY);
    const int coid = ConnectAttach(0, 0, chid, _NTO_SIDE_CHANNEL, 0);

    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, coid, PRIO_SENSOR, PULSE_SENSOR, 0);
    timer_t timer;
    if (timer_create(CLOCK_MONOTONIC, &ev, &timer) != 0) {
        perror("sensor timer_create");
        return nullptr;
    }
    itimerspec its{};
    its.it_value.tv_nsec = its.it_interval.tv_nsec = SENSOR_PERIOD_MS * 1000000L;
    timer_settime(timer, 0, &its, nullptr);

    unsigned seed = 2026;
    float moisture = 34.0f, tank = 40.0f, last_moisture = 34.0f;
    uint32_t seq = 0;
    const uint64_t start = ClockCycles();

    while (g_running) {
        struct _pulse pulse;
        if (MsgReceivePulse(chid, &pulse, sizeof pulse, nullptr) != 0) continue;
        if (g_stall_sensor_after_s > 0 &&
            cycles_to_ms(ClockCycles() - start) > g_stall_sensor_after_s * 1000.0) {
            printf("[sensor] injected fault: sensor thread stalls\n");
            while (g_running) usleep(100000);
            break;
        }
        const double cpu0 = thread_cpu_ms();

        moisture += g_pump_on ? 0.8f : -0.4f;
        tank += g_tank_pump_on ? 2.0f : (g_pump_on ? -1.2f : 0.0f);
        moisture = fminf(fmaxf(moisture, 5.0f), 80.0f);
        tank = fminf(fmaxf(tank, 0.0f), 100.0f);

        SensorRecord r{};
        r.seq = ++seq;
        r.moisture = moisture + noise(&seed, 0.5f);
        r.temperature = 30.0f + 3.0f * sinf(seq / 50.0f) + noise(&seed, 0.3f);
        r.humidity = 65.0f + noise(&seed, 2.0f);
        r.tank_level = tank + noise(&seed, 0.3f);
        if (seq % 73 == 0) r.moisture = 99.0f;
        r.crc = crc32_of(&r, offsetof(SensorRecord, crc));

        if (fabsf(r.moisture - last_moisture) > 15.0f) {
            ++anomalies;
            MsgSendPulse(g_watchdog_coid, -1, PULSE_ANOMALY, (int)seq);
        }
        last_moisture = moisture;

        const double cpu = thread_cpu_ms() - cpu0;
        if (cpu > wcet_ms) wcet_ms = cpu;

        ring_push(r);
        ++samples;
        heartbeat(TASK_SENSOR);
    }
    timer_delete(timer);
    return nullptr;
}

void sensor_report() {
    printf("sensor_sample : %u samples, %u anomaly pulses, WCET %.3f ms\n",
           samples, anomalies, wcet_ms);
}
