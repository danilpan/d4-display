#include "photo_view.h"
#include "photo_store.h"

extern const lv_font_t terrain_font_30;

static lv_obj_t *s_img, *s_text;
static lv_image_dsc_t s_dsc;

void photo_view_create(lv_obj_t *parent) {
    lv_obj_t *root = lv_obj_create(parent);
    lv_obj_remove_style_all(root);
    lv_obj_set_size(root, 466, 466);
    lv_obj_set_pos(root, 0, 0);
    lv_obj_set_style_bg_color(root, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);

    s_text = lv_label_create(root);
    lv_obj_set_style_text_font(s_text, &terrain_font_30, 0);
    lv_obj_set_style_text_color(s_text, lv_color_hex(0x4A4670), 0);
    lv_label_set_text(s_text, "NO PHOTO");
    lv_obj_center(s_text);

    s_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    s_dsc.header.cf = LV_COLOR_FORMAT_RGB565;
    s_dsc.header.w = 466;
    s_dsc.header.h = 466;
    s_dsc.header.stride = 466 * 2;
    s_dsc.data_size = PHOTO_SIZE;
    s_img = lv_image_create(root);
    lv_obj_set_pos(s_img, 0, 0);
    lv_obj_add_flag(s_img, LV_OBJ_FLAG_HIDDEN);
    photo_view_refresh();
}

void photo_view_refresh(void) {
    const uint8_t *d = photo_store_data();
    if (d) {
        s_dsc.data = d;
        lv_image_set_src(s_img, &s_dsc);
        lv_obj_invalidate(s_img);
        lv_obj_remove_flag(s_img, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_text, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_img, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(s_text, LV_OBJ_FLAG_HIDDEN);
    }
}
