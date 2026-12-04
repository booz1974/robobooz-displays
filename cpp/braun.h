#pragma once
// ROBOBOOZ display-test (retro Braun): kleine hulpjes voor de toetsen, navigatie en de hoes.
// Wordt via esphome: includes: in main.cpp gezet, na de declaraties van alle
// onderdelen (ESPHome 2026.11 en nieuwer), dus de namen uit de yaml zijn hier bekend.
// Let op: hier vertaalt ESPHome id(...) niet. Schrijf dus wat ESPHome er in een
// lambda van maakt: een global als naam->value(), al het andere als naam.

// ---- kleuren (zelfde als in de mockup)
constexpr uint32_t RB_CREME = 0xEBE7DF, RB_CREME_RAND = 0xC9C3B8, RB_INKT = 0x232323;
constexpr uint32_t RB_ORANJE = 0xF26A1B, RB_ORANJE_RAND = 0xC4520F, RB_ORANJE_INKT = 0x1A1A1A;
constexpr uint32_t RB_DONKER = 0x3B3D40, RB_DONKER_RAND = 0x2B2D2F, RB_DONKER_INKT = 0xE9E4DA;
constexpr uint32_t RB_LED_UIT = 0xB9B3A7, RB_LED_DONKER = 0x5A5D61, RB_LCD_TEKST = 0xF4F0E8;

// ---- toets in een stand zetten: 0 = crème, 1 = oranje (gekozen / aan), 2 = donker
inline void rb_knop(lv_obj_t *k, int soort) {
  if (k == nullptr) return;
  uint32_t bg = RB_CREME, rand = RB_CREME_RAND, inkt = RB_INKT;
  if (soort == 1) { bg = RB_ORANJE; rand = RB_ORANJE_RAND; inkt = RB_ORANJE_INKT; }
  else if (soort == 2) { bg = RB_DONKER; rand = RB_DONKER_RAND; inkt = RB_DONKER_INKT; }
  lv_obj_set_style_bg_color(k, lv_color_hex(bg), 0);
  lv_obj_set_style_border_color(k, lv_color_hex(rand), 0);
  lv_obj_set_style_text_color(k, lv_color_hex(inkt), 0);
}

// ---- ledje in een toets: aan = oranje, uit = grijs (op een oranje toets: licht)
inline void rb_led(lv_obj_t *led, bool aan, bool op_oranje = false) {
  if (led == nullptr) return;
  uint32_t c = aan ? RB_ORANJE : RB_LED_UIT;
  if (op_oranje) c = 0xFFE0CC;
  lv_obj_set_style_bg_color(led, lv_color_hex(c), 0);
}

// ---- na een paginawissel: dezelfde aanraking niet ook op de nieuwe pagina laten tellen
inline void rb_nav(const char *naar) {
  lv_indev_t *in = lv_indev_active();
  if (in) lv_indev_wait_release(in);
  ESP_LOGI("nav", "naar %s", naar);
}

// ---- draaiknop (volume, thermostaat): het witte streepje op de oranje knop
//      waarde 0..1 -> hoek -135..+135 graden; straal = afstand van het midden van de knop
inline void rb_knop_stip(lv_obj_t *stip, int straal, float waarde) {
  if (stip == nullptr || std::isnan(waarde)) return;
  if (waarde < 0.0f) waarde = 0.0f;
  if (waarde > 1.0f) waarde = 1.0f;
  lv_obj_t *knop = lv_obj_get_parent(stip);
  lv_obj_update_layout(knop);
  const float mx = lv_obj_get_content_width(knop) / 2.0f, my = lv_obj_get_content_height(knop) / 2.0f;
  const float h = (-135.0f + waarde * 270.0f - 90.0f) * 0.01745329f;
  const int w = lv_obj_get_width(stip), hh = lv_obj_get_height(stip);
  lv_obj_set_pos(stip, (int32_t) lroundf(mx + cosf(h) * straal - w / 2.0f), (int32_t) lroundf(my + sinf(h) * straal - hh / 2.0f));
}

// ---- hoes: één download van 250 px (Muziek) en daaruit zelf 156 px voor Thuis en 80 px voor
//      het rustscherm maken (gemiddelde van het blok bronpixels: geen kartels bij het verkleinen)
inline void rb_hoes_schaal(const lv_image_dsc_t *src, int D, uint16_t *buf, lv_image_dsc_t &dm, lv_obj_t *obj) {
  const int SW = src->header.w, SH = src->header.h;
  const int ss = src->header.stride ? src->header.stride / 2 : SW;
  const uint16_t *sp = (const uint16_t *) src->data;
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
      buf[y * D + x] = (uint16_t) (((r / n) << 11) | ((g / n) << 5) | (b / n));
    }
  }
  lv_image_set_src(obj, (const void *) nullptr);   // eerst los, zodat LVGL de nieuwe inhoud zeker tekent
  memset(&dm, 0, sizeof(dm));
  dm.header.magic = LV_IMAGE_HEADER_MAGIC;
  dm.header.cf = LV_COLOR_FORMAT_RGB565;
  dm.header.w = D; dm.header.h = D; dm.header.stride = D * 2;
  dm.data = (const uint8_t *) buf; dm.data_size = D * D * 2;
  lv_image_set_src(obj, &dm);
  lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
  lv_obj_invalidate(obj);
}

inline void rb_hoes_braun() {
  hoes_pogingen->value() = 0;
  const lv_image_dsc_t *src = hoes_groot->get_lv_image_dsc();
  if (src == nullptr || src->data == nullptr || src->header.cf != LV_COLOR_FORMAT_RGB565 || src->header.w < 8 || src->header.h < 8) return;
  static uint16_t *mid = (uint16_t *) heap_caps_malloc(156 * 156 * 2, MALLOC_CAP_SPIRAM);
  static uint16_t *klein = (uint16_t *) heap_caps_malloc(80 * 80 * 2, MALLOC_CAP_SPIRAM);
  static lv_image_dsc_t dm, dk;
  if (mid != nullptr) rb_hoes_schaal(src, 156, mid, dm, (lv_obj_t *) th_hoes_img);     // Thuis
  if (klein != nullptr) rb_hoes_schaal(src, 80, klein, dk, (lv_obj_t *) rs_hoes_img);  // rustscherm
}
