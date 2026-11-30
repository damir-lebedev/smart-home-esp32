#include "globals.h"

AsyncWebServer server(80);
AsyncWebSocket ws("/ws");
Preferences prefs;
WiFiUDP udp;

IPAddress broadcastIP;

const int RELAY_PIN = 1;
bool relayState = false;

bool rgbPower = true;
uint8_t rgbMode = 1;  // RGB_MODE_STATIC
uint8_t rgbBrightness = 120;
uint8_t rgbSpeed = 128;
uint32_t rgbColorHex = 0xFFFFFF;

String deviceName = "Module";
String role = "slave";
String moduleType = "relay";

std::map<String, ModuleInfo> discoveredModules;

const int UDP_PORT = 12345;
const unsigned long ANNOUNCE_INTERVAL = 5000;
const unsigned long MODULE_TIMEOUT = 15000;

// Override only for bench tests (PLATFORMIO_BUILD_FLAGS=-DSETUP_AP_SSID=...),
// so a PC can pick the board under test out of a room full of setup APs.
// Real modules must keep the default: other modules look for this exact name.
#ifndef SETUP_AP_SSID
#define SETUP_AP_SSID "SmartModule_Setup"
#endif
const char* apSSID = SETUP_AP_SSID;
const IPAddress apIP(192, 168, 4, 1);
const IPAddress apSubnet(255, 255, 255, 0);

String otaKey() {
  // isKey first: getString() on a missing key logs an NVS error every call.
  return prefs.isKey("otakey") ? prefs.getString("otakey", "") : String("");
}

bool adminKeyOk(AsyncWebServerRequest* r) {
  String required = otaKey();
  if (required.length() == 0) return true;
  String provided;
  if (r->hasHeader("X-OTA-Key")) provided = r->getHeader("X-OTA-Key")->value();
  else if (r->hasParam("key", true)) provided = r->getParam("key", true)->value();
  else if (r->hasParam("key")) provided = r->getParam("key")->value();
  return provided == required;
}

String urlEncode(const String& s) {
  String out;
  out.reserve(s.length() * 3);
  const char* hex = "0123456789ABCDEF";
  for (size_t i = 0; i < s.length(); i++) {
    uint8_t c = (uint8_t)s[i];
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out += (char)c;
    } else {
      out += '%';
      out += hex[c >> 4];
      out += hex[c & 0x0F];
    }
  }
  return out;
}

String utf8Truncate(const String& s, size_t maxBytes) {
  if (s.length() <= maxBytes) return s;
  size_t cut = maxBytes;
  // Step back over continuation bytes (10xxxxxx) to a character boundary.
  while (cut > 0 && (((uint8_t)s[cut]) & 0xC0) == 0x80) cut--;
  return s.substring(0, cut);
}

String htmlEscape(const String& s) {
  String out;
  out.reserve(s.length() + 8);
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    switch (c) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      case '\'': out += "&#39;"; break;
      default: out += c;
    }
  }
  return out;
}

String macShortId() {
  uint8_t mac[6];
  WiFi.macAddress(mac);
  char buf[5];
  snprintf(buf, sizeof(buf), "%02X%02X", mac[4], mac[5]);
  return String(buf);
}

String defaultModuleName() {
  return "Модуль " + macShortId();
}
