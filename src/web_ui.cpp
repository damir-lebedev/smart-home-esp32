#include "web_ui.h"
#include "globals.h"
#include "discovery.h"
#include <ArduinoJson.h>
#include "dashboard_html.h"

// Fragments returned by /ui are injected via innerHTML into a wrapper <div
// class="module-card"> that the dashboard's JS already created (loadModuleCard,
// further down) — they must NOT wrap themselves in another .module-card or
// the box/shadow nests.
static String getRelayUiFragment() {
  return R"rawliteral(
<div class="tappable" onclick="cmd('{{ip}}','toggle')">
  <h3>{{name}}</h3>
  <div class="status" id="status_{{safeid}}">Загрузка...</div>
  <div class="indicator" id="indicator_{{safeid}}">⚪</div>
</div>
)rawliteral";
}

static String getRgbUiFragment() {
  return R"rawliteral(
<div class="tappable" onclick="cmd('{{ip}}','toggle')">
  <h3>🌈 {{name}}</h3>
  <div class="status" id="status_{{safeid}}">Загрузка...</div>
  <div class="indicator" id="indicator_{{safeid}}">⚪</div>
</div>
<!-- stopPropagation so dragging the sliders or opening the mode/color
     pickers doesn't bubble up into the .tappable above and toggle power -->
<div class="rgb-controls" onclick="event.stopPropagation()">
  <select onchange="fetch('http://{{ip}}/mode?set='+this.value)">
    <option value="1">🎨 Статичный</option>
    <option value="2">🌈 Радуга</option>
    <option value="3">🌈 Цикл</option>
    <option value="4">🌬️ Дыхание</option>
    <option value="5">🏃 Chase</option>
  </select>
  <div style="margin-top:10px">
    <input type="color" onchange="fetch('http://{{ip}}/color?hex='+this.value.replace('#',''))">
  </div>
  <div style="margin-top:10px">
    <input type="range" min="5" max="216" oninput="fetch('http://{{ip}}/brightness?val='+this.value)">
  </div>
  <div style="margin-top:10px">
    <input type="range" min="0" max="255" oninput="fetch('http://{{ip}}/speed?val='+this.value)">
  </div>
</div>
)rawliteral";
}

void webUiRegisterCommonRoutes() {
  server.on("/status", HTTP_GET, [](AsyncWebServerRequest* r) {
    JsonDocument doc;
    doc["api"] = 1;
    doc["type"] = moduleType;
    doc["name"] = deviceName;
    doc["role"] = role;
    doc["fw"] = FIRMWARE_VERSION;

    JsonObject state = doc["state"].to<JsonObject>();
    if (moduleType == "rgb") {
      state["power"] = rgbPower;
      state["mode"] = rgbMode;
      state["brightness"] = rgbBrightness;
      state["color"] = rgbColorHex;
      state["speed"] = rgbSpeed;
    } else if (moduleType == "button") {
      state["power"] = prefs.getBool("btnlast", false);
    } else {
      state["power"] = relayState;
    }

    String buf;
    serializeJson(doc, buf);

    AsyncWebServerResponse* resp = r->beginResponse(200, "application/json", buf);
    resp->addHeader("Access-Control-Allow-Origin", "*");
    r->send(resp);
  });

  server.on("/ui", HTTP_GET, [](AsyncWebServerRequest* r) {
    String fragment = moduleType == "rgb" ? getRgbUiFragment() : getRelayUiFragment();
    String ipStr = WiFi.localIP().toString();
    String safeId = ipStr;
    safeId.replace(".", "_");

    fragment.replace("{{name}}", htmlEscape(deviceName));
    fragment.replace("{{ip}}", ipStr);
    fragment.replace("{{safeid}}", safeId);

    AsyncWebServerResponse* resp = r->beginResponse(200, "text/html; charset=utf-8", fragment);
    resp->addHeader("Access-Control-Allow-Origin", "*");
    r->send(resp);
  });

  server.on("/master", HTTP_GET, [](AsyncWebServerRequest* r) {
    JsonDocument doc;
    doc.to<JsonObject>();  // always emit {} rather than null when no master is known
    String ip, name;
    if (discoveryGetMaster(ip, name)) {
      doc["ip"] = ip;
      doc["name"] = name;
    }
    String buf;
    serializeJson(doc, buf);
    r->send(200, "application/json; charset=utf-8", buf);
  });

  // Every module (not just the master) now has a full picture of the fleet
  // via discovery, so this powers the same dashboard everywhere.
  server.on("/modules", HTTP_GET, [](AsyncWebServerRequest* r) {
    JsonDocument doc;
    JsonArray arr = doc["modules"].to<JsonArray>();

    JsonObject own = arr.add<JsonObject>();
    own["name"] = deviceName;
    own["ip"] = WiFi.localIP().toString();
    own["type"] = moduleType;
    own["isOwn"] = true;

    for (auto& entry : discoveredModules) {
      JsonObject mod = arr.add<JsonObject>();
      mod["name"] = entry.second.name;
      mod["ip"] = entry.first;
      mod["type"] = entry.second.type;
    }

    String buf;
    serializeJson(doc, buf);
    r->send(200, "application/json", buf);
  });
}

// Identical dashboard on every module regardless of role: any device can
// control the whole house from its own page. The page itself is static (see
// dashboard_html.h) and sent straight from flash; it reads this module's
// role from /settings and only then shows the network firmware panel, since
// /fleet/* stays master-only (see ota.cpp).
void webUiRegisterDashboardRoute() {
  server.on("/", HTTP_GET, [](AsyncWebServerRequest* r) {
    AsyncWebServerResponse* resp = r->beginResponse(
      200, "text/html; charset=utf-8", (const uint8_t*)DASHBOARD_HTML, sizeof(DASHBOARD_HTML) - 1
    );
    resp->addHeader("Cache-Control", "no-cache");
    r->send(resp);
  });
}
