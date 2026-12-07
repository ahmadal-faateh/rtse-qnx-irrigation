#include <semaphore.h>
#include "edge.h"

constexpr double BURST_MS = 200.0;
static sem_t go;

void stress_init() { sem_init(&go, 0, 0); }
void stress_trigger() { sem_post(&go); }
void stress_shutdown() { sem_post(&go); }

void *stress_thread(void *) {
    while (true) {
        sem_wait(&go);
        if (!g_running) break;
        trace_mark("M_stress_start");
        burn_cpu_ms(1.0);
        trace_mark("alarm_raised");
        actuator_release(ClockCycles(), true);
        burn_cpu_ms(BURST_MS);
        trace_mark("M_stress_end");
    }
    return nullptr;
}
