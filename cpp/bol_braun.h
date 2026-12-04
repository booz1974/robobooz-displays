#pragma once
// ROBOBOOZ display-test (retro Braun): de deeltjesbol als rustscherm, in Braun-stijl,
// met beweging op de muziek. Keuze tussen bol en rooster: 'Rustscherm' in HA.
// Wordt via esphome: includes: in main.cpp gezet, na de declaraties van alle
// onderdelen (ESPHome 2026.11 en nieuwer), dus de namen uit de yaml zijn hier bekend.
// Let op: hier vertaalt ESPHome id(...) niet. Schrijf dus wat ESPHome er in een
// lambda van maakt: een global als naam->value(), al het andere als naam.
//
// De bol: ~900 puntjes op een draaiende bol. De kleur volgt de zon: hoe groter het deel van
// de stroom dat nu van de zon komt, hoe meer puntjes groen; minder zon = steeds roder.
// Achter = vager, voor = helderder en groter. Langzaam loopt er een lichtband over de bol:
// de puntjes daarin lichten fel op.
// Speelt er muziek in de woonkamer, dan:
//   - draait de bol sneller,
//   - zwelt hij op elke tel even op (elke 4e tel sterker),
//   - loopt er op elke tel een felle band van boven naar beneden over de bol,
//   - golft het oppervlak zachtjes, alsof de bol meetrilt.
// Het display hoort de muziek niet zelf: het tempo is 'Rooster tempo' (BPM) in HA.
// Zoals de eerste bol: draait langzamer naarmate het buiten kouder is, en om de bol draait
// een maantje met een staart van stipjes: rood = de thermostaat stookt, blauw = aan maar
// stookt niet, grijs = uit.

// Eén beeld; aangeroepen door het interval van 16 ms (als 'Rustscherm' = Bol).
// fase: 0 rust, 1 uiteenspatten, 2 LVGL-pagina's, 3 terug, 4 start heen, 5 start terug
inline void rb_bol_braun_tekenen() {
  int fase = bol_fase->value();
  if (fase == 2) return;                // LVGL-pagina's: LVGL tekent
  if (fase == 0 && (lvgl_main->is_paused() || !display_backlight->current_values.is_on())) return;   // scherm uit
  if (!bol_beeld->value() || !bol_opvang->value()) {
    // geen beeldbuffers: geen animatie, maar wel gewoon naar de pagina
    if (fase == 4) { lvgl_main->show_page(bol_doel->value(), LV_SCREEN_LOAD_ANIM_NONE, 0); bol_fase->value() = 2; }
    else if (fase == 5) { lvgl_main->show_page(page_bol->index, LV_SCREEN_LOAD_ANIM_NONE, 0); bol_fase->value() = 0; }
    return;
  }

  // zelfde vierkant als het rooster: midden (360,300)
  constexpr float CX = 360.0f, CY = 300.0f, R = 212.0f, RING = 246.0f;
  constexpr int X0 = 106, Y0 = 46, W = 508, H = 508;
  constexpr int RIJ = 720 * 3;
  constexpr int MAXN = 1500;

  static float ux[MAXN], uy[MAXN], uz[MAXN], kans[MAXN];
  static int gebouwd = 0;
  static float hoek = 0.0f, t_tot = 0.0f, golf = 0.0f;
  static uint32_t vorige_us = 0;
  // overgang: begin (a), eind (b), kleur, grootte, vertraging
  static float ax[MAXN], ay[MAXN], bx[MAXN], by[MAXN], ar[MAXN], vertr[MAXN];
  static uint8_t kb[MAXN], kg[MAXN], kr[MAXN];
  static uint32_t start_us = 0, ov_beelden = 0;
  static uint32_t rnd = 12345;
  static uint8_t *d = nullptr, *achter = nullptr;   // blok van dit beeld en de vaste achtergrond

  auto rnd01 = [&]() { rnd = rnd * 1664525u + 1013904223u; return (rnd >> 8) / 16777216.0f; };
  auto ease_out = [](float u) { u = u < 0.0f ? 0.0f : (u > 1.0f ? 1.0f : u); float k = 1.0f - u; return 1.0f - k * k * k; };
  auto klem = [](float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); };

  if (d == nullptr) {
    d = (uint8_t *) heap_caps_aligned_alloc(64, (W * H * 3 + 63) & ~63, MALLOC_CAP_SPIRAM);
    achter = (uint8_t *) heap_caps_malloc(W * H * 3, MALLOC_CAP_SPIRAM);
    if (d == nullptr || achter == nullptr) { ESP_LOGE("bol", "geheugen bol MISLUKT"); d = nullptr; return; }
  }

  // ---- achtergrond: paginakleur met een dun ringetje om de bol; opnieuw bij een ander thema
  const bool licht = rb_licht_nu;       // cpp/thema.h
  static int achter_thema = -1;
  // paginakleur (b, g, r)
  const uint8_t PB = licht ? 0xEB : 0x2A, PG = licht ? 0xF0 : 0x28, PR = licht ? 0xF2 : 0x26;
  if (achter_thema != (int) licht) {
    achter_thema = (int) licht;
    const float RB = licht ? 0xC9 : 0x36, RG = licht ? 0xCD : 0x38, RR = licht ? 0xD0 : 0x3B;   // ringetje
    for (int y = 0; y < H; y++)
      for (int x = 0; x < W; x++) {
        const float dx = X0 + x + 0.5f - CX, dy = Y0 + y + 0.5f - CY;
        const float r = sqrtf(dx * dx + dy * dy);
        const float a = klem(1.0f - fabsf(r - RING) / 1.2f);
        uint8_t *q = achter + (y * W + x) * 3;
        q[0] = (uint8_t) (PB + (RB - PB) * a);
        q[1] = (uint8_t) (PG + (RG - PG) * a);
        q[2] = (uint8_t) (PR + (RR - PR) * a);
      }
    ESP_LOGI("bol", "achtergrond %s", licht ? "licht" : "donker");
  }

  // rondje met zachte rand in een buffer (b, g, r), mengen met dekking a
  auto rondje = [](uint8_t *buf, int bw, int bh, int ox, int oy, float x, float y, float rad,
                   uint8_t b, uint8_t g, uint8_t r, float a) {
    const int xa = (int) floorf(x - rad - 1), xb = (int) ceilf(x + rad + 1);
    const int ya = (int) floorf(y - rad - 1), yb = (int) ceilf(y + rad + 1);
    for (int py = ya; py <= yb; py++) {
      const int ly = py - oy;
      if (ly < 0 || ly >= bh) continue;
      for (int px = xa; px <= xb; px++) {
        const int lx = px - ox;
        if (lx < 0 || lx >= bw) continue;
        const float ddx = px + 0.5f - x, ddy = py + 0.5f - y;
        float c = rad + 0.5f - sqrtf(ddx * ddx + ddy * ddy);
        if (c <= 0.0f) continue;
        if (c > 1.0f) c = 1.0f;
        c *= a;
        uint8_t *q = buf + (ly * bw + lx) * 3;
        q[0] = (uint8_t) (q[0] + (b - q[0]) * c);
        q[1] = (uint8_t) (q[1] + (g - q[1]) * c);
        q[2] = (uint8_t) (q[2] + (r - q[2]) * c);
      }
    }
  };

  // ---- de puntjes (gelijk verdeeld: Fibonacci-bol)
  int n = (int) n_deeltjes->state;
  if (n < 200) n = 200;
  if (n > MAXN) n = MAXN;
  if (fase == 1 || fase == 3) n = gebouwd;   // niet wisselen midden in een overgang
  if (n != gebouwd) {
    const float gh = 3.14159265f * (3.0f - sqrtf(5.0f));
    for (int i = 0; i < n; i++) {
      float y = 1.0f - (i / (float) (n - 1)) * 2.0f;
      float r = sqrtf(1.0f - y * y);
      float t = gh * i;
      ux[i] = cosf(t) * r; uy[i] = y; uz[i] = sinf(t) * r;
      float h = sinf(i * 12.9898f) * 43758.5453f;   // vaste 'dobbelsteen' per puntje: zon of net
      kans[i] = h - floorf(h);
    }
    gebouwd = n;
    ESP_LOGI("bol", "%d puntjes", n);
  }

  // ---- tijd, maat en draaien
  uint32_t nu = micros();
  float dt = vorige_us ? (nu - vorige_us) / 1e6f : 0.0f;
  vorige_us = nu;
  if (dt > 0.1f) dt = 0.1f;
  t_tot += dt;

  const bool muziek = mz_speelt->value();
  static float tel = 0.0f, maat_sterk = 0.0f;
  float bpm = n_bpm->state;             // 'Rooster tempo' (BPM)
  if (!(bpm >= 40.0f)) bpm = 118.0f;
  tel += dt * bpm / 60.0f;
  if (tel > 4000.0f) tel -= 4000.0f;
  maat_sterk += ((muziek ? 1.0f : 0.0f) - maat_sterk) * fminf(1.0f, dt * 1.5f);   // zacht aan en uit
  const float tel_fase = tel - floorf(tel);                         // 0..1 binnen de tel
  const bool eerste = ((int) floorf(tel)) % 4 == 0;                 // elke 4e tel sterker
  const float klap = maat_sterk * (1.0f - tel_fase) * (1.0f - tel_fase) * (eerste ? 1.0f : 0.55f);

  float T = n_golf->state;              // 'Rooster golf' (s): tijd van één lichtband
  if (!(T >= 2.0f)) T = 7.0f;
  golf += dt / (T * (1.0f - 0.35f * maat_sterk));
  if (golf > 1000.0f) golf -= 1000.0f;

  // snelheid volgt de buitentemperatuur (zoals de eerste bol): -5° of kouder = 1%,
  // 30° of warmer = 100% van 'Bol draaisnelheid'; met muziek 80% sneller
  float snel = n_snelheid->state;       // 'Bol draaisnelheid' (graden per seconde bij 30°)
  if (!(snel >= 1.0f)) snel = 40.0f;
  float tb = weer_t->state, pct = 0.35f;
  if (!std::isnan(tb)) { pct = 0.01f + (tb + 5.0f) / 35.0f * 0.99f; if (pct < 0.01f) pct = 0.01f; if (pct > 1.0f) pct = 1.0f; }
  hoek += snel * pct * (1.0f + 0.8f * maat_sterk) * 0.01745329f * dt;
  if (hoek > 6.2831853f) hoek -= 6.2831853f;
  const float knik = 0.35f + 0.06f * sinf(t_tot * 0.35f);
  const float ca = cosf(hoek), sa = sinf(hoek), ct = cosf(knik), st = sinf(knik);
  const float Rnu = R * (1.0f + 0.055f * klap);   // opzwellen op de tel
  const float rimpel = 0.03f * maat_sterk;         // oppervlak golft mee met de muziek

  // positie op het scherm; z2 = -1 achter ... +1 voor
  auto proj = [&](int i, float &sx, float &sy, float &z2) {
    float x = ux[i] * ca + uz[i] * sa;
    float z = -ux[i] * sa + uz[i] * ca;
    float ry = uy[i] * ct - z * st;
    z2 = uy[i] * st + z * ct;
    float f = 1.0f;
    if (rimpel > 0.001f) f += rimpel * sinf(uy[i] * 9.0f - t_tot * 5.0f + ux[i] * 3.0f);
    sx = CX + x * Rnu * f;
    sy = CY + ry * Rnu * f;
  };

  // kleur en grootte van puntje i: neutraal, en in de lichtband(en) oranje of groen
  const bool kleuren = sw_kleur->state && str_ok->value();
  const float zon = str_zon->value();
  float pmaat = n_punt->state;          // 'Bol puntgrootte' (straal voor in px)
  if (!(pmaat >= 1.0f)) pmaat = 2.2f;
  // band 1: langzaam rond (rust); band 2: op elke tel van boven naar beneden (muziek)
  const float band1 = 1.2f - 2.4f * (golf - floorf(golf));
  const float band2 = -1.15f + 2.3f * tel_fase;
  const float band2_a = maat_sterk * (1.0f - tel_fase * 0.7f) * (eerste ? 1.0f : 0.7f);
  // Kleur volgt de zon: elk puntje gooit één keer een vaste 'dobbelsteen' (kans 0..1).
  // Is het aandeel zon in wat het huis nu gebruikt groter dan die kans, dan is het puntje
  // groen, anders rood. Meer zon = steeds meer groene puntjes, minder zon = steeds roder.
  // 'Rooster kleurt mee met stroom' uit (of geen P1-meter): crème (licht thema: grafiet).
  auto kleur = [&](int i, float sy, float z2, uint8_t &b, uint8_t &g, uint8_t &r, float &rad) {
    const float diep = (z2 + 1.0f) * 0.5f;                          // 0 achter .. 1 voor
    float Nb, Ng, Nr;
    const bool groen = kans[i] < zon;
    if (!kleuren) { Nb = licht ? 0x40 : 0xDF; Ng = licht ? 0x3D : 0xE6; Nr = licht ? 0x3B : 0xEB; }
    else if (groen) { Nb = licht ? 0x4E : 0x6A; Ng = licht ? 0x9E : 0xBE; Nr = licht ? 0x2C : 0x3D; }   // #3DBE6A
    else { Nb = licht ? 0x2C : 0x3E; Ng = licht ? 0x34 : 0x4A; Nr = licht ? 0xC8 : 0xE4; }              // #E44A3E
    // achter vager (naar de paginakleur toe)
    const float zicht = 0.22f + 0.78f * diep;
    float fb = PB + (Nb - PB) * zicht, fg = PG + (Ng - PG) * zicht, fr = PR + (Nr - PR) * zicht;
    rad = pmaat * (0.45f + 0.55f * diep);
    // lichtbanden: gemeten in schermhoogte (-1 boven .. +1 onder), alleen de voorkant licht echt op
    const float ny = (sy - CY) / Rnu;
    float k = 0.0f;
    { const float x = (ny - band1) / 0.16f; k = fmaxf(k, 0.85f * expf(-x * x)); }
    if (band2_a > 0.01f) { const float x = (ny - band2) / 0.12f; k = fmaxf(k, band2_a * expf(-x * x)); }
    k *= 0.35f + 0.65f * diep;
    if (k > 0.01f) {
      // in de band: neutraal wordt oranje; groen en rood worden fel (lichter van kleur)
      float Ab, Ag, Ar;
      if (!kleuren) { Ab = 0x1B; Ag = 0x6A; Ar = 0xF2; }
      else if (groen) { Ab = 0x9A; Ag = 0xF2; Ar = 0x7A; }
      else { Ab = 0x5A; Ag = 0x7A; Ar = 0xFF; }
      fb += (Ab - fb) * k; fg += (Ag - fg) * k; fr += (Ar - fr) * k;
      rad *= 1.0f + 0.45f * k;
    }
    rad *= 1.0f + 0.25f * klap * diep;                              // puntjes kloppen mee
    b = (uint8_t) fb; g = (uint8_t) fg; r = (uint8_t) fr;
  };

  // afstand vanaf (px,py) in richting (dx,dy) tot 6 px van de rand van het scherm
  auto tot_rand = [](float px, float py, float dx, float dy) {
    float te = 1e9f;
    if (dx > 0.001f) te = fminf(te, (713.0f - px) / dx); else if (dx < -0.001f) te = fminf(te, (6.0f - px) / dx);
    if (dy > 0.001f) te = fminf(te, (713.0f - py) / dy); else if (dy < -0.001f) te = fminf(te, (6.0f - py) / dy);
    return te < 0.0f ? 0.0f : te;
  };

  lv_display_t *disp = lv_display_get_default();
  // LVGL telt aan/uit op (teller); zet hem precies op aan (1) of uit (0)
  auto teken = [&](bool aan) {
    for (int i = 0; i < 16 && lv_display_is_invalidation_enabled(disp) != aan; i++)
      lv_display_enable_invalidation(disp, aan);
  };
  // huidige LVGL-pagina één keer opvangen (24-bit) zonder hem te laten zien
  auto opvangen = [&]() {
    uint32_t tv = micros();
    teken(true);
    lv_obj_invalidate(lv_screen_active());
    bol_vangen->value() = true;
    lv_refr_now(disp);
    bol_vangen->value() = false;
    teken(false);                   // LVGL tekent even niets
    ESP_LOGI("bol", "pagina opgevangen in %u ms", (unsigned) ((micros() - tv) / 1000));
  };
  // tijdens een overgang telt aanraken niet (anders raak je onzichtbare knoppen)
  auto aanraken = [](bool aan) { lv_indev_t *in = lv_indev_get_next(nullptr); if (in) lv_indev_enable(in, aan); };

  // ---------------- start uiteenspatten (vanaf de vinger)
  if (fase == 4) {
    { lv_indev_t *in = lv_indev_get_next(nullptr); if (in) lv_indev_wait_release(in); }
    aanraken(false);
    lvgl_main->show_page(bol_doel->value(), LV_SCREEN_LOAD_ANIM_NONE, 0);
    opvangen();
    const float tx = bol_tx->value(), ty = bol_ty->value();
    for (int i = 0; i < n; i++) {
      float sx, sy, z2;
      proj(i, sx, sy, z2);
      kleur(i, sy, z2, kb[i], kg[i], kr[i], ar[i]);
      ax[i] = sx; ay[i] = sy;
      float dx = sx - tx, dy = sy - ty, afst = sqrtf(dx * dx + dy * dy);
      if (afst < 1.0f) { float h = rnd01() * 6.2831853f; dx = cosf(h); dy = sinf(h); afst = 1.0f; }
      else { dx /= afst; dy /= afst; }
      const float te = tot_rand(sx, sy, dx, dy) * (0.45f + sqrtf(rnd01()) * 0.55f);
      bx[i] = sx + dx * te; by[i] = sy + dy * te;
      vertr[i] = fminf(afst, 400.0f) / 400.0f * 0.15f;   // dichtbij de vinger eerst
    }
    start_us = micros(); ov_beelden = 0;
    fase = 1; bol_fase->value() = 1;
  }
  // ---------------- start terug naar de bol
  else if (fase == 5) {
    aanraken(false);
    opvangen();                         // de pagina zoals hij nu is
    lvgl_main->show_page(page_bol->index, LV_SCREEN_LOAD_ANIM_NONE, 0);
    for (int i = 0; i < n; i++) {
      float h = rnd01() * 6.2831853f, dx = cosf(h), dy = sinf(h);
      const float te = tot_rand(CX, CY, dx, dy) * (0.45f + sqrtf(rnd01()) * 0.55f);
      ax[i] = CX + dx * te; ay[i] = CY + dy * te;
      vertr[i] = rnd01() * 0.12f;
    }
    start_us = micros(); ov_beelden = 0;
    fase = 3; bol_fase->value() = 3;
  }

  // ---------------- overgang: opgevangen pagina + puntjes, heel scherm
  if (fase == 1 || fase == 3) {
    const float echt = (micros() - start_us) / 1e6f;   // seconden
    float duur = n_overgang->state;
    if (!(duur >= 0.3f)) duur = 2.0f;
    const float t = echt / duur;      // 0..1 over de hele overgang
    uint8_t *F = bol_beeld->value();
    const uint8_t *S = bol_opvang->value();

    int off;                            // pagina schuift van onderen in / zakt weg
    if (fase == 1) off = (int) ((1.0f - ease_out((t - 0.2f) / 0.65f)) * 720.0f);
    else { float u = t / 0.6f; u = u < 0.0f ? 0.0f : (u > 1.0f ? 1.0f : u); off = (int) (u * u * u * 720.0f); }
    if (off < 0) off = 0;
    if (off > 720) off = 720;
    if (off > 0) {                      // boven de pagina: de kleur van de pagina (geen zwart gat)
      for (int y = 0; y < off; y++) {
        uint8_t *q = F + y * RIJ;
        for (int x = 0; x < 720; x++) { q[0] = PB; q[1] = PG; q[2] = PR; q += 3; }
      }
    }
    if (off < 720) memcpy(F + off * RIJ, S, (720 - off) * RIJ);

    if (fase == 1) {
      float vaag = t < 0.55f ? 1.0f : 1.0f - (t - 0.55f) / 0.45f;
      if (vaag < 0.0f) vaag = 0.0f;
      if (vaag > 0.0f)
        for (int i = 0; i < n; i++) {
          const float e = ease_out((t - vertr[i]) / 0.7f);
          rondje(F, 720, 720, 0, 0, ax[i] + (bx[i] - ax[i]) * e, ay[i] + (by[i] - ay[i]) * e,
                 ar[i] * (1.0f - 0.3f * e), kb[i], kg[i], kr[i], vaag);
        }
    } else {
      float a = t / 0.35f;
      if (a > 1.0f) a = 1.0f;
      for (int i = 0; i < n; i++) {
        float sx, sy, z2, rad;
        proj(i, sx, sy, z2);            // doel = de draaiende bol van nu
        uint8_t b, g, r;
        kleur(i, sy, z2, b, g, r, rad);
        const float e = ease_out((t - 0.15f - vertr[i]) / 0.75f);
        rondje(F, 720, 720, 0, 0, ax[i] + (sx - ax[i]) * e, ay[i] + (sy - ay[i]) * e, rad, b, g, r, a);
      }
    }

    if (!lvgl_main->is_paused())
      static_cast<display::Display *>(my_display)
          ->draw_pixels_at(0, 0, 720, 720, F, display::COLOR_BITNESS_888, false);
    ov_beelden++;

    if (t >= 1.0f) {
      ESP_LOGI("bol", "%s: %u beelden in %.0f ms (%.0f fps)", fase == 1 ? "uiteenspatten" : "terug",
               (unsigned) ov_beelden, echt * 1000.0f, ov_beelden / echt);
      teken(true);
      aanraken(true);
      lv_obj_t *scr = lv_screen_active();
      if (fase == 1) {
        lv_obj_invalidate(scr);         // de pagina: zelfde beeld, nu door LVGL
        bol_fase->value() = 2;
      } else {
        // rustpagina: alles behalve het vierkant van de bol (daar tekent de bol)
        lv_area_t b1 = {0, 0, 719, Y0 - 1}, b2 = {0, Y0 + H, 719, 719};
        lv_area_t b3 = {0, Y0, X0 - 1, Y0 + H - 1}, b4 = {X0 + W, Y0, 719, Y0 + H - 1};
        lv_obj_invalidate_area(scr, &b1); lv_obj_invalidate_area(scr, &b2);
        lv_obj_invalidate_area(scr, &b3); lv_obj_invalidate_area(scr, &b4);
        bol_fase->value() = 0;
      }
    }
    return;
  }

  // ---------------- bol in rust (directe route, alleen het vierkant van de bol)
  uint32_t t0 = micros();
  memcpy(d, achter, W * H * 3);

  // ---- thermostaat-maantje: schuine baan om de bol, met een staart van stipjes
  //   rood + langere staart = stookt (sneller), blauw = aan maar stookt niet, grijs = uit (kruipt)
  static float maan = 0.0f;
  const bool stookt = cl_actie->state == "heating";
  const bool cv_aan = !cl_mode->state.empty() && cl_mode->state != "off" &&
                      cl_mode->state != "unknown" && cl_mode->state != "unavailable";
  const int stand = stookt ? 2 : (cv_aan ? 1 : 0);
  maan += (stand == 2 ? 0.9f : (stand == 1 ? 0.45f : 0.12f)) * dt;
  if (maan > 6.2831853f) maan -= 6.2831853f;
  uint8_t mr, mg, mb;
  if (stand == 2) { mr = 0xF0; mg = 0x50; mb = 0x3C; }
  else if (stand == 1) { mr = 0x4C; mg = 0x8D; mb = 0xFF; }
  else if (licht) { mr = 0x8C; mg = 0x8A; mb = 0x86; }
  else { mr = 0x7A; mg = 0x7A; mb = 0x7E; }
  // 'Bol maan grootte' (50..300%): maantje en staartpuntjes groter of kleiner
  float mschaal = n_maan->state / 100.0f;
  if (!(mschaal >= 0.5f)) mschaal = 1.0f;
  if (mschaal > 3.0f) mschaal = 3.0f;
  const int staart = stand == 2 ? 16 : 11;
  // achter = true: alleen de stukjes achter de bol (die tekenen we vóór de puntjes)
  auto maantje = [&](bool achter_kant) {
    for (int j = staart; j >= 0; j--) {
      const float a = maan - j * (stand == 2 ? 0.045f : 0.05f);
      const float z = sinf(a);                          // > 0 = voor de bol
      if ((z < 0.0f) != achter_kant) continue;
      const float x = CX + cosf(a) * (RING - 14.0f - 4.0f * mschaal);
      const float y = CY - 18.0f + z * 62.0f;
      const bool achter_bol = z < 0.0f && fabsf(x - CX) < Rnu * 0.92f;
      float f = z >= 0.0f ? 1.0f : (achter_bol ? 0.25f : 0.5f);
      float rad;
      if (j == 0) rad = 5.0f * mschaal;                 // het maantje zelf
      else { f *= 0.85f * (1.0f - (float) j / (staart + 1)); rad = (j < 4 ? 2.0f : 1.3f) * mschaal; }
      rondje(d, W, H, X0, Y0, x, y, rad, mb, mg, mr, f);
    }
  };
  maantje(true);

  // eerst de achterkant, dan de voorkant (zo liggen de voorste puntjes er bovenop)
  for (int pas = 0; pas < 2; pas++)
    for (int i = 0; i < n; i++) {
      float sx, sy, z2;
      proj(i, sx, sy, z2);
      if ((z2 >= 0.0f) != (pas == 1)) continue;
      uint8_t b, g, r;
      float rad;
      kleur(i, sy, z2, b, g, r, rad);
      rondje(d, W, H, X0, Y0, sx, sy, rad, b, g, r, 1.0f);
    }
  maantje(false);                       // het deel van de baan vóór de bol
  uint32_t t1 = micros();
  if (!lvgl_main->is_paused())
    static_cast<display::Display *>(my_display)
        ->draw_pixels_at(X0, Y0, W, H, d, display::COLOR_BITNESS_888, false);
  bol_teken_us_som->value() += t1 - t0;
  bol_scherm_us_som->value() += micros() - t1;
  bol_frames->value() += 1;
}
