#pragma once
// ROBOBOOZ display-test (retro Braun): licht en donker thema.
// Wordt via esphome: includes: in main.cpp gezet, na de declaraties van alle
// onderdelen (ESPHome 2026.11 en nieuwer), dus de namen uit de yaml zijn hier bekend.
// Let op: hier vertaalt ESPHome id(...) niet. Schrijf dus wat ESPHome er in een
// lambda van maakt: een global als naam->value(), al het andere als naam.
//
// Hoe het werkt: de yaml is in de donkere kleuren geschreven. Bij 'licht' wisselen we:
//   - de gedeelde stijlen (paneel, labels, de ring van de draaiknoppen, schuif-sporen);
//   - bij elk object op elke pagina de eigen kleuren die in de tabellen hieronder staan
//     (pagina, tekst op panelen, scheidingslijnen, hoes-vakjes, knop-randen).
// Niet gewisseld: alles in een LCD-venster (blijft donkerblauw, zoals een echt Braun-display)
// en alles in een toets (crème / oranje / donker blijven hetzelfde). Terug naar donker gaat
// met dezelfde tabellen andersom. Het rooster (rustscherm) leest rb_licht_nu zelf.

struct RbKleur { uint32_t donker, licht; };

// eigen tekstkleuren op pagina's en panelen
static const RbKleur RB_TH_TEKST[] = {
  {0xF4F0E8, 0x232323},   // standaardtekst (pagina, panelen)
  {0xE8E4DC, 0x4A463F},   // artiest, statusregel thermostaat
  {0xE6E1D8, 0x55514A},   // koppen boven panelen
  {0xC9C4BA, 0x6B665D},   // hulpteksten
  {0xE9E4DA, 0x2B2B2B},   // rustscherm: labels bovenin
  {0xC4BFB5, 0x5F5B54},   // 'favorieten worden opgehaald'
  {0x55585C, 0x9A958B},   // muzieknoot in een leeg hoes-vakje
};
// eigen achtergrondkleuren
static const RbKleur RB_TH_BG[] = {
  {0x26282A, 0xF2F0EB},   // pagina
  {0x34373A, 0xCFCAC0},   // scheidingslijn
  {0x2E3033, 0xD6D2CA},   // leeg hoes-vakje
};
// eigen randkleuren
static const RbKleur RB_TH_RAND[] = {
  {0x2E3033, 0xCFCAC0},   // rand om de oranje draaiknoppen
};

constexpr uint32_t RB_PANEEL_D = 0x1F2123, RB_PANEEL_L = 0xE4E1DA;
constexpr uint32_t RB_PANEELRAND_D = 0x151617, RB_PANEELRAND_L = 0xCFCAC0;
constexpr uint32_t RB_LBL_D = 0xE6E1D8, RB_LBL_L = 0x55514A;
constexpr uint32_t RB_RING_D = 0x4A4D51, RB_RING_L = 0xC9C4BA;     // draaiknop-ring
constexpr uint32_t RB_SPOOR_D = 0x121314, RB_SPOOR_L = 0xC9C4BA;   // schuif-spoor
constexpr uint32_t RB_LCD_BG = 0x1C2B3B;

inline bool rb_licht_nu = false;   // het thema dat nu op het scherm staat
inline int rb_thema_gezet = -1;     // -1 = nog nooit gezet

inline uint32_t rb_kleur_hex(lv_color_t c) { return ((uint32_t) c.red << 16) | ((uint32_t) c.green << 8) | c.blue; }

// kleur c volgens de tabel naar het gevraagde thema (anders onveranderd)
inline bool rb_th_wissel(uint32_t c, const RbKleur *t, size_t n, bool licht, uint32_t &uit) {
  for (size_t i = 0; i < n; i++) {
    if (licht && c == t[i].donker) { uit = t[i].licht; return true; }
    if (!licht && c == t[i].licht) { uit = t[i].donker; return true; }
  }
  return false;
}

// ligt dit object in een LCD-venster of in een toets? (dan blijven de kleuren)
inline bool rb_th_overslaan(lv_obj_t *o) {
  for (lv_obj_t *a = o; a != nullptr; a = lv_obj_get_parent(a)) {
    const uint32_t bg = rb_kleur_hex(lv_obj_get_style_bg_color(a, LV_PART_MAIN));
    const bool dekt = lv_obj_get_style_bg_opa(a, LV_PART_MAIN) >= LV_OPA_50;
    if (dekt && bg == RB_LCD_BG) return true;
    if (lv_obj_check_type(a, &lv_button_class) && dekt && bg != RB_PANEEL_D && bg != RB_PANEEL_L) return true;
  }
  return false;
}

inline void rb_th_eigen(lv_obj_t *o, lv_style_prop_t prop, const RbKleur *t, size_t n, bool licht) {
  lv_style_value_t v;
  if (lv_obj_get_local_style_prop(o, prop, &v, LV_PART_MAIN | LV_STATE_DEFAULT) != LV_RESULT_OK) return;
  uint32_t nieuw;
  if (rb_th_wissel(rb_kleur_hex(v.color), t, n, licht, nieuw)) {
    v.color = lv_color_hex(nieuw);
    lv_obj_set_local_style_prop(o, prop, v, LV_PART_MAIN | LV_STATE_DEFAULT);
  }
}

inline void rb_th_boom(lv_obj_t *o, bool licht) {
  // LCD-venster: tekst altijd licht (anders erft hij in het lichte thema de donkere paginatekst)
  if (lv_obj_get_style_bg_opa(o, LV_PART_MAIN) >= LV_OPA_50 && rb_kleur_hex(lv_obj_get_style_bg_color(o, LV_PART_MAIN)) == RB_LCD_BG)
    lv_obj_set_style_text_color(o, lv_color_hex(0xF4F0E8), LV_PART_MAIN);
  if (!rb_th_overslaan(o)) {
    rb_th_eigen(o, LV_STYLE_TEXT_COLOR, RB_TH_TEKST, sizeof(RB_TH_TEKST) / sizeof(RB_TH_TEKST[0]), licht);
    rb_th_eigen(o, LV_STYLE_BG_COLOR, RB_TH_BG, sizeof(RB_TH_BG) / sizeof(RB_TH_BG[0]), licht);
    rb_th_eigen(o, LV_STYLE_BORDER_COLOR, RB_TH_RAND, sizeof(RB_TH_RAND) / sizeof(RB_TH_RAND[0]), licht);
  }
  const uint32_t n = lv_obj_get_child_count(o);
  for (uint32_t i = 0; i < n; i++) rb_th_boom(lv_obj_get_child(o, i), licht);
}

// thema zetten op alle pagina's (doet niets als het al zo staat)
inline void rb_thema(bool licht, lv_obj_t *const *paginas, int n) {
  if (rb_thema_gezet == (int) licht) return;
  if (lv_display_get_default() == nullptr) return;
  for (int i = 0; i < n; i++) if (paginas[i] == nullptr) return;
  const uint32_t t0 = millis();
  // gedeelde stijlen
  lv_style_set_bg_color(st_pnl, lv_color_hex(licht ? RB_PANEEL_L : RB_PANEEL_D));
  lv_style_set_border_color(st_pnl, lv_color_hex(licht ? RB_PANEELRAND_L : RB_PANEELRAND_D));
  lv_style_set_text_color(st_lbl, lv_color_hex(licht ? RB_LBL_L : RB_LBL_D));
  lv_style_set_arc_color(_lv_theme_style_arc_main_default, lv_color_hex(licht ? RB_RING_L : RB_RING_D));
  lv_style_set_bg_color(_lv_theme_style_slider_main_default, lv_color_hex(licht ? RB_SPOOR_L : RB_SPOOR_D));
  lv_obj_report_style_change(nullptr);   // alle objecten die deze stijlen gebruiken opnieuw
  // eigen kleuren per object
  for (int i = 0; i < n; i++) rb_th_boom(paginas[i], licht);
  rb_licht_nu = licht;
  rb_thema_gezet = (int) licht;
  lv_obj_invalidate(lv_screen_active());
  ESP_LOGI("thema", "%s (%u ms)", licht ? "licht" : "donker", (unsigned) (millis() - t0));
}
