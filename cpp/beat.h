#pragma once
// ROBOBOOZ display-test: de maat van de muziek zelf horen, met de microfoons van het display
// (ES7210). Alles gebeurt op het display zelf: er gaat geen geluid naar HA of naar internet.
//
// Hoe het werkt (in gewone woorden):
//  1. Elke 10 ms meten we hoe hard de lage tonen (bas en kick, onder ~150 Hz) zijn.
//  2. Een plotselinge stijging = een 'klap' (meestal de bassdrum). Die klappen bewaren we 6 s.
//  3. Elke halve seconde zoeken we welk vast ritme (70..180 BPM) het best op die klappen past
//     (autocorrelatie), en waar de laatste tel viel. Zo kennen we tempo én het moment van de tel.
//  4. De bol en het rooster laten hun 'klap' daarop vallen. Hoort hij geen duidelijke maat
//     (stil, praten, rustige muziek), dan valt hij terug op 'Rooster tempo' uit HA.
//
// Wordt gevoed vanuit de microfoon (packages/braun/beat.yaml: on_data -> rb_beat_voed)
// en elke 500 ms geanalyseerd (rb_beat_analyse). Opvragen: rb_beat_tel().

#include <cmath>
#include <cstdint>
#include <vector>

namespace rbbeat {
constexpr int FPS = 100;              // klap-metingen per seconde (elke 10 ms)
constexpr int N = 6 * FPS;            // 6 seconden geschiedenis
constexpr int LAG_MIN = FPS * 60 / 180;   // 180 BPM
constexpr int LAG_MAX = FPS * 60 / 70;    // 70 BPM

inline float env[N];                  // klap-sterkte per 10 ms (ring)
inline volatile int kop = 0;          // volgende schrijfplek
inline volatile uint32_t frames = 0;  // totaal aantal metingen
inline volatile uint32_t laatste_us = 0;   // tijdstip (micros) van de nieuwste meting
// lopende meting
inline float lp = 0.0f, som = 0.0f, vorige_log = 0.0f, rms_som = 0.0f;
inline int telt = 0, per_frame = 480;
inline float niveau_db = -90.0f;      // geluidsniveau van de laatste 0,5 s (dBFS)
// uitkomst
inline float bpm = 0.0f;              // gevonden tempo (0 = niets zeker)
inline float zeker = 0.0f;            // 0..1: hoe duidelijk de maat is
inline uint32_t tel_us = 0;           // tijdstip van een tel (micros)
inline uint32_t goed_us = 0;          // laatste keer dat de maat duidelijk was
}  // namespace rbbeat

// samples van de microfoon (16-bit, 'kanalen' door elkaar); rate = samplerate
inline void rb_beat_voed(const uint8_t *data, size_t bytes, int kanalen, int rate) {
  using namespace rbbeat;
  if (kanalen < 1) kanalen = 1;
  per_frame = rate / FPS;
  const float a = expf(-2.0f * 3.14159265f * 150.0f / (float) rate);   // laagdoorlaat ~150 Hz
  const int16_t *s = (const int16_t *) data;
  const size_t n = bytes / 2;
  for (size_t i = 0; i + kanalen <= n; i += kanalen) {
    const float v = s[i] / 32768.0f;              // eerste kanaal (microfoon 1)
    lp = a * lp + (1.0f - a) * v;
    som += lp * lp;
    rms_som += v * v;
    if (++telt >= per_frame) {
      const float lg = logf(1e-7f + som / telt);
      float k = lg - vorige_log;                   // stijging = klap
      vorige_log = 0.7f * vorige_log + 0.3f * lg;  // langzaam volgen: korte pieken tellen
      if (k < 0.0f) k = 0.0f;
      env[kop] = k;
      kop = (kop + 1) % N;
      frames = frames + 1;
      laatste_us = micros();
      som = 0.0f;
      telt = 0;
    }
  }
}

// elke 500 ms vanuit de hoofdlus: tempo en tel bepalen
inline void rb_beat_analyse() {
  using namespace rbbeat;
  // geluidsniveau van de laatste halve seconde
  const float rms = sqrtf(rms_som / (FPS / 2 * (float) per_frame) + 1e-12f);
  rms_som = 0.0f;
  niveau_db = 20.0f * log10f(rms + 1e-9f);
  if (frames < (uint32_t) N || niveau_db < -55.0f) { zeker = 0.0f; return; }   // te kort of te stil

  // kopie, oudste eerst, zonder gemiddelde
  static float e[N];
  const int k0 = kop;
  float gem = 0.0f;
  for (int i = 0; i < N; i++) { e[i] = env[(k0 + i) % N]; gem += e[i]; }
  gem /= N;
  float e0 = 0.0f;
  for (int i = 0; i < N; i++) { e[i] -= gem; e0 += e[i] * e[i]; }
  if (e0 <= 1e-9f) { zeker = 0.0f; return; }

  // autocorrelatie, met een lichte voorkeur voor ~120 BPM (zo kiest hij zelden half of dubbel)
  static float ac[LAG_MAX + 2];
  int beste = -1;
  float beste_w = 0.0f;
  for (int L = LAG_MIN - 1; L <= LAG_MAX + 1; L++) {
    float c = 0.0f;
    for (int i = L; i < N; i++) c += e[i] * e[i - L];
    ac[L] = c / e0;
  }
  for (int L = LAG_MIN; L <= LAG_MAX; L++) {
    const float b = 6000.0f / L;
    const float o = log2f(b / 120.0f);
    const float w = ac[L] * expf(-0.5f * (o / 0.6f) * (o / 0.6f));
    if (ac[L] > ac[L - 1] && ac[L] >= ac[L + 1] && w > beste_w) { beste_w = w; beste = L; }
  }
  if (beste < 0 || ac[beste] < 0.08f) { zeker = 0.0f; return; }
  // precieze plek tussen twee metingen (parabool)
  float d = 0.0f;
  {
    const float y0 = ac[beste - 1], y1 = ac[beste], y2 = ac[beste + 1];
    const float den = y0 - 2.0f * y1 + y2;
    if (fabsf(den) > 1e-9f) d = 0.5f * (y0 - y2) / den;
    if (d > 0.5f) d = 0.5f;
    if (d < -0.5f) d = -0.5f;
  }
  const float L = beste + d;
  float nieuw = 60.0f * FPS / L;

  // niet springen tussen half en dubbel tempo; kleine verschillen uitmiddelen
  if (bpm > 0.0f && (micros() - goed_us) < 8000000u) {
    float r = nieuw / bpm;
    if (fabsf(r - 2.0f) < 0.08f) nieuw *= 0.5f;
    else if (fabsf(r - 0.5f) < 0.04f) nieuw *= 2.0f;
    r = nieuw / bpm;
    if (fabsf(r - 1.0f) < 0.06f) nieuw = bpm + 0.3f * (nieuw - bpm);
  }

  // waar viel de laatste tel? het begin (verschuiving) waarop 6 tellen terug het hardst klinken
  const float per = 60.0f * FPS / nieuw;      // metingen per tel
  float best_s = -1.0f;
  int best_o = 0;
  for (int o = 0; o < (int) per; o++) {
    float s = 0.0f;
    for (int k = 0; k < 6; k++) {
      const int i = N - 1 - o - (int) lroundf(k * per);
      if (i < 1) break;
      s += e[i] + 0.5f * (e[i - 1] + (i + 1 < N ? e[i + 1] : 0.0f));
    }
    if (s > best_s) { best_s = s; best_o = o; }
  }
  bpm = nieuw;
  zeker = ac[beste] > 1.0f ? 1.0f : ac[beste];
  tel_us = laatste_us - (uint32_t) (best_o * (1000000 / FPS));
  goed_us = micros();
}

// Tellen voor bol en rooster. Schuift 'tel' (in tellen) dt seconden op. Hoort hij een duidelijke
// maat, dan op dat tempo en zachtjes naar het echte moment van de tel toe; anders op bpm_hand.
// Geeft true als het tempo van de microfoon komt.
inline bool rb_beat_tel(float dt, float &tel, float bpm_hand, bool mic_aan) {
  using namespace rbbeat;
  const bool hoort = mic_aan && bpm > 0.0f && zeker > 0.12f && (micros() - goed_us) < 3000000u;
  if (!hoort) {
    tel += dt * bpm_hand / 60.0f;
  } else {
    const float periode = 60.0f / bpm;
    tel += dt / periode;
    // waar zou de tel nu moeten staan (0..1 binnen de tel)?
    float doel = (float) (int32_t) (micros() - tel_us) / 1e6f / periode;
    doel -= floorf(doel);
    float nu = tel - floorf(tel);
    float verschil = doel - nu;
    if (verschil > 0.5f) verschil -= 1.0f;
    if (verschil < -0.5f) verschil += 1.0f;
    tel += verschil * fminf(1.0f, dt * 4.0f);   // in ~1/4 s bijgetrokken, zonder te springen
  }
  if (tel > 4000.0f) tel -= 4000.0f;
  return hoort;
}
