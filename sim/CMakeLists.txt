# Настольный симулятор экрана часов (LVGL + SDL2). Собирает ТЕ ЖЕ ui.c /
# clock_face.c / шрифт, что и прошивка (../main), но без ESP-IDF - для разработки
# экранов без железа. См. sim/README.md.
#
# Требует: brew install sdl2 cmake; managed_components/lvgl__lvgl (появляется
# после `idf.py reconfigure` в d4-display) и сгенерированный локально
# main/clock_font_eurostile_68.c (не в git - лицензия шрифта).
cmake_minimum_required(VERSION 3.16)
project(d4_sim C)

set(CMAKE_C_STANDARD 11)

set(LVGL_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../managed_components/lvgl__lvgl)
if(NOT EXISTS ${LVGL_DIR}/CMakeLists.txt)
    message(FATAL_ERROR "Нет ${LVGL_DIR} - выполни `idf.py reconfigure` в d4-display, чтобы скачался LVGL")
endif()

set(LV_CONF_PATH ${CMAKE_CURRENT_SOURCE_DIR}/lv_conf.h CACHE STRING "" FORCE)
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
add_subdirectory(${LVGL_DIR} lvgl_build)

# SDL2 берём строго по sdl2-config из PATH (на машине может лежать вторая,
# чужой архитектуры копия в /usr/local - find_package её подхватывал и ломал сборку).
execute_process(COMMAND sdl2-config --prefix OUTPUT_VARIABLE SDL_PREFIX OUTPUT_STRIP_TRAILING_WHITESPACE)
execute_process(COMMAND sdl2-config --libs OUTPUT_VARIABLE SDL_LIBS OUTPUT_STRIP_TRAILING_WHITESPACE)
separate_arguments(SDL_LIBS)
message(STATUS "SDL2: ${SDL_PREFIX}")
target_include_directories(lvgl BEFORE PUBLIC ${SDL_PREFIX}/include)
target_link_libraries(lvgl PUBLIC ${SDL_LIBS})

set(MAIN ${CMAKE_CURRENT_SOURCE_DIR}/../main)
add_executable(d4_sim
    main_sim.c
    telemetry.c
    ble_stub.c
    ${MAIN}/ui.c
    terrain_assets_sim.c
    photo_store_sim.c
    attitude_sim.c
    ${MAIN}/photo_view.c
    ${MAIN}/clock_face.c
    ${MAIN}/suspension_view.c
    ${MAIN}/susp_topo.c
    ${MAIN}/susp_font_50.c
    ${MAIN}/susp_font_30.c
    ${MAIN}/susp_font_17.c
    ${MAIN}/terrain_view.c
    ${MAIN}/gauge_view.c
    ${MAIN}/terrain_font_30.c
    ${MAIN}/gauge_icons.c
    ${MAIN}/gauge_font_92.c
    ${MAIN}/gauge_font_26.c
    ${MAIN}/gauge_font_22.c
    ${MAIN}/gauge_font_16.c
    ${MAIN}/gauge_font_14.c
    ${MAIN}/clock_font_eurostile_68.c)
target_include_directories(d4_sim PRIVATE ${MAIN} ${CMAKE_CURRENT_SOURCE_DIR}/inc)
target_link_libraries(d4_sim PRIVATE lvgl)
