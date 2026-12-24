#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <Preferences.h>
#include <WiFiUdp.h>
#include <map>

// Bump this string before every build you intend to flash. It is reported by
// /status on every module, so you can always tell which firmware a device is
// actually running (and the network-wide OTA rollout uses it to confirm a
// device has actually rebooted into the new build).
#define FIRMWARE_VERSION "2026.12.06-2"

extern AsyncWebServer server;
extern AsyncWebSocket ws;
extern Preferences prefs;
extern WiFiUDP udp;

extern IPAddress broadcastIP;

extern const int RELAY_PIN;
extern bool relayState;

extern bool rgbPower;
extern uint8_t rgbMode;
extern uint8_t rgbBrightness;
extern uint8_t rgbSpeed;
extern uint32_t rgbColorHex;

extern String deviceName;
extern String role;          // "slave" or "master"
extern String moduleType;    // "relay" or "rgb", persisted via /config

struct ModuleInfo 
{ 
  String name; 
  String type; 
  unsigned long lastSeen; 
  String mac; uint8_t chan; 
};

// IP -> info for every other module heard on the network. Every module
// (regardless of its own role) builds this from UDP announcements, so any
// device's dashboard can show and control the whole fleet, not just master's.
extern std::map<String, ModuleInfo> discoveredModules;

extern const int UDP_PORT;
extern const unsigned long ANNOUNCE_INTERVAL;
extern const unsigned long MODULE_TIMEOUT;

extern const char* apSSID;
extern const IPAddress apIP;
extern const IPAddress apSubnet;

// Shared secret required for admin actions on this device: triggering OTA
// and changing its settings via /config. Empty = open to anyone on the LAN
// (fine for a trusted home network, but set it once you have more than a
// couple of modules). The same key must be set on every module, since the
// master uses it when it talks to the others.
String otaKey();

// Checks a request's "key" (query string or form body) / "X-OTA-Key" header
// against otaKey(). Always true if no key is configured. The dashboard sends
// it in the form body, not the header: a custom header would turn its
// cross-module POSTs into CORS-preflighted requests the modules don't answer.
bool adminKeyOk(AsyncWebServerRequest* r);

// Longest module name kept, in bytes (UTF-8). deviceName reserves more than
// this at boot, so renaming at runtime never reallocates its buffer while
// another task (a web request) is reading it.
static const size_t NAME_MAX_BYTES = 48;

// Cuts a UTF-8 string to at most maxBytes without splitting a character.
String utf8Truncate(const String& s, size_t maxBytes);

// Escapes &<>"' for embedding user text (module names) into HTML.
String htmlEscape(const String& s);

// "Модуль 8DC8" from the last two bytes of the STA MAC: the name a module has
// before anyone renames it. The Wi-Fi sharing list on the dashboard shows the
// same 4 hex digits, so a new module is recognisable before and after joining.
String defaultModuleName();
String macShortId();

// Percent-encodes a URL for safe embedding as a query-string value.
String urlEncode(const String& s);

