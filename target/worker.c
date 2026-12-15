/*
 * PulseGuard worker — heartbeats to the watchdog via QNX MsgSend.
 * Usage: ./worker <index> <period_ms> <pulseguard_chid>
 * Build: qcc -Vgcc_ntox86_64 -o worker worker.c
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/neutrino.h>
#include <time.h>
#include <unistd.h>

#define MSG_HEARTBEAT 0x100

typedef struct {
    uint16_t type;
    uint16_t worker_idx;
} hb_msg_t;

int main(int argc, char **argv) {
    if (argc != 4) return 1;
    int idx = atoi(argv[1]);
    int period_ms = atoi(argv[2]);
    int chid = atoi(argv[3]);

    int coid = ConnectAttach(0, getppid(), chid, _NTO_SIDE_CHANNEL, 0);
    if (coid < 0) { perror("worker ConnectAttach"); return 1; }

    struct timespec next;
    clock_gettime(CLOCK_MONOTONIC, &next);
    for (;;) {
        hb_msg_t msg = {MSG_HEARTBEAT, (uint16_t)idx};
        MsgSend(coid, &msg, sizeof(msg), NULL, 0);
        next.tv_nsec += period_ms * 1000000L;
        while (next.tv_nsec >= 1000000000L) {
            next.tv_nsec -= 1000000000L;
            next.tv_sec++;
        }
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
    }
}
