#pragma once
// ROBOBOOZ display-test (retro Braun): het luidsprekerrooster (rustscherm) en de overgang
// (de gaatjes spatten uiteen bij aanraken / vliegen terug in het rooster).
// Wordt via esphome: includes: in main.cpp gezet, na de declaraties van alle
// onderdelen (ESPHome 2026.11 en nieuwer), dus de namen uit de yaml zijn hier bekend.
// Let op: hier vertaalt ESPHome id(...) niet. Schrijf dus wat ESPHome er in een
// lambda van maakt: een global als naam->value(), al het andere als naam.
//
// Het rooster: een ronde plaat met ~580 gaatjes. Door de gaatjes loopt langzaam een
// spiraalgolf: een gaatje licht oranje op (of groen: dat deel van de stroom komt van de
// zon), zwelt even op en dooft via bruin weer uit. Het knopje in het midden ademt mee.
// Speelt er muziek in de woonkamer, dan gaat de golf sneller en klopt het rooster op de maat:
// op elke tel loopt een ring van het midden naar buiten (elke 4e tel sterker) en het knopje
// pulseert. Het display hoort de muziek niet zelf: het tempo is 'Rooster tempo' (BPM) in HA.

// Eén beeld; aangeroepen door het interval van 16 ms.
// fase: 0 rust, 1 uiteenspatten, 2 LVGL-pagina's, 3 terug, 4 start heen, 5 start terug
inline void rb_rooster_tekenen() {
  int fase = bol_fase->value();
  if (fase == 2) return;                // LVGL-pagina's: LVGL tekent
  if (fase == 0 && (lvgl_main->is_paused() || !display_backlight->current_values.is_on())) return;   // scherm uit
  if (!bol_beeld->value() || !bol_opvang->value()) {
    // geen beeldbuffers: geen animatie, maar wel gewoon naar de pagina
    if (fase == 4) { lvgl_main->show_page(bol_doel->value(), LV_SCREEN_LOAD_ANIM_NONE, 0); bol_fase->value() = 2; }
    else if (fase == 5) { lvgl_main->show_page(page_bol->index, LV_SCREEN_LOAD_ANIM_NONE, 0); bol_fase->value() = 0; }
    return;
  }

  // vaste maten (zie de mockup): plaat rond (360,340), straal 244, ring tot 253
  constexpr float CX = 360.0f, CY = 340.0f;
  constexpr float PLAAT = 244.0f, RING = 252.0f, RAND = 253.5f;
  constexpr int X0 = 106, Y0 = 86, W = 508, H = 508;        // vierkant rond het rooster
  constexpr int RIJ = 720 * 3;
  constexpr int MAXN = 700;
  constexpr float STAP = 17.0f, GAT_MAX = 232.0f, GAT_MIN = 26.0f;

  static float gx[MAXN], gy[MAXN], gd[MAXN], ga[MAXN], kans[MAXN];
  static uint8_t cb[MAXN], cg[MAXN], cr[MAXN];   // kleur van elk gaatje in het laatste beeld
  static float cs[MAXN];                         // grootte-factor in het laatste beeld
  static int n = 0;
  static float t_tot = 0.0f, golf = 0.0f;
  static uint32_t vorige_us = 0;
  static float ax[MAXN], ay[MAXN], bx[MAXN], by[MAXN], vertr[MAXN];
  static uint32_t start_us = 0, ov_beelden = 0;
  static uint32_t rnd = 12345;
  static uint8_t *d = nullptr, *achter = nullptr;   // blok van dit beeld en de vaste achtergrond

  auto rnd01 = [&]() { rnd = rnd * 1664525u + 1013904223u; return (rnd >> 8) / 16777216.0f; };
  auto ease_out = [](float u) { u = u < 0.0f ? 0.0f : (u > 1.0f ? 1.0f : u); float k = 1.0f - u; return 1.0f - k * k * k; };
  auto klem = [](float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); };

  // ---- eenmalig: de gaatjes; de achtergrond (pagina, plaat, ring) opnieuw bij een ander thema
  static int achter_thema = -1;
  if (d == nullptr) {
    d = (uint8_t *) heap_caps_aligned_alloc(64, (W * H * 3 + 63) & ~63, MALLOC_CAP_SPIRAM);
    achter = (uint8_t *) heap_caps_malloc(W * H * 3, MALLOC_CAP_SPIRAM);
    if (d == nullptr || achter == nullptr) { ESP_LOGE("rooster", "geheugen rooster MISLUKT"); d = nullptr; return; }
    for (float y = -GAT_MAX; y <= GAT_MAX; y += STAP)
      for (float x = -GAT_MAX; x <= GAT_MAX; x += STAP) {
        const float r = sqrtf(x * x + y * y);
        if (r > GAT_MAX || r < GAT_MIN || n >= MAXN) continue;
        gx[n] = CX + x; gy[n] = CY + y;
        gd[n] = r / GAT_MAX;
        ga[n] = (atan2f(y, x) + 3.14159265f) / 6.2831853f;
        float h = sinf(n * 12.9898f) * 43758.5453f;   // vaste 'dobbelsteen' per gaatje: zon of net
        kans[n] = h - floorf(h);
        cs[n] = 1.0f; cb[n] = 0x40; cg[n] = 0x3D; cr[n] = 0x3B;
        n++;
      }
    ESP_LOGI("rooster", "%d gaatjes", n);
  }
  const bool licht = rb_licht_nu;   // cpp/thema.h
  if (achter_thema != (int) licht) {
    achter_thema = (int) licht;
    // donker: pagina 0x26282A, plaat 0x1E2022, ring 0x2E3033, randje 0x18191A
    // licht:  pagina 0xF2F0EB, plaat 0xDCD8CF, ring 0xD0CBC1, randje 0xBDB8AE
    const float P[3] = {licht ? 0xF2 : 0x26, licht ? 0xF0 : 0x28, licht ? 0xEB : 0x2A};
    const float L[3] = {licht ? 0xDC : 0x1E, licht ? 0xD8 : 0x20, licht ? 0xCF : 0x22};
    const float R[3] = {licht ? 0xD0 : 0x2E, licht ? 0xCB : 0x30, licht ? 0xC1 : 0x33};
    const float Q[3] = {licht ? 0xBD : 0x18, licht ? 0xB8 : 0x19, licht ? 0xAE : 0x1A};
    for (int y = 0; y < H; y++)
      for (int x = 0; x < W; x++) {
        const float dx = X0 + x + 0.5f - CX, dy = Y0 + y + 0.5f - CY;
        const float r = sqrtf(dx * dx + dy * dy);
        float Rr = P[0], Gg = P[1], Bb = P[2];
        auto meng = [&](float r2, float g2, float b2, float a) { Rr += (r2 - Rr) * a; Gg += (g2 - Gg) * a; Bb += (b2 - Bb) * a; };
        meng(Q[0], Q[1], Q[2], klem(RAND + 0.5f - r));
        meng(R[0], R[1], R[2], klem(RING + 0.5f - r));
        const float binnen = klem(PLAAT + 0.5f - r);
        if (binnen > 0.0f) {
          const float rand = klem(1.0f - (PLAAT - r) / 16.0f);               // 0 midden .. 1 rand
          const float schaduw = 1.0f - rand * (licht ? 0.12f : 0.35f + 0.25f * klem(-dy / PLAAT));
          meng(L[0] * schaduw, L[1] * schaduw, L[2] * schaduw, binnen);
        }
        uint8_t *q = achter + (y * W + x) * 3;
        q[0] = (uint8_t) Bb; q[1] = (uint8_t) Gg; q[2] = (uint8_t) Rr;
      }
    ESP_LOGI("rooster", "achtergrond %s", licht ? "licht" : "donker");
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

  // ---- tijd en golf
  uint32_t nu = micros();
  float dt = vorige_us ? (nu - vorige_us) / 1e6f : 0.0f;
  vorige_us = nu;
  if (dt > 0.1f) dt = 0.1f;
  t_tot += dt;
  float T = n_golf->state;                  // 'Rooster golf' (s): tijd van één golf
  if (!(T >= 2.0f)) T = 7.0f;
  const bool muziek = mz_speelt->value();
  if (muziek) T *= 0.65f;                   // muziek: de golf gaat sneller
  golf += dt / T;
  if (golf > 1000.0f) golf -= 1000.0f;

  // maat: tellen op 'Rooster tempo' (BPM); bij muziek zachtjes aan, zonder muziek uitfaden
  static float tel = 0.0f, maat_sterk = 0.0f;
  float bpm = n_bpm->state;                 // als de microfoon geen maat hoort
  if (!(bpm >= 40.0f)) bpm = 118.0f;
  rb_beat_tel(dt, tel, bpm, sw_beat->state);   // cpp/beat.h: de maat die de microfoon hoort
  maat_sterk += ((muziek ? 1.0f : 0.0f) - maat_sterk) * fminf(1.0f, dt * 1.5f);
  const float tel_fase = tel - floorf(tel);                         // 0..1 binnen de tel
  const bool eerste = ((int) floorf(tel)) % 4 == 0;                 // elke 4e tel sterker
  const float ring_r = tel_fase * 1.35f;                            // ring in afstand 0..1 (midden..rand)
  const float ring_a = maat_sterk * (1.0f - tel_fase) * (eerste ? 1.0f : 0.6f);

  // kleur van het oplichten: oranje (net) of groen (zon), naar het aandeel zon
  const bool kleuren = sw_kleur->state && str_ok->value();
  const float zon = str_zon->value();
  float rmaat = n_gat->state;               // 'Rooster gaatjes' (straal in px)
  if (!(rmaat >= 1.5f)) rmaat = 3.5f;

  // stand van gaatje i in dit beeld -> cb/cg/cr/cs
  auto bereken = [&](int i) {
    float p = golf + gd[i] * 2.4f / 7.0f + ga[i];
    p -= floorf(p);
    const bool groen = kleuren && kans[i] < zon;
    const float Ar = groen ? 0x3D : 0xF2, Ag = groen ? 0xBE : 0x6A, Ab = groen ? 0x6A : 0x1B;
    const float Sr = groen ? 0x24 : 0x7A, Sg = groen ? 0x5E : 0x41, Sb = groen ? 0x3A : 0x26;   // nagloei
    const float Gr = licht ? 0xA8 : 0x3B, Gg = licht ? 0xA3 : 0x3D, Gb = licht ? 0x99 : 0x40;     // gaatje in rust
    float r, g, b, s;
    auto lerp = [](float a, float b2, float u) { return a + (b2 - a) * u; };
    if (p < 0.06f) { float u = p / 0.06f; r = lerp(Gr, Ar, u); g = lerp(Gg, Ag, u); b = lerp(Gb, Ab, u); s = 1.0f + 0.55f * u; }
    else if (p < 0.18f) { float u = (p - 0.06f) / 0.12f; r = lerp(Ar, Sr, u); g = lerp(Ag, Sg, u); b = lerp(Ab, Sb, u); s = 1.55f - 0.4f * u; }
    else if (p < 0.34f) { float u = (p - 0.18f) / 0.16f; r = lerp(Sr, Gr, u); g = lerp(Sg, Gg, u); b = lerp(Sb, Gb, u); s = 1.15f - 0.15f * u; }
    else { r = Gr; g = Gg; b = Gb; s = 1.0f; }
    if (ring_a > 0.01f) {               // de ring van de tel
      const float x = (gd[i] - ring_r) / 0.09f;
      const float k = ring_a * expf(-x * x);
      if (k > 0.01f) { r = lerp(r, Ar, k); g = lerp(g, Ag, k); b = lerp(b, Ab, k); s += 0.5f * k; }
    }
    cr[i] = (uint8_t) r; cg[i] = (uint8_t) g; cb[i] = (uint8_t) b; cs[i] = s;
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
    ESP_LOGI("rooster", "pagina opgevangen in %u ms", (unsigned) ((micros() - tv) / 1000));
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
      ax[i] = gx[i]; ay[i] = gy[i];
      // gaatjes in rust worden even zichtbaar grijs-crème, zodat je ze ziet wegvliegen
      if (cs[i] <= 1.01f) {                       // gaatje in rust: goed zichtbaar maken
        if (licht) { cr[i] = 0x6B; cg[i] = 0x66; cb[i] = 0x5D; } else { cr[i] = 0x8A; cg[i] = 0x86; cb[i] = 0x7E; }
      }
      float dx = gx[i] - tx, dy = gy[i] - ty, afst = sqrtf(dx * dx + dy * dy);
      if (afst < 1.0f) { float h = rnd01() * 6.2831853f; dx = cosf(h); dy = sinf(h); afst = 1.0f; }
      else { dx /= afst; dy /= afst; }
      const float te = tot_rand(gx[i], gy[i], dx, dy) * (0.45f + sqrtf(rnd01()) * 0.55f);
      bx[i] = gx[i] + dx * te; by[i] = gy[i] + dy * te;
      vertr[i] = fminf(afst, 400.0f) / 400.0f * 0.15f;   // dichtbij de vinger eerst
    }
    start_us = micros(); ov_beelden = 0;
    fase = 1; bol_fase->value() = 1;
  }
  // ---------------- start terug naar het rooster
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

  // ---------------- overgang: opgevangen pagina + gaatjes, heel scherm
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
        for (int x = 0; x < 720; x++) { q[0] = licht ? 0xEB : 0x2A; q[1] = licht ? 0xF0 : 0x28; q[2] = licht ? 0xF2 : 0x26; q += 3; }
      }
    }
    if (off < 720) memcpy(F + off * RIJ, S, (720 - off) * RIJ);

    if (fase == 1) {
      float vaag = t < 0.55f ? 1.0f : 1.0f - (t - 0.55f) / 0.45f;
      if (vaag < 0.0f) vaag = 0.0f;
      for (int i = 0; i < n; i++) {
        const float e = ease_out((t - vertr[i]) / 0.7f);
        if (vaag > 0.0f)
          rondje(F, 720, 720, 0, 0, ax[i] + (bx[i] - ax[i]) * e, ay[i] + (by[i] - ay[i]) * e,
                 rmaat * cs[i] * (1.0f - 0.4f * e), cb[i], cg[i], cr[i], vaag);
      }
      if (t < 0.6f) {                   // oranje ring vanaf de vinger
        const float u = t / 0.6f, r = 20.0f + 180.0f * ease_out(u);
        const int stappen = (int) (6.2831853f * r);
        const float tx = bol_tx->value(), ty = bol_ty->value();
        for (int k = 0; k < stappen; k++) {
          const float h = k * 6.2831853f / stappen;
          rondje(F, 720, 720, 0, 0, tx + cosf(h) * r, ty + sinf(h) * r, 1.0f, 0x1B, 0x6A, 0xF2, 0.6f * (1.0f - u));
        }
      }
    } else {
      float a = t / 0.35f;
      if (a > 1.0f) a = 1.0f;
      for (int i = 0; i < n; i++) {
        bereken(i);                     // doel = het rooster van nu
        const float e = ease_out((t - 0.15f - vertr[i]) / 0.75f);
        // onderweg crème (licht thema: donkergrijs), aan het eind de kleur van het rooster
        const float vb = licht ? 0x5D : 0x7E, vg = licht ? 0x66 : 0x86, vr = licht ? 0x6B : 0x8A;   // kleur onderweg
        const uint8_t b = (uint8_t) (vb + (cb[i] - vb) * e), g = (uint8_t) (vg + (cg[i] - vg) * e), r = (uint8_t) (vr + (cr[i] - vr) * e);
        rondje(F, 720, 720, 0, 0, ax[i] + (gx[i] - ax[i]) * e, ay[i] + (gy[i] - ay[i]) * e, rmaat * cs[i], b, g, r, a);
      }
    }

    if (!lvgl_main->is_paused())
      static_cast<display::Display *>(my_display)
          ->draw_pixels_at(0, 0, 720, 720, F, display::COLOR_BITNESS_888, false);
    ov_beelden++;

    if (t >= 1.0f) {
      ESP_LOGI("rooster", "%s: %u beelden in %.0f ms (%.0f fps)", fase == 1 ? "uiteenspatten" : "terug",
               (unsigned) ov_beelden, echt * 1000.0f, ov_beelden / echt);
      teken(true);
      aanraken(true);
      lv_obj_t *scr = lv_screen_active();
      if (fase == 1) {
        lv_obj_invalidate(scr);         // de pagina: zelfde beeld, nu door LVGL
        bol_fase->value() = 2;
      } else {
        // rustpagina: alles behalve het vierkant van het rooster (daar tekent het rooster)
        lv_area_t b1 = {0, 0, 719, Y0 - 1}, b2 = {0, Y0 + H, 719, 719};
        lv_area_t b3 = {0, Y0, X0 - 1, Y0 + H - 1}, b4 = {X0 + W, Y0, 719, Y0 + H - 1};
        lv_obj_invalidate_area(scr, &b1); lv_obj_invalidate_area(scr, &b2);
        lv_obj_invalidate_area(scr, &b3); lv_obj_invalidate_area(scr, &b4);
        bol_fase->value() = 0;
      }
    }
    return;
  }

  // ---------------- rooster in rust (directe route, alleen het vierkant van het rooster)
  uint32_t t0 = micros();
  memcpy(d, achter, W * H * 3);
  // knopje in het midden ademt mee met de golf: zachte oranje gloed, dan het knopje zelf
  {
    float adem = 0.5f - 0.5f * cosf(golf * 6.2831853f);
    adem = fmaxf(adem, maat_sterk * (1.0f - tel_fase) * (eerste ? 1.0f : 0.7f));   // pulseert op de tel
    for (int k = 0; k < 6; k++) {
      const float r = 18.0f + k * 3.0f;
      rondje(d, W, H, X0, Y0, CX, CY, r, 0x1B, 0x6A, 0xF2, 0.07f * adem);
    }
    rondje(d, W, H, X0, Y0, CX, CY, 16.0f, 0x0F, 0x52, 0xC4, 1.0f);           // onderrand
    rondje(d, W, H, X0, Y0, CX, CY - 1.5f, 14.5f, 0x1B, 0x6A, 0xF2, 1.0f);    // knopje
  }
  for (int i = 0; i < n; i++) {
    bereken(i);
    rondje(d, W, H, X0, Y0, gx[i], gy[i], rmaat * cs[i], cb[i], cg[i], cr[i], 1.0f);
  }
  uint32_t t1 = micros();
  if (!lvgl_main->is_paused())
    static_cast<display::Display *>(my_display)
        ->draw_pixels_at(X0, Y0, W, H, d, display::COLOR_BITNESS_888, false);
  bol_teken_us_som->value() += t1 - t0;
  bol_scherm_us_som->value() += micros() - t1;
  bol_frames->value() += 1;
}
