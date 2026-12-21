#include "terrain_assets.h"
#include <stdio.h>
#include <stdlib.h>

// Симулятор: читает ту же сырую картинку, что прошивается в раздел terrain.
// Путь - $D4_TERRAIN_IMAGES или ../../assets/terrain_images.bin (из sim/build).
const unsigned char *terrain_assets_data(void) {
    static unsigned char *buf;
    static int tried;
    if (tried) return buf;
    tried = 1;
    const char *path = getenv("D4_TERRAIN_IMAGES");
    FILE *f = fopen(path ? path : "../../assets/terrain_images.bin", "rb");
    if (!f) return NULL;
    size_t n = 5u * 466 * 466 * 2;
    buf = malloc(n);
    if (buf && fread(buf, 1, n, f) != n) { free(buf); buf = NULL; }
    fclose(f);
    return buf;
}
