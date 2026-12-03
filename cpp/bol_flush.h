#pragma once
// ROBOBOOZ display-test (deeltjesbol): beeldbuffers en de snelle flush-functie (LVGL 16-bit -> paneel 24-bit)
// Wordt via esphome: includes: in main.cpp gezet, na de declaraties van alle
// onderdelen (ESPHome 2026.11 en nieuwer), dus de namen uit de yaml zijn hier bekend.
// Let op: hier vertaalt ESPHome id(...) niet. Schrijf dus wat ESPHome er in een
// lambda van maakt: een global als naam->value(), al het andere als naam.

// Aangeroepen vanuit on_boot (prioriteit -100), na het aanmaken van LVGL.
inline void rb_bol_buffers_en_flush() {
  // uitgelijnd op 64 bytes (cache-regel): de schermdriver kopieert hier rechtstreeks uit
  bol_omzet->value() = (uint8_t *) heap_caps_aligned_alloc(64, 720 * 720 * 3, MALLOC_CAP_SPIRAM);
  bol_opvang->value() = (uint8_t *) heap_caps_aligned_alloc(64, 720 * 720 * 3, MALLOC_CAP_SPIRAM);
  bol_beeld->value() = (uint8_t *) heap_caps_aligned_alloc(64, 720 * 720 * 3, MALLOC_CAP_SPIRAM);
  if (!bol_omzet->value() || !bol_opvang->value() || !bol_beeld->value()) {
    ESP_LOGE("bol", "beeldbuffers MISLUKT");
  } else {
    memset(bol_opvang->value(), 0, 720 * 720 * 3);
    // pagina's niet laten scrollen: een kleine beweging van de vinger mag geen veeg worden
    for (lv_obj_t *pg : {page_bol->obj, page_thuis->obj, page_muziek->obj, page_lampen->obj,
                         page_sfeer->obj, page_klimaat->obj, page_tv->obj, page_weer->obj, page_energie->obj, page_fav->obj}) {
      lv_obj_remove_flag(pg, LV_OBJ_FLAG_SCROLLABLE);
      lv_obj_remove_flag(pg, LV_OBJ_FLAG_SCROLL_ELASTIC);
      lv_obj_remove_flag(pg, LV_OBJ_FLAG_SCROLL_MOMENTUM);
    }
    // LVGL (16-bit) -> paneel (24-bit, b,g,r); bij 'opvangen' naar de opvangbuffer
    lv_display_set_flush_cb(lv_display_get_default(), [](lv_display_t *disp, const lv_area_t *a, uint8_t *px) {
      static uint8_t r5[32], g6[64];
      static bool lut = false;
      if (!lut) {
        for (int i = 0; i < 32; i++) r5[i] = (i << 3) | (i >> 2);
        for (int i = 0; i < 64; i++) g6[i] = (i << 2) | (i >> 4);
        lut = true;
      }
      const int w = a->x2 - a->x1 + 1, h = a->y2 - a->y1 + 1;
      const uint16_t *src = (const uint16_t *) px;
      const bool vang = bol_vangen->value();
      for (int y = 0; y < h; y++) {
        uint8_t *dst = vang ? bol_opvang->value() + ((a->y1 + y) * 720 + a->x1) * 3
                            : bol_omzet->value() + y * w * 3;
        for (int x = 0; x < w; x++) {
          uint16_t c = *src++;
          dst[0] = r5[c & 0x1F];          // blauw
          dst[1] = g6[(c >> 5) & 0x3F];   // groen
          dst[2] = r5[c >> 11];           // rood
          dst += 3;
        }
      }
      if (!vang && !lvgl_main->is_paused())
        static_cast<display::Display *>(my_display)
            ->draw_pixels_at(a->x1, a->y1, w, h, bol_omzet->value(), display::COLOR_BITNESS_888, false);
      lv_display_flush_ready(disp);
    });
  }
  ESP_LOGI("bol", "PSRAM vrij %u KB, intern RAM vrij %u KB",
           (unsigned) (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024),
           (unsigned) (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
}
