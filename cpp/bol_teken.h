#pragma once
// ROBOBOOZ display-test (deeltjesbol): de draaiende bol en de overgang (uiteenspatten / terug)
// Wordt via esphome: includes: in main.cpp gezet, na de declaraties van alle
// onderdelen (ESPHome 2026.11 en nieuwer), dus de namen uit de yaml zijn hier bekend.
// Let op: hier vertaalt ESPHome id(...) niet. Schrijf dus wat ESPHome er in een
// lambda van maakt: een global als naam->value(), al het andere als naam.

// Eén beeld; aangeroepen door het interval van 16 ms.
// fase: 0 rust, 1 uiteenspatten, 2 LVGL-pagina's, 3 terug, 4 start heen, 5 start terug
inline void rb_bol_tekenen() {
  int fase = bol_fase->value();
  if (fase == 2) return;                // LVGL-pagina's: LVGL tekent
  if (fase == 0 && (lvgl_main->is_paused() || !display_backlight->current_values.is_on())) return;   // scherm uit
  if (!bol_beeld->value() || !bol_opvang->value()) {
    // geen beeldbuffers: geen animatie, maar wel gewoon naar de pagina
    if (fase == 4) { lvgl_main->show_page(bol_doel->value(), LV_SCREEN_LOAD_ANIM_NONE, 0); bol_fase->value() = 2; }
    else if (fase == 5) { lvgl_main->show_page(page_bol->index, LV_SCREEN_LOAD_ANIM_NONE, 0); bol_fase->value() = 0; }
    return;
  }

  // vaste maten uit de mockup
  constexpr float CX = 360.0f, CY = 340.0f, R = 230.0f;
  constexpr int X0 = 123, X1 = 597, Y0 = 103, Y1 = 577;   // vierkant rond de bol
  constexpr int W = X1 - X0, H = Y1 - Y0;                 // 474x474
  constexpr int MAXN = 1500;
  constexpr int RIJ = 720 * 3;
  constexpr int VLEKMAX = MAXN * 100 + 4000;               // gezette pixels (ook bij dikke puntjes)

  static float ux[MAXN], uy[MAXN], uz[MAXN], kans[MAXN];
  static int gebouwd = 0;
  static float hoek = 0.0f, t_tot = 0.0f;
  static uint32_t vorige_us = 0;
  // overgang: begin (a), eind (b), helderheid, kleur, grootte, vertraging
  static float ax[MAXN], ay[MAXN], bx[MAXN], by[MAXN], av[MAXN], vertr[MAXN];
  static uint8_t kb[MAXN], kg[MAXN], kr[MAXN], klas[MAXN];
  static uint32_t start_us = 0, ov_beelden = 0;
  static uint32_t rnd = 12345;
  // bol in rust: eigen blok + lijst van gezette pixels
  static uint8_t *d = nullptr;
  static uint32_t *vlek = nullptr;
  static int nvlek = -1;
  if (d == nullptr) {
    d = (uint8_t *) heap_caps_aligned_alloc(64, (W * H * 3 + 63) & ~63, MALLOC_CAP_SPIRAM);
    vlek = (uint32_t *) heap_caps_malloc(VLEKMAX * sizeof(uint32_t), MALLOC_CAP_SPIRAM);
    if (d == nullptr || vlek == nullptr) { ESP_LOGE("bol", "geheugen bol MISLUKT"); return; }
  }

  auto rnd01 = [&]() { rnd = rnd * 1664525u + 1013904223u; return (rnd >> 8) / 16777216.0f; };
  auto ease_out = [](float u) { u = u < 0.0f ? 0.0f : (u > 1.0f ? 1.0f : u); float k = 1.0f - u; return 1.0f - k * k * k; };

  int n = (int) n_deeltjes->state;
  if (n < 50) n = 50;
  if (n > MAXN) n = MAXN;
  if (fase == 1 || fase == 3) n = gebouwd;   // niet wisselen midden in een overgang
  if (n != gebouwd) {                   // gelijk verdeelde punten (Fibonacci-bol)
    const float ga = 3.14159265f * (3.0f - sqrtf(5.0f));
    for (int i = 0; i < n; i++) {
      float y = 1.0f - (i / (float) (n - 1)) * 2.0f;
      float r = sqrtf(1.0f - y * y);
      float t = ga * i;
      ux[i] = cosf(t) * r; uy[i] = y; uz[i] = sinf(t) * r;
      float h = sinf(i * 12.9898f) * 43758.5453f;   // vaste 'dobbelsteen' per puntje: groen of oranje
      kans[i] = h - floorf(h);
    }
    gebouwd = n;
  }

  // de bol draait altijd door (ook tijdens 'terug': puntjes vliegen naar de draaiende bol)
  uint32_t nu = micros();
  float dt = vorige_us ? (nu - vorige_us) / 1e6f : 0.0f;
  vorige_us = nu;
  if (dt > 0.1f) dt = 0.1f;
  t_tot += dt;
  // snelheid volgt de buitentemperatuur: -5° of kouder = 1%, 30° of warmer = 100% van 'Bol draaisnelheid'
  float tb = weer_t->state, pct = 0.35f;
  if (!std::isnan(tb)) { pct = 0.01f + (tb + 5.0f) / 35.0f * 0.99f; if (pct < 0.01f) pct = 0.01f; if (pct > 1.0f) pct = 1.0f; }
  hoek += n_snelheid->state * pct * 0.01745329f * dt;
  if (hoek > 6.2831853f) hoek -= 6.2831853f;
  const float knik = 0.35f + 0.06f * sinf(t_tot * 0.35f);
  const float ca = cosf(hoek), sa = sinf(hoek), ct = cosf(knik), st = sinf(knik);

  // positie op het scherm, z2 = -1 achter ... +1 voor
  auto proj = [&](int i, float &sx, float &sy, float &z2) {
    float x = ux[i] * ca + uz[i] * sa;
    float z = -ux[i] * sa + uz[i] * ca;
    sy = CY + (uy[i] * ct - z * st) * R;
    z2 = uy[i] * st + z * ct;
    sx = CX + x * R;
  };
  // helderheid 0,18 (achter) .. 1,0 (voor)
  auto helder = [](float z2) { float v = 0.18f + (z2 + 1.0f) * 0.41f; return v > 1.0f ? 1.0f : v; };
  auto klasse = [](float z2) -> uint8_t { return z2 < -0.3f ? 0 : (z2 < 0.45f ? 1 : 2); };
  // 'Bol puntgrootte': 1 = zoals altijd, 2..4 = rondje met straal klasse + (grootte - 1)
  int ext = (int) lroundf(n_punt->state) - 1;
  if (ext < 0 || ext > 3) ext = 0;
  // kleur van puntje i (b, g, r): wit, of oranje (net) / groen (zon) naar het zonaandeel
  const bool kleuren = sw_kleur->state && str_ok->value();
  const float zon = str_zon->value();
  auto kleur = [&](int i, uint8_t &b, uint8_t &g, uint8_t &r) {
    if (!kleuren) { b = g = r = 0xED; return; }
    if (kans[i] < zon) { r = 0x3D; g = 0xBE; b = 0x6A; }   // #3DBE6A zon / terug
    else { r = 0xF0; g = 0x8A; b = 0x2E; }                  // #F08A2E van het net
  };
  // afstand vanaf (px,py) in richting (dx,dy) tot 6 px van de rand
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

  // ---------------- start uiteenspatten
  // tijdens een overgang telt aanraken niet (anders raak je onzichtbare knoppen)
  auto aanraken = [](bool aan) { lv_indev_t *in = lv_indev_get_next(nullptr); if (in) lv_indev_enable(in, aan); };
  if (fase == 4) {
    { lv_indev_t *in = lv_indev_get_next(nullptr); if (in) lv_indev_wait_release(in); }
    aanraken(false);
    lvgl_main->show_page(bol_doel->value(), LV_SCREEN_LOAD_ANIM_NONE, 0);
    opvangen();
    const float tx = bol_tx->value(), ty = bol_ty->value();
    for (int i = 0; i < n; i++) {
      float sx, sy, z2;
      proj(i, sx, sy, z2);
      ax[i] = sx; ay[i] = sy; av[i] = helder(z2); klas[i] = klasse(z2);
      kleur(i, kb[i], kg[i], kr[i]);
      float dx = sx - tx, dy = sy - ty, afst = sqrtf(dx * dx + dy * dy);
      if (afst < 1.0f) { float h = rnd01() * 6.2831853f; dx = cosf(h); dy = sinf(h); afst = 1.0f; }
      else { dx /= afst; dy /= afst; }
      const float f = 0.45f + sqrtf(rnd01()) * 0.55f;   // verdeling uit de mockup
      const float te = tot_rand(sx, sy, dx, dy) * f;
      bx[i] = sx + dx * te; by[i] = sy + dy * te;
      vertr[i] = fminf(afst, 400.0f) / 400.0f * 0.15f; // dichtbij de vinger eerst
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
    if (off > 0) memset(F, 0, off * RIJ);
    if (off < 720) memcpy(F + off * RIJ, S, (720 - off) * RIJ);

    auto zet = [&](int x, int y, uint8_t b, uint8_t g, uint8_t r) {
      if ((unsigned) x >= 720u || (unsigned) y >= 720u) return;
      uint8_t *q = F + (y * 720 + x) * 3;
      if (q[0] < b) q[0] = b;
      if (q[1] < g) q[1] = g;
      if (q[2] < r) q[2] = r;
    };
    auto stip = [&](int x, int y, uint8_t b, uint8_t g, uint8_t r, uint8_t k) {
      if (ext > 0) {                    // dikkere bolletjes
        const int rd = k + ext;
        for (int dy = -rd; dy <= rd; dy++)
          for (int dx = -rd; dx <= rd; dx++)
            if (dx * dx + dy * dy <= rd * rd + rd / 2) zet(x + dx, y + dy, b, g, r);
        return;
      }
      zet(x, y, b, g, r);
      if (k == 1) { zet(x + 1, y, b, g, r); zet(x, y + 1, b, g, r); zet(x + 1, y + 1, b, g, r); }
      else if (k == 2) { zet(x - 1, y, b, g, r); zet(x + 1, y, b, g, r); zet(x, y - 1, b, g, r); zet(x, y + 1, b, g, r); }
    };

    if (fase == 1) {
      float vaag = t < 0.55f ? 1.0f : 1.0f - (t - 0.55f) / 0.45f;
      if (vaag < 0.0f) vaag = 0.0f;
      for (int i = 0; i < n; i++) {
        const float e = ease_out((t - vertr[i]) / 0.7f);
        const float f = av[i] * vaag;
        if (f > 0.0f)
          stip((int) (ax[i] + (bx[i] - ax[i]) * e), (int) (ay[i] + (by[i] - ay[i]) * e),
               (uint8_t) (kb[i] * f), (uint8_t) (kg[i] * f), (uint8_t) (kr[i] * f), klas[i]);
      }
      if (t < 0.6f) {                   // ring vanaf de vinger
        const float u = t / 0.6f, r = 20.0f + 180.0f * ease_out(u);
        const uint8_t g = (uint8_t) (237.0f * 0.45f * (1.0f - u));
        const int stappen = (int) (6.2831853f * r);
        const float tx = bol_tx->value(), ty = bol_ty->value();
        for (int k = 0; k < stappen; k++) {
          const float h = k * 6.2831853f / stappen;
          zet((int) (tx + cosf(h) * r), (int) (ty + sinf(h) * r), g, g, g);
        }
      }
    } else {
      float a = t / 0.35f;
      if (a > 1.0f) a = 1.0f;
      for (int i = 0; i < n; i++) {
        float sx, sy, z2;
        proj(i, sx, sy, z2);            // doel = de draaiende bol van nu
        const float e = ease_out((t - 0.15f - vertr[i]) / 0.75f);
        uint8_t b, g, r;
        kleur(i, b, g, r);
        const float f = helder(z2) * a;
        stip((int) (ax[i] + (sx - ax[i]) * e), (int) (ay[i] + (sy - ay[i]) * e),
             (uint8_t) (b * f), (uint8_t) (g * f), (uint8_t) (r * f), klasse(z2));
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
        // bol-pagina: alles behalve het vierkant van de bol (daar tekent de bol)
        lv_area_t b1 = {0, 0, 719, Y0 - 1}, b2 = {0, Y1, 719, 719};
        lv_area_t b3 = {0, Y0, X0 - 1, Y1 - 1}, b4 = {X1, Y0, 719, Y1 - 1};
        lv_obj_invalidate_area(scr, &b1); lv_obj_invalidate_area(scr, &b2);
        lv_obj_invalidate_area(scr, &b3); lv_obj_invalidate_area(scr, &b4);
        nvlek = -1;                     // bolblok helemaal opnieuw
        bol_fase->value() = 0;
      }
    }
    return;
  }

  // ---------------- bol in rust (directe route)
  uint32_t t0 = micros();
  if (nvlek < 0) { memset(d, 0, W * H * 3); nvlek = 0; }
  for (int k = 0; k < nvlek; k++) {     // alleen vorige puntjes wissen
    uint8_t *q = d + vlek[k]; q[0] = q[1] = q[2] = 0;
  }
  nvlek = 0;
  const int rij = W * 3;
  for (int i = 0; i < n; i++) {
    float sx, sy, z2;
    proj(i, sx, sy, z2);
    uint8_t cb, cg, cr;
    kleur(i, cb, cg, cr);
    const float f = helder(z2);
    const uint8_t b = (uint8_t) (cb * f), g = (uint8_t) (cg * f), r = (uint8_t) (cr * f);
    const int som = b + g + r;
    const uint32_t o = (uint32_t) (((int) sy - Y0) * W + ((int) sx - X0)) * 3;
    // lichtste wint; een pixel die van zwart naar iets gaat komt in de wislijst
    #define ZETC(off) do { uint8_t *q = d + (off); int oud = q[0] + q[1] + q[2]; if (oud < som) { \
        if (oud == 0) { if (nvlek >= VLEKMAX) break; vlek[nvlek++] = (off); } q[0] = b; q[1] = g; q[2] = r; } } while (0)
    if (ext > 0) {                      // 'Bol puntgrootte' 2..4: rondjes
      const int rd = klasse(z2) + ext;
      const int lx = (int) sx - X0, ly = (int) sy - Y0;
      for (int dy = -rd; dy <= rd; dy++)
        for (int dx = -rd; dx <= rd; dx++) {
          if (dx * dx + dy * dy > rd * rd + rd / 2) continue;
          const int px = lx + dx, py = ly + dy;
          if (px < 0 || py < 0 || px >= W || py >= H) continue;
          ZETC((uint32_t) (py * W + px) * 3);
        }
    } else switch (klasse(z2)) {
      case 0: ZETC(o); break;                                                  // achter: 1 pixel
      case 1: ZETC(o); ZETC(o + 3); ZETC(o + rij); ZETC(o + rij + 3); break;   // midden: 2x2
      default: ZETC(o); ZETC(o - 3); ZETC(o + 3); ZETC(o - rij); ZETC(o + rij); // voor: plusje
    }
    #undef ZETC
  }
  // ---- thermostaat-maantje: schuine baan om de bol
  //   rood + staartje = stookt (sneller), blauw = aan maar stookt niet, grijs = uit (kruipt)
  {
    static float maan = 0.0f;
    const int stand = cl_anim->value();
    maan += (stand == 2 ? 0.9f : (stand == 1 ? 0.45f : 0.12f)) * dt;
    if (maan > 6.2831853f) maan -= 6.2831853f;
    uint8_t mr, mg, mb;
    if (stand == 2) { mr = 0xF0; mg = 0x50; mb = 0x3C; }
    else if (stand == 1) { mr = 0x4C; mg = 0x8D; mb = 0xFF; }
    else { mr = 0x7A; mg = 0x7A; mb = 0x7E; }
    auto zetk = [&](int x, int y, float f) {
      int lx = x - X0, ly = y - Y0;
      if (lx < 0 || ly < 0 || lx >= W || ly >= H || f <= 0.0f) return;
      const uint32_t off = (uint32_t) (ly * W + lx) * 3;
      uint8_t *q = d + off;
      const uint8_t b = (uint8_t) (mb * f), g = (uint8_t) (mg * f), r = (uint8_t) (mr * f);
      const int oud = q[0] + q[1] + q[2];
      if (oud < b + g + r) { if (oud == 0) { if (nvlek >= VLEKMAX) return; vlek[nvlek++] = off; } q[0] = b; q[1] = g; q[2] = r; }
    };
    // staart van puntjes in dezelfde kleur, steeds kleiner en vager; bij stoken langer
    const int staart = stand == 2 ? 16 : 11;
    // 'Bol maan grootte' (50..300%): maantje en staartpuntjes groter of kleiner
    float mschaal = n_maan->state / 100.0f;
    if (!(mschaal >= 0.5f)) mschaal = 1.0f;
    if (mschaal > 3.0f) mschaal = 3.0f;
    for (int j = staart; j >= 0; j--) {
      const float a = maan - j * (stand == 2 ? 0.045f : 0.05f);
      const float z = sinf(a);                          // > 0 = voor de bol
      const float x = CX + cosf(a) * fminf(230.0f, 236.0f - 5.0f * mschaal);   // groot maantje: baan iets krapper (blijft in beeld)
      const float y = CY - 18.0f + z * 62.0f;
      const bool achter_bol = z < 0.0f && fabsf(x - CX) < R * 0.92f;
      float f = z >= 0.0f ? 1.0f : (achter_bol ? 0.12f : 0.4f);
      int rad;
      if (j == 0) rad = (int) lroundf(5.0f * mschaal);  // het maantje zelf
      else { f *= 0.8f * (1.0f - (float) j / (staart + 1)); rad = (int) lroundf((j < 4 ? 2.0f : 1.0f) * mschaal); }
      if (rad < 1) rad = 1;
      for (int dy = -rad; dy <= rad; dy++)
        for (int dx = -rad; dx <= rad; dx++)
          if (dx * dx + dy * dy <= rad * rad + rad / 2) zetk((int) x + dx, (int) y + dy, f);
    }
  }

  uint32_t t1 = micros();
  if (!lvgl_main->is_paused())
    static_cast<display::Display *>(my_display)
        ->draw_pixels_at(X0, Y0, W, H, d, display::COLOR_BITNESS_888, false);
  bol_teken_us_som->value() += t1 - t0;
  bol_scherm_us_som->value() += micros() - t1;
  bol_frames->value() += 1;
}
