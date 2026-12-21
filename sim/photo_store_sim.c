#include "photo_store.h"
#include <stdio.h>
#include <stdlib.h>

// Симулятор: фото читается из файла $D4_PHOTO (сырой RGB565 466x466), если задан.
const uint8_t *photo_store_data(void) {
    static uint8_t *buf;
    static int tried;
    if (tried) return buf;
    tried = 1;
    const char *path = getenv("D4_PHOTO");
    if (!path) return NULL;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    buf = malloc(PHOTO_SIZE);
    if (buf && fread(buf, 1, PHOTO_SIZE, f) != PHOTO_SIZE) { free(buf); buf = NULL; }
    fclose(f);
    return buf;
}
