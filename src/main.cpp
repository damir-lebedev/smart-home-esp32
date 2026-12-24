#include "globals.h"
#include "relay.h"
#include "rgb.h"
#include "button.h"
#include "net_setup.h"
#include "discovery.h"
#include "ws_events.h"
#include "web_ui.h"
#include "ota.h"
#include "health.h"
#include "provision.h"
#include "mdns_name.h"

void setup() {
  healthInitWatchdog();
  // Native USB port (HWCDC). Output is dropped, not blocked on, while no USB
  // host is attached, so this is free on a module powered from the wall.
  USBSerial.begin();

  prefs.begin("smartmod", false);
  moduleType = prefs.getString("type", "relay");
  // Проснулись от касания кнопки: отправить пакет и сразу обратно в deep sleep
  if (buttonQuickSendIfWoken()) return;
  

  // Load config and put the output hardware in a known, safe state (blanked
  // strip / de-energized relay) before anything else touches it — in
  // particular before WiFi comes up and remote commands become possible.
  if (moduleType == "rgb") { rgbInit(); rgbLoadConfig(); }
  else if (moduleType == "button") { pinMode(BTN_PIN, INPUT); } // TTP223, а не реле
  else { relayLoadConfig(); relayForceOff(); }

  String savedSsid = prefs.isKey("ssid") ? prefs.getString("ssid", "") : String("");
  String savedPass = prefs.isKey("pass") ? prefs.getString("pass", "") : String("");
  deviceName = prefs.getString("name", defaultModuleName());
  // Room for any later rename without reallocating (see NAME_MAX_BYTES).
  deviceName.reserve(NAME_MAX_BYTES + 16);
  role = prefs.getString("role", "slave");

  if (moduleType != "rgb") {
    relayState = prefs.getBool("relay", false);
    relayApplyState();
  }
  

  // No SSID saved yet (factory state) — become the setup AP and stop here;
  // setup() resumes fresh after the config form reboots the device with
  // credentials in place.
  if (savedSsid == "") {
    netStartApMode();
    return;
  }

  // Can't reach the saved network: fall back to the setup AP but keep every
  // setting. Wiping them here used to reset the whole house to factory state
  // after a power cut, because the modules boot faster than the router. If
  // nobody joins the AP, netTick() reboots after a few minutes to retry; if
  // the password really is wrong, fix it on the (prefilled) setup page.
  if (!netConnectSTA(savedSsid, savedPass)) {
    netStartApMode();
    return;
  }

  // Native USB CDC, not a UART bridge: nothing printed here reaches a
  // terminal until this line runs, so a device that never gets this far
  // (still negotiating WiFi, or wedged before it) looks completely silent
  // over serial even while it's still alive and retrying.
  Serial.begin(115200);
  Serial.println("WiFi connected. IP: " + WiFi.localIP().toString());
  Serial.println("Subnet: " + WiFi.subnetMask().toString());
  Serial.println("Firmware: " FIRMWARE_VERSION);

  netComputeBroadcastIP();
  Serial.print("Calculated broadcast IP: ");
  Serial.println(broadcastIP);
  USBSerial.printf("[boot] %s \"%s\" %s, IP %s, fw %s\n", moduleType.c_str(), deviceName.c_str(), role.c_str(),
                   WiFi.localIP().toString().c_str(), FIRMWARE_VERSION);

  udp.begin(UDP_PORT);

  webUiRegisterCommonRoutes();
  if (moduleType == "rgb") { rgbRegisterRoutes(); }
  else if (moduleType == "button") { buttonRegisterRoutes(); }
  else { relayRegisterRoutes(); }
  netRegisterConfigRoutes();
  provisionRegisterRoutes();

  webUiRegisterDashboardRoute();

  otaBegin();

  ws.onEvent(wsOnEvent);
  server.addHandler(&ws);

  server.begin();
  // The dashboard on one module's IP calls the API on every other module's
  // IP directly from the browser (see cmd()/updateStatus() in web_ui.cpp) —
  // without this, those are cross-origin requests the browser would refuse
  // to let the page read the response of.
  DefaultHeaders::Instance().addHeader("Access-Control-Allow-Origin", "*");

  // <name>.local, so iPhone Shortcuts don't depend on the DHCP-assigned IP.
  mdnsBegin();

  // Hands our Wi-Fi to factory-fresh modules nearby (ESP-NOW, provision.cpp).
  provisionBeginStation();
  if (moduleType == "button") buttonInit();
  
}

void loop() {
  healthFeedWatchdog();
  netTick();
  // Relay only animates during /test; otherwise it just reacts to /on, /off, /toggle.
 if (moduleType == "rgb") rgbLoop();
  else if (moduleType == "button") buttonLoop();
  else relayTestLoop();
  provisionLoop();
  

  // Setup AP: no LAN to announce on, no OTA — the network side isn't set up.
  if (netIsApMode()) return;
  healthWatchWifi();
  discoveryLoop();
  mdnsLoop();
  otaLoop();
}
