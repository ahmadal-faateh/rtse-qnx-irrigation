#pragma once
#include <atomic>
#include <pthread.h>
#include <stdint.h>
#include "protocol.h"
#include "rt_util.h"

enum RunMode { MODE_BASELINE, MODE_RESOLUTION };

struct SensorRecord {
    uint32_t seq;
    float moisture, temperature, humidity, tank_level;
    uint32_t crc;
};

constexpr int RING_SIZE = 16;
constexpr int HISTORY = 5;

extern RunMode g_mode;
extern std::atomic<bool> g_running;
extern std::atomic<bool> g_pump_on, g_tank_pump_on, g_safe_state;
extern int g_watchdog_coid;
extern int g_stall_sensor_after_s;

void ring_init(RunMode mode);
void ring_push(const SensorRecord &rec);
int ring_copy_latest(SensorRecord out[HISTORY]);
void ring_lock();
void ring_unlock();

void actuator_release(uint64_t t_release, bool injected);
void actuator_shutdown();

constexpr int PULSE_HEARTBEAT = _PULSE_CODE_MINAVAIL + 1;
constexpr int PULSE_ANOMALY   = _PULSE_CODE_MINAVAIL + 2;
constexpr int PULSE_CHECK     = _PULSE_CODE_MINAVAIL + 3;
constexpr int PULSE_SENSOR    = _PULSE_CODE_MINAVAIL + 4;
constexpr int PULSE_STOP      = _PULSE_CODE_MINAVAIL + 5;
enum TaskId { TASK_SENSOR = 0, TASK_ACTUATOR, TASK_SNAPSHOT, TASK_COUNT };

inline void heartbeat(TaskId id) { MsgSendPulse(g_watchdog_coid, -1, PULSE_HEARTBEAT, id); }

void *sensor_thread(void *);
void *actuator_thread(void *);
void *watchdog_thread(void *);
void *snapshot_thread(void *);
void *stress_thread(void *);

bool watchdog_init();
void watchdog_stop();
void stress_init();
void stress_trigger();
void stress_shutdown();
void actuator_report(const char *csv_path);
void sensor_report();
