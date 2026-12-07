#include <unistd.h>
#include "edge.h"

static SensorRecord ring[RING_SIZE];
static uint32_t head = 0;
static pthread_mutex_t lock;

void ring_init(RunMode mode) {
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_setprotocol(&a, mode == MODE_BASELINE ? PTHREAD_PRIO_NONE
                                                            : PTHREAD_PRIO_INHERIT);
    pthread_mutex_init(&lock, &a);
    pthread_mutexattr_destroy(&a);
}

void ring_lock() { pthread_mutex_lock(&lock); }
void ring_unlock() { pthread_mutex_unlock(&lock); }

void ring_push(const SensorRecord &rec) {
    const uint64_t t_release = ClockCycles();
    if (g_mode == MODE_BASELINE) {
        ring_lock();
        SensorRecord &slot = ring[head % RING_SIZE];
        ++head;
        ring_unlock();

        slot.seq = rec.seq;
        slot.moisture = rec.moisture;
        actuator_release(t_release, false);
        usleep(500);
        slot.temperature = rec.temperature;
        slot.humidity = rec.humidity;
        slot.tank_level = rec.tank_level;
        slot.crc = rec.crc;
    } else {
        ring_lock();
        ring[head % RING_SIZE] = rec;
        ++head;
        ring_unlock();
        actuator_release(t_release, false);
    }
}

int ring_copy_latest(SensorRecord out[HISTORY]) {
    const int n = head < HISTORY ? (int)head : HISTORY;
    for (int i = 0; i < n; ++i) out[i] = ring[(head - 1 - i) % RING_SIZE];
    return n;
}
