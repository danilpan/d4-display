#pragma once
#include <stdbool.h>
#include <math.h>

// Последние известные значения сигналов, пришедшие от проигрывателя лога
// (d4-sniffer/replay_log.py) по UDP. NAN / пустая строка = ещё не получено.
typedef struct {
    double t_log; // время в логе сниффера, сек
    float rpm, coolant, speed, oil, steer;
    float trans; // температура АКПП, °C
    float fl, fr, rl, rr; // высота подвески по углам
    float g[16]; // произвольный виджет по id (gN=значение), NAN - нет данных
    char terrain[12];
    char gear[4];
} sim_telemetry_t;

void telemetry_reset(sim_telemetry_t *t);
// Разбор строки вида "t=708.4 fl=15 gear=D"; возвращает число принятых полей.
int telemetry_apply_line(sim_telemetry_t *t, const char *line);
// Открывает неблокирующий UDP-сокет на 127.0.0.1:port; -1 при ошибке.
int telemetry_udp_open(int port);
// Читает все ожидающие датаграммы; возвращает true, если что-то изменилось.
bool telemetry_udp_poll(int fd, sim_telemetry_t *t);
