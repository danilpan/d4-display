# Симулятор экрана часов

Настольный LVGL+SDL2 симулятор: собирает **те же** `main/ui.c`, `main/clock_face.c` и шрифт, что и
прошивка, но без ESP-IDF. Для разработки экранов без железа и без поездок.

## Сборка

    brew install sdl2 cmake
    # LVGL берётся из ../managed_components (появляется после `idf.py reconfigure` в d4-display)
    # main/clock_font_eurostile_68.c генерируется локально (не в git, лицензия шрифта)
    cmake -S sim -B sim/build -DCMAKE_BUILD_TYPE=Release
    cmake --build sim/build -j8

## Запуск

    sim/build/d4_sim                          # окно 466x466, время системное
    sim/build/d4_sim --time 10:08             # фиксированное время
    sim/build/d4_sim --shot out.ppm --time 10:08 --round   # кадр без окна -> PPM
    sips -s format png out.ppm --out out.png  # PPM -> PNG (macOS)

## Проигрыватель лога

Симулятор слушает UDP 127.0.0.1:9999 и показывает пришедшие значения в **втором окне (HUD)**. Источник -
`d4-sniffer/replay_log.py`, он декодирует лог сниффера (UDS-ответы и широковещательные кадры) и шлёт
значения в темпе записи:

    sim/build/d4_sim --verbose &
    python3 ../d4-sniffer/replay_log.py ../d4-sniffer/d4_raw_2026-12-18_2.log --start 640 --end 810 --speed 5 --loop

`replay_log.py --dump` печатает события без отправки. Формат датаграммы описан в шапке `replay_log.py`.
Сейчас значения видны только в HUD: в `main/ui.c` пока нет приёма данных, экраны подвески/Terrain/руля
ещё не нарисованы. HUD использует английские подписи - встроенный Montserrat не содержит кириллицы.
Для проверки без окон: `--shot out.ppm --hud-shot hud.ppm --feed "rpm=1112 fl=15 gear=D"`.

`--round` обнуляет пиксели вне круга диаметром 466 (видимая область под куполом).

## Важно

- `sim/lv_conf.h` держит те же рендер-опции, что и `sdkconfig.defaults` прошивки (RGB565, сжатые шрифты,
  Montserrat 24). Меняешь их в прошивке - меняй и здесь.
- SDL2 берётся по `sdl2-config` из PATH. Если в системе лежит вторая копия другой архитектуры
  (например, x86 в /usr/local), `find_package(SDL2)` её подхватит и сборка упадёт - поэтому он не используется.
- Симулятор не знает про аппаратную часть: byte-swap RGB565 в `flush_cb`, `esp_lcd_panel_set_gap`, яркость
  панели - это только на железе. Баги, зависящие от них, в симуляторе не воспроизведутся.
