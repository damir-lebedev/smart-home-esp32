#include "web_ui.h"
#include "globals.h"
#include "discovery.h"
#include <ArduinoJson.h>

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
// control the whole fleet from its own page. Only role=="master" reveals the
// network firmware panel in the footer, since /fleet/* stays master-only
// (see ota.cpp) — a slave's copy of that panel would just get 401/400s.
void webUiRegisterDashboardRoute() {
  server.on("/", HTTP_GET, [](AsyncWebServerRequest* r) {
    String html = R"rawliteral(
<!DOCTYPE html>
<html lang="ru">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>SmartModule — Управление</title>
<style>
  :root{--bg:#f0f2f5;--card:#fff;--pri:#1a73e8;--on:#34a853;--off:#ea4335;--gray:#5f6368;}
  body{font-family:system-ui,sans-serif;background:var(--bg);margin:0;padding:20px;color:#202124;}
  h1{text-align:center;margin-bottom:32px;}
  h2{font-size:1.2em;}
  .toolbar{text-align:center;margin-bottom:32px;}
  .big-btn{padding:14px 32px;font-size:17px;border:none;border-radius:10px;color:white;cursor:pointer;margin:0 12px;}
  .all-on{background:var(--on);}
  .all-off{background:var(--off);}
  .grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(320px,1fr));gap:20px;}
  .module-card{background:var(--card);border-radius:16px;padding:20px;box-shadow:0 2px 10px rgba(0,0,0,0.08);text-align:center;}
  .module-card h3{margin:0 0 12px;font-size:1.4em;}
  .status{font-size:1.3em;font-weight:600;margin:12px 0;}
  .indicator{font-size:3.8em;margin:8px 0;min-height:1.2em;}
  .tappable{cursor:pointer;border-radius:12px;transition:opacity .1s;}
  .tappable:active{opacity:0.7;}
  .offline .status{color:#d93025 !important;}
  .offline .indicator{opacity:0.4;}
  .ota-panel{background:var(--card);border-radius:16px;padding:20px;box-shadow:0 2px 10px rgba(0,0,0,0.08);max-width:640px;margin:24px auto 0;}
  .ota-panel input[type=file]{width:100%;margin:8px 0;}
  .ota-panel button{padding:10px 18px;border:none;border-radius:8px;background:var(--pri);color:white;cursor:pointer;margin:6px 6px 6px 0;}
  .ota-panel label{display:block;margin:10px 0;}
  #fwInfo, #deployStatus{font-size:14px;color:var(--gray);margin-top:8px;}
  .deploy-row{padding:4px 0;}
  .footer-row{margin:32px 0 0;text-align:center;font-size:13px;display:flex;gap:18px;justify-content:center;flex-wrap:wrap;}
  .footer-row a{color:var(--gray);cursor:pointer;text-decoration:underline;}
  .hidden{display:none;}
  .module-card{position:relative;}
  .gear{position:absolute;top:10px;right:10px;width:42px;height:42px;border-radius:50%;border:none;background:#f1f3f4;font-size:21px;line-height:42px;padding:0;cursor:pointer;color:#3c4043;}
  .gear:hover{background:#e3e5e8;}
  .btn{padding:9px 16px;border:none;border-radius:8px;background:var(--pri);color:#fff;cursor:pointer;font-size:15px;}
  .btn.ghost{background:#fff;color:var(--pri);border:1px solid var(--pri);}
  .btn.warn{background:#fbbc05;color:#202124;}
  .btn.ok{background:var(--on);}
  .muted{color:var(--gray);font-size:13px;}
  .newbox{max-width:900px;margin:0 auto 28px;background:#e8f0fe;border-radius:16px;padding:16px 20px;}
  .newbox.hidden{display:none;}
  .newbox h2{margin:0 0 6px;font-size:1.1em;}
  .nc-top{display:flex;flex-wrap:wrap;gap:10px;align-items:center;justify-content:space-between;margin-bottom:6px;}
  .nc-row{display:flex;flex-wrap:wrap;gap:8px;align-items:center;padding:10px 0;border-top:1px solid rgba(0,0,0,.08);}
  .nc-name{flex:1 1 150px;font-weight:600;}
  .nc-row input{flex:1 1 150px;min-width:0;padding:8px 10px;border:1px solid #ccc;border-radius:8px;font-size:15px;}
  .modal-bg{position:fixed;inset:0;background:rgba(0,0,0,.45);display:flex;align-items:center;justify-content:center;padding:16px;z-index:10;}
  .modal-bg.hidden{display:none;}
  .modal{background:#fff;border-radius:16px;padding:20px;width:100%;max-width:420px;max-height:92vh;overflow:auto;box-sizing:border-box;}
  .modal h2{margin:0 0 2px;font-size:1.25em;padding-right:8px;}
  .modal label{display:block;margin:16px 0 6px;font-weight:600;}
  .modal input[type=text],.modal input[type=number]{width:100%;padding:10px;border:1px solid #ccc;border-radius:8px;font-size:16px;box-sizing:border-box;}
  .modal .row{display:flex;gap:8px;margin-top:12px;flex-wrap:wrap;}
  .modal .row .btn{flex:1;padding:11px 14px;}
  .modal summary{cursor:pointer;margin-top:16px;font-weight:600;}
  .seg{display:flex;border:1px solid var(--pri);border-radius:8px;overflow:hidden;}
  .seg button{flex:1;padding:10px;border:none;background:#fff;color:var(--pri);font-size:15px;cursor:pointer;}
  .seg button.on{background:var(--pri);color:#fff;}
  #setMsg{min-height:1.3em;margin-top:12px;font-size:14px;color:var(--gray);}
</style>
</head>
<body>
<h1>Управление домом</h1>

<div class="toolbar">
  <button class="big-btn all-on" onclick="allCmd('on')">ВКЛ ВСЁ</button>
  <button class="big-btn all-off" onclick="allCmd('off')">ВЫКЛ ВСЁ</button>
</div>

<div class="newbox hidden" id="newBox"></div>

<div class="grid" id="grid"></div>

<div class="footer-row">
  <a onclick="shareFor(30)">＋ Добавить новые модули</a>
  <a href="/config">Настройки этого модуля (Wi-Fi, ключ)</a>
  <a id="masterLink" class="hidden"></a>
  <a id="fwLink" class="hidden" onclick="toggleSettings()">Настройки, прошивка</a>
</div>

<div class="modal-bg hidden" id="setBg" onclick="if(event.target===this)closeSettings()">
  <div class="modal" role="dialog" aria-modal="true" aria-labelledby="setTitle">
    <h2 id="setTitle">Настройки</h2>
    <div class="muted" id="setSub"></div>
    <div class="muted hidden" id="setHost" style="margin-top:6px"></div>
    <div id="setBody" class="hidden">
      <label for="setName">Название</label>
      <input type="text" id="setName" maxlength="24" autocomplete="off">
      <div id="setRelay">
        <label>Проверка</label>
        <div class="row" style="margin-top:0">
          <button class="btn ghost" id="setPowerBtn" onclick="setPower()">Включить</button>
          <button class="btn warn" onclick="setBlink()">Мигнуть 5 раз</button>
        </div>
        <label>Инверсия реле</label>
        <div class="seg">
          <button id="invOff" onclick="setInvert(false)">Обычное</button>
          <button id="invOn" onclick="setInvert(true)">Инвертировано</button>
        </div>
        <div class="muted" style="margin-top:6px">На экране «Включено», а свет не горит? Переключи — срабатывает сразу, без перезагрузки.</div>
      </div>
      <div id="setRgb">
        <div class="row"><button class="btn warn" onclick="setBlink()">Мигнуть 5 раз</button></div>
      </div>
      <details id="setTypeBox">
        <summary>Тип модуля</summary>
        <div class="seg" style="margin-top:10px">
          <button id="typeRelay" onclick="pickType('relay')">Реле</button>
          <button id="typeRgb" onclick="pickType('rgb')">RGB-лента</button>
        </div>
        <div id="pinRow"><label for="setPin">GPIO ленты (0–10)</label><input type="number" id="setPin" min="0" max="10"></div>
        <div class="muted" style="margin-top:6px">Тип — это железо (реле или адресная лента), а не название. Применяется после перезагрузки модуля (~15 с).</div>
      </details>
      <div class="row">
        <button class="btn" onclick="saveSettings()">Сохранить</button>
        <button class="btn ghost" onclick="closeSettings()">Закрыть</button>
      </div>
    </div>
    <div id="setMsg"></div>
  </div>
</div>

<div class="ota-panel hidden" id="otaPanel">
  <h2>Обновление прошивки по сети</h2>
  <input type="file" id="fwFile" accept=".bin">
  <button onclick="uploadFirmware()">Загрузить .bin на мастер</button>
  <div id="fwInfo"></div>
  <label><input type="checkbox" id="includeSelf" checked> Обновить и этот модуль (мастер) — последним</label>
  <button onclick="deployFirmware()">Обновить всю сеть</button>
  <div id="deployStatus"></div>
</div>

<script>
const MY_ROLE = "{{role}}";
const OWN_IP = "{{ownip}}";

if (MY_ROLE === "master") {
  document.getElementById('fwLink').classList.remove('hidden');
}

function toggleSettings() {
  document.getElementById('otaPanel').classList.toggle('hidden');
}

async function loadMaster() {
  try {
    const r = await fetch('/master');
    const d = await r.json();
    const link = document.getElementById('masterLink');
    if (d.ip && d.ip !== OWN_IP) {
      link.textContent = `🏠 Мастер (${d.name})`;
      link.href = `http://${d.ip}/`;
      link.classList.remove('hidden');
    } else {
      link.classList.add('hidden');
    }
  } catch (e) {}
}

let modules = [];

function safeId(ip) {
  return ip.replace(/\./g, '_');
}

function cmd(ip, act) {
  fetch(`http://${ip}/${act}`).then(() => {
    updateStatus({ip: ip});
  }).catch(e => console.log("cmd error", e));
}

function allCmd(act) {
  modules.forEach(m => cmd(m.ip, act));
}

function esc(s) {
  return String(s).replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
}

// Admin calls (settings, Wi-Fi sharing) as plain form POSTs: a "simple" CORS
// request, so the dashboard on one module can change another module directly.
// The OTA key, if the network has one, is asked once and kept in this browser.
const KEY_LS = 'smartmodule_key';
async function post(url, data) {
  const body = new URLSearchParams(data || {});
  const k = localStorage.getItem(KEY_LS);
  if (k) body.set('key', k);
  let r;
  try { r = await fetch(url, {method: 'POST', body}); } catch (e) { return null; }
  if (r.status === 401) {
    const nk = prompt('Нужен ключ OTA этой сети (один раз, браузер его запомнит):');
    if (nk) { localStorage.setItem(KEY_LS, nk); return post(url, data); }
  }
  return r;
}

async function fillCard(div, m) {
  const sid = safeId(m.ip);
  try {
    const resp = await fetch(`http://${m.ip}/ui`);
    let htmlFrag = await resp.text();

    htmlFrag = htmlFrag.replace(/{{ip}}/g, m.ip);
    htmlFrag = htmlFrag.replace(/{{safeid}}/g, sid);
    htmlFrag = htmlFrag.replace(/{{name}}/g, esc(m.name));

    div.innerHTML = htmlFrag;
    div.classList.remove('offline');
  } catch(e) {
    div.innerHTML = `<h3>${esc(m.name)}</h3><div class="status">Нет связи</div><div class="indicator">❌</div>`;
    div.classList.add('offline');
  }
  // Added here, not in /ui, so it shows on modules with older firmware too.
  const g = document.createElement('button');
  g.className = 'gear';
  g.title = 'Настройки';
  g.setAttribute('aria-label', 'Настройки');
  g.textContent = '⚙';
  g.onclick = (ev) => { ev.stopPropagation(); openSettings(m.ip); };
  div.appendChild(g);
}

async function loadModuleCard(m) {
  const sid = safeId(m.ip);
  const existingCard = document.getElementById('card_' + sid);
  if (existingCard) {
    // Renamed elsewhere (or from another dashboard): redraw the tile.
    if (existingCard.dataset.name !== m.name) {
      existingCard.dataset.name = m.name;
      await fillCard(existingCard, m);
    }
    return;
  }

  const grid = document.getElementById('grid');
  const div = document.createElement('div');
  div.className = 'module-card';
  div.id = 'card_' + sid;
  div.dataset.name = m.name;
  await fillCard(div, m);

  grid.appendChild(div);
  updateStatus(m);
}

// ── ⚙ settings dialog (talks to the module's own /settings) ──

let setIp = null, setData = null, pickedType = 'relay';

function $(id) { return document.getElementById(id); }

async function openSettings(ip) {
  setIp = ip; setData = null;
  $('setBg').classList.remove('hidden');
  $('setBody').classList.add('hidden');
  $('setTitle').textContent = 'Настройки';
  $('setSub').textContent = ip;
  $('setMsg').textContent = 'Загрузка…';
  try {
    const r = await fetch(`http://${ip}/settings`);
    if (!r.ok) throw new Error(r.status);
    setData = await r.json();
  } catch (e) {
    $('setMsg').innerHTML = `Этот модуль на старой прошивке — у него ещё нет быстрых настроек. ` +
      `Обнови его через «Настройки, прошивка» → «Обновить всю сеть» на мастере, ` +
      `или открой <a href="http://${ip}/config">старую страницу настроек</a>.`;
    return;
  }
  $('setName').value = setData.name;
  pickedType = setData.savedType || setData.type;
  $('setPin').value = setData.ledpin;
  $('setTypeBox').open = false;
  $('setMsg').textContent = '';
  renderSettings();
  $('setBody').classList.remove('hidden');
}

function renderSettings() {
  const d = setData;
  const isRgb = d.type === 'rgb';
  $('setTitle').textContent = d.name;
  $('setSub').textContent = `${setIp} · ${isRgb ? 'RGB-лента' : 'реле'} · ${d.id} · прошивка ${d.fw}`;
  // Name-based address: survives the router handing out another IP.
  $('setHost').classList.toggle('hidden', !d.host);
  if (d.host) $('setHost').innerHTML = `Для Siri / Команд: <b>http://${esc(d.host)}/toggle</b> (или /on, /off) — работает, даже если роутер сменит IP`;
  $('setRelay').classList.toggle('hidden', isRgb);
  $('setRgb').classList.toggle('hidden', !isRgb);
  $('setPowerBtn').textContent = d.power ? 'Выключить' : 'Включить';
  $('setPowerBtn').className = d.power ? 'btn ok' : 'btn ghost';
  $('invOff').classList.toggle('on', !d.invert);
  $('invOn').classList.toggle('on', !!d.invert);
  $('typeRelay').classList.toggle('on', pickedType !== 'rgb');
  $('typeRgb').classList.toggle('on', pickedType === 'rgb');
  $('pinRow').classList.toggle('hidden', pickedType !== 'rgb');
}

function closeSettings() {
  $('setBg').classList.add('hidden');
  setIp = null;
}

async function setPower() {
  try {
    const t = await (await fetch(`http://${setIp}/${setData.power ? 'off' : 'on'}`)).text();
    setData.power = t.trim() === 'ON';
  } catch (e) { $('setMsg').textContent = 'Нет связи с модулем'; return; }
  renderSettings();
  updateStatus({ip: setIp});
}

async function setInvert(v) {
  const r = await post(`http://${setIp}/settings`, {invert: v ? '1' : '0'});
  if (!r || !r.ok) { $('setMsg').textContent = 'Не получилось: ' + (r ? r.status : 'нет связи'); return; }
  setData.invert = v;
  $('setMsg').textContent = v ? 'Инверсия включена — проверь кнопкой «Включить».' : 'Инверсия выключена.';
  renderSettings();
}

function setBlink() {
  fetch(`http://${setIp}/test`).catch(() => {});
  $('setMsg').textContent = 'Мигает 5 раз (~5 с) — смотри, какой свет моргает.';
}

function pickType(t) { pickedType = t; renderSettings(); }

async function saveSettings() {
  const ip = setIp;
  const name = $('setName').value.trim();
  if (!name) { $('setMsg').textContent = 'Название не может быть пустым'; return; }
  const data = {name};
  if (pickedType !== (setData.savedType || setData.type)) data.type = pickedType;
  if (pickedType === 'rgb' && String($('setPin').value) !== String(setData.ledpin)) data.ledpin = $('setPin').value;
  $('setMsg').textContent = 'Сохраняю…';
  const r = await post(`http://${ip}/settings`, data);
  if (!r || !r.ok) { $('setMsg').textContent = 'Не сохранилось: ' + (r ? r.status : 'нет связи'); return; }
  const j = await r.json();
  setData.name = name;
  try { const s2 = await (await fetch(`http://${ip}/settings`)).json(); setData.host = s2.host; } catch (e) {}
  renderSettings();
  const card = document.getElementById('card_' + safeId(ip));
  if (j.reboot) {
    $('setMsg').textContent = 'Сохранено. Модуль перезагружается (~15 с)…';
    if (card) card.remove();
    setTimeout(refreshModules, 15000);
  } else {
    $('setMsg').textContent = 'Сохранено ✔';
    if (card) { card.dataset.name = name; fillCard(card, {ip, name}).then(() => updateStatus({ip})); }
  }
}

document.addEventListener('keydown', (e) => { if (e.key === 'Escape' && setIp) closeSettings(); });

// ── New modules nearby (Wi-Fi sharing over ESP-NOW, see provision.cpp) ──

const ncNames = {};   // what's typed into each newcomer's name field, by MAC
let ncJoinedSeen = new Set();

async function shareFor(min) {
  if (min > 0 && !confirm('Раздавать Wi-Fi новым модулям ' + min + ' минут?\n\nВсе ненастроенные модули рядом подключатся к сети сами — просто включи их в розетку.')) return;
  const r = await post('/provision/share', {min: String(min)});
  if (r && r.status === 404) { alert('Этот модуль на старой прошивке — раздача появится после обновления.'); return; }
  if (!r || !r.ok) { alert('Не получилось: ' + (r ? r.status : 'нет связи')); return; }
  refreshNewcomers();
}

async function ncJoin(mac) {
  const data = {mac};
  if (ncNames[mac]) data.name = ncNames[mac].trim();
  const r = await post('/provision/join', data);
  if (!r || !r.ok) alert('Не получилось: ' + (r ? await r.text() : 'нет связи'));
  refreshNewcomers();
}

// One by one, so each keeps the name typed for it.
async function ncJoinAll(macs) {
  for (const mac of macs) {
    const data = {mac};
    if (ncNames[mac]) data.name = ncNames[mac].trim();
    const r = await post('/provision/join', data);
    if (!r) break;
  }
  refreshNewcomers();
}

function ncBlink(mac) {
  post('/provision/blink', {mac});
}

async function refreshNewcomers() {
  const box = $('newBox');
  // Don't redraw under the cursor while a name is being typed.
  if (box.contains(document.activeElement) && document.activeElement.tagName === 'INPUT') return;
  let d;
  try { d = await (await fetch('/provision')).json(); } catch (e) { return; }
  const legacy = d.legacy || [];
  if (!d.ready || (!d.share && !d.newcomers.length && !legacy.length)) { box.classList.add('hidden'); return; }

  let h = '';
  if (d.share) {
    h += `<div class="nc-top"><span>📡 <b>Раздаю Wi-Fi</b> ещё ${Math.max(1, Math.ceil(d.shareLeft / 60))} мин — новые модули подключаются сами, просто включай их.</span>` +
         `<button class="btn ghost" onclick="shareFor(0)">Остановить</button></div>`;
  } else {
    h += `<div class="nc-top"><h2>🆕 Рядом новые модули</h2>` +
         `<button class="btn ghost" onclick="shareFor(30)">Раздавать всем 30 мин</button></div>`;
  }
  if (!d.canShare) h += `<div class="muted">Wi-Fi этого модуля нельзя раздать: пароль длиннее 64 символов или ключ OTA длиннее 40.</div>`;

  const waiting = d.newcomers.filter(n => n.state === 'waiting')
    .concat(legacy.filter(l => l.state === 'waiting' || l.state === 'failed'));
  const nameInput = (mac) => `<input placeholder="Название, напр. Кухня" maxlength="24" value="${esc(ncNames[mac] || '')}" oninput="ncNames['${mac}']=this.value">`;
  for (const l of legacy) {
    const title = `Модуль ${esc(l.id)} <span class="muted">· старая прошивка</span>`;
    if (l.state === 'joined') {
      h += `<div class="nc-row"><span class="nc-name">${l.name ? esc(l.name) : title}</span><span>✔ получил Wi-Fi, появится ниже через ~30 с. Потом обнови ему прошивку.</span></div>`;
      if (!ncJoinedSeen.has(l.mac)) { ncJoinedSeen.add(l.mac); setTimeout(refreshModules, 30000); setTimeout(refreshModules, 50000); }
    } else if (l.state === 'queued' || l.state === 'joining') {
      h += `<div class="nc-row"><span class="nc-name">${title}</span><span class="muted">подключаю через его точку доступа — эта страница пропадёт секунд на 15</span></div>`;
    } else {
      h += `<div class="nc-row"><span class="nc-name">${title}${l.state === 'failed' ? ' <span class="muted">· не вышло, ещё раз?</span>' : ''}</span>` +
           nameInput(l.mac) +
           `<button class="btn" onclick="ncJoin('${l.mac}')"${d.canShare ? '' : ' disabled'}>Подключить</button></div>`;
    }
  }
  for (const n of d.newcomers) {
    const title = `Модуль ${esc(n.id)}${n.type === 'rgb' ? ' · лента' : ''}`;
    if (n.state === 'joined') {
      h += `<div class="nc-row"><span class="nc-name">${n.name ? esc(n.name) : title}</span><span>✔ получил Wi-Fi, появится ниже через ~20 с</span></div>`;
      if (!ncJoinedSeen.has(n.mac)) { ncJoinedSeen.add(n.mac); setTimeout(refreshModules, 20000); setTimeout(refreshModules, 40000); }
    } else if (n.state === 'sending') {
      h += `<div class="nc-row"><span class="nc-name">${title}</span><span class="muted">передаю Wi-Fi…</span></div>`;
    } else {
      h += `<div class="nc-row"><span class="nc-name">${title}</span>` +
           nameInput(n.mac) +
           `<button class="btn warn" onclick="ncBlink('${n.mac}')">Мигнуть</button>` +
           `<button class="btn" onclick="ncJoin('${n.mac}')"${d.canShare ? '' : ' disabled'}>Подключить</button></div>`;
    }
  }
  if (waiting.length > 1 && d.canShare) {
    const macs = JSON.stringify(waiting.map(n => n.mac)).replace(/"/g, "'");
    h += `<div class="nc-row"><span class="nc-name"></span><button class="btn" onclick="ncJoinAll(${macs})">Подключить все (${waiting.length})</button></div>`;
  }
  box.innerHTML = h;
  box.classList.remove('hidden');
}

async function updateStatus(m) {
  const sid = safeId(m.ip);
  const card = document.getElementById('card_' + sid);
  if (!card) return;

  try {
    const r = await fetch(`http://${m.ip}/status`);
    const d = await r.json();
    const power = !!d.state?.power;

    const st = card.querySelector('.status');
    const ind = card.querySelector('.indicator');

    if (st && ind) {
      st.textContent = power ? 'ВКЛЮЧЕНО' : 'ВЫКЛЮЧЕНО';
      st.style.color = power ? 'var(--on)' : 'var(--off)';
      ind.textContent = power ? '💡' : '⚪';
      ind.style.color = power ? 'var(--on)' : 'var(--gray)';
      card.classList.remove('offline');
    }
  } catch(e) {
    const st = card.querySelector('.status');
    const ind = card.querySelector('.indicator');
    if (st) st.textContent = 'Нет связи';
    if (ind) ind.textContent = '❌';
    card.classList.add('offline');
  }
}

let refreshing = false;
async function refreshModules() {
  // An offline module can stall a pass for a while; two overlapping passes
  // would both create its tile.
  if (refreshing) return;
  refreshing = true;
  try {
    const resp = await fetch('/modules');
    const data = await resp.json();
    modules = data.modules;

    const grid = document.getElementById('grid');
    const currentIds = new Set(modules.map(m => safeId(m.ip)));
    Array.from(grid.children).forEach(child => {
      const sid = child.id.replace('card_', '');
      if (!currentIds.has(sid)) grid.removeChild(child);
    });

    for (const m of modules) {
      await loadModuleCard(m);
      updateStatus(m);
    }
  } catch(e) {
    console.log('Ошибка загрузки modules');
  }
  refreshing = false;
}

let ws = null;

function connectWebSocket() {
  const protocol = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
  const wsUrl = protocol + '//' + window.location.host + '/ws';

  ws = new WebSocket(wsUrl);

  ws.onopen = () => {
    console.log('WebSocket connected');
  };

  ws.onmessage = (event) => {
    try {
      const data = JSON.parse(event.data);
      if (data.event === 'state') {
        const sid = safeId(data.ip);
        const card = document.getElementById('card_' + sid);
        if (!card) return;

        const st = card.querySelector('.status');
        const ind = card.querySelector('.indicator');

        if (st && ind) {
          const power = data.power;
          st.textContent = power ? 'ВКЛЮЧЕНО' : 'ВЫКЛЮЧЕНО';
          st.style.color = power ? 'var(--on)' : 'var(--off)';
          ind.textContent = power ? '💡' : '⚪';
          ind.style.color = power ? 'var(--on)' : 'var(--gray)';
          card.classList.remove('offline');
        }
      }
    } catch(e) {
      console.error('WS parse error', e);
    }
  };

  ws.onclose = () => {
    console.log('WebSocket disconnected — reconnecting...');
    setTimeout(connectWebSocket, 2000);
  };

  ws.onerror = (err) => {
    console.error('WebSocket error', err);
    ws.close();
  };
}

async function uploadFirmware() {
  const f = document.getElementById('fwFile').files[0];
  if (!f) { alert('Выберите .bin файл'); return; }
  const fd = new FormData();
  fd.append('firmware', f, f.name);
  const info = document.getElementById('fwInfo');
  info.textContent = 'Загрузка...';
  try {
    const r = await fetch('/fleet/upload', {method: 'POST', body: fd});
    info.textContent = r.ok
      ? `Прошивка загружена (${f.size} байт). Можно запускать обновление сети.`
      : `Ошибка загрузки: ${r.status}`;
  } catch(e) {
    info.textContent = 'Ошибка загрузки: ' + e;
  }
}

let deployPoll = null;

async function deployFirmware() {
  const includeSelf = document.getElementById('includeSelf').checked ? '1' : '0';
  try {
    const r = await fetch('/fleet/deploy?includeSelf=' + includeSelf, {method: 'POST'});
    if (!r.ok) {
      alert('Не удалось запустить обновление: ' + r.status + ' ' + await r.text());
      return;
    }
    pollDeployStatus();
  } catch(e) {
    alert('Не удалось запустить обновление: ' + e);
  }
}

function pollDeployStatus() {
  if (deployPoll) clearInterval(deployPoll);
  deployPoll = setInterval(async () => {
    try {
      const r = await fetch('/fleet/deploy/status');
      const d = await r.json();
      const box = document.getElementById('deployStatus');
      let html = '';
      for (const t of d.targets) {
        html += `<div class="deploy-row">${t.name} (${t.ip}): ${t.state}</div>`;
      }
      box.innerHTML = html || 'Нет активного обновления';
      if (!d.active) clearInterval(deployPoll);
    } catch(e) {
      console.log('Ошибка опроса статуса обновления');
    }
  }, 2000);
}

connectWebSocket();
loadMaster();
setInterval(loadMaster, 10000);
setInterval(refreshModules, 15000);
refreshModules();
refreshNewcomers();
setInterval(refreshNewcomers, 3000);
if (MY_ROLE === "master") pollDeployStatus();
</script>
</body>
</html>
)rawliteral";

    html.replace("{{role}}", role);
    html.replace("{{ownip}}", WiFi.localIP().toString());
    r->send(200, "text/html; charset=utf-8", html);
  });
}
