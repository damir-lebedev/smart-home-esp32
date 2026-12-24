#include "net_setup.h"
#include "button.h"
#include "globals.h"
#include "ws_events.h"
#include "health.h"
#include "relay.h"
#include "rgb.h"
#include "discovery.h"
#include "provision.h"
#include "mdns_name.h"
#include <ArduinoJson.h>

static bool apModeActive = false;
static unsigned long apIdleSince = 0;
static unsigned long restartAtMs = 0;
// Set once in netStartApMode(). Credentials only change through a save,
// which reboots - and asking NVS for a missing key logs an error, which
// netTick() would otherwise do on every loop() of a fresh module.
static bool apHasSavedWifi = false;

// Why the last attempt to join the saved network failed (Wi-Fi driver reason
// code, 0 = none yet). The fallback setup page shows it in words, so a wrong
// password and a router the module can't see stop looking the same.
static volatile uint8_t lastStaFailReason = 0;

static const char* staFailText(uint8_t reason) {
  switch (reason) {
    case 0: return "";
    case WIFI_REASON_NO_AP_FOUND: return "сеть не найдена (выключен роутер, 5 ГГц вместо 2.4 или далеко)";
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_802_1X_AUTH_FAILED: return "неверный пароль";
    case WIFI_REASON_ASSOC_FAIL:
    case WIFI_REASON_ASSOC_EXPIRE:
    case WIFI_REASON_AUTH_EXPIRE: return "роутер не пустил (занят или фильтр по MAC)";
    case WIFI_REASON_BEACON_TIMEOUT: return "связь с роутером пропала";
    default: return "ошибка Wi-Fi";
  }
}

// How long a module that already has WiFi credentials sits in the fallback
// setup AP with nobody connected to it before rebooting to retry the saved
// network (e.g. the router was still booting after a power cut).
static const unsigned long AP_FALLBACK_RETRY_MS = 180000;

static String renderConfigPage() {
  String checkedSlave = role == "master" ? "" : "checked";
  String checkedMaster = role == "master" ? "checked" : "";
  String currentType = prefs.getString("type", "relay");
  String checkedRelay = currentType == "rgb" ? "" : "checked";
  String checkedRgb = currentType == "rgb" ? "checked" : "";
  String checkedButton = currentType == "button" ? "checked" : "";

  String page = R"rawliteral(
<!DOCTYPE html>
<html lang="ru">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0, viewport-fit=cover">
  <meta name="theme-color" content="#09090b">
  <title>Настройка модуля</title>
  <style>
    :root{--bg:#09090b;--surface:rgba(255,255,255,.05);--surface2:rgba(255,255,255,.09);--line:rgba(255,255,255,.09);--line2:rgba(255,255,255,.16);
      --text:#f4f4f5;--muted:#8e8e96;--amber:255,176,64;--ease:cubic-bezier(.2,.9,.25,1);color-scheme:dark}
    @media (prefers-color-scheme: light){:root{--bg:#f3f3f5;--surface:#fff;--surface2:#ececf1;--line:rgba(0,0,0,.07);--line2:rgba(0,0,0,.13);--text:#111114;--muted:#6b6b74;color-scheme:light}}
    *{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
    body{margin:0;background:radial-gradient(900px 500px at 90% -10%,rgba(var(--amber),.12),transparent 60%),var(--bg);background-attachment:fixed;color:var(--text);
      font:15px/1.45 -apple-system,BlinkMacSystemFont,"SF Pro Text","Segoe UI Variable Text","Segoe UI",Roboto,sans-serif;-webkit-font-smoothing:antialiased}
    .wrap{max-width:520px;margin:0 auto;padding:calc(22px + env(safe-area-inset-top)) 18px calc(40px + env(safe-area-inset-bottom))}
    .logo{width:52px;height:52px;border-radius:16px;display:grid;place-items:center;background:rgb(var(--amber));color:#1b1206;box-shadow:0 0 34px rgba(var(--amber),.45);margin-bottom:16px}
    .logo svg{width:28px;height:28px}
    h1{font:700 32px/1.1 -apple-system,BlinkMacSystemFont,"SF Pro Display","Segoe UI Variable Display","Segoe UI",Roboto,sans-serif;letter-spacing:-.03em;margin:0 0 6px}
    .lead{color:var(--muted);margin:0 0 22px}
    .card{background:var(--surface);border:1px solid var(--line);border-radius:22px;padding:16px;margin:0 0 14px}
    .card h2{font-size:13px;font-weight:600;color:var(--muted);text-transform:uppercase;letter-spacing:.06em;margin:0 0 12px}
    label.f{display:block;font-size:13px;color:var(--muted);margin:12px 2px 6px}
    input[type=text],input[type=password],input[type=number]{width:100%;padding:13px 14px;border-radius:14px;border:1px solid var(--line2);background:transparent;color:inherit;font:inherit;font-size:16px;outline:none;transition:border-color .2s}
    input:focus{border-color:rgba(var(--amber),.85)}
    .seg{display:flex;gap:4px;padding:4px;border-radius:14px;background:var(--surface);border:1px solid var(--line)}
    .seg label{flex:1;position:relative}
    .seg input{position:absolute;opacity:0;inset:0;margin:0;cursor:pointer}
    .seg span{display:block;text-align:center;padding:10px 6px;border-radius:10px;font-weight:600;font-size:14px;color:var(--muted);transition:background .25s,color .25s}
    .seg input:checked+span{background:var(--surface2);color:var(--text);box-shadow:0 1px 0 var(--line2) inset,0 4px 14px rgba(0,0,0,.18)}
    button{font:inherit;border:0;cursor:pointer;border-radius:14px;padding:13px 16px;font-weight:600;font-size:15px;transition:transform .15s var(--ease),background .25s,color .25s}
    button:active{transform:scale(.97)}
    .live-row{display:flex;gap:10px}
    .live-row button{flex:1}
    #pwrBtn{background:var(--surface2);color:var(--text);border:1px solid var(--line)}
    #pwrBtn.on{background:rgb(var(--amber));color:#1b1206;box-shadow:0 0 26px rgba(var(--amber),.45)}
    #invBtn{background:transparent;color:var(--text);border:1px solid var(--line2)}
    #invBtn.on{background:var(--text);color:var(--bg)}
    #invBtn[hidden]{display:none}
    .test-btn{width:100%;margin-top:10px;background:transparent;color:var(--text);border:1px solid var(--line2)}
    .hint{color:var(--muted);font-size:13px;margin:8px 2px 0}
    #testStatus{font-size:13px;color:var(--muted);min-height:1.2em;margin:6px 2px 0}
    .note{border-radius:18px;padding:14px 16px;font-size:14px;line-height:1.5;margin:0 0 14px;background:linear-gradient(160deg,rgba(90,140,255,.16),var(--surface) 70%);border:1px solid rgba(110,150,255,.3)}
    .note.bad{background:linear-gradient(160deg,rgba(255,80,80,.18),var(--surface) 70%);border-color:rgba(255,90,90,.35)}
    details{margin:0 0 14px}
    summary{cursor:pointer;list-style:none;padding:12px 4px;color:var(--muted);font-weight:600;display:flex;justify-content:space-between}
    summary::-webkit-details-marker{display:none}
    summary:after{content:"＋";font-weight:400}
    details[open] summary:after{content:"−"}
    .save{width:100%;padding:16px;font-size:17px;background:var(--text);color:var(--bg);margin-top:6px}
  </style>
</head>
<body>
<div class="wrap">
<div class="logo"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M9 18h6M10 21h4"/><path d="M12 3a6 6 0 0 0-3.6 10.8c.6.5 1 1.2 1.1 2V16h5v-.2c.1-.8.5-1.5 1.1-2A6 6 0 0 0 12 3z"/></svg></div>
<h1>Настройка модуля</h1>
<p class="lead">Wi-Fi вводится один раз — остальные модули дома получат его сами.</p>

{{sharenote}}

<form id="setupForm" action="{{action}}" method="POST">
  <div class="card">
    <h2>Сеть</h2>
    <label class="f">Wi-Fi (2.4 ГГц)</label>
    <input type="text" name="ssid" value="{{ssid}}" required autocomplete="off" autocapitalize="off">
    <label class="f">Пароль</label>
    <input type="password" name="pass" placeholder="оставь пустым, чтобы не менять">
  </div>

  <div class="card">
    <h2>Модуль</h2>
    <label class="f">Название (комната)</label>
    <input type="text" name="name" value="{{name}}" maxlength="24" required>
    <label class="f">Что подключено</label>
    <div class="seg">
      <label><input type="radio" name="type" value="relay" {{checkedRelay}}><span>Свет · реле</span></label>
      <label><input type="radio" name="type" value="rgb" {{checkedRgb}}><span>RGB-лента</span></label>
      <label><input type="radio" name="type" value="button" {{checkedButton}}><span>Кнопка</span></label>
    </div>
  </div>

  <div class="card" id="live">
    <h2>Проверка прямо сейчас</h2>
    <div class="live-row">
      <button type="button" id="pwrBtn" onclick="livePower()">Включить</button>
      <button type="button" id="invBtn" onclick="liveInvert()">Инверсия: выкл</button>
    </div>
    <p class="hint" id="liveHint"></p>
    <button type="button" class="test-btn" onclick="runTest()">Мигнуть 5 раз</button>
    <div id="testStatus"></div>
    
  </div>
    <div class="card" id="btnsec" style="display:none">
    <h2>Сенсорная кнопка (TTP223)</h2>
    <label class="f">Управляем модуль</label>
    <select id="btntarget" style="width:100%;padding:13px 14px;border-radius:14px;border:1px solid var(--line2);background:transparent;color:inherit;font:inherit;font-size:16px"></select>
    <div class="live-row" style="margin-top:10px">
      <button type="button" onclick="loadBtnInfo()">Обновить список</button>
      <button type="button" onclick="saveBtnBind()">Привязать</button>
    </div>
    <p class="hint" id="btnbindres"></p>
    <p class="hint" id="btnstate"></p>
  </div>
  <input type="hidden" name="invert" id="invField" value="{{invertVal}}">

  <details>
    <summary>Дополнительно</summary>
    <div class="card">
      <label class="f">Роль</label>
      <div class="seg">
        <label><input type="radio" name="role" value="slave" {{checkedSlave}}><span>Обычный</span></label>
        <label><input type="radio" name="role" value="master" {{checkedMaster}}><span>Мастер (прошивки)</span></label>
      </div>
      <label class="f">Пин данных RGB-ленты (GPIO 0–10)</label>
      <input type="number" name="ledpin" min="0" max="10" value="{{ledpin}}">
      <label class="f">Ключ OTA — общий для всей сети, необязательно</label>
      <input type="text" name="otakey" placeholder="оставь пустым, чтобы не менять" value="{{keyfield}}">
      <p class="hint">Один и тот же ключ на всех модулях, иначе мастер не сможет их обновить.{{keyhint}}</p>
    </div>
  </details>

  {{adminkey}}

  <button type="submit" class="save">Сохранить и перезагрузить</button>
</form>
</div>
<script>
const CURRENT_TYPE = "{{currentType}}";
let live = {power: false, invert: {{invertVal}} === 1};

function keyBody() {
  const b = new URLSearchParams();
  const k = document.querySelector('input[name=key]');
  if (k && k.value) b.set('key', k.value);
  return b;
}

function paintLive() {
  const isRelay = CURRENT_TYPE !== 'rgb';
  const pwr = document.getElementById('pwrBtn');
  pwr.textContent = live.power ? 'Выключить' : 'Включить';
  pwr.classList.toggle('on', live.power);
  const inv = document.getElementById('invBtn');
  inv.hidden = !isRelay;
  inv.textContent = 'Инверсия: ' + (live.invert ? 'вкл' : 'выкл');
  inv.classList.toggle('on', live.invert);
  document.getElementById('invField').value = live.invert ? '1' : '0';
  document.getElementById('liveHint').textContent = isRelay
    ? 'Сейчас реле ' + (live.power ? 'ВКЛЮЧЕНО' : 'ВЫКЛЮЧЕНО') + '. Если свет делает наоборот — нажми «Инверсия». Применяется сразу, без перезагрузки.'
    : 'Включает и выключает ленту прямо сейчас.';
}

async function loadLive() {
  try {
    const d = await (await fetch('/settings')).json();
    live.power = !!d.power;
    live.invert = !!d.invert;
  } catch (e) {}
  paintLive();
}

async function livePower() {
  try {
    const t = await (await fetch(live.power ? '/off' : '/on')).text();
    live.power = t.trim() === 'ON';
  } catch (e) {}
  paintLive();
}

async function liveInvert() {
  const b = keyBody();
  b.set('invert', live.invert ? '0' : '1');
  try {
    const r = await fetch('/settings', {method: 'POST', body: b});
    if (r.status === 401) { alert('Сначала введите текущий ключ OTA внизу формы'); return; }
    if (r.ok) live.invert = !live.invert;
  } catch (e) {}
  paintLive();
}

function runTest() {
  const st = document.getElementById('testStatus');
  const chosen = document.querySelector('input[name=type]:checked');
  const note = chosen && chosen.value !== CURRENT_TYPE
    ? ' (тест идёт по сохранённому типу — «' + (CURRENT_TYPE === 'rgb' ? 'RGB' : 'реле') + '»; новый тип заработает после сохранения)'
    : '';
  st.textContent = 'Мигаю...' + note;
  fetch('/test')
    .then(r => { st.textContent = (r.ok ? 'Мигает 5 раз (~5 с)' : 'Ошибка: ' + r.status) + note; })
    .catch(() => { st.textContent = 'Нет связи с модулем'; });
}

paintLive();
loadLive();
</script>
</body>
</html>
)rawliteral";

  page.replace("{{ssid}}", htmlEscape(prefs.isKey("ssid") ? prefs.getString("ssid", "") : String("")));
  page.replace("{{name}}", htmlEscape(deviceName));
  page.replace("{{checkedSlave}}", checkedSlave);
  page.replace("{{checkedMaster}}", checkedMaster);
  page.replace("{{checkedRelay}}", checkedRelay);
  page.replace("{{checkedRgb}}", checkedRgb);
  page.replace("{{checkedButton}}", checkedButton);
  page.replace("{{invertVal}}", prefs.getBool("invert", false) ? "1" : "0");
  page.replace("{{ledpin}}", String(prefs.getUChar("ledpin", 0)));
  page.replace("{{keyfield}}", "");
  page.replace("{{currentType}}", currentType);
  page += buttonConfigUi();
  return page;
}

static void handleConfigForm(AsyncWebServerRequest* r, const String& action) {
  String page = renderConfigPage();
  page.replace("{{action}}", action);
  // Only a factory-fresh module listens for Wi-Fi from its neighbours.
  bool fresh = !prefs.isKey("ssid");
  String failNote;
  if (!fresh && lastStaFailReason) {
    failNote = "<p class=\"note bad\"><b>Не подключился к «" + htmlEscape(prefs.getString("ssid", "")) +
               "»:</b> " + staFailText(lastStaFailReason) + " (код " + String(lastStaFailReason) +
               "). Поправь и сохрани — или подожди: через 3 минуты модуль попробует ещё раз сам.</p>";
  }
  page.replace(
    "{{sharenote}}",
    !fresh ? failNote :
    fresh
      ? "<p class=\"note\"><b>Уже есть настроенный модуль дома?</b> Тогда тут ничего вводить не надо: "
        "открой его страницу — там появится «Новый модуль» с кнопкой «Подключить», и он передаст этому "
        "модулю Wi-Fi сам. Первые 30 минут после настройки модуль раздаёт Wi-Fi новым соседям "
        "автоматически.</p>"
      : ""
  );
  // The fallback setup AP (see netStartApMode) keeps every saved setting,
  // including the key, so it's required on /save as well as /config — an open
  // setup AP must not let anyone nearby reconfigure a deployed module.
  bool needsKey = otaKey().length() > 0;
  page.replace(
    "{{keyhint}}",
    needsKey ? " На этом модуле ключ уже задан — понадобится ввести его ниже, чтобы сохранить изменения." : ""
  );
  page.replace(
    "{{adminkey}}",
    needsKey
      ? "<div class=\"card\"><label class=\"f\">Текущий ключ OTA (для подтверждения)</label><input type=\"text\" name=\"key\" required></div>"
      : ""
  );
  r->send(200, "text/html; charset=utf-8", page);
}

static void handleConfigSave(AsyncWebServerRequest* r) {
  if (!adminKeyOk(r)) {
    r->send(401, "text/plain; charset=utf-8", "Неверный ключ OTA");
    return;
  }

  String ssid, pass, name, roleVal, typeVal, otakey, ledpinStr;
  if (r->hasParam("ssid", true)) ssid = r->getParam("ssid", true)->value();
  if (r->hasParam("pass", true)) pass = r->getParam("pass", true)->value();
  if (r->hasParam("name", true)) name = r->getParam("name", true)->value();
  if (r->hasParam("role", true)) roleVal = r->getParam("role", true)->value();
  if (r->hasParam("type", true)) typeVal = r->getParam("type", true)->value();
  if (r->hasParam("otakey", true)) otakey = r->getParam("otakey", true)->value();
  if (r->hasParam("ledpin", true)) ledpinStr = r->getParam("ledpin", true)->value();
  // Hidden field driven by the live «Инверсия» button ("0"/"1"); older pages
  // sent a checkbox that was simply present ("1") or absent.
  bool invert = r->hasParam("invert", true) && r->getParam("invert", true)->value() == "1";

  if (ssid == "") {
    r->send(400, "text/plain; charset=utf-8", "SSID обязателен");
    return;
  }

  // Blank password/key fields mean "keep the current value", so renaming a
  // module doesn't force retyping the WiFi password every time.
  if (pass.length() == 0) pass = prefs.getString("pass", "");
  if (otakey.length() == 0) otakey = otaKey();
  uint8_t ledpin = ledpinStr.length() ? (uint8_t)ledpinStr.toInt() : prefs.getUChar("ledpin", 0);
  name.trim();
  name = utf8Truncate(name, NAME_MAX_BYTES);

  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  prefs.putString("name", name.length() > 0 ? name : defaultModuleName());
  prefs.putString("role", roleVal == "master" ? "master" : "slave");
  prefs.putString("type", typeVal == "rgb" ? "rgb" : (typeVal == "button" ? "button" : "relay"));
  prefs.putString("otakey", otakey);
  prefs.putBool("invert", invert);
  prefs.putUChar("ledpin", ledpin);

  // First module set up by hand (setup AP form): after the reboot it hands the
  // network to new modules nearby on its own for a while.
  bool fromSetupAp = r->url() == "/save";
  if (fromSetupAp) provisionShareAfterReboot();

  r->send(
    200, "text/plain; charset=utf-8",
    fromSetupAp
      ? "Сохранено. Перезагрузка...\n\nСледующие 30 минут этот модуль сам раздаёт Wi-Fi новым модулям рядом — просто включай их в розетку."
      : "Сохранено. Перезагрузка..."
  );
  // Restart from loop() shortly after, not here: this handler runs on the
  // AsyncTCP task, and blocking it with delay()+restart() can tear the
  // connection down before the response actually reaches the client.
  restartAtMs = millis() + 800;
}

// ── /settings: JSON for the dashboard's ⚙ dialog and the setup page ──

static bool paramPresent(AsyncWebServerRequest* r, const char* k) {
  return r->hasParam(k, true) || r->hasParam(k);
}

static String paramValue(AsyncWebServerRequest* r, const char* k) {
  if (r->hasParam(k, true)) return r->getParam(k, true)->value();
  if (r->hasParam(k)) return r->getParam(k)->value();
  return "";
}

static void handleSettingsGet(AsyncWebServerRequest* r) {
  JsonDocument doc;
  doc["api"] = 2;
  doc["name"] = deviceName;
  doc["type"] = moduleType;
  doc["savedType"] = prefs.getString("type", "relay");
  doc["role"] = role;
  doc["invert"] = moduleType == "rgb" ? prefs.getBool("invert", false) : relayIsInverted();
  doc["ledpin"] = prefs.getUChar("ledpin", 0);
  doc["power"] = moduleType == "rgb" ? rgbPower : relayState;
  doc["fw"] = FIRMWARE_VERSION;
  doc["mac"] = WiFi.macAddress();
  doc["id"] = macShortId();
  doc["host"] = apModeActive ? String("") : mdnsHost() + ".local";
  doc["keyRequired"] = otaKey().length() > 0;
  doc["ap"] = apModeActive;
  doc["up"] = millis() / 1000;
  doc["wifiFail"] = lastStaFailReason;
  doc["heap"] = ESP.getFreeHeap();
  String buf;
  serializeJson(doc, buf);
  r->send(200, "application/json; charset=utf-8", buf);
}

// Form fields, all optional: name, invert (0/1), type (relay/rgb),
// ledpin (0-10), role (slave/master), key. Name and invert apply at once;
// type, LED pin (on an RGB module) and role need a reboot, which this
// schedules and reports as {"reboot":true}.
static void handleSettingsPost(AsyncWebServerRequest* r) {
  if (!adminKeyOk(r)) {
    r->send(401, "application/json; charset=utf-8", "{\"ok\":false,\"error\":\"key\"}");
    return;
  }
  bool reboot = false;

  if (paramPresent(r, "name")) {
    String n = paramValue(r, "name");
    n.trim();
    n = utf8Truncate(n, NAME_MAX_BYTES);
    if (n.length() && n != deviceName) {
      prefs.putString("name", n);
      deviceName = n;
      discoveryAnnounceSoon();
      mdnsRefreshSoon();
    }
  }

  if (paramPresent(r, "invert")) {
    bool inv = paramValue(r, "invert") == "1";
    if (moduleType == "rgb") prefs.putBool("invert", inv);
    else relaySetInverted(inv);
  }

  String newType = prefs.getString("type", "relay");
  if (paramPresent(r, "type")) {
    String t = paramValue(r, "type");
    if (t != "rgb" && t != "button") t = "relay";
    if (t != newType) {
      prefs.putString("type", t);
      newType = t;
    }
  }
  if (newType != moduleType) reboot = true;

  if (paramPresent(r, "ledpin")) {
    long pin = paramValue(r, "ledpin").toInt();
    if (pin >= 0 && pin <= 10 && pin != prefs.getUChar("ledpin", 0)) {
      prefs.putUChar("ledpin", (uint8_t)pin);
      if (newType == "rgb") reboot = true;
    }
  }

  if (paramPresent(r, "role")) {
    String ro = paramValue(r, "role") == "master" ? "master" : "slave";
    if (ro != role) {
      prefs.putString("role", ro);
      reboot = true;
    }
  }

  r->send(200, "application/json; charset=utf-8", reboot ? "{\"ok\":true,\"reboot\":true}" : "{\"ok\":true,\"reboot\":false}");
  if (reboot) restartAtMs = millis() + 800;
}

void netTick() {
  if (restartAtMs && millis() >= restartAtMs) {
    ESP.restart();
  }

  // Fallback AP on a module that already has credentials: nobody is setting
  // it up, so reboot and try the saved network again.
  if (apModeActive && apHasSavedWifi) {
    if (WiFi.softAPgetStationNum() > 0) {
      apIdleSince = millis();
    } else if (millis() - apIdleSince > AP_FALLBACK_RETRY_MS) {
      ESP.restart();
    }
  }
}

bool netIsApMode() {
  return apModeActive;
}

// Available in every mode: lets you rename/re-role/re-key an already
// configured module without physical USB access.
void netRegisterConfigRoutes() {
  server.on("/config", HTTP_GET, [](AsyncWebServerRequest* r) {
    handleConfigForm(r, "/config");
  });
  server.on("/config", HTTP_POST, handleConfigSave);

  server.on("/settings", HTTP_GET, handleSettingsGet);
  server.on("/settings", HTTP_POST, handleSettingsPost);

  // Open like /toggle: it only blinks the output, changes no settings.
  server.on("/test", HTTP_GET, [](AsyncWebServerRequest* r) {
    if (moduleType == "rgb") rgbTestStart();
    else relayTestStart();
    r->send(200, "text/plain; charset=utf-8", "OK");
  });
  buttonRegisterInfoRoutes();
}

void netStartApMode() {
  apModeActive = true;
  apIdleSince = millis();
  // A factory-fresh module also listens for a neighbour handing it the Wi-Fi
  // (provision.cpp): that needs the STA interface up next to the AP.
  apHasSavedWifi = prefs.isKey("ssid") && prefs.getString("ssid", "") != "";
  bool fresh = !apHasSavedWifi;
  WiFi.disconnect(true);
  WiFi.mode(fresh ? WIFI_AP_STA : WIFI_AP);
  WiFi.softAPConfig(apIP, apIP, apSubnet);
  WiFi.softAP(apSSID);

  server.on("/", HTTP_GET, [](AsyncWebServerRequest* r) {
    handleConfigForm(r, "/save");
  });
  server.on("/save", HTTP_POST, handleConfigSave);
  netRegisterConfigRoutes();
  // /on, /off, /toggle for the live «Включить» button on the setup page.
  if (moduleType == "rgb") { rgbRegisterRoutes(); }
  else if (moduleType == "button") { buttonRegisterRoutes(); }
  else { relayRegisterRoutes(); }

  ws.onEvent(wsOnEvent);
  server.addHandler(&ws);

  server.begin();
  DefaultHeaders::Instance().addHeader("Access-Control-Allow-Origin", "*");

  if (fresh) provisionBeginNewcomer();
}

void netAllowOldWpa() {
  // The Arduino core refuses anything below WPA2 by default, so a router whose
  // 2.4 GHz band is set to plain WPA ("WPA-Personal", even with AES/CCMP) is
  // never joined: the module just falls back to its setup AP forever.
  WiFi.setMinSecurity(WIFI_AUTH_WPA_PSK);
}

bool netConnectSTA(const String& ssid, const String& pass) {
  static bool hooked = false;
  if (!hooked) {
    hooked = true;
    WiFi.onEvent(
      [](arduino_event_id_t, arduino_event_info_t info) { lastStaFailReason = info.wifi_sta_disconnected.reason; },
      ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  }
  lastStaFailReason = 0;
  WiFi.mode(WIFI_STA);
  netAllowOldWpa();
  WiFi.begin(ssid.c_str(), pass.c_str());
  WiFi.setSleep(false);

  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 14000) {
    delay(400);
    healthFeedWatchdog();  // this runs before loop() starts feeding it
  }
  bool ok = WiFi.status() == WL_CONNECTED;
  if (ok) lastStaFailReason = 0;
  else if (!lastStaFailReason) lastStaFailReason = WIFI_REASON_NO_AP_FOUND;
  return ok;
}

void netComputeBroadcastIP() {
  broadcastIP = WiFi.localIP();
  IPAddress subnet = WiFi.subnetMask();
  for (int i = 0; i < 4; i++) {
    broadcastIP[i] = (broadcastIP[i] & subnet[i]) | (~subnet[i]);
  }
}
