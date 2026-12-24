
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
  USBSerial.begin();

  prefs.begin("smartmod", false);
  moduleType = prefs.getString("type", "relay");

  // Если кнопка проснулась от касания и уже привязана,
  // отправляем команду и сразу возвращаемся в deep sleep.
  if (moduleType == "button") {
    if (buttonQuickSendIfWoken()) {
      return;
    }
    buttonInit();
  }

  // Инициализируем только оборудование выбранного типа.
  if (moduleType == "rgb") {
    rgbInit();
    rgbLoadConfig();
  }
  else if (moduleType == "relay") {
    relayLoadConfig();
    relayForceOff();
  }

  String savedSsid = prefs.isKey("ssid")
      ? prefs.getString("ssid", "")
      : String("");

  String savedPass = prefs.isKey("pass")
      ? prefs.getString("pass", "")
      : String("");

  deviceName = prefs.getString("name", defaultModuleName());
  deviceName.reserve(NAME_MAX_BYTES + 16);

  role = prefs.getString("role", "slave");

  // Восстанавливаем состояние только релейного модуля.
  if (moduleType == "relay") {
    relayState = prefs.getBool("relay", false);
    relayApplyState();
  }

  // Если Wi-Fi ещё не настроен — запускаем точку настройки.
  if (savedSsid == "") {
    netStartApMode();
    return;
  }

  // Подключаемся к сохранённой сети.
  if (!netConnectSTA(savedSsid, savedPass)) {
    netStartApMode();
    return;
  }

  Serial.begin(115200);

  Serial.println("WiFi connected. IP: " + WiFi.localIP().toString());
  Serial.println("Subnet: " + WiFi.subnetMask().toString());
  Serial.println("Firmware: " FIRMWARE_VERSION);

  netComputeBroadcastIP();

  Serial.print("Calculated broadcast IP: ");
  Serial.println(broadcastIP);

  USBSerial.printf(
      "[boot] %s \"%s\" %s, IP %s, fw %s\n",
      moduleType.c_str(),
      deviceName.c_str(),
      role.c_str(),
      WiFi.localIP().toString().c_str(),
      FIRMWARE_VERSION
  );

  udp.begin(UDP_PORT);

  webUiRegisterCommonRoutes();

  // Регистрируем маршруты конкретного типа модуля.
  if (moduleType == "rgb") {
    rgbRegisterRoutes();
  }
  else if (moduleType == "button") {
    buttonRegisterRoutes();
  }
  else if (moduleType == "relay") {
    relayRegisterRoutes();
  }

  netRegisterConfigRoutes();
  provisionRegisterRoutes();
  webUiRegisterDashboardRoute();

  otaBegin();

  ws.onEvent(wsOnEvent);
  server.addHandler(&ws);

  server.begin();

  DefaultHeaders::Instance().addHeader(
      "Access-Control-Allow-Origin",
      "*"
  );

  mdnsBegin();

  // Поднимаем ESP-NOW для приёма команд и привязки модулей.
  provisionBeginStation();
}

void loop() {
  healthFeedWatchdog();

  netTick();

  // Выполняем логику только выбранного типа.
  if (moduleType == "rgb") {
    rgbLoop();
  }
  else if (moduleType == "relay") {
    relayTestLoop();
  }
  else if (moduleType == "button") {
    buttonLoop();
  }

  provisionLoop();

  // В режиме настройки нет LAN-discovery и OTA.
  if (netIsApMode()) {
    return;
  }

  healthWatchWifi();
  discoveryLoop();
  mdnsLoop();
  otaLoop();
}
