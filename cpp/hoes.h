#pragma once
// ROBOBOOZ display-test (deeltjesbol): hoes verkleinen (één download van 396 px -> 300 px voor Thuis en 72 px voor de bol)
// Wordt via esphome: includes: in main.cpp gezet, na de declaraties van alle
// onderdelen (ESPHome 2026.11 en nieuwer), dus de namen uit de yaml zijn hier bekend.
// Let op: hier vertaalt ESPHome id(...) niet. Schrijf dus wat ESPHome er in een
// lambda van maakt: een global als naam->value(), al het andere als naam.

inline void rb_hoes_verkleinen() {
  // zelf verkleinen naar 300x300 (Thuis) en 72x72 (bol): één download in plaats van drie
  hoes_pogingen->value() = 0;
  const lv_image_dsc_t *src = hoes_groot->get_lv_image_dsc();
  if (src == nullptr || src->data == nullptr || src->header.cf != LV_COLOR_FORMAT_RGB565 || src->header.w < 8 || src->header.h < 8) return;
  static uint16_t *mid = (uint16_t *) heap_caps_malloc(300 * 300 * 2, MALLOC_CAP_SPIRAM);
  static uint16_t *kl = (uint16_t *) heap_caps_malloc(72 * 72 * 2, MALLOC_CAP_SPIRAM);
  static lv_image_dsc_t dm, dk;
  if (mid == nullptr || kl == nullptr) return;
  const int SW = src->header.w, SH = src->header.h;
  const int ss = src->header.stride ? src->header.stride / 2 : SW;
  const uint16_t *sp = (const uint16_t *) src->data;
  // gemiddelde van het blok bronpixels per doelpixel (geen kartels bij het verkleinen)
  auto schaal = [&](uint16_t *dst, int D, lv_image_dsc_t &d, lv_obj_t *obj) {
    for (int y = 0; y < D; y++) {
      const int y0 = y * SH / D, y1 = std::max(y0 + 1, (y + 1) * SH / D);
      for (int x = 0; x < D; x++) {
        const int x0 = x * SW / D, x1 = std::max(x0 + 1, (x + 1) * SW / D);
        uint32_t r = 0, g = 0, b = 0, n = 0;
        for (int yy = y0; yy < y1; yy++)
          for (int xx = x0; xx < x1; xx++) {
            const uint16_t c = sp[yy * ss + xx];
            r += c >> 11; g += (c >> 5) & 0x3F; b += c & 0x1F; n++;
          }
        dst[y * D + x] = (uint16_t) (((r / n) << 11) | ((g / n) << 5) | (b / n));
      }
    }
    lv_image_set_src(obj, (const void *) nullptr);   // eerst los, zodat LVGL de nieuwe inhoud zeker tekent
    memset(&d, 0, sizeof(d));
    d.header.magic = LV_IMAGE_HEADER_MAGIC;
    d.header.cf = LV_COLOR_FORMAT_RGB565;
    d.header.w = D; d.header.h = D; d.header.stride = D * 2;
    d.data = (const uint8_t *) dst; d.data_size = D * D * 2;
    lv_image_set_src(obj, &d);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    lv_obj_invalidate(obj);
  };
  schaal(mid, 300, dm, (lv_obj_t *) th_hoes_img);
  schaal(kl, 72, dk, (lv_obj_t *) bol_hoes_img);
}
