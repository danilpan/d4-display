// Заглушки BLE для симулятора (в прошивке - main/ble_link.c).
#include <stdbool.h>
#include "ble_link.h"
static bool s_open;
bool ble_link_is_up(void) { return true; }
void ble_link_open_pairing(uint32_t s) { (void)s; s_open = true; }
bool ble_link_pairing_open(void) { return s_open; }
int ble_link_bond_count(void) { return 1; }
void ble_link_forget_all(void) { s_open = false; }
