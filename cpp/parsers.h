#pragma once
// ROBOBOOZ display-test (deeltjesbol): tekst uit HA, Buienradar, iTunes en Music Assistant omzetten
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

// ---- rgb_color van HA, bv. "[255, 100, 0]" of "(255, 100, 0)" -> c[0..2]; false = uit of onbekend
inline bool rb_rgb_lezen(const std::string &v, int c[3]) {
  int ci = 0, cur = -1;
  for (char ch : v) {
    if (ch >= '0' && ch <= '9') cur = (cur < 0 ? 0 : cur * 10) + (ch - '0');
    else if (cur >= 0) { if (ci < 3) c[ci++] = cur; cur = -1; }
  }
  if (cur >= 0 && ci < 3) c[ci++] = cur;
  return ci >= 3;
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

// ---- tekst veilig in een url (iTunes-zoekvraag)
inline std::string rb_url_codeer(const std::string &s) {
  std::string o;
  char b[4];
  for (unsigned char c : s) {
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') o += (char) c;
    else if (c == ' ') o += '+';
    else { snprintf(b, sizeof(b), "%%%02X", c); o += b; }
  }
  return o;
}

// ---- iTunes-antwoord: hoes van het nummer (200x200) of "-" (geen hoes: zenderlogo)
inline std::string rb_itunes_hoes(int status, const std::string &body) {
  if (status != 200) {
    ESP_LOGW("hoes", "iTunes: status %d", status);
    return "-";
  }
  JsonDocument filter;
  filter["results"][0]["artworkUrl100"] = true;
  JsonDocument doc;
  if (deserializeJson(doc, body, DeserializationOption::Filter(filter))) return "-";
  std::string art = doc["results"][0]["artworkUrl100"] | "";
  if (art.empty()) return "-";
  size_t p = art.find("100x100bb");
  if (p != std::string::npos) art.replace(p, 9, "200x200bb");
  return art;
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
