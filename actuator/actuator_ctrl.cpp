#include <algorithm>
#include "edge.h"

static pthread_mutex_t evt_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t evt_cv = PTHREAD_COND_INITIALIZER;
static bool pending = false, pending_injected = false;
static uint64_t pending_release = 0;

struct Job {
    double release_ms, response_ms, blocking_ms, exec_ms;
    bool injected, torn, miss;
};
constexpr int MAX_JOBS = 20000;
static Job jobs[MAX_JOBS];
static int job_count = 0;

void actuator_release(uint64_t t_release, bool injected) {
    pthread_mutex_lock(&evt_lock);
    if (!pending) {
        pending = true;
        pending_release = t_release;
        pending_injected = injected;
    }
    pthread_cond_signal(&evt_cv);
    pthread_mutex_unlock(&evt_lock);
}

void actuator_shutdown() {
    pthread_mutex_lock(&evt_lock);
    pthread_cond_broadcast(&evt_cv);
    pthread_mutex_unlock(&evt_lock);
}

static void decide_pumps(const SensorRecord *h, int n) {
    float m[HISTORY];
    for (int i = 0; i < n; ++i) m[i] = h[i].moisture;
    std::sort(m, m + n);
    const float moisture = m[n / 2];
    const float tank = h[0].tank_level;

    if (moisture < 30.0f) g_pump_on = true;
    else if (moisture > 45.0f) g_pump_on = false;

    if (tank < 10.0f) g_tank_pump_on = true;
    else if (tank > 80.0f) g_tank_pump_on = false;

    if (tank < 5.0f || g_safe_state) g_pump_on = false;
    if (g_safe_state) g_tank_pump_on = false;
}

void *actuator_thread(void *) {
    const uint64_t start = ClockCycles();
    while (true) {
        pthread_mutex_lock(&evt_lock);
        while (!pending && g_running) pthread_cond_wait(&evt_cv, &evt_lock);
        if (!pending) {
            pthread_mutex_unlock(&evt_lock);
            break;
        }
        const uint64_t release = pending_release;
        const bool injected = pending_injected;
        pending = false;
        pthread_mutex_unlock(&evt_lock);

        const double cpu0 = thread_cpu_ms();
        SensorRecord hist[HISTORY];

        const uint64_t before_lock = ClockCycles();
        ring_lock();
        const uint64_t locked = ClockCycles();
        const int n = ring_copy_latest(hist);
        ring_unlock();

        bool torn = false;
        if (n > 0) {
            torn = hist[0].crc != crc32_of(&hist[0], offsetof(SensorRecord, crc));
            decide_pumps(hist, n);
        }
        const uint64_t done = ClockCycles();

        Job j;
        j.release_ms = cycles_to_ms(release - start);
        j.response_ms = cycles_to_ms(done - release);
        j.blocking_ms = cycles_to_ms(locked - before_lock);
        j.exec_ms = thread_cpu_ms() - cpu0;
        j.injected = injected;
        j.torn = torn;
        j.miss = j.response_ms > ACTUATOR_DEADLINE_MS;
        if (job_count < MAX_JOBS) jobs[job_count++] = j;
        if (j.miss) {
            trace_mark("tau1_DEADLINE_MISS");
            printf("[actuator] DEADLINE MISS (%s): response %.1f ms, actuator blocked %.1f ms\n",
                   j.injected ? "alarm" : "delayed sample", j.response_ms, j.blocking_ms);
        }
        trace_mark("tau1_done");
        heartbeat(TASK_ACTUATOR);
    }
    return nullptr;
}

void actuator_report(const char *csv_path) {
    double min_r = 1e9, max_r = 0, sum_r = 0, max_b = 0, wcet = 0;
    int misses = 0, torn = 0, injected = 0;
    FILE *f = fopen(csv_path, "w");
    if (f) fprintf(f, "job,release_ms,response_ms,blocking_ms,exec_ms,injected,torn,miss\n");
    for (int i = 0; i < job_count; ++i) {
        const Job &j = jobs[i];
        if (f) fprintf(f, "%d,%.3f,%.3f,%.3f,%.3f,%d,%d,%d\n", i, j.release_ms, j.response_ms,
                       j.blocking_ms, j.exec_ms, j.injected, j.torn, j.miss);
        min_r = std::min(min_r, j.response_ms);
        max_r = std::max(max_r, j.response_ms);
        max_b = std::max(max_b, j.blocking_ms);
        wcet = std::max(wcet, j.exec_ms);
        sum_r += j.response_ms;
        misses += j.miss;
        torn += j.torn;
        injected += j.injected;
    }
    if (f) fclose(f);
    if (job_count == 0) return;
    printf("actuator_ctrl : %d activations (%d injected alarms)\n", job_count, injected);
    printf("  response ms : min %.3f  avg %.3f  max %.3f  (D = %.0f)\n",
           min_r, sum_r / job_count, max_r, ACTUATOR_DEADLINE_MS);
    printf("  max blocking: %.3f ms    WCET: %.3f ms\n", max_b, wcet);
    printf("  deadline misses: %d    torn records read: %d\n", misses, torn);
    printf("  CSV written to %s\n", csv_path);
}
