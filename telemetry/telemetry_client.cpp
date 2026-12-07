#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/socket.h>
#include <unistd.h>
#include "protocol.h"
#include "rt_util.h"

static const char *host_ip = "192.168.56.1";
static pthread_mutex_t json_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t json_cv = PTHREAD_COND_INITIALIZER;
static char json[256];
static bool json_ready = false;

static int send_msg(int coid, IrrigMsg &m, IrrigReply &r, bool tamper = false) {
    m.type = IRRIG_MSG_TYPE;
    m.crc = msg_crc(m);
    if (tamper) m.data.moisture += 1.0f;
    return MsgSend(coid, &m, sizeof m, &r, sizeof r) == -1 ? errno : EOK;
}

static void expect(const char *name, int got, bool should_pass) {
    const bool ok = should_pass ? got == EOK : got != EOK;
    printf("  %-34s -> %-28s %s\n", name, got == EOK ? "accepted" : strerror(got),
           ok ? "PASS" : "FAIL");
}

static int security_tests() {
    const int coid = name_open(BROKER_NAME, 0);
    if (coid == -1) {
        perror("name_open (is the broker running?)");
        return 1;
    }
    IrrigReply r;
    IrrigMsg m{};
    printf("Security tests against the broker:\n");
    m.kind = MSG_REGISTER; m.token = 0xDEADBEEF; m.seq = 1;
    expect("unknown token", send_msg(coid, m, r), false);
    m.token = TOKEN_TELEMETRY;
    expect("valid registration", send_msg(coid, m, r), true);
    m.kind = MSG_FETCH; m.seq = 2;
    expect("tampered payload", send_msg(coid, m, r, true), false);
    m.data = {};
    expect("valid fetch", send_msg(coid, m, r), true);
    expect("replayed message", send_msg(coid, m, r), false);
    m.kind = MSG_ACT_CMD; m.seq = 3; m.data.pump_on = 1;
    expect("pump command from telemetry role", send_msg(coid, m, r), false);
    name_close(coid);
    return 0;
}

static int chid_a, chid_b, coid_a, coid_b;
static bool fixed_order;
static volatile int finished;

static void *node_a(void *) {
    char msg = 'a', rep;
    MsgSend(coid_b, &msg, 1, &rep, 1);
    __sync_fetch_and_add(&finished, 1);
    return nullptr;
}

static void *node_b(void *) {
    char msg = 'b', rep = 'k';
    if (!fixed_order) {
        MsgSend(coid_a, &msg, 1, &rep, 1);
    } else {
        MsgSendPulse(coid_a, -1, _PULSE_CODE_MINAVAIL, 0);
        const rcvid_t id = MsgReceive(chid_b, &msg, 1, nullptr);
        MsgReply(id, EOK, &rep, 1);
    }
    __sync_fetch_and_add(&finished, 1);
    return nullptr;
}

static int deadlock_test(bool fix) {
    fixed_order = fix;
    chid_a = ChannelCreate(0);
    chid_b = ChannelCreate(0);
    coid_a = ConnectAttach(0, 0, chid_a, _NTO_SIDE_CHANNEL, 0);
    coid_b = ConnectAttach(0, 0, chid_b, _NTO_SIDE_CHANNEL, 0);
    pthread_t a, b;
    pthread_create(&a, nullptr, node_a, nullptr);
    pthread_create(&b, nullptr, node_b, nullptr);
    sleep(2);
    printf("Deadlock test (%s): %d of 2 threads finished after 2 s -> %s\n",
           fix ? "send hierarchy" : "baseline", finished,
           finished == 2 ? "no deadlock" : "DEADLOCK (both blocked in MsgSend)");
    return 0;
}

static void *udp_thread(void *) {
    const int s = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(5005);
    inet_pton(AF_INET, host_ip, &to.sin_addr);
    while (true) {
        char out[sizeof json];
        pthread_mutex_lock(&json_lock);
        while (!json_ready) pthread_cond_wait(&json_cv, &json_lock);
        memcpy(out, json, sizeof out);
        json_ready = false;
        pthread_mutex_unlock(&json_lock);
        if (sendto(s, out, strlen(out), 0, (sockaddr *)&to, sizeof to) < 0) perror("sendto");
    }
    return nullptr;
}

static int run_client() {
    int coid;
    while ((coid = name_open(BROKER_NAME, 0)) == -1) sleep(1);

    const int chid = ChannelCreate(_NTO_CHF_PRIVATE);
    const int self = ConnectAttach(0, 0, chid, _NTO_SIDE_CHANNEL, 0);

    IrrigReply r{};
    IrrigMsg m{};
    m.token = TOKEN_TELEMETRY;
    m.kind = MSG_REGISTER; m.seq = 1;
    if (send_msg(coid, m, r) != EOK) return 1;

    SIGEV_PULSE_INIT(&m.event, self, SIGEV_PULSE_PRIO_INHERIT, _PULSE_CODE_MINAVAIL, 0);
    if (MsgRegisterEvent(&m.event, coid) == -1) perror("MsgRegisterEvent");
    m.kind = MSG_SUBSCRIBE; m.seq = 2;
    if (send_msg(coid, m, r) != EOK) return 1;

    pthread_t udp;
    start_thread(&udp, PRIO_UDP, "udp_bridge", udp_thread, nullptr);
    sched_param p{};
    p.sched_priority = PRIO_SNAPSHOT;
    pthread_setschedparam(pthread_self(), SCHED_FIFO, &p);
    printf("[telemetry] subscribed; forwarding JSON to %s:5005\n", host_ip);

    uint32_t seq = 2, count = 0;
    double sum_moisture = 0;
    while (true) {
        struct _pulse pulse;
        if (MsgReceivePulse(chid, &pulse, sizeof pulse, nullptr) != 0) continue;
        memset(&m, 0, sizeof m);
        m.token = TOKEN_TELEMETRY;
        m.kind = MSG_FETCH; m.seq = ++seq;
        if (send_msg(coid, m, r) != EOK) continue;
        sum_moisture += r.data.moisture;
        ++count;

        pthread_mutex_lock(&json_lock);
        snprintf(json, sizeof json,
                 "{\"seq\":%u,\"moisture\":%.1f,\"avg_moisture\":%.1f,\"temp\":%.1f,"
                 "\"humidity\":%.1f,\"tank\":%.1f,\"pump\":%u,\"tank_pump\":%u,\"rejected\":%u}",
                 r.seq, r.data.moisture, sum_moisture / count, r.data.temperature,
                 r.data.humidity, r.data.tank_level, r.data.pump_on, r.data.tank_pump_on,
                 r.rejected);
        json_ready = true;
        printf("[telemetry] %s\n", json);
        pthread_cond_signal(&json_cv);
        pthread_mutex_unlock(&json_lock);
    }
}

int main(int argc, char **argv) {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    int opt;
    while ((opt = getopt(argc, argv, "sD:h:")) != -1) {
        if (opt == 's') return security_tests();
        if (opt == 'D') return deadlock_test(strcmp(optarg, "fix") == 0);
        if (opt == 'h') host_ip = optarg;
    }
    return run_client();
}
