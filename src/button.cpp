#include "button.h"
#include "globals.h"
#include "provision.h"
#include "net_setup.h"
#include "relay.h"
#include "rgb.h"
#include "discovery.h"
#include "health.h"
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_sleep.h>
#include <esp_now.h>
#include <ArduinoJson.h>

#define PLOG(...) USBSerial.printf(__VA_ARGS__)

namespace {

const uint8_t MAGIC[4] = {'S', 'M', 'H', '1'};
// Сверхбыстрые повторные пробуждения (старый API wake на IDF<5.3 будит и на
// спаде;line ушла в LOW) гасятся здесь: одно и то же нажатие не тумблит дважды.
uint8_t targetMac[6];
bool haveTarget = false;
volatile bool ackSeen = false;

uint8_t lastPressSender[6] = {};
uint16_t lastPressSeq = 0;
bool haveLastPress = false;
unsigned long awakeAt = 0;

bool parseMac(const String& s, uint8_t out[6]) {
  unsigned v[6];
  if (sscanf(s.c_str(), "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) return false;
  for (int i = 0; i < 6; i++) { if (v[i] > 0xFF) return false; out[i] = (uint8_t)v[i]; }
  return true;
}

void loadTarget() {
  haveTarget = false;
  String s = prefs.getString("btnmac", "");
  if (s.length() == 17) haveTarget = parseMac(s, targetMac);
}

uint16_t nextSeq() {
  uint32_t s = (prefs.getUInt("btnseq", 0) + 1) & 0xFFFF;
  if (!s) s = 1;
  prefs.putUInt("btnseq", s);
  return (uint16_t)s;
}

size_t buildFrame(uint8_t* out, uint8_t type, const uint8_t* body, size_t bodyLen) {
  memcpy(out, MAGIC, 4);
  out[4] = type;
  if (bodyLen) memcpy(out + 5, body, bodyLen);
  return 5 + bodyLen;
}

// ---- приём в quick-пути: нужен только ACK от цели ----
static void recvCommon(const uint8_t* mac, const uint8_t* data, int len) {
  if (len >= 6 && memcmp(data, MAGIC, 4) == 0 && data[4] == F_BTNACK &&
      memcmp(mac, targetMac, 6) == 0) ackSeen = true;
}
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
void recvShim(const esp_now_recv_info_t* info, const uint8_t* data, int len) { recvCommon(info->src_addr, data, len); }
#else
void recvShim(const uint8_t* mac, const uint8_t* data, int len) { recvCommon(mac, data, len); }
#endif

bool sendPress(uint8_t chan, uint16_t seq) {
  esp_wifi_set_channel(chan, WIFI_SECOND_CHAN_NONE);
  if (!esp_now_is_peer_exist(targetMac)) {
    esp_now_peer_info_t p = {};
    memcpy(p.peer_addr, targetMac, 6);
    p.channel = 0; p.ifidx = WIFI_IF_STA; p.encrypt = false;
    esp_now_add_peer(&p);
  }
  uint8_t body[8];
  memcpy(body, targetMac, 6);
  body[6] = seq & 0xFF; body[7] = seq >> 8;
  uint8_t frame[13];
  size_t n = buildFrame(frame, F_BTN, body, 8);
  ackSeen = false;
  esp_now_send(targetMac, frame, n);   // две копии: ESP-NOW в air не guaranteed
  delay(25);
  esp_now_send(targetMac, frame, n);
  unsigned long t0 = millis();
  while (!ackSeen && millis() - t0 < 250) { delay(5); healthFeedWatchdog(); }
  return ackSeen;
}

} // namespace

// ---------------------------------------------------------------------------
// Путь «проснулся от касания»: отправить и снова уснуть. Вызывается в самом
// начале setup(), до инициализации реле/веба. Возвращает true, если модуль
// ушёл в сон прямо здесь.
bool buttonQuickSendIfWoken() {
  if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_EXT1) return false;
  if (moduleType != "button") return false;
    loadTarget();
  if (!haveTarget) return false; // не к чему слать — грузимся полностью, чтобы привязать

  WiFi.mode(WIFI_STA);             // драйвер поднять, но ни к чему не коннектиться
  if (esp_now_init() != ESP_OK) { PLOG("[btn] esp_now_init failed\n"); return false; }
  esp_now_register_recv_cb(recvShim);

  uint16_t seq = nextSeq();
  int home = (int)prefs.getUChar("btnch", 1);
  int order[14]; int n = 0;
  if (home >= 1 && home <= 13) order[n++] = home;
  for (int ch = 1; ch <= 13; ch++) if (ch != home) order[n++] = ch;

  for (int i = 0; i < n; i++) {
    if (sendPress((uint8_t)order[i], seq)) {
      prefs.putUChar("btnch", (uint8_t)order[i]); // роутер мог сменить канал — запомнить
      PLOG("[btn] press acked on channel %d\n", order[i]);
      delay(20);
      esp_deep_sleep_start(); // не возвращается
    }
  }
  PLOG("[btn] no ACK on any channel, booting fully\n");
  esp_now_deinit(); // чтобы provisionBeginStation() потом поднял стек заново
  return false;
}

void buttonInit() {
  pinMode(BTN_PIN, INPUT);
  awakeAt = millis();
  loadTarget();
  PLOG("[btn] awake for %l min, target: %s\n",
       BUTTON_CONFIG_WINDOW_MS / 60000, haveTarget ? prefs.getString("btnmac", "?").c_str() : "нет");
}

// Из UDP-discovery (там теперь есть mac+channel) подхватываем адрес цели.
void buttonResolveTarget() {
  String t = prefs.getString("btntarget", "");
  if (!t.length()) return;
  for (auto& e : discoveredModules) {
    if (e.second.name != t) continue;
    bool changed = false;
    if (e.second.mac.length() == 17 && e.second.mac != prefs.getString("btnmac", "")) {
      prefs.putString("btnmac", e.second.mac); changed = true;
    }
    if (e.second.chan >= 1 && e.second.chan <= 13 &&
        (uint8_t)e.second.chan != prefs.getUChar("btnch", 0)) {
      prefs.putUChar("btnch", e.second.chan); changed = true;
    }
    if (changed) PLOG("[btn] target resolved: %s %s ch%u\n", t.c_str(),
                      prefs.getString("btnmac", "?").c_str(), (unsigned)prefs.getUChar("btnch", 0));
    loadTarget();
    break;
  }
}

// Касание не спящего модуля — тест привязки: отправить сразу на текущий канал.
void buttonTouchSend() {
  if (netIsApMode()) return;
  if (!haveTarget) buttonResolveTarget();
  if (!haveTarget) { PLOG("[btn] no target bound\n"); return; }
  uint8_t body[8];
  memcpy(body, targetMac, 6);
  uint16_t seq = nextSeq();
  body[6] = seq & 0xFF; body[7] = seq >> 8;
  provisionSendFrame(targetMac, F_BTN, body, 8);
  PLOG("[btn] press sent (awake) seq %u\n", seq);
}

void buttonSleep() {
  PLOG("[btn] zzz\n");
  delay(20);
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 3, 0)
  esp_deep_sleep_enable_gpio_wakeup(1ULL << BTN_PIN, ESP_GPIO_WAKEUP_GPIO_HIGH);
#else
  esp_sleep_enable_gpio_wakeup(); // старый API; ложные пробы отфильтрует дедуп
#endif
  esp_deep_sleep_start();
}

void buttonLoop() {
  static unsigned long lastResolve = 0;
  if (millis() - lastResolve > 2000) { lastResolve = millis(); buttonResolveTarget(); }

  static bool lastLevel = false;
  static unsigned long lastEdge = 0;
  bool level = digitalRead(BTN_PIN) == HIGH;
  if (level && !lastLevel && millis() - lastEdge > 300) { lastEdge = millis(); buttonTouchSend(); }
  lastLevel = level;

  if (millis() - awakeAt > BUTTON_CONFIG_WINDOW_MS) buttonSleep();
}

// ---------------------------------------------------------------------------
// Приёмная сторона (все настроенные модули): вызывается из stationLoop()

bool buttonHandleFrame(
    uint8_t type,
    const uint8_t* sender,
    const uint8_t* body,
    size_t len
) {
    uint8_t myMac[6];
    WiFi.macAddress(myMac);

    if (type == F_BTN) {
        if (len < 8) {
            return true;
        }

        // Проверяем, предназначена ли команда этому модулю.
        if (memcmp(body, myMac, 6) != 0) {
            return true;
        }

        uint16_t seq =
            body[6] |
            ((uint16_t)body[7] << 8);

        // Две копии одного пакета имеют одинаковый seq.
        bool duplicate =
            haveLastPress &&
            memcmp(sender, lastPressSender, 6) == 0 &&
            seq == lastPressSeq;

        bool state;

        if (!duplicate) {
            // Новое нажатие — переключаем выход.
            if (moduleType == "rgb") {
                state = !rgbPower;
                rgbSet(state);
            }
            else {
                state = !relayState;
                relaySet(state);
            }

            memcpy(lastPressSender, sender, 6);
            lastPressSeq = seq;
            haveLastPress = true;
        }
        else {
            // Повторная копия: состояние не меняем.
            state = moduleType == "rgb"
                ? rgbPower
                : relayState;
        }

        prefs.putBool("btnlast", state);

        // ACK отправляем всегда, включая повторный пакет.
        uint8_t ack[3] = {
            (uint8_t)(seq & 0xFF),
            (uint8_t)(seq >> 8),
            state ? (uint8_t)1 : (uint8_t)0
        };

        provisionSendFrame(sender, F_BTNACK, ack, 3);

        return true;
    }

    if (type == F_BTNACK) {
        if (len >= 3) {
            prefs.putBool("btnlast", body[2] != 0);
        }

        return true;
    }

    return false;
}


// ---------------------------------------------------------------------------
void buttonRegisterRoutes() {
  server.on("/on", HTTP_GET, [](AsyncWebServerRequest* r) {
    r->send(200, "text/plain; charset=utf-8", prefs.getBool("btnlast", false) ? "ON" : "OFF");
  });
  server.on("/off", HTTP_GET, [](AsyncWebServerRequest* r) {
    r->send(200, "text/plain; charset=utf-8", prefs.getBool("btnlast", false) ? "ON" : "OFF");
  });
  server.on("/toggle", HTTP_GET, [](AsyncWebServerRequest* r) {
    buttonTouchSend();
    r->send(200, "text/plain; charset=utf-8", "OK");
  });
  server.on("/test", HTTP_GET, [](AsyncWebServerRequest* r) {
    buttonTouchSend();
    r->send(200, "text/plain; charset=utf-8", "OK");
  });
}

void buttonRegisterInfoRoutes() {
  server.on("/buttoninfo", HTTP_GET, [](AsyncWebServerRequest* r) {
    JsonDocument doc;
    String t = prefs.getString("btntarget", "");
    doc["target"] = t;
    doc["hasTarget"] = prefs.isKey("btnmac") && prefs.getString("btnmac", "").length() == 17;
    doc["mac"] = prefs.getString("btnmac", "");
    doc["ch"] = (int)prefs.getUChar("btnch", 0);
    JsonArray arr = doc["modules"].to<JsonArray>();
    for (auto& e : discoveredModules) {
      if (e.second.name == deviceName) continue;
      JsonObject o = arr.add<JsonObject>();
      o["name"] = e.second.name;
      o["type"] = e.second.type;
    }
    String buf; serializeJson(doc, buf);
    r->send(200, "application/json; charset=utf-8", buf);
  });

  server.on("/buttonbind", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!adminKeyOk(r)) { r->send(401, "text/plain; charset=utf-8", "Неверный ключ OTA"); return; }
    String name = r->hasParam("btntarget", true) ? r->getParam("btntarget", true)->value() : "";
    name.trim();
    if (!name.length()) {
      prefs.remove("btntarget"); prefs.remove("btnmac");
      loadTarget();
      r->send(200, "text/plain; charset=utf-8", "Отвязано");
      return;
    }
    prefs.putString("btntarget", name);
    String res = "Привязано к «" + name + "»";
    bool found = false;
    for (auto& e : discoveredModules) {
      if (e.second.name != name) continue;
      found = true;
      if (e.second.mac.length() == 17) prefs.putString("btnmac", e.second.mac);
      if (e.second.chan >= 1 && e.second.chan <= 13) prefs.putUChar("btnch", e.second.chan);
      break;
    }
    loadTarget();
    if (found && haveTarget) res += " (" + prefs.getString("btnmac", "") + ", канал " + String((int)prefs.getUChar("btnch", 0)) + ")";
    else res += " — адрес подхвачу, как только услышу модуль";
    r->send(200, "text/plain; charset=utf-8", res);
  });
}

// UI для страницы /config: радио «Кнопка» + блок привязки. Добирается JS-ом,
// поэтому не зависит вёрстки самой страницы.
String buttonConfigUi() {
  return R"rawliteral(
<script>
(function(){
  function typeChecked(){ var b = document.querySelector('input[name="type"]:checked'); return b ? b.value : ''; }
  function upd(){
    var sec = document.getElementById('btnsec');
    if (sec) sec.style.display = typeChecked() === 'button' ? 'block' : 'none';
    if (typeChecked() === 'button') loadBtnInfo();
  }
  document.addEventListener('change', function(e){ if (e.target && e.target.name === 'type') upd(); });
  window.addEventListener('load', function(){
    // If the module is already saved as a button — check the option and show the block
    if (typeof CURRENT_TYPE !== 'undefined' && CURRENT_TYPE === 'button') {
      var i = document.querySelector('input[name="type"][value="button"]');
      if (i) i.checked = true;
    }
    upd();
  });
  window.loadBtnInfo = function(){
    fetch('/buttoninfo').then(function(r){return r.json();}).then(function(d){
      var sel = document.getElementById('btntarget');
      if (!sel) return;
      sel.innerHTML = '<option value="">— не привязан —</option>';
      (d.modules || []).forEach(function(m){
        var o = document.createElement('option');
        o.value = m.name; o.textContent = m.name + ' (' + m.type + ')';
        if (m.name === d.target) o.selected = true;
        sel.appendChild(o);
      });
      var st = document.getElementById('btnstate');
      if (st) st.textContent = d.hasTarget
        ? 'Привязан: ' + (d.target || '?') + ' · MAC ' + (d.mac || '?') + ' · канал ' + (d.ch || '?') + '. Через 10 минут модуль уснёт; перенастроить — кнопкой BOOT на нём.'
        : 'Не привязан. Выберите модуль и нажмите «Привязать».';
    }).catch(function(){});
  };
  window.saveBtnBind = function(){
    var sel = document.getElementById('btntarget');
    if (!sel) return;
    var b = new URLSearchParams();
    b.set('btntarget', sel.value);
    var k = document.querySelector('input[name="key"]');   // field "Текущий ключ OTA"
    if (k && k.value) b.set('key', k.value);
    fetch('/buttonbind', {method: 'POST', body: b})
      .then(function(r){return r.text();})
      .then(function(t){
        var el = document.getElementById('btnbindres');
        if (el) el.textContent = t;
        loadBtnInfo();
      });
  };
})();
</script>
)rawliteral";
}