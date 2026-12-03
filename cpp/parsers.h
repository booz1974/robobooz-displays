#pragma once
// ROBOBOOZ display-test (deeltjesbol): tekst uit HA, Buienradar en Music Assistant omzetten
// Wordt via esphome: includes: in main.cpp gezet, na de declaraties van alle
// onderdelen (ESPHome 2026.11 en nieuwer), dus de namen uit de yaml zijn hier bekend.
// Let op: hier vertaalt ESPHome id(...) niet. Schrijf dus wat ESPHome er in een
// lambda van maakt: een global als naam->value(), al het andere als naam.

// ---- HA geeft voor een ontbrekend attribuut soms letterlijk "None" / "unknown"
inline std::string rb_schoon(const std::string &v) {
  return (v == "None" || v == "none" || v == "unknown" || v == "unavailable") ? std::string() : v;
}

// ---- tekst in stukken knippen op scheidingsteken c (lege stukken blijven staan)
inline std::vector<std::string> rb_splits(const std::string &s, char c) {
  std::vector<std::string> v; size_t a = 0;
  while (true) { size_t b = s.find(c, a); v.push_back(s.substr(a, b == std::string::npos ? std::string::npos : b - a)); if (b == std::string::npos) break; a = b + 1; }
  return v;
}

// ---- Buienradar: 'waarde|HH:MM waarde|HH:MM ...' -> val[] en tm[] (hooguit max stuks)
inline int rb_regen_lezen(const std::string &s, int *val, std::string *tm, int max) {
  int n = 0;
  size_t a = 0;
  while (n < max && a < s.size()) {
    size_t b = s.find(' ', a);
    std::string e = s.substr(a, b == std::string::npos ? std::string::npos : b - a);
    size_t p = e.find('|');
    if (p != std::string::npos) { val[n] = atoi(e.substr(0, p).c_str()); tm[n] = e.substr(p + 1); n++; }
    if (b == std::string::npos) break;
    a = b + 1;
  }
  return n;
}

// ---- alleen tekens die het lettertype heeft (ASCII en Latijn-1)
inline std::string rb_latin1(const std::string &in) {
  std::string o;
  for (size_t i = 0; i < in.size();) {
    unsigned char c = in[i];
    if (c < 0x80) { o += (c >= 0x20) ? (char) c : ' '; i++; continue; }
    int len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
    if ((c == 0xC2 || c == 0xC3) && i + 1 < in.size()) o += in.substr(i, 2);
    i += len;
  }
  return o.empty() ? std::string("?") : o;
}

// ---- Music Assistant: favorieten (radio of playlist) -> naam, uri, plaatje, naam, uri, ... achter 'uit'
//      geeft het aantal terug, of -1 bij een fout
inline int rb_fav_lezen(int status, const std::string &body, const std::string &kind,
                        const std::string &ma_url, std::vector<std::string> &uit) {
  if (status != 200) {
    ESP_LOGW("fav", "%s: HTTP %d", kind.c_str(), status);
    return -1;
  }
  bool arr = false;
  for (char c : body) {
    if (c == ' ' || c == '\n' || c == '\r' || c == '\t') continue;
    arr = (c == '[');
    break;
  }
  JsonDocument filter;
  JsonObject ef = arr ? filter.add<JsonObject>() : filter["items"].add<JsonObject>();
  ef["name"] = true;
  ef["uri"] = true;
  ef["item_id"] = true;
  ef["image"]["path"] = true;
  ef["image"]["proxy_id"] = true;
  ef["metadata"]["images"][0]["path"] = true;
  ef["metadata"]["images"][0]["proxy_id"] = true;
  JsonDocument doc;
  if (deserializeJson(doc, body, DeserializationOption::Filter(filter))) {
    ESP_LOGW("fav", "%s: JSON-fout", kind.c_str());
    return -1;
  }
  JsonArray lst = arr ? doc.as<JsonArray>() : doc["items"].as<JsonArray>();
  int k = 0;
  for (JsonObject it : lst) {
    std::string uri = it["uri"] | "";
    if (uri.empty()) {
      std::string iid = it["item_id"] | "";
      if (iid.empty()) continue;
      uri = std::string("library://") + kind + "/" + iid;
    }
    std::string pxid, pth;
    JsonObject cands[2] = {it["image"], it["metadata"]["images"][0]};
    for (auto &c : cands) {
      if (c.isNull()) continue;
      std::string px = c["proxy_id"] | "";
      std::string pp = c["path"] | "";
      if (px.empty() && pp.empty()) continue;
      pxid = px; pth = pp;
      break;
    }
    std::string img;
    if (!pxid.empty()) img = ma_url + "/imageproxy/" + pxid + "?size=160&fmt=jpeg";
    else if (pth.rfind("http", 0) == 0) img = pth;
    uit.push_back(it["name"] | "");
    uit.push_back(uri);
    uit.push_back(img);
    k++;
  }
  return k;
}

// ---- weer: toestand van HA -> soort (voor kleur en de puntjes op het weerscherm)
//      0 bewolkt, 1 zon, 2 heldere nacht, 3 regen, 4 stortregen, 5 sneeuw/hagel, 6 onweer,
//      7 mist, 8 wind, 9 half bewolkt
inline int rb_weer_soort(const std::string &k) {
  if (k == "sunny") return 1;
  if (k == "clear-night") return 2;
  if (k == "rainy") return 3;
  if (k == "pouring") return 4;
  if (k == "snowy" || k == "snowy-rainy" || k == "hail") return 5;
  if (k == "lightning" || k == "lightning-rainy") return 6;
  if (k == "fog") return 7;
  if (k == "windy" || k == "windy-variant") return 8;
  if (k == "partlycloudy") return 9;
  return 0;
}

// ---- weer: kleur van het icoon per soort (zacht, niet schreeuwerig)
inline uint32_t rb_weer_kleur(int s) {
  static const uint32_t k[10] = {0xB5BAC2, 0xF2C46B, 0xA9B8FF, 0x5B9BFF, 0x4C8DFF,
                                 0xDDE8F5, 0xA48CFF, 0x9A9A9A, 0x8FC9BB, 0xF2D38B};
  return (s >= 0 && s < 10) ? k[s] : 0xEDEDED;
}

// ---- weer: achtergrond van de 'nu'-kaart per soort (net iets getint)
inline uint32_t rb_weer_lucht(int s) {
  static const uint32_t k[10] = {0x17181B, 0x1D1A12, 0x0F1220, 0x0F1620, 0x0D1320,
                                 0x161A20, 0x15121F, 0x18181A, 0x131A19, 0x1A1915};
  return (s >= 0 && s < 10) ? k[s] : 0x141416;
}

// ---- temperatuur -> kleur (koud blauw, mild wit, warm geel/oranje)
inline uint32_t rb_temp_kleur(float t) {
  if (std::isnan(t)) return 0xEDEDED;
  if (t < 0.0f) return 0x8EC5FF;
  if (t < 8.0f) return 0xB9D6FF;
  if (t < 18.0f) return 0xEDEDED;
  if (t < 25.0f) return 0xF2C46B;
  return 0xF0884C;
}
