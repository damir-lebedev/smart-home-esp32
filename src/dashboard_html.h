#pragma once

// The whole-house dashboard, served as-is from flash (no String copy, no
// templating): the page asks /settings and /modules for everything dynamic.
// Self-contained on purpose - no web fonts, CDNs or images - because the house
// must work with the internet down. Tiles are drawn here from each module's
// /status JSON (not from its /ui fragment), so every module looks the same
// whatever firmware it runs.

static const char DASHBOARD_HTML[] = R"rawliteral(<!doctype html>
<html lang="ru">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="theme-color" content="#09090b" media="(prefers-color-scheme: dark)">
<meta name="theme-color" content="#f3f3f5" media="(prefers-color-scheme: light)">
<meta name="apple-mobile-web-app-capable" content="yes">
<meta name="apple-mobile-web-app-status-bar-style" content="black-translucent">
<meta name="apple-mobile-web-app-title" content="Дом">
<title>Дом</title>
<link rel="icon" href="data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 64 64'%3E%3Crect width='64' height='64' rx='16' fill='%2309090b'/%3E%3Ccircle cx='32' cy='28' r='13' fill='%23ffb040'/%3E%3Crect x='25' y='44' width='14' height='5' rx='2.5' fill='%23ffb040'/%3E%3C/svg%3E">
<style>
:root{
  --bg:#09090b; --bg2:#111114; --surface:rgba(255,255,255,.045); --surface2:rgba(255,255,255,.08);
  --line:rgba(255,255,255,.08); --line2:rgba(255,255,255,.14);
  --text:#f4f4f5; --muted:#8e8e96; --faint:#5b5b63;
  --amber:255,176,64; --danger:#ff5d5d; --ok:#4ade80;
  --sheet:rgba(24,24,28,.86); --shadow:0 30px 80px rgba(0,0,0,.55);
  --r-tile:26px; --ease:cubic-bezier(.2,.9,.25,1);
  color-scheme:dark;
}
@media (prefers-color-scheme: light){
  :root{
    --bg:#f3f3f5; --bg2:#e9e9ee; --surface:rgba(255,255,255,.85); --surface2:#fff;
    --line:rgba(0,0,0,.06); --line2:rgba(0,0,0,.12);
    --text:#111114; --muted:#6b6b74; --faint:#a1a1aa;
    --surface2:#ececf1;
    --sheet:rgba(250,250,252,.9); --shadow:0 30px 80px rgba(20,20,40,.18);
    color-scheme:light;
  }
}
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
html,body{margin:0;background:var(--bg);color:var(--text)}
body{
  font:15px/1.4 -apple-system,BlinkMacSystemFont,"SF Pro Text","Segoe UI Variable Text","Segoe UI",Roboto,"Helvetica Neue",Arial,sans-serif;
  -webkit-font-smoothing:antialiased;min-height:100vh;
  background:
    radial-gradient(1200px 600px at 85% -10%, rgba(var(--amber),.10), transparent 60%),
    radial-gradient(900px 500px at -10% 10%, rgba(120,140,255,.07), transparent 60%),
    var(--bg);
  background-attachment:fixed;
}
button,input,select{font:inherit;color:inherit}
button{cursor:pointer;border:0;background:none}
.hidden{display:none!important}
.app{max-width:1100px;margin:0 auto;padding:calc(18px + env(safe-area-inset-top)) 18px calc(40px + env(safe-area-inset-bottom))}

/* header */
.top{display:flex;align-items:flex-end;justify-content:space-between;gap:16px;margin:8px 2px 18px}
.eyebrow{font-size:13px;color:var(--muted);letter-spacing:.01em;text-transform:capitalize}
h1{font:700 40px/1.05 -apple-system,BlinkMacSystemFont,"SF Pro Display","Segoe UI Variable Display","Segoe UI",Roboto,sans-serif;letter-spacing:-.035em;margin:4px 0 6px}
.summary{font-size:15px;color:var(--muted)}
.summary b{color:var(--text);font-weight:600}
.icon-btn{width:44px;height:44px;border-radius:50%;display:grid;place-items:center;background:var(--surface);border:1px solid var(--line);transition:transform .2s var(--ease),background .2s}
.icon-btn:active{transform:scale(.92)}
.icon-btn svg{width:22px;height:22px}

/* scene pills */
.scenes{display:flex;gap:10px;overflow-x:auto;scrollbar-width:none;margin:0 -18px 22px;padding:2px 18px}
.scenes::-webkit-scrollbar{display:none}
.scene{flex:0 0 auto;display:flex;align-items:center;gap:10px;padding:12px 18px 12px 14px;border-radius:18px;background:var(--surface);border:1px solid var(--line);font-weight:600;font-size:14px;transition:transform .2s var(--ease),background .25s,border-color .25s}
.scene:active{transform:scale(.95)}
.scene .dot{width:30px;height:30px;border-radius:50%;display:grid;place-items:center;background:var(--surface2)}
.scene .dot svg{width:17px;height:17px}
.scene.on .dot{background:rgb(var(--amber));color:#1b1206;box-shadow:0 0 18px rgba(var(--amber),.55)}

/* tiles */
.grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(158px,1fr));gap:12px}
@media (min-width:700px){.grid{grid-template-columns:repeat(auto-fill,minmax(190px,1fr));gap:14px}}
.tile{--rgb:var(--amber);position:relative;isolation:isolate;overflow:hidden;aspect-ratio:1/.9;min-height:146px;border-radius:var(--r-tile);
  padding:16px;display:flex;flex-direction:column;justify-content:space-between;text-align:left;user-select:none;-webkit-user-select:none;
  background:var(--surface);border:1px solid var(--line);
  transition:transform .22s var(--ease),border-color .4s,background .4s,opacity .3s;
  animation:rise .5s var(--ease) both}
@keyframes rise{from{opacity:0;transform:translateY(10px) scale(.98)}}
.tile:active{transform:scale(.955)}
.tile .glow{position:absolute;inset:-30%;z-index:-1;opacity:0;transition:opacity .5s;
  background:radial-gradient(circle at 28% 22%, rgba(var(--rgb),.55), rgba(var(--rgb),.12) 38%, transparent 62%)}
.tile.on{border-color:rgba(var(--rgb),.45);background:linear-gradient(165deg, rgba(var(--rgb),.16), var(--surface) 65%)}
.tile.on .glow{opacity:1}
.tile.rainbow .glow{background:conic-gradient(from 0deg at 30% 25%, #ff4d4d,#ffb13d,#f5ff47,#3dff8a,#3dc6ff,#7b5cff,#ff4dd8,#ff4d4d);filter:blur(28px) saturate(1.2);opacity:.55;animation:spin 6s linear infinite}
@keyframes spin{to{transform:rotate(360deg)}}
.tile .row{display:flex;justify-content:space-between;align-items:flex-start}
.ico{width:46px;height:46px;border-radius:50%;display:grid;place-items:center;background:var(--surface2);color:var(--muted);transition:background .35s,color .35s,box-shadow .35s}
.ico svg{width:24px;height:24px}
.tile.on .ico{background:rgb(var(--rgb));color:#140e05;box-shadow:0 0 28px rgba(var(--rgb),.65)}
.tile.rainbow.on .ico{background:conic-gradient(#ff5e5e,#ffc23d,#5cff8d,#4dc3ff,#9b6bff,#ff5e5e);color:#fff}
.more{width:34px;height:34px;margin:-4px -4px 0 0;border-radius:50%;display:grid;place-items:center;color:var(--muted);transition:background .2s}
.more:hover,.more:focus-visible{background:var(--surface2)}
.more svg{width:20px;height:20px}
.name{font-weight:650;font-size:16px;letter-spacing:-.01em;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.state{font-size:13px;color:var(--muted);margin-top:2px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.tile.on .state{color:rgb(var(--rgb));filter:brightness(1.15)}
@media (prefers-color-scheme: light){.tile.on .state{filter:brightness(.62) saturate(1.4)}.tile.on{background:linear-gradient(165deg, rgba(var(--rgb),.22), var(--surface) 65%)}}
.tile.off-line{opacity:.42}
.tile.busy .ico{animation:pulse .9s ease-in-out infinite}
@keyframes pulse{50%{transform:scale(.88)}}
.empty{grid-column:1/-1;padding:40px 10px;text-align:center;color:var(--muted)}

/* new modules card */
.newbox{margin:0 0 22px;padding:16px 16px 6px;border-radius:24px;background:linear-gradient(160deg,rgba(90,140,255,.14),var(--surface) 70%);border:1px solid rgba(110,150,255,.28)}
.nb-head{display:flex;align-items:center;justify-content:space-between;gap:10px;flex-wrap:wrap;margin-bottom:6px}
.nb-head h2{margin:0;font-size:17px;letter-spacing:-.01em}
.nb-sub{font-size:13px;color:var(--muted);margin:2px 0 8px}
.nb-row{display:flex;flex-wrap:wrap;align-items:center;gap:8px;padding:11px 0;border-top:1px solid var(--line)}
.nb-name{flex:1 1 140px;font-weight:600}
.nb-name small{display:block;font-weight:400;color:var(--muted);font-size:12px}
.nb-row input{flex:1 1 150px;min-width:0}

/* controls */
.btn{display:inline-flex;align-items:center;justify-content:center;gap:8px;padding:11px 16px;border-radius:14px;font-weight:600;font-size:14px;background:var(--text);color:var(--bg);transition:transform .15s var(--ease),opacity .2s}
.btn:active{transform:scale(.96)}
.btn[disabled]{opacity:.4;pointer-events:none}
.btn.ghost{background:var(--surface2);color:var(--text);border:1px solid var(--line)}
.btn.warm{background:rgb(var(--amber));color:#1b1206}
.btn.full{width:100%}
.field{width:100%;padding:12px 14px;border-radius:14px;border:1px solid var(--line2);background:var(--surface);outline:none;transition:border-color .2s}
.field:focus{border-color:rgba(var(--amber),.8)}
.seg{display:flex;padding:4px;border-radius:14px;background:var(--surface);border:1px solid var(--line);gap:4px}
.seg button{flex:1;padding:10px 8px;border-radius:10px;font-weight:600;font-size:14px;color:var(--muted);transition:background .25s,color .25s}
.seg button.on{background:var(--surface2);color:var(--text);box-shadow:0 1px 0 var(--line2) inset,0 4px 14px rgba(0,0,0,.18)}
.switch{position:relative;width:62px;height:36px;flex:0 0 auto}
.switch input{position:absolute;opacity:0;inset:0;margin:0;cursor:pointer;z-index:1}
.switch span{position:absolute;inset:0;border-radius:99px;background:var(--surface2);border:1px solid var(--line2);transition:background .3s}
.switch span:after{content:"";position:absolute;top:3px;left:3px;width:28px;height:28px;border-radius:50%;background:#fff;box-shadow:0 2px 8px rgba(0,0,0,.35);transition:transform .3s var(--ease)}
.switch input:checked+span{background:rgb(var(--rgb,var(--amber)));border-color:transparent}
.switch input:checked+span:after{transform:translateX(26px)}
.slider{-webkit-appearance:none;appearance:none;width:100%;height:44px;border-radius:14px;background:var(--surface);border:1px solid var(--line);overflow:hidden;outline:none;cursor:pointer;
  background-image:linear-gradient(90deg, rgba(var(--rgb,var(--amber)),.85) var(--p,50%), transparent var(--p,50%))}
.slider::-webkit-slider-thumb{-webkit-appearance:none;width:6px;height:44px;background:#fff;border-radius:3px;box-shadow:0 0 0 3px rgba(0,0,0,.08)}
.slider::-moz-range-thumb{width:6px;height:44px;border:0;background:#fff;border-radius:3px}
.chips{display:flex;flex-wrap:wrap;gap:8px}
.chip{padding:9px 14px;border-radius:99px;background:var(--surface);border:1px solid var(--line);font-size:14px;font-weight:600;color:var(--muted);transition:all .2s}
.chip.on{background:var(--text);color:var(--bg);border-color:transparent}
.swatches{display:grid;grid-template-columns:repeat(auto-fill,minmax(40px,1fr));gap:10px}
.sw{aspect-ratio:1;border-radius:50%;border:2px solid transparent;box-shadow:0 0 0 1px var(--line2) inset;transition:transform .2s var(--ease);position:relative}
.sw:active{transform:scale(.9)}
.sw.on{border-color:var(--text);box-shadow:0 0 0 3px var(--bg) inset}
.sw.custom{background:conic-gradient(#f55,#fc3,#5f8,#4cf,#96f,#f5c,#f55);overflow:hidden}
.sw.custom input{position:absolute;inset:0;opacity:0;cursor:pointer;width:100%;height:100%;border:0;padding:0}

/* bottom sheet */
.sheet-bg{position:fixed;inset:0;z-index:20;background:rgba(0,0,0,.45);-webkit-backdrop-filter:blur(4px);backdrop-filter:blur(4px);opacity:0;visibility:hidden;transition:opacity .3s,visibility 0s .3s}
.sheet-bg.open{opacity:1;visibility:visible;transition:opacity .3s}
.sheet{position:fixed;left:50%;bottom:0;z-index:21;width:min(560px,100%);max-height:92vh;overflow:auto;overscroll-behavior:contain;
  transform:translate(-50%,105%);transition:transform .38s var(--ease),visibility 0s .38s;visibility:hidden;
  background:var(--sheet);-webkit-backdrop-filter:blur(30px) saturate(1.5);backdrop-filter:blur(30px) saturate(1.5);
  border:1px solid var(--line2);border-bottom:0;border-radius:30px 30px 0 0;box-shadow:var(--shadow);
  padding:8px 20px calc(24px + env(safe-area-inset-bottom))}
.sheet.open{transform:translate(-50%,0);visibility:visible;transition:transform .38s var(--ease)}
@media (min-width:700px){.sheet{bottom:50%;border-radius:30px;border-bottom:1px solid var(--line2);transform:translate(-50%,60%) scale(.96);opacity:0;transition:transform .35s var(--ease),opacity .25s,visibility 0s .35s}
  .sheet.open{transform:translate(-50%,50%) scale(1);opacity:1;transition:transform .35s var(--ease),opacity .25s}}
.grab{width:40px;height:5px;border-radius:9px;background:var(--line2);margin:4px auto 14px}
.sh-head{display:flex;align-items:center;gap:14px;margin-bottom:6px}
.sh-head .ico{width:54px;height:54px;flex:0 0 auto}
.sh-title{flex:1;min-width:0}
.sh-name{width:100%;font:700 22px/1.2 inherit;letter-spacing:-.02em;background:none;border:0;outline:none;padding:4px 0;border-bottom:1px dashed transparent}
.sh-name:focus{border-bottom-color:var(--line2)}
.sh-sub{font-size:13px;color:var(--muted)}
.sec{display:flex;justify-content:space-between;align-items:baseline;font-size:13px;font-weight:600;color:var(--muted);text-transform:uppercase;letter-spacing:.06em;margin:22px 2px 10px}
.sec span{text-transform:none;letter-spacing:0;color:var(--text)}
.hint{font-size:13px;color:var(--muted);margin:8px 2px 0}
.row2{display:grid;grid-template-columns:1fr 1fr;gap:10px}
.addr{display:flex;align-items:center;gap:10px;padding:12px 14px;border-radius:14px;background:var(--surface);border:1px solid var(--line);font-size:14px}
.addr code{flex:1;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;font:600 14px ui-monospace,SFMono-Regular,Menlo,Consolas,monospace}
details.adv{margin-top:22px;border-top:1px solid var(--line);padding-top:6px}
details.adv summary{cursor:pointer;list-style:none;padding:12px 2px;font-weight:600;color:var(--muted);display:flex;justify-content:space-between}
details.adv summary::-webkit-details-marker{display:none}
details.adv summary:after{content:"＋";font-weight:400}
details.adv[open] summary:after{content:"−"}
.sh-foot{margin-top:18px;font-size:12px;color:var(--faint);text-align:center}

/* footer + panels */
.foot{display:flex;flex-wrap:wrap;justify-content:center;gap:8px 20px;margin:34px 0 0;font-size:13px}
.foot a{color:var(--muted);text-decoration:none;cursor:pointer;border-bottom:1px solid var(--line2);padding-bottom:1px}
.panel{margin:18px auto 0;max-width:560px;padding:18px;border-radius:24px;background:var(--surface);border:1px solid var(--line)}
.panel h2{margin:0 0 4px;font-size:17px}
.panel .row{display:flex;gap:10px;flex-wrap:wrap;margin-top:12px}
.panel label{display:flex;gap:8px;align-items:center;font-size:14px;margin-top:12px;color:var(--muted)}
.dep{font-size:13px;color:var(--muted);margin-top:10px;line-height:1.7}

.toast{position:fixed;left:50%;bottom:calc(24px + env(safe-area-inset-bottom));z-index:40;transform:translate(-50%,20px);opacity:0;
  padding:12px 18px;border-radius:16px;background:var(--text);color:var(--bg);font-weight:600;font-size:14px;box-shadow:var(--shadow);
  transition:opacity .25s,transform .35s var(--ease);pointer-events:none;max-width:calc(100% - 32px);text-align:center}
.toast.show{opacity:1;transform:translate(-50%,0)}
@media (prefers-reduced-motion: reduce){*{animation:none!important;transition:none!important}}
</style>
</head>
<body>
<div class="app">
  <header class="top">
    <div>
      <div class="eyebrow" id="clock">&nbsp;</div>
      <h1>Дом</h1>
      <div class="summary" id="summary">Ищу модули…</div>
    </div>
    <button class="icon-btn" onclick="shareFor(30)" aria-label="Добавить модули" title="Добавить модули">
      <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><path d="M12 5v14M5 12h14"/></svg>
    </button>
  </header>

  <div class="scenes">
    <button class="scene" id="sceneOn" onclick="allCmd('on')">
      <span class="dot"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round"><circle cx="12" cy="12" r="4"/><path d="M12 2v2M12 20v2M4.9 4.9l1.4 1.4M17.7 17.7l1.4 1.4M2 12h2M20 12h2M4.9 19.1l1.4-1.4M17.7 6.3l1.4-1.4"/></svg></span>Всё включить
    </button>
    <button class="scene" id="sceneOff" onclick="allCmd('off')">
      <span class="dot"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M21 12.8A9 9 0 1 1 11.2 3a7 7 0 0 0 9.8 9.8z"/></svg></span>Всё выключить
    </button>
  </div>

  <section class="newbox hidden" id="newBox"></section>

  <main class="grid" id="grid"></main>

  <footer class="foot">
    <a href="/config">Wi-Fi и ключ этого модуля</a>
    <a id="masterLink" class="hidden"></a>
    <a id="fwLink" class="hidden" onclick="toggleFw()">Обновить прошивку сети</a>
  </footer>

  <section class="panel hidden" id="otaPanel">
    <h2>Прошивка по воздуху</h2>
    <div class="hint" style="margin:0">Загрузи .bin на этот модуль — он раздаст его остальным по очереди.</div>
    <div class="row"><input type="file" id="fwFile" accept=".bin" class="field"></div>
    <div class="row"><button class="btn ghost" onclick="uploadFirmware()">Загрузить .bin</button><button class="btn" onclick="deployFirmware()">Обновить всю сеть</button></div>
    <label><input type="checkbox" id="includeSelf" checked> и этот модуль тоже — последним</label>
    <div class="dep" id="fwInfo"></div>
    <div class="dep" id="deployStatus"></div>
  </section>
</div>

<div class="sheet-bg" id="sheetBg" onclick="closeSheet()"></div>
<div class="sheet" id="sheet" role="dialog" aria-modal="true" aria-label="Модуль"><div class="grab" id="grab"></div><div id="sheetBody"></div></div>
<div class="toast" id="toast"></div>

<script>
'use strict';
const $ = (id) => document.getElementById(id);
const esc = (s) => String(s).replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const AMBER = '255,176,64';
const MODES = [[1,'Цвет'],[2,'Радуга'],[3,'Перелив'],[4,'Дыхание'],[5,'Бегущий огонь']];
const SWATCHES = ['ffb040','fff1d6','ffffff','ff3b30','ff2d95','af52de','5856d6','0a84ff','32d2ff','30d158','ffd60a'];
const ICON = {
  relay: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9" stroke-linecap="round" stroke-linejoin="round"><path d="M9 18h6M10 21h4"/><path d="M12 3a6 6 0 0 0-3.6 10.8c.6.5 1 1.2 1.1 2V16h5v-.2c.1-.8.5-1.5 1.1-2A6 6 0 0 0 12 3z"/></svg>',
  rgb: '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9" stroke-linecap="round"><rect x="2.5" y="9" width="19" height="6" rx="3"/><circle cx="7" cy="12" r=".9" fill="currentColor"/><circle cx="12" cy="12" r=".9" fill="currentColor"/><circle cx="17" cy="12" r=".9" fill="currentColor"/><path d="M7 5.5v1.5M12 4.5V7M17 5.5V7M7 17v1.5M12 17v2.5M17 17v1.5"/></svg>',
  more: '<svg viewBox="0 0 24 24" fill="currentColor"><circle cx="5" cy="12" r="1.8"/><circle cx="12" cy="12" r="1.8"/><circle cx="19" cy="12" r="1.8"/></svg>',
};

let OWN_IP = '', MY_ROLE = 'slave';
const mods = new Map();   // ip -> module state

function toast(msg) {
  const t = $('toast'); t.textContent = msg; t.classList.add('show');
  clearTimeout(toast.t); toast.t = setTimeout(() => t.classList.remove('show'), 2200);
}
function buzz() { if (navigator.vibrate) navigator.vibrate(8); }
function hexToRgb(h) { const n = parseInt(h, 16); return `${(n >> 16) & 255},${(n >> 8) & 255},${n & 255}`; }
function hex6(n) { return ('000000' + (n >>> 0).toString(16)).slice(-6); }
function pct(b) { return Math.round(b / 216 * 100); }

async function getJSON(url, ms = 2500) {
  const c = new AbortController(); const t = setTimeout(() => c.abort(), ms);
  try { const r = await fetch(url, {signal: c.signal}); if (!r.ok) throw new Error(r.status); return await r.json(); }
  finally { clearTimeout(t); }
}

// Admin calls go straight to the target module as plain form POSTs: a
// "simple" CORS request, no preflight. The OTA key is asked once.
const KEY_LS = 'smartmodule_key';
async function post(url, data) {
  const body = new URLSearchParams(data || {});
  const k = localStorage.getItem(KEY_LS); if (k) body.set('key', k);
  let r; try { r = await fetch(url, {method: 'POST', body}); } catch (e) { return null; }
  if (r.status === 401) {
    const nk = prompt('Нужен ключ OTA этой сети (браузер его запомнит):');
    if (nk) { localStorage.setItem(KEY_LS, nk); return post(url, data); }
  }
  return r;
}

/* ── clock + summary ── */
function tickClock() {
  $('clock').textContent = new Date().toLocaleDateString('ru-RU', {weekday: 'long', day: 'numeric', month: 'long'});
}
function renderSummary() {
  const list = [...mods.values()];
  const online = list.filter(m => m.online);
  const on = online.filter(m => m.power).length;
  if (!list.length) { $('summary').textContent = 'Ищу модули…'; return; }
  $('summary').innerHTML = on ? `Горит <b>${on}</b> из ${list.length}` : `Всё выключено · ${list.length} ${plural(list.length, 'модуль', 'модуля', 'модулей')}`;
  $('sceneOn').classList.toggle('on', online.length > 0 && on === online.length);
}
function plural(n, a, b, c) { const m = n % 10, h = n % 100; return m === 1 && h !== 11 ? a : m >= 2 && m <= 4 && (h < 12 || h > 14) ? b : c; }

/* ── tiles ── */
function stateText(m) {
  if (!m.online) return m.seen ? 'Нет связи' : 'Подключаюсь…';
  if (!m.power) return 'Выключено';
  if (m.type === 'rgb') {
    const mode = (MODES.find(x => x[0] === m.mode) || [0, ''])[1];
    return `${m.mode === 1 ? 'Включено' : mode} · ${pct(m.brightness || 0)}%`;
  }
  return 'Включено';
}
function tileColor(m) {
  if (m.type === 'rgb' && m.color != null && m.mode !== 2 && m.mode !== 3) {
    return (m.color & 0xffffff) ? hexToRgb(hex6(m.color)) : AMBER;
  }
  return AMBER;
}
function ensureTile(m) {
  if (m.el) return m.el;
  const el = document.createElement('div');
  el.className = 'tile'; el.tabIndex = 0; el.setAttribute('role', 'button');
  el.innerHTML = `<span class="glow"></span><div class="row"><span class="ico"></span>
    <button class="more" aria-label="Настройки">${ICON.more}</button></div>
    <div><div class="name"></div><div class="state"></div></div>`;
  // Tap toggles, long-press or ⋯ opens the module's sheet.
  let timer = null, long = false;
  const start = () => { long = false; timer = setTimeout(() => { long = true; buzz(); openSheet(m.ip); }, 480); };
  const cancel = () => clearTimeout(timer);
  el.addEventListener('pointerdown', (e) => { if (!e.target.closest('.more')) start(); });
  ['pointerup', 'pointerleave', 'pointercancel'].forEach(ev => el.addEventListener(ev, cancel));
  el.addEventListener('click', (e) => {
    if (e.target.closest('.more')) { openSheet(m.ip); return; }
    if (long) return;
    toggle(m.ip);
  });
  el.addEventListener('keydown', (e) => { if (e.key === 'Enter' || e.key === ' ') { e.preventDefault(); toggle(m.ip); } });
  el.addEventListener('contextmenu', (e) => e.preventDefault());
  m.el = el;
  return el;
}
function renderTile(m) {
  const el = ensureTile(m);
  el.classList.toggle('on', !!(m.online && m.power));
  el.classList.toggle('off-line', !m.online && !!m.seen);
  el.classList.toggle('busy', !!m.busy);
  el.classList.toggle('rainbow', m.type === 'rgb' && (m.mode === 2 || m.mode === 3));
  el.style.setProperty('--rgb', tileColor(m));
  const ico = el.querySelector('.ico'), type = m.type === 'rgb' ? 'rgb' : 'relay';
  if (ico.dataset.t !== type) { ico.innerHTML = ICON[type]; ico.dataset.t = type; }
  el.querySelector('.name').textContent = m.name;
  el.querySelector('.state').textContent = stateText(m);
  el.setAttribute('aria-label', `${m.name}: ${stateText(m)}`);
}
function layout() {
  const grid = $('grid');
  const list = [...mods.values()].sort((a, b) => a.name.localeCompare(b.name, 'ru'));
  list.forEach(m => { renderTile(m); grid.appendChild(m.el); });
  if (!list.length) grid.innerHTML = '<div class="empty">Модули появятся здесь через пару секунд…</div>';
  renderSummary();
}

/* ── state ── */
function applyStatus(m, d) {
  m.online = true; m.seen = true;
  if (d.name) m.name = d.name;
  m.type = d.type || m.type;
  const s = d.state || {};
  m.power = !!s.power;
  if (m.type === 'rgb') { m.mode = s.mode; m.brightness = s.brightness; m.color = s.color; m.speed = s.speed; }
}
async function poll(m) {
  if (m.busy) return;
  try { applyStatus(m, await getJSON(`http://${m.ip}/status`)); m.fails = 0; }
  catch (e) { if (++m.fails >= 2) m.online = false; }
  renderTile(m); renderSummary();
  if (sheetIp === m.ip) syncSheetLive();
}
async function refreshModules() {
  let data;
  try { data = await getJSON('/modules', 4000); } catch (e) { return; }
  const seen = new Set();
  for (const x of data.modules) {
    seen.add(x.ip);
    if (x.isOwn) OWN_IP = x.ip;
    let m = mods.get(x.ip);
    if (!m) { m = {ip: x.ip, name: x.name, type: x.type, fails: 0}; mods.set(x.ip, m); }
    else if (x.name && !m.busyName) m.name = x.name;
  }
  for (const [ip, m] of mods) if (!seen.has(ip)) { m.el && m.el.remove(); mods.delete(ip); }
  if ($('grid').querySelector('.empty') && mods.size) $('grid').innerHTML = '';
  layout();
  mods.forEach(poll);
}

async function cmd(ip, path) {
  const r = await fetch(`http://${ip}/${path}`).catch(() => null);
  return r && r.ok ? (await r.text()).trim() : null;
}
async function toggle(ip) {
  const m = mods.get(ip); if (!m) return;
  buzz();
  const want = !m.power;
  m.power = want; m.busy = true; renderTile(m); renderSummary();   // optimistic
  const t = await cmd(ip, want ? 'on' : 'off');
  m.busy = false;
  if (t === null) { m.power = !want; toast(`${m.name}: нет связи`); }
  else { m.power = t === 'ON'; m.online = true; }
  renderTile(m); renderSummary();
  if (sheetIp === ip) syncSheetLive();
}
function allCmd(act) {
  buzz();
  mods.forEach(m => { if (!m.online) return; m.power = act === 'on'; renderTile(m); cmd(m.ip, act).then(t => { if (t === null) poll(m); }); });
  renderSummary();
}

/* ── module sheet ── */
let sheetIp = null, sheetSettings = null, sendTimer = {};
function throttled(key, fn, ms = 120) {
  // Sliders fire dozens of events a second; the module only needs a few.
  if (sendTimer[key]) { sendTimer[key].next = fn; return; }
  fn(); sendTimer[key] = {next: null};
  setTimeout(function run() { const n = sendTimer[key].next; sendTimer[key] = null; if (n) throttled(key, n, ms); }, ms);
}
async function openSheet(ip) {
  const m = mods.get(ip); if (!m) return;
  sheetIp = ip; sheetSettings = null;
  renderSheet();
  $('sheetBg').classList.add('open'); $('sheet').classList.add('open');
  try { sheetSettings = await getJSON(`http://${ip}/settings`, 3000); }
  catch (e) { sheetSettings = {error: true}; }
  if (sheetIp === ip) renderSheet();
}
function closeSheet() {
  const inp = $('shName'); if (inp && document.activeElement === inp) inp.blur();
  $('sheetBg').classList.remove('open'); $('sheet').classList.remove('open');
  $('sheet').style.transform = '';
  sheetIp = null;
}
function renderSheet() {
  const m = mods.get(sheetIp); if (!m) return;
  const s = sheetSettings, isRgb = m.type === 'rgb';
  $('sheet').style.setProperty('--rgb', tileColor(m));
  const rainbow = isRgb && (m.mode === 2 || m.mode === 3);
  const icoStyle = !m.power ? '' : rainbow
    ? 'background:conic-gradient(#ff5e5e,#ffc23d,#5cff8d,#4dc3ff,#9b6bff,#ff5e5e);color:#fff;box-shadow:0 0 28px rgba(160,120,255,.5)'
    : `background:rgb(${tileColor(m)});color:#140e05;box-shadow:0 0 28px rgba(${tileColor(m)},.6)`;
  let h = `<div class="sh-head"><span class="ico" style="${icoStyle}">${ICON[isRgb ? 'rgb' : 'relay']}</span>
    <div class="sh-title"><input class="sh-name" id="shName" maxlength="24" value="${esc(m.name)}" aria-label="Название" enterkeyhint="done">
    <div class="sh-sub" id="shSub">${isRgb ? 'RGB-лента' : 'Свет · реле'}${s && s.host ? ' · ' + esc(s.host) : ''}</div></div>
    <label class="switch" aria-label="Питание"><input type="checkbox" id="shPower" ${m.power ? 'checked' : ''}><span></span></label></div>`;

  if (isRgb) {
    const cur = hex6(m.color || 0);
    h += `<div class="sec">Цвет</div><div class="swatches">` +
      SWATCHES.map(c => `<button class="sw${m.mode !== 2 && m.mode !== 3 && cur === c ? ' on' : ''}" style="background:#${c}" data-c="${c}" aria-label="#${c}"></button>`).join('') +
      `<label class="sw custom" aria-label="Свой цвет"><input type="color" id="shColor" value="#${cur}"></label></div>
      <div class="sec">Яркость <span id="shBrV">${pct(m.brightness || 0)}%</span></div>
      <input type="range" class="slider" id="shBr" min="5" max="216" value="${m.brightness || 120}">
      <div class="sec">Эффект</div><div class="chips">` +
      MODES.map(([v, t]) => `<button class="chip${m.mode === v ? ' on' : ''}" data-m="${v}">${t}</button>`).join('') +
      `</div><div id="shSpeedBox" class="${m.mode === 1 ? 'hidden' : ''}"><div class="sec">Скорость</div>
      <input type="range" class="slider" id="shSp" min="0" max="255" value="${m.speed ?? 128}"></div>`;
  }

  if (!s) {
    h += `<div class="hint" style="margin-top:22px">Загружаю настройки…</div>`;
  } else if (s.error) {
    h += `<div class="hint" style="margin-top:22px">Модуль на старой прошивке или не отвечает. Обнови его через «Обновить прошивку сети» внизу дашборда мастера или открой <a href="http://${m.ip}/config" style="color:inherit">старую страницу настроек</a>.</div>`;
  } else {
    if (!isRgb) {
      h += `<div class="sec">Реле</div><div class="seg" id="shInv">
        <button data-v="0" class="${s.invert ? '' : 'on'}">Обычное</button><button data-v="1" class="${s.invert ? 'on' : ''}">Инверсия</button></div>
        <div class="hint">На экране «Включено», а свет не горит? Нажми «Инверсия» — сработает сразу.</div>`;
    }
    h += `<div class="sec">Найти и позвать</div><div class="row2">
      <button class="btn ghost" id="shBlink">Мигнуть 5 раз</button><button class="btn ghost" id="shCopy">Адрес для Siri</button></div>`;
    if (s.host) h += `<div class="addr" style="margin-top:10px"><code id="shAddr">http://${esc(s.host)}/toggle</code></div>
      <div class="hint">Вставь в «Команды» на айфоне — «Содержимое URL». Есть ещё /on и /off. Адрес не меняется, даже если роутер раздаст новые IP.</div>`;
    h += `<details class="adv"><summary>Тип модуля</summary>
      <div class="seg" id="shType"><button data-v="relay" class="${s.savedType !== 'rgb' ? 'on' : ''}">Реле</button><button data-v="rgb" class="${s.savedType === 'rgb' ? 'on' : ''}">RGB-лента</button></div>
      <div id="shPinBox" class="${s.savedType === 'rgb' ? '' : 'hidden'}"><div class="sec">Пин данных ленты (GPIO 0–10)</div><input class="field" id="shPin" type="number" min="0" max="10" value="${s.ledpin}"></div>
      <div class="hint">Тип — это железо (реле или адресная лента), а не название. Модуль перезагрузится (~15 с).</div>
      <button class="btn full" id="shTypeSave" style="margin-top:12px">Применить</button></details>
      <div class="sh-foot">${esc(m.ip)} · ${esc(s.id || '')} · прошивка ${esc(s.fw || '?')}</div>`;
  }
  $('sheetBody').innerHTML = h;
  wireSheet(m);
}
function setSliderFill(el) { el.style.setProperty('--p', ((el.value - el.min) / (el.max - el.min) * 100) + '%'); }
function wireSheet(m) {
  const ip = m.ip, name = $('shName');
  const saveName = async () => {
    const v = name.value.trim();
    if (!v || v === m.name) { name.value = m.name; return; }
    m.busyName = true;
    const r = await post(`http://${ip}/settings`, {name: v});
    m.busyName = false;
    if (r && r.ok) {
      m.name = v; layout(); toast('Сохранено');
      try { sheetSettings = await getJSON(`http://${ip}/settings`); if (sheetIp === ip) { const sub = $('shSub'); if (sub) sub.textContent = `${m.type === 'rgb' ? 'RGB-лента' : 'Свет · реле'} · ${sheetSettings.host}`; const a = $('shAddr'); if (a) a.textContent = `http://${sheetSettings.host}/toggle`; } } catch (e) {}
    } else { name.value = m.name; toast('Не сохранилось'); }
  };
  name.addEventListener('keydown', (e) => { if (e.key === 'Enter') name.blur(); });
  name.addEventListener('blur', saveName);
  $('shPower').addEventListener('change', () => toggle(ip));

  document.querySelectorAll('#sheetBody .sw[data-c]').forEach(b => b.addEventListener('click', () => setColor(m, b.dataset.c)));
  const col = $('shColor'); if (col) col.addEventListener('input', () => throttled('c', () => setColor(m, col.value.slice(1), true)));
  const br = $('shBr');
  if (br) { setSliderFill(br); br.addEventListener('input', () => { setSliderFill(br); $('shBrV').textContent = pct(br.value) + '%'; m.brightness = +br.value; renderTile(m); throttled('b', () => cmd(ip, 'brightness?val=' + br.value)); }); }
  const sp = $('shSp');
  if (sp) { setSliderFill(sp); sp.addEventListener('input', () => { setSliderFill(sp); m.speed = +sp.value; throttled('s', () => cmd(ip, 'speed?val=' + sp.value)); }); }
  document.querySelectorAll('#sheetBody .chip').forEach(b => b.addEventListener('click', async () => {
    m.mode = +b.dataset.m; if (!m.power) { m.power = true; cmd(ip, 'on'); }
    renderTile(m); renderSheet(); buzz(); await cmd(ip, 'mode?set=' + m.mode);
  }));

  const inv = $('shInv');
  if (inv) inv.querySelectorAll('button').forEach(b => b.addEventListener('click', async () => {
    const v = b.dataset.v === '1'; if (v === !!sheetSettings.invert) return;
    const r = await post(`http://${ip}/settings`, {invert: v ? '1' : '0'});
    if (r && r.ok) { sheetSettings.invert = v; renderSheet(); toast(v ? 'Инверсия включена' : 'Инверсия выключена'); } else toast('Не получилось');
  }));
  const bl = $('shBlink'); if (bl) bl.addEventListener('click', () => { cmd(ip, 'test'); toast('Мигает 5 раз — смотри, где'); });
  const cp = $('shCopy'); if (cp) cp.addEventListener('click', async () => {
    const t = sheetSettings && sheetSettings.host ? `http://${sheetSettings.host}/toggle` : `http://${ip}/toggle`;
    try { await navigator.clipboard.writeText(t); toast('Скопировано: ' + t); } catch (e) { prompt('Скопируй адрес:', t); }
  });
  let pickedType = sheetSettings && sheetSettings.savedType;
  const ty = $('shType');
  if (ty) ty.querySelectorAll('button').forEach(b => b.addEventListener('click', () => {
    pickedType = b.dataset.v; ty.querySelectorAll('button').forEach(x => x.classList.toggle('on', x === b));
    $('shPinBox').classList.toggle('hidden', pickedType !== 'rgb');
  }));
  const ts = $('shTypeSave'); if (ts) ts.addEventListener('click', async () => {
    const data = {type: pickedType}; if (pickedType === 'rgb') data.ledpin = $('shPin').value;
    const r = await post(`http://${ip}/settings`, data);
    if (!r || !r.ok) { toast('Не получилось'); return; }
    const j = await r.json();
    if (j.reboot) { toast('Перезагружается…'); closeSheet(); m.online = false; m.type = pickedType; renderTile(m); setTimeout(() => poll(m), 15000); }
    else toast('Без изменений');
  });
}
async function setColor(m, hex, fromPicker) {
  m.color = parseInt(hex, 16);
  const needMode = m.mode !== 1 && m.mode !== 4 && m.mode !== 5;
  if (needMode) m.mode = 1;
  if (!m.power) { m.power = true; cmd(m.ip, 'on'); }
  renderTile(m);
  if (!fromPicker) { renderSheet(); buzz(); }
  else $('sheet').style.setProperty('--rgb', tileColor(m));
  await cmd(m.ip, 'color?hex=' + hex);
  if (needMode) cmd(m.ip, 'mode?set=1');
}
function syncSheetLive() {
  // Keep the power switch honest if the module changed from elsewhere.
  const m = mods.get(sheetIp), sw = $('shPower');
  if (m && sw && sw.checked !== !!m.power) sw.checked = !!m.power;
}
// Swipe the sheet down to close it.
(() => {
  const sh = $('sheet'); let y0 = null, dy = 0;
  sh.addEventListener('touchstart', (e) => { if (sh.scrollTop > 0) return; y0 = e.touches[0].clientY; dy = 0; sh.style.transition = 'none'; }, {passive: true});
  sh.addEventListener('touchmove', (e) => { if (y0 === null) return; dy = Math.max(0, e.touches[0].clientY - y0); if (window.innerWidth < 700) sh.style.transform = `translate(-50%,${dy}px)`; }, {passive: true});
  sh.addEventListener('touchend', () => { if (y0 === null) return; sh.style.transition = ''; if (dy > 110 && window.innerWidth < 700) closeSheet(); else sh.style.transform = ''; y0 = null; });
})();
document.addEventListener('keydown', (e) => { if (e.key === 'Escape' && sheetIp) closeSheet(); });

/* ── new modules nearby (Wi-Fi sharing, provision.cpp) ── */
const ncNames = {}; const ncJoinedSeen = new Set();
async function shareFor(min) {
  if (min > 0 && !confirm('Раздавать Wi-Fi новым модулям ' + min + ' минут?\n\nВсе ненастроенные модули рядом подключатся сами — просто включай их в розетку.')) return;
  const r = await post('/provision/share', {min: String(min)});
  if (!r || !r.ok) { toast('Не получилось'); return; }
  toast(min > 0 ? 'Раздаю Wi-Fi ' + min + ' минут' : 'Раздача выключена');
  refreshNewcomers();
}
async function ncJoin(mac) {
  const data = {mac}; if (ncNames[mac]) data.name = ncNames[mac].trim();
  const r = await post('/provision/join', data);
  if (!r || !r.ok) toast('Не получилось: ' + (r ? await r.text() : 'нет связи'));
  refreshNewcomers();
}
async function ncJoinAll(macs) { for (const mac of macs) await ncJoin(mac); }
function ncBlink(mac) { post('/provision/blink', {mac}); toast('Мигает — смотри, какой'); }
async function refreshNewcomers() {
  const box = $('newBox');
  if (box.contains(document.activeElement) && document.activeElement.tagName === 'INPUT') return;
  let d; try { d = await getJSON('/provision'); } catch (e) { return; }
  const legacy = d.legacy || [];
  if (!d.ready || (!d.share && !d.newcomers.length && !legacy.length)) { box.classList.add('hidden'); return; }
  const input = (mac) => `<input class="field" placeholder="Название, напр. Кухня" maxlength="24" value="${esc(ncNames[mac] || '')}" oninput="ncNames['${mac}']=this.value">`;
  let h = `<div class="nb-head"><h2>${d.share ? 'Раздаю Wi-Fi' : 'Рядом новые модули'}</h2>` +
    (d.share ? `<button class="btn ghost" onclick="shareFor(0)">Остановить</button>` : `<button class="btn ghost" onclick="shareFor(30)">Раздавать всем 30 мин</button>`) + `</div>`;
  if (d.share) h += `<div class="nb-sub">Ещё ${Math.max(1, Math.ceil(d.shareLeft / 60))} мин — новые модули подключаются сами, просто включай их.</div>`;
  if (!d.canShare) h += `<div class="nb-sub">Wi-Fi этого модуля нельзя раздать: пароль длиннее 64 символов или ключ OTA длиннее 40.</div>`;
  const waiting = [];
  const row = (title, sub, right) => `<div class="nb-row"><div class="nb-name">${title}<small>${sub}</small></div>${right}</div>`;
  for (const n of d.newcomers) {
    const t = `Модуль ${esc(n.id)}`;
    if (n.state === 'joined') { h += row(n.name ? esc(n.name) : t, 'получил Wi-Fi — появится ниже через ~20 с', ''); if (!ncJoinedSeen.has(n.mac)) { ncJoinedSeen.add(n.mac); setTimeout(refreshModules, 20000); setTimeout(refreshModules, 40000); } }
    else if (n.state === 'sending') h += row(t, 'передаю Wi-Fi…', '');
    else { waiting.push(n.mac); h += row(t, n.type === 'rgb' ? 'лента' : 'реле', input(n.mac) + `<button class="btn ghost" onclick="ncBlink('${n.mac}')">Мигнуть</button><button class="btn" onclick="ncJoin('${n.mac}')"${d.canShare ? '' : ' disabled'}>Подключить</button>`); }
  }
  for (const l of legacy) {
    const t = `Модуль ${esc(l.id)}`;
    if (l.state === 'joined') { h += row(l.name ? esc(l.name) : t, 'получил Wi-Fi — потом обнови ему прошивку', ''); if (!ncJoinedSeen.has(l.mac)) { ncJoinedSeen.add(l.mac); setTimeout(refreshModules, 30000); setTimeout(refreshModules, 50000); } }
    else if (l.state === 'queued' || l.state === 'joining') h += row(t, 'подключаю через его точку доступа — страница пропадёт секунд на 15', '');
    else { waiting.push(l.mac); h += row(t, 'старая прошивка' + (l.state === 'failed' ? ' · не вышло, ещё раз?' : ''), input(l.mac) + `<button class="btn" onclick="ncJoin('${l.mac}')"${d.canShare ? '' : ' disabled'}>Подключить</button>`); }
  }
  if (waiting.length > 1 && d.canShare) h += `<div class="nb-row" style="justify-content:flex-end"><button class="btn warm" onclick='ncJoinAll(${JSON.stringify(waiting)})'>Подключить все (${waiting.length})</button></div>`;
  box.innerHTML = h; box.classList.remove('hidden');
}

/* ── master: firmware rollout ── */
function toggleFw() { $('otaPanel').classList.toggle('hidden'); }
async function loadMaster() {
  try {
    const d = await getJSON('/master'); const a = $('masterLink');
    if (d.ip && d.ip !== OWN_IP) { a.textContent = `Мастер: ${d.name}`; a.href = `http://${d.ip}/`; a.classList.remove('hidden'); }
    else a.classList.add('hidden');
  } catch (e) {}
}
async function uploadFirmware() {
  const f = $('fwFile').files[0]; if (!f) { toast('Выбери .bin файл'); return; }
  const fd = new FormData(); fd.append('firmware', f, f.name);
  $('fwInfo').textContent = 'Загружаю…';
  try {
    const r = await fetch('/fleet/upload', {method: 'POST', body: fd});
    $('fwInfo').textContent = r.ok ? `Загружено (${Math.round(f.size / 1024)} КБ). Жми «Обновить всю сеть».` : `Ошибка: ${r.status}`;
  } catch (e) { $('fwInfo').textContent = 'Ошибка: ' + e; }
}
let deployPoll = null;
async function deployFirmware() {
  const r = await fetch('/fleet/deploy?includeSelf=' + ($('includeSelf').checked ? '1' : '0'), {method: 'POST'}).catch(() => null);
  if (!r || !r.ok) { toast('Не запустилось: ' + (r ? r.status + ' ' + await r.text() : 'нет связи')); return; }
  pollDeploy();
}
function pollDeploy() {
  clearInterval(deployPoll);
  deployPoll = setInterval(async () => {
    try {
      const d = await getJSON('/fleet/deploy/status');
      $('deployStatus').innerHTML = d.targets.map(t => `${esc(t.name)} · ${esc(t.ip)} — ${esc(t.state)}`).join('<br>') || '';
      if (!d.active) clearInterval(deployPoll);
    } catch (e) {}
  }, 2000);
}

/* ── live push for this module's own state ── */
function connectWebSocket() {
  const ws = new WebSocket((location.protocol === 'https:' ? 'wss:' : 'ws:') + '//' + location.host + '/ws');
  ws.onmessage = (ev) => {
    try {
      const d = JSON.parse(ev.data); if (d.event !== 'state') return;
      const m = mods.get(d.ip); if (!m || m.busy) return;
      m.power = !!d.power; m.online = true; renderTile(m); renderSummary(); if (sheetIp === d.ip) syncSheetLive();
    } catch (e) {}
  };
  ws.onclose = () => setTimeout(connectWebSocket, 2500);
  ws.onerror = () => ws.close();
}

(async function init() {
  tickClock(); setInterval(tickClock, 60000);
  try { const s = await getJSON('/settings'); MY_ROLE = s.role; } catch (e) {}
  if (MY_ROLE === 'master') { $('fwLink').classList.remove('hidden'); pollDeploy(); }
  await refreshModules();
  setInterval(refreshModules, 15000);
  setInterval(() => { if (!document.hidden) mods.forEach(poll); }, 4000);
  document.addEventListener('visibilitychange', () => { if (!document.hidden) mods.forEach(poll); });
  connectWebSocket();
  loadMaster(); setInterval(loadMaster, 15000);
  refreshNewcomers(); setInterval(refreshNewcomers, 3000);
})();
</script>
</body>
</html>
)rawliteral";
