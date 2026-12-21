#pragma once

// Картинки режимов Terrain Response (5 x 466x466 RGB565, подряд) - в отдельном
// разделе флеша `terrain`, читаются без копирования в RAM (mmap). На
// симуляторе - из файла assets/terrain_images.bin (sim/terrain_assets_sim.c).
// NULL - данных нет (раздел не прошит / нет файла): экран показывает текст.
const unsigned char *terrain_assets_data(void);
