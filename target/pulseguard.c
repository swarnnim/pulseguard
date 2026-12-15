/*
 * PulseGuard — QNX-native watchdog + heartbeat monitor (QNX SDP 8.0).
 *
 * Architecture (all QNX-specific IPC, no POSIX mq):
 *   - PulseGuard creates a channel (ChannelCreate) and a connection
 *     to itself (ConnectAttach) so timers can deliver pulses.
 *   - Each supervised worker is spawned with a heartbeat period.
 *     Workers MsgSend a heartbeat message every period; PulseGuard
 *     MsgReceive's it and replies immediately.
 *   - A periodic timer pulse (timer_create with SIGEV_PULSE) drives
 *     the deadline scan: any worker whose last heartbeat is older
 *     than its deadline is declared missed, killed, and respawned;
 *     detection latency and restart latency are measured with
 *     clock_gettime(CLOCK_MONOTONIC) and logged.
 *   - A minimal HTTP server thread serves /status as JSON in the
 *     exact shape the host CLI consumes (see host/sim_target.py).
 *
 * Build: qcc -Vgcc_ntox86_64 -o pulseguard pulseguard.c -lsocket
 * Run:   ./pulseguard   (spawns ./worker instances itself)
 */
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/neutrino.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MAX_WORKERS 3
#define PULSE_SCAN 1
#define MSG_HEARTBEAT 0x100
#define HTTP_PORT 8765

typedef struct {
    const char *name;
    pid_t pid;
    int period_ms;
    int deadline_ms;
    long heartbeats;
    struct timespec last_beat;
    double jitter_sum_ms;
    double jitter_max_ms;
    long jitter_n;
    int restarts;
    int missed;
} worker_t;

typedef struct {
    uint16_t type;
    uint16_t worker_idx;
} hb_msg_t;

extern char **environ;

static worker_t workers[MAX_WORKERS] = {
    {"sensor-reader", 0, 100, 300, 0, {0, 0}, 0, 0, 0, 0, 0},
    {"control-loop", 0, 100, 300, 0, {0, 0}, 0, 0, 0, 0, 0},
    {"telemetry", 0, 200, 600, 0, {0, 0}, 0, 0, 0, 0, 0},
};
static struct timespec start_ts;
static char restart_log[2048] = "";
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static double ms_between(const struct timespec *a, const struct timespec *b) {
    return (b->tv_sec - a->tv_sec) * 1000.0 + (b->tv_nsec - a->tv_nsec) / 1e6;
}

static pid_t spawn_worker(int idx) {
    char period[16], chid_arg[16], idx_arg[16];
    snprintf(period, sizeof(period), "%d", workers[idx].period_ms);
    snprintf(idx_arg, sizeof(idx_arg), "%d", idx);
    /* channel id is passed via env-like argv by main() through global */
    extern int g_chid;
    snprintf(chid_arg, sizeof(chid_arg), "%d", g_chid);
    char *argv[] = {"./worker", idx_arg, period, chid_arg, NULL};
    pid_t pid;
    if (posix_spawn(&pid, "./worker", NULL, NULL, argv, environ) != 0)
        return -1;
    return pid;
}

int g_chid = -1;

static void scan_deadlines(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    pthread_mutex_lock(&lock);
    for (int i = 0; i < MAX_WORKERS; i++) {
        worker_t *w = &workers[i];
        if (w->pid <= 0) continue;
        double age = ms_between(&w->last_beat, &now);
        if (age > w->deadline_ms && !w->missed) {
            w->missed = 1;
            struct timespec t0;
            clock_gettime(CLOCK_MONOTONIC, &t0);
            kill(w->pid, SIGKILL);
            waitpid(w->pid, NULL, 0);
            w->pid = spawn_worker(i);
            struct timespec t1;
            clock_gettime(CLOCK_MONOTONIC, &t1);
            clock_gettime(CLOCK_MONOTONIC, &w->last_beat);
            w->restarts++;
            w->missed = 0;
            char line[256];
            snprintf(line, sizeof(line),
                     "{\"worker\":\"%s\",\"detected_after_ms\":%.0f,"
                     "\"restarted_in_ms\":%.0f,\"at_s\":%.1f},",
                     w->name, age, ms_between(&t0, &t1),
                     ms_between(&start_ts, &t1) / 1000.0);
            if (strlen(restart_log) + strlen(line) < sizeof(restart_log))
                strcat(restart_log, line);
            fprintf(stderr, "pulseguard: %s missed heartbeat (%.0f ms), "
                            "restarted in %.0f ms\n",
                    w->name, age, ms_between(&t0, &t1));
        }
    }
    pthread_mutex_unlock(&lock);
}

static void *http_thread(void *arg) {
    (void)arg;
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    int on = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(HTTP_PORT);
    addr.sin_addr.s_addr = INADDR_ANY;
    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) != 0 ||
        listen(srv, 4) != 0) {
        perror("pulseguard http");
        return NULL;
    }
    for (;;) {
        int cli = accept(srv, NULL, NULL);
        if (cli < 0) continue;
        char req[1024] = {0};
        recv(cli, req, sizeof(req) - 1, 0);
        if (strncmp(req, "GET /kill/", 10) == 0) {
            char name[64] = {0};
            sscanf(req + 10, "%63[^ ?]", name);
            int killed = 0;
            pthread_mutex_lock(&lock);
            for (int i = 0; i < MAX_WORKERS; i++) {
                if (strcmp(workers[i].name, name) == 0 &&
                    workers[i].pid > 0) {
                    kill(workers[i].pid, SIGKILL);
                    killed = 1;
                }
            }
            pthread_mutex_unlock(&lock);
            char ack[128];
            int an = snprintf(ack, sizeof(ack),
                              "{\"killed\":%s}",
                              killed ? "\"yes\"" : "null");
            char resp2[256];
            int rn2 = snprintf(resp2, sizeof(resp2),
                               "HTTP/1.1 %d OK\r\nContent-Type: "
                               "application/json\r\nContent-Length: "
                               "%d\r\n\r\n%s",
                               killed ? 200 : 404, an, ack);
            send(cli, resp2, rn2, 0);
            close(cli);
            continue;
        }
        char body[4096];
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        int n = snprintf(body, sizeof(body),
                         "{\"service\":\"pulseguard\",\"target\":\"QNX 8.0 "
                         "QEMU x86_64\",\"uptime_s\":%.1f,\"workers\":[",
                         ms_between(&start_ts, &now) / 1000.0);
        pthread_mutex_lock(&lock);
        for (int i = 0; i < MAX_WORKERS; i++) {
            worker_t *w = &workers[i];
            n += snprintf(body + n, sizeof(body) - n,
                          "%s{\"name\":\"%s\",\"state\":\"%s\","
                          "\"heartbeats\":%ld,\"last_beat_age_ms\":%.0f,"
                          "\"jitter_mean_ms\":%.3f,\"jitter_max_ms\":%.3f,"
                          "\"restarts\":%d}",
                          i ? "," : "", w->name,
                          w->missed ? "missed-heartbeat" : "running",
                          w->heartbeats, ms_between(&w->last_beat, &now),
                          w->jitter_n ? w->jitter_sum_ms / w->jitter_n : 0.0,
                          w->jitter_max_ms, w->restarts);
        }
        char log_copy[2048];
        snprintf(log_copy, sizeof(log_copy), "%s", restart_log);
        size_t ll = strlen(log_copy);
        if (ll && log_copy[ll - 1] == ',') log_copy[ll - 1] = '\0';
        if (n > (int)sizeof(body) - 64) n = (int)sizeof(body) - 64;
        n += snprintf(body + n, sizeof(body) - n,
                      "],\"restart_log\":[%s]}", log_copy);
        if (n >= (int)sizeof(body)) n = (int)sizeof(body) - 1;
        pthread_mutex_unlock(&lock);
        char resp[4608];
        int rn = snprintf(resp, sizeof(resp),
                          "HTTP/1.1 200 OK\r\nContent-Type: "
                          "application/json\r\nContent-Length: %d\r\n\r\n%s",
                          n, body);
        send(cli, resp, rn, 0);
        close(cli);
    }
    return NULL;
}

int main(void) {
    clock_gettime(CLOCK_MONOTONIC, &start_ts);
    g_chid = ChannelCreate(0);
    if (g_chid < 0) { perror("ChannelCreate"); return 1; }
    int coid = ConnectAttach(0, 0, g_chid, _NTO_SIDE_CHANNEL, 0);
    if (coid < 0) { perror("ConnectAttach"); return 1; }

    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, coid, 10, PULSE_SCAN, 0);
    timer_t timer;
    timer_create(CLOCK_MONOTONIC, &ev, &timer);
    struct itimerspec its = {{0, 50 * 1000000}, {0, 50 * 1000000}};
    timer_settime(timer, 0, &its, NULL);

    for (int i = 0; i < MAX_WORKERS; i++) {
        clock_gettime(CLOCK_MONOTONIC, &workers[i].last_beat);
        workers[i].pid = spawn_worker(i);
    }

    pthread_t th;
    pthread_create(&th, NULL, http_thread, NULL);
    fprintf(stderr, "pulseguard: supervising %d workers, /status on :%d\n",
            MAX_WORKERS, HTTP_PORT);

    for (;;) {
        hb_msg_t msg;
        int rcvid = MsgReceive(g_chid, &msg, sizeof(msg), NULL);
        if (rcvid < 0) continue;
        if (rcvid == 0) { /* pulse */
            scan_deadlines();
            continue;
        }
        if (msg.type == MSG_HEARTBEAT && msg.worker_idx < MAX_WORKERS) {
            struct timespec now;
            clock_gettime(CLOCK_MONOTONIC, &now);
            pthread_mutex_lock(&lock);
            worker_t *w = &workers[msg.worker_idx];
            double gap = ms_between(&w->last_beat, &now);
            double jitter = gap > w->period_ms ? gap - w->period_ms
                                               : w->period_ms - gap;
            w->jitter_sum_ms += jitter;
            if (jitter > w->jitter_max_ms) w->jitter_max_ms = jitter;
            w->jitter_n++;
            w->heartbeats++;
            w->last_beat = now;
            pthread_mutex_unlock(&lock);
            MsgReply(rcvid, 0, NULL, 0);
        } else {
            MsgError(rcvid, ENOSYS);
        }
    }
}
