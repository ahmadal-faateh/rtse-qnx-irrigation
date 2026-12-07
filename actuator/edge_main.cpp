#include <stdlib.h>
#include <unistd.h>
#include "edge.h"

RunMode g_mode = MODE_RESOLUTION;
std::atomic<bool> g_running{true};
std::atomic<bool> g_pump_on{false}, g_tank_pump_on{false}, g_safe_state{false};
int g_stall_sensor_after_s = 0;

int main(int argc, char **argv) {
    int duration = 20, opt;
    const char *csv = nullptr;
    while ((opt = getopt(argc, argv, "brt:o:S:")) != -1) {
        if (opt == 'b') g_mode = MODE_BASELINE;
        else if (opt == 'r') g_mode = MODE_RESOLUTION;
        else if (opt == 't') duration = atoi(optarg);
        else if (opt == 'o') csv = optarg;
        else if (opt == 'S') g_stall_sensor_after_s = atoi(optarg);
        else {
            fprintf(stderr, "usage: %s [-b|-r] [-t seconds] [-o file.csv] [-S stall_after_s]\n",
                    argv[0]);
            return 1;
        }
    }
    if (!csv) csv = g_mode == MODE_BASELINE ? "/tmp/baseline.csv" : "/tmp/resolution.csv";
    setvbuf(stdout, nullptr, _IOLBF, 0);

    printf("=== edge_controller: %s run, %d s, %d CPU(s) ===\n",
           g_mode == MODE_BASELINE ? "BASELINE" : "QNX RESOLUTION", duration,
           (int)_syspage_ptr->num_cpu);
    if (_syspage_ptr->num_cpu > 1)
        printf("WARNING: use a 1-CPU VM or the inversion may not appear\n");

    ring_init(g_mode);
    stress_init();
    if (!watchdog_init()) {
        perror("watchdog_init");
        return 1;
    }

    pthread_t wd, act, sen, str, snap;
    if (start_thread(&wd, PRIO_WATCHDOG, "watchdog", watchdog_thread, nullptr) ||
        start_thread(&act, PRIO_ACTUATOR, "actuator_ctrl", actuator_thread, nullptr) ||
        start_thread(&str, PRIO_STRESS, "stress_M", stress_thread, nullptr) ||
        start_thread(&snap, PRIO_SNAPSHOT, "snapshot_L", snapshot_thread, nullptr) ||
        start_thread(&sen, PRIO_SENSOR, "sensor_sample", sensor_thread, nullptr))
        return 1;

    sleep(duration);
    g_running = false;
    actuator_shutdown();
    stress_shutdown();
    pthread_join(sen, nullptr);
    pthread_join(snap, nullptr);
    pthread_join(str, nullptr);
    pthread_join(act, nullptr);
    watchdog_stop();
    pthread_join(wd, nullptr);

    printf("\n--- SUMMARY (%s) ---\n", g_mode == MODE_BASELINE ? "BASELINE" : "RESOLUTION");
    actuator_report(csv);
    sensor_report();
    printf("watchdog safe state: %s\n", g_safe_state ? "ENTERED" : "not needed");
    return 0;
}
