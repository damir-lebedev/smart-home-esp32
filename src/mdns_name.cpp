#include "mdns_name.h"
#include "globals.h"
#include <ESPmDNS.h>

static String currentHost;
static volatile bool refreshPending = false;

// Russian letters (U+0430..U+044F, ё) -> Latin, close to how people type
// them in a URL. Uppercase is folded to lowercase before the lookup.
static const char* const RU[32] = {
  "a", "b", "v", "g", "d", "e", "zh", "z", "i", "y", "k", "l", "m", "n", "o", "p",
  "r", "s", "t", "u", "f", "h", "ts", "ch", "sh", "sch", "", "y", "", "e", "yu", "ya",
};

String mdnsHostFor(const String& name) {
  String out;
  bool dash = false;
  auto put = [&](const char* s) {
    if (!*s) return;
    out += s;
    dash = false;
  };
  for (size_t i = 0; i < name.length(); i++) {
    uint8_t c = (uint8_t)name[i];
    if (c < 0x80) {
      if (isalnum(c)) {
        char ch[2] = {(char)tolower(c), 0};
        put(ch);
      } else if (!dash && out.length()) {
        out += '-';
        dash = true;
      }
      continue;
    }
    // Two-byte UTF-8: decode and map Cyrillic, skip anything else.
    if ((c & 0xE0) == 0xC0 && i + 1 < name.length()) {
      uint16_t cp = ((c & 0x1F) << 6) | ((uint8_t)name[i + 1] & 0x3F);
      i++;
      if (cp == 0x401 || cp == 0x451) put("e");                 // Ё ё
      else if (cp >= 0x410 && cp <= 0x42F) put(RU[cp - 0x410]);  // А..Я
      else if (cp >= 0x430 && cp <= 0x44F) put(RU[cp - 0x430]);  // а..я
      continue;
    }
    // Longer sequences (emoji etc.): skip the continuation bytes.
    while (i + 1 < name.length() && (((uint8_t)name[i + 1]) & 0xC0) == 0x80) i++;
  }
  while (out.endsWith("-")) out.remove(out.length() - 1);
  if (out.length() > 40) out = out.substring(0, 40);
  while (out.endsWith("-")) out.remove(out.length() - 1);

  // Generic names would collide across modules: fall back to the MAC id.
  String id = macShortId();
  id.toLowerCase();
  if (out.length() == 0 || out == "module" || out == "modul-" + id || out == "modul") return "smart-" + id;
  return out;
}

String mdnsHost() {
  return currentHost.length() ? currentHost : mdnsHostFor(deviceName);
}

void mdnsBegin() {
  currentHost = mdnsHostFor(deviceName);
  if (MDNS.begin(currentHost.c_str())) {
    MDNS.addService("http", "tcp", 80);
    MDNS.addServiceTxt("http", "tcp", "name", deviceName.c_str());
  }
}

void mdnsRefreshSoon() {
  refreshPending = true;
}

void mdnsLoop() {
  if (!refreshPending) return;
  refreshPending = false;
  String host = mdnsHostFor(deviceName);
  if (host == currentHost) return;
  MDNS.end();
  mdnsBegin();
}
