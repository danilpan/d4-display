#include "telemetry.h"
#include <arpa/inet.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

void telemetry_reset(sim_telemetry_t *t) {
    memset(t, 0, sizeof(*t));
    t->rpm = t->coolant = t->speed = t->oil = t->steer = t->trans = NAN;
    for (int i = 0; i < 16; i++) t->g[i] = NAN;
    t->fl = t->fr = t->rl = t->rr = NAN;
}

int telemetry_apply_line(sim_telemetry_t *t, const char *line) {
    char buf[256];
    snprintf(buf, sizeof(buf), "%s", line);
    int n = 0;
    for (char *tok = strtok(buf, " \t\r\n"); tok; tok = strtok(NULL, " \t\r\n")) {
        char *eq = strchr(tok, '=');
        if (!eq) continue;
        *eq = 0;
        const char *k = tok, *v = eq + 1;
        float f = strtof(v, NULL);
        if (!strcmp(k, "t")) { t->t_log = strtod(v, NULL); continue; }
        else if (!strcmp(k, "rpm")) t->rpm = f;
        else if (!strcmp(k, "coolant")) t->coolant = f;
        else if (!strcmp(k, "speed")) t->speed = f;
        else if (!strcmp(k, "oil")) t->oil = f;
        else if (!strcmp(k, "trans")) t->trans = f;
        else if (!strcmp(k, "steer")) t->steer = f;
        else if (!strcmp(k, "fl")) t->fl = f;
        else if (!strcmp(k, "fr")) t->fr = f;
        else if (!strcmp(k, "rl")) t->rl = f;
        else if (!strcmp(k, "rr")) t->rr = f;
        else if (!strcmp(k, "terrain")) snprintf(t->terrain, sizeof(t->terrain), "%s", v);
        else if (k[0] == 'g' && k[1] >= '0' && k[1] <= '9') { int id = atoi(k + 1); if (id < 16) t->g[id] = f; else continue; }
        else if (!strcmp(k, "gear")) snprintf(t->gear, sizeof(t->gear), "%s", v);
        else continue;
        n++;
    }
    return n;
}

int telemetry_udp_open(int port) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return -1;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(port)};
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(fd, (struct sockaddr *)&a, sizeof(a)) < 0) { close(fd); return -1; }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    return fd;
}

bool telemetry_udp_poll(int fd, sim_telemetry_t *t) {
    char buf[512];
    bool changed = false;
    ssize_t n;
    while ((n = recv(fd, buf, sizeof(buf) - 1, 0)) > 0) {
        buf[n] = 0;
        if (telemetry_apply_line(t, buf) > 0) changed = true;
    }
    return changed;
}
