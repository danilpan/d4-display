// Конфиг LVGL для настольного симулятора (sim/). Переопределяет только то,
// что нужно; всё остальное берётся из lv_conf_internal.h по умолчанию.
// Опции, влияющие на РЕНДЕР, держим такими же, как в прошивке
// (sdkconfig.defaults): 16 бит цвета (RGB565 - как на панели, чтобы видеть
// те же полосы/квантование), сжатые шрифты, Montserrat 24 по умолчанию,
// sprintf из libc (встроенный не умеет %f).
#if 1
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_DEPTH 16

#define LV_USE_STDLIB_MALLOC  LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING  LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB

#define LV_FONT_MONTSERRAT_24    1
#define LV_FONT_DEFAULT          &lv_font_montserrat_24
#define LV_USE_FONT_COMPRESSED   1

#define LV_USE_SNAPSHOT 1

#define LV_USE_SDL 1
#define LV_SDL_INCLUDE_PATH <SDL2/SDL.h>

#define LV_USE_LOG 1
#define LV_LOG_LEVEL LV_LOG_LEVEL_WARN
#define LV_LOG_PRINTF 1

#endif
#endif
