#include <signal.h>
#include "edge.h"

int g_watchdog_coid = -1;
static int chid = -1;

bool watchdog_init() {
    chid = ChannelCreate(_NTO_CHF_PRIVATE | _NTO_CHF_FIXED_PRIORITY);
    if (chid == -1) return false;
    g_watchdog_coid = ConnectAttach(0, 0, chid, _NTO_SIDE_CHANNEL, 0);
    return g_watchdog_coid != -1;
}

void watchdog_stop() { MsgSendPulse(g_watchdog_coid, -1, PULSE_STOP, 0); }

void *watchdog_thread(void *) {
    static const char *name[TASK_COUNT] = {"sensor", "actuator", "snapshot"};
    static const double limit_ms[TASK_COUNT] = {600, 600, 3000};
    uint64_t seen[TASK_COUNT];
    for (int i = 0; i < TASK_COUNT; ++i) seen[i] = ClockCycles();

    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, g_watchdog_coid, PRIO_WATCHDOG, PULSE_CHECK, 0);
    timer_t timer;
    if (timer_create(CLOCK_MONOTONIC, &ev, &timer) != 0) {
        perror("watchdog timer_create");
        return nullptr;
    }
    itimerspec its{};
    its.it_value.tv_nsec = its.it_interval.tv_nsec = 250000000L;
    timer_settime(timer, 0, &its, nullptr);

    while (true) {
        struct _pulse p;
        if (MsgReceivePulse(chid, &p, sizeof p, nullptr) != 0) continue;
        if (p.code == PULSE_STOP) break;
        if (p.code == PULSE_HEARTBEAT) {
            seen[p.value.sival_int] = ClockCycles();
        } else if (p.code == PULSE_ANOMALY) {
            printf("[watchdog] anomaly pulse: implausible reading, sample %d\n",
                   p.value.sival_int);
        } else if (p.code == PULSE_CHECK && g_running && !g_safe_state) {
            for (int i = 0; i < TASK_COUNT; ++i) {
                if (cycles_to_ms(ClockCycles() - seen[i]) > limit_ms[i]) {
                    g_safe_state = true;
                    g_pump_on = false;
                    g_tank_pump_on = false;
                    trace_mark("watchdog_SAFE_STATE");
                    printf("[watchdog] %s missed heartbeat -> SAFE STATE, pumps OFF\n", name[i]);
                    break;
                }
            }
        }
    }
    timer_delete(timer);
    return nullptr;
}
