#pragma once

#include "lvgl.h"

// Страница с фото пользователя (из приложения, см. photo_store.h). Нет фото -
// надпись "NO PHOTO".
void photo_view_create(lv_obj_t *parent);

// Перечитать состояние хранилища (после приёма нового фото).
void photo_view_refresh(void);
