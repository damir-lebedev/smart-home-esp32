#include "provision.h"
#include "button.h"
#include "globals.h"
#include "relay.h"
#include "rgb.h"
#include "health.h"
#include "net_setup.h"

#include <HTTPClient.h>

#include <ArduinoJson.h>
#include <esp_idf_version.h>
#include <esp_now.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <mbedtls/ecdh.h>
#include <mbedtls/ecp.h>
#include <mbedtls/gcm.h>
#include <mbedtls/md.h>

// Logs go to the native USB port (USBSerial): plain Serial on this board is
// UART0, which nothing is attached to. HWCDC drops output when no USB host is
// connected, so this costs nothing on a module powered from a wall adapter.
#define PLOG(...) USBSerial.printf(__VA_ARGS__)

namespace {

// ── Wire format ──
// Every frame: "SMH1" + type byte.
//   HELLO  newcomer -> broadcast : + X25519 public key (32) + flags (bit0 = RGB)
//   SEEN   station  -> newcomer  : + station's channel (1) "I hear you, come to this channel"
//   CREDS  station  -> newcomer  : + station public key (32) + nonce (12) + GCM tag (16)
//                                  + ciphertext of [len,ssid][len,pass][len,otakey][len,name]
//   ACK    newcomer -> station   : (nothing) "saved, rebooting"
//   BLINK  station  -> newcomer  : + station's channel (1) blink 5 times, so you see which one it is
// SEEN/BLINK from older firmware have no body: then the newcomer stays on
// whatever channel it heard them on. That is not always the station's
// channel: 2.4 GHz channels overlap, so a module nearby on channel 10 hears
// a HELLO sent on 9 and answers it, and a newcomer that settled on 9 then
// loses the long CREDS frames. The explicit channel fixes that.
// Only CREDS carries anything secret, and it is authenticated (the 5 header
// bytes are GCM additional data). SEEN/BLINK/ACK can be spoofed by anyone
// with an ESP32 nearby; the worst they do is blink a module or pin it to one
// channel for a few seconds.

const uint8_t MAGIC[4] = {'S', 'M', 'H', '1'};
const size_t HDR = 5;
enum FrameType : uint8_t { F_HELLO = 1, F_SEEN = 2, F_CREDS = 3, F_ACK = 4, F_BLINK = 5 };
const uint8_t BCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
const size_t PUB_LEN = 32;
const size_t NONCE_LEN = 12;
const size_t TAG_LEN = 16;
const size_t MAX_FRAME = 250;  // ESP_NOW_MAX_DATA_LEN

// Field limits. Wi-Fi itself caps SSID at 32 and WPA2 passphrases at 63; the
// OTA key and name are ours. Worst case 5+32+12+16 + 4+32+64+40+40 = 245 bytes.
const size_t SSID_MAX = 32;
const size_t PASS_MAX = 64;
const size_t KEY_MAX = 40;
const size_t NAME_FIELD_MAX = 40;

struct RxFrame {
  uint8_t mac[6];
  uint8_t len;
  uint8_t data[MAX_FRAME];
};

QueueHandle_t rxQueue = nullptr;
bool espNowUp = false;
bool newcomerMode = false;

// ── Crypto ──

int rng(void*, unsigned char* out, size_t len) {
  esp_fill_random(out, len);  // hardware RNG (true random while the radio is on)
  return 0;
}

mbedtls_mpi myPriv;
uint8_t myPub[PUB_LEN];
bool haveKeypair = false;

bool genKeypair() {
  mbedtls_ecp_group grp;
  mbedtls_ecp_point q;
  mbedtls_ecp_group_init(&grp);
  mbedtls_ecp_point_init(&q);
  mbedtls_mpi_init(&myPriv);
  size_t olen = 0;
  bool ok = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_CURVE25519) == 0 &&
            mbedtls_ecp_gen_keypair(&grp, &myPriv, &q, rng, nullptr) == 0 &&
            mbedtls_ecp_point_write_binary(&grp, &q, MBEDTLS_ECP_PF_UNCOMPRESSED, &olen, myPub, PUB_LEN) == 0 &&
            olen == PUB_LEN;
  mbedtls_ecp_point_free(&q);
  mbedtls_ecp_group_free(&grp);
  return ok;
}

// AES key for one newcomer<->station pair: SHA-256 over a label, the X25519
// shared secret and both public keys (newcomer's first).
bool deriveKey(const uint8_t* peerPub, const uint8_t* newcomerPub, const uint8_t* stationPub, uint8_t key[32]) {
  mbedtls_ecp_group grp;
  mbedtls_ecp_point p;
  mbedtls_mpi z;
  mbedtls_ecp_group_init(&grp);
  mbedtls_ecp_point_init(&p);
  mbedtls_mpi_init(&z);
  uint8_t zb[32];
  bool ok = mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_CURVE25519) == 0 &&
            mbedtls_ecp_point_read_binary(&grp, &p, peerPub, PUB_LEN) == 0 &&
            mbedtls_ecdh_compute_shared(&grp, &z, &p, &myPriv, rng, nullptr) == 0 &&
            mbedtls_mpi_write_binary(&z, zb, sizeof(zb)) == 0;
  if (ok) {
    uint8_t acc = 0;
    for (uint8_t b : zb) acc |= b;
    if (acc == 0) ok = false;  // low-order public key: refuse
  }
  if (ok) {
    static const char LABEL[] = "SMH1-wifi-share";
    uint8_t buf[sizeof(LABEL) - 1 + 32 + PUB_LEN * 2];
    size_t n = 0;
    memcpy(buf + n, LABEL, sizeof(LABEL) - 1);
    n += sizeof(LABEL) - 1;
    memcpy(buf + n, zb, 32);
    n += 32;
    memcpy(buf + n, newcomerPub, PUB_LEN);
    n += PUB_LEN;
    memcpy(buf + n, stationPub, PUB_LEN);
    n += PUB_LEN;
    ok = mbedtls_md(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), buf, n, key) == 0;
    memset(buf, 0, sizeof(buf));
  }
  memset(zb, 0, sizeof(zb));
  mbedtls_mpi_free(&z);
  mbedtls_ecp_point_free(&p);
  mbedtls_ecp_group_free(&grp);
  return ok;
}

// ── ESP-NOW plumbing ──

void onRecvCommon(const uint8_t* mac, const uint8_t* data, int len) {
  if (!rxQueue || len < (int)HDR || len > (int)MAX_FRAME) return;
  if (memcmp(data, MAGIC, 4) != 0) return;
  RxFrame f;
  memcpy(f.mac, mac, 6);
  f.len = (uint8_t)len;
  memcpy(f.data, data, len);
  xQueueSend(rxQueue, &f, 0);  // Wi-Fi task: never block here, drop if full
}

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
void onRecv(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
  onRecvCommon(info->src_addr, data, len);
}
#else
void onRecv(const uint8_t* mac, const uint8_t* data, int len) {
  onRecvCommon(mac, data, len);
}
#endif

bool ensurePeer(const uint8_t* mac) {
  if (esp_now_is_peer_exist(mac)) return true;
  esp_now_peer_info_t p = {};
  memcpy(p.peer_addr, mac, 6);
  p.channel = 0;  // whatever channel the radio is on right now
  p.ifidx = WIFI_IF_STA;
  p.encrypt = false;
  esp_err_t e = esp_now_add_peer(&p);
  if (e == ESP_ERR_ESPNOW_FULL) {
    // Peer table full (20): drop every unicast peer, they're re-added on demand.
    esp_now_peer_info_t it;
    bool from_head = true;
    uint8_t drop[20][6];
    int n = 0;
    while (n < 20 && esp_now_fetch_peer(from_head, &it) == ESP_OK) {
      from_head = false;
      if (memcmp(it.peer_addr, BCAST, 6) != 0) memcpy(drop[n++], it.peer_addr, 6);
    }
    for (int i = 0; i < n; i++) esp_now_del_peer(drop[i]);
    e = esp_now_add_peer(&p);
  }
  return e == ESP_OK;
}

void sendFrame(const uint8_t* mac, FrameType type, const uint8_t* body = nullptr, size_t bodyLen = 0) {
  uint8_t buf[MAX_FRAME];
  if (HDR + bodyLen > sizeof(buf)) return;
  memcpy(buf, MAGIC, 4);
  buf[4] = type;
  if (bodyLen) memcpy(buf + HDR, body, bodyLen);
  if (ensurePeer(mac)) esp_now_send(mac, buf, HDR + bodyLen);
}

bool startEspNow() {
  if (espNowUp) return true;
  if (!rxQueue) rxQueue = xQueueCreate(8, sizeof(RxFrame));
  if (esp_now_init() != ESP_OK) {
    PLOG("[share] esp_now_init failed\n");
    return false;
  }
  esp_now_register_recv_cb(onRecv);
  ensurePeer(BCAST);
  espNowUp = true;
  return true;
}

String macToString(const uint8_t* mac) {
  char buf[18];
  snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return String(buf);
}

bool parseMac(const String& s, uint8_t out[6]) {
  unsigned v[6];
  if (sscanf(s.c_str(), "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) return false;
  for (int i = 0; i < 6; i++) {
    if (v[i] > 0xFF) return false;
    out[i] = (uint8_t)v[i];
  }
  return true;
}

// ════════════════════ Newcomer (factory-fresh module) ════════════════════

const uint8_t HOME_CHANNEL = 1;              // the setup AP's own channel
const unsigned long SWEEP_DWELL_MS = 120;    // per channel while hunting
const unsigned long HOME_DWELL_MS = 5000;    // back on the AP channel between sweeps (phones must still find the AP)
const unsigned long HELLO_EVERY_MS = 1000;   // while sitting on one channel
const unsigned long LOCK_MS = 12000;         // stay put this long after a SEEN

uint8_t curChan = HOME_CHANNEL;
bool sweeping = false;
uint8_t sweepChan = 1;
unsigned long phaseAt = 0;
unsigned long lastHelloAt = 0;
unsigned long lockedUntil = 0;
uint8_t lockedChan = 0;
bool lockedExact = false;  // lockedChan came from the station itself, not guessed
unsigned long lastBlinkAt = 0;
const unsigned long BLINK_DEDUP_MS = 4000;

bool credsSaved = false;
uint8_t ackMac[6];
uint8_t acksLeft = 0;
unsigned long lastAckAt = 0;
unsigned long rebootAt = 0;

void setChannel(uint8_t ch) {
  if (ch == curChan) return;
  if (esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE) == ESP_OK) curChan = ch;
}

void sendHello() {
  uint8_t body[PUB_LEN + 1];
  memcpy(body, myPub, PUB_LEN);
  body[PUB_LEN] = moduleType == "rgb" ? 1 : 0;
  sendFrame(BCAST, F_HELLO, body, sizeof(body));
  lastHelloAt = millis();
}

bool readField(const uint8_t* p, size_t len, size_t& pos, size_t maxLen, String& out) {
  if (pos >= len) return false;
  size_t n = p[pos++];
  if (n > maxLen || pos + n > len) return false;
  out = "";
  out.reserve(n);
  for (size_t i = 0; i < n; i++) out += (char)p[pos + i];
  pos += n;
  return true;
}

void newcomerHandleCreds(const RxFrame& f) {
  const size_t fixed = HDR + PUB_LEN + NONCE_LEN + TAG_LEN;
  if (f.len < fixed + 4) return;
  if (credsSaved) {
    // Another station also sent them: just tell it to stop.
    sendFrame(f.mac, F_ACK);
    return;
  }
  const uint8_t* stationPub = f.data + HDR;
  const uint8_t* nonce = stationPub + PUB_LEN;
  const uint8_t* tag = nonce + NONCE_LEN;
  const uint8_t* ct = tag + TAG_LEN;
  size_t ctLen = f.len - fixed;

  uint8_t key[32];
  if (!deriveKey(stationPub, myPub, stationPub, key)) {
    PLOG("[share] key derivation failed\n");
    return;
  }
  uint8_t pt[MAX_FRAME];
  mbedtls_gcm_context gcm;
  mbedtls_gcm_init(&gcm);
  bool ok = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, 256) == 0 &&
            mbedtls_gcm_auth_decrypt(&gcm, ctLen, nonce, NONCE_LEN, f.data, HDR, tag, TAG_LEN, ct, pt) == 0;
  mbedtls_gcm_free(&gcm);
  memset(key, 0, sizeof(key));
  if (!ok) {
    PLOG("[share] CREDS from %s failed to decrypt\n", macToString(f.mac).c_str());
    return;
  }

  String ssid, pass, otakeyVal, name;
  size_t pos = 0;
  ok = readField(pt, ctLen, pos, SSID_MAX, ssid) && readField(pt, ctLen, pos, PASS_MAX, pass) &&
       readField(pt, ctLen, pos, KEY_MAX, otakeyVal) && readField(pt, ctLen, pos, NAME_FIELD_MAX, name);
  memset(pt, 0, sizeof(pt));
  if (!ok || ssid.length() == 0) {
    PLOG("[share] CREDS malformed\n");
    return;
  }

  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  if (otakeyVal.length()) prefs.putString("otakey", otakeyVal);
  prefs.putString("name", name.length() ? name : defaultModuleName());
  provisionShareAfterReboot();
  PLOG("[share] got Wi-Fi \"%s\" from %s, rebooting\n", ssid.c_str(), macToString(f.mac).c_str());

  credsSaved = true;
  memcpy(ackMac, f.mac, 6);
  acksLeft = 4;
  lastAckAt = 0;
  rebootAt = millis() + 1500;
}

void newcomerLoop() {
  unsigned long now = millis();

  RxFrame f;
  while (xQueueReceive(rxQueue, &f, 0) == pdTRUE) {
    uint8_t type = f.data[4];
    if (type == F_SEEN || type == F_BLINK) {
      uint8_t ch = curChan;
      bool exact = false;
      if (f.len > HDR && f.data[HDR] >= 1 && f.data[HDR] <= 13) {
        ch = f.data[HDR];
        exact = true;
      }
      // A body-less SEEN (older firmware) only says "heard you here": don't
      // let it pull us off a channel a station named outright.
      bool keep = lockedExact && !exact && (long)(lockedUntil - now) > 0;
      if (!keep) {
        if (lockedChan != ch) PLOG("[share] station %s on channel %u%s\n", macToString(f.mac).c_str(), ch, exact ? "" : " (guessed)");
        lockedChan = ch;
        lockedExact = exact;
        setChannel(ch);
      }
      lockedUntil = now + LOCK_MS;
      sweeping = false;
      // Stations repeat BLINK for weak links: act on the first copy only.
      if (type == F_BLINK && (lastBlinkAt == 0 || now - lastBlinkAt >= BLINK_DEDUP_MS)) {
        lastBlinkAt = now;
        PLOG("[share] blink from %s\n", macToString(f.mac).c_str());
        if (moduleType == "rgb") rgbTestStart();
        else relayTestStart();
      }
    } else if (type == F_CREDS) {
      newcomerHandleCreds(f);
    }
  }

  if (credsSaved) {
    if (acksLeft && now - lastAckAt >= 120) {
      sendFrame(ackMac, F_ACK);
      acksLeft--;
      lastAckAt = now;
    }
    if (now >= rebootAt) ESP.restart();
    return;
  }

  bool locked = lockedChan && (long)(lockedUntil - now) > 0;
  if (!locked) {
    lockedChan = 0;
    lockedExact = false;
  }

  // Someone is on the setup AP with a phone: keep the radio still so the
  // page doesn't drop, just keep saying hello on this channel.
  bool phoneOnAp = WiFi.softAPgetStationNum() > 0;

  if (locked || phoneOnAp) {
    sweeping = false;
    if (locked) setChannel(lockedChan);
    if (now - lastHelloAt >= HELLO_EVERY_MS) sendHello();
    phaseAt = now;
    return;
  }

  if (sweeping) {
    if (now - phaseAt < SWEEP_DWELL_MS) return;
    phaseAt = now;
    if (sweepChan > 13) {
      sweeping = false;
      setChannel(HOME_CHANNEL);
      sendHello();
      return;
    }
    setChannel(sweepChan++);
    sendHello();
    return;
  }

  // Sitting on the AP channel between sweeps.
  if (now - lastHelloAt >= HELLO_EVERY_MS) sendHello();
  if (now - phaseAt >= HOME_DWELL_MS) {
    sweeping = true;
    sweepChan = 1;
    phaseAt = now - SWEEP_DWELL_MS;  // first hop on the next call
  }
}

// ════════════════════ Station (configured module) ════════════════════

struct Newcomer {
  bool used;
  uint8_t mac[6];
  uint8_t pub[PUB_LEN];
  bool rgb;
  unsigned long firstSeen;
  unsigned long lastSeen;
  bool autoTried;      // auto-share already queued for this key (don't loop forever)
  uint8_t credsLeft;   // CREDS frames still to send
  unsigned long lastCredsAt;
  uint8_t blinkLeft;   // BLINK copies still to send
  unsigned long lastBlinkAt;
  bool joined;
  unsigned long joinedAt;
  char name[NAME_FIELD_MAX + 1];
};

const int MAX_NEWCOMERS = 8;
Newcomer newcomers[MAX_NEWCOMERS];
SemaphoreHandle_t lock = nullptr;
unsigned long shareUntil = 0;  // millis(); 0 = off

const unsigned long NEWCOMER_GONE_MS = 20000;
const unsigned long JOINED_KEEP_MS = 90000;
// A newcomer at the edge of the house's coverage may hear only one frame in
// ten or twenty. Keep sending until it ACKs (credsLeft drops to 0), for about
// 14 s; a newcomer that already saved the Wi-Fi just ACKs the extra copies.
const uint8_t CREDS_TRIES = 40;
const unsigned long CREDS_RETRY_MS = 350;
const uint8_t BLINK_COPIES = 5;  // the newcomer acts on the first one it hears
const unsigned long BLINK_RETRY_MS = 400;

bool shareActive() {
  return shareUntil && (long)(shareUntil - millis()) > 0;
}

struct Guard {
  bool ok;
  explicit Guard(TickType_t wait) { ok = lock && xSemaphoreTake(lock, wait) == pdTRUE; }
  ~Guard() {
    if (ok) xSemaphoreGive(lock);
  }
};

Newcomer* findNewcomer(const uint8_t* mac) {
  for (auto& n : newcomers)
    if (n.used && memcmp(n.mac, mac, 6) == 0) return &n;
  return nullptr;
}

Newcomer* allocNewcomer(const uint8_t* mac) {
  Newcomer* slot = nullptr;
  for (auto& n : newcomers) {
    if (!n.used) {
      slot = &n;
      break;
    }
    if (!slot || n.lastSeen < slot->lastSeen) slot = &n;  // evict the stalest
  }
  memset(slot, 0, sizeof(*slot));
  slot->used = true;
  memcpy(slot->mac, mac, 6);
  slot->firstSeen = millis();
  return slot;
}

// Our own Wi-Fi, ready to hand out. False if it can't fit the frame.
bool buildPlaintext(const char* name, uint8_t* out, size_t& outLen) {
  String ssid = prefs.getString("ssid", "");
  String pass = prefs.getString("pass", "");
  String key = otaKey();
  String nm = utf8Truncate(String(name), NAME_FIELD_MAX);
  if (ssid.length() == 0 || ssid.length() > SSID_MAX || pass.length() > PASS_MAX || key.length() > KEY_MAX) return false;
  size_t n = 0;
  for (const String* s : {&ssid, &pass, &key, &nm}) {
    out[n++] = (uint8_t)s->length();
    memcpy(out + n, s->c_str(), s->length());
    n += s->length();
  }
  outLen = n;
  return true;
}

bool canShare() {
  uint8_t tmp[MAX_FRAME];
  size_t n;
  bool ok = buildPlaintext("", tmp, n);
  memset(tmp, 0, sizeof(tmp));
  return ok;
}

void sendCreds(Newcomer& n) {
  uint8_t key[32];
  if (!deriveKey(n.pub, n.pub, myPub, key)) {
    PLOG("[share] key derivation failed for %s\n", macToString(n.mac).c_str());
    n.credsLeft = 0;
    return;
  }
  uint8_t pt[MAX_FRAME];
  size_t ptLen = 0;
  if (!buildPlaintext(n.name, pt, ptLen)) {
    n.credsLeft = 0;
    memset(key, 0, sizeof(key));
    return;
  }

  uint8_t frame[MAX_FRAME];
  memcpy(frame, MAGIC, 4);
  frame[4] = F_CREDS;
  uint8_t* stationPub = frame + HDR;
  uint8_t* nonce = stationPub + PUB_LEN;
  uint8_t* tag = nonce + NONCE_LEN;
  uint8_t* ct = tag + TAG_LEN;
  memcpy(stationPub, myPub, PUB_LEN);
  esp_fill_random(nonce, NONCE_LEN);

  mbedtls_gcm_context gcm;
  mbedtls_gcm_init(&gcm);
  bool ok = mbedtls_gcm_setkey(&gcm, MBEDTLS_CIPHER_ID_AES, key, 256) == 0 &&
            mbedtls_gcm_crypt_and_tag(&gcm, MBEDTLS_GCM_ENCRYPT, ptLen, nonce, NONCE_LEN, frame, HDR, pt, ct, TAG_LEN, tag) == 0;
  mbedtls_gcm_free(&gcm);
  memset(key, 0, sizeof(key));
  memset(pt, 0, sizeof(pt));
  if (!ok) {
    n.credsLeft = 0;
    return;
  }
  size_t len = (ct - frame) + ptLen;
  if (ensurePeer(n.mac)) esp_now_send(n.mac, frame, len);
  memset(frame, 0, sizeof(frame));
  PLOG("[share] sent Wi-Fi to %s (%u tries left)\n", macToString(n.mac).c_str(), n.credsLeft - 1);
}

void stationLoop() {
  unsigned long now = millis();
  uint8_t myChan = (uint8_t)WiFi.channel();  // the newcomer must be here to hear CREDS
  Guard g(pdMS_TO_TICKS(20));
  if (!g.ok) return;

  RxFrame f;
  while (xQueueReceive(rxQueue, &f, 0) == pdTRUE) {
    uint8_t type = f.data[4];
    if (type == F_HELLO && f.len >= HDR + PUB_LEN + 1) {
      Newcomer* n = findNewcomer(f.mac);
      bool fresh = false;
      if (!n) {
        n = allocNewcomer(f.mac);
        fresh = true;
      }
      if (fresh || memcmp(n->pub, f.data + HDR, PUB_LEN) != 0) {
        // New key = the module rebooted and is a newcomer again.
        memcpy(n->pub, f.data + HDR, PUB_LEN);
        n->autoTried = false;
        n->joined = false;
        n->credsLeft = 0;
        PLOG("[share] newcomer %s\n", macToString(f.mac).c_str());
      }
      n->rgb = f.data[HDR + PUB_LEN] & 1;
      n->lastSeen = now;
      if (!n->joined && !n->autoTried && n->credsLeft == 0 && shareActive()) {
        n->autoTried = true;
        n->name[0] = 0;
        n->credsLeft = CREDS_TRIES;
        n->lastCredsAt = 0;
      }
      sendFrame(f.mac, F_SEEN, &myChan, 1);
    } else if (type == F_ACK) {
      Newcomer* n = findNewcomer(f.mac);
      if (n && !n->joined) {
        n->joined = true;
        n->joinedAt = now;
        n->credsLeft = 0;
        PLOG("[share] %s saved the Wi-Fi\n", macToString(f.mac).c_str());
      }
    } else if (type == F_BTN || type == F_BTNACK) {
      buttonHandleFrame(type, f.mac, f.data + HDR, f.len - HDR);
    }
  }

  for (auto& n : newcomers) {
    if (!n.used) continue;
    if (n.blinkLeft && now - n.lastBlinkAt >= BLINK_RETRY_MS) {
      n.lastBlinkAt = now;
      n.blinkLeft--;
      sendFrame(n.mac, F_BLINK, &myChan, 1);
    }
    if (n.credsLeft && now - n.lastCredsAt >= CREDS_RETRY_MS) {
      n.lastCredsAt = now;
      sendCreds(n);
      if (n.credsLeft) n.credsLeft--;
    }
    bool gone = n.joined ? now - n.joinedAt > JOINED_KEEP_MS : now - n.lastSeen > NEWCOMER_GONE_MS;
    if (gone) {
      esp_now_del_peer(n.mac);
      n.used = false;
    }
  }
}

// ════════════════════ Old firmware: through its setup AP ════════════════════
//
// Modules flashed before Wi-Fi sharing existed only have the open setup AP
// ("SmartModule_Setup") and its form. A configured module can still set them
// up: it scans for those APs, briefly leaves the home network, joins one by
// its BSSID, posts the same form a person would fill in (/save) and comes
// back. The module is off the home network for ~5-15 s per batch, so this
// only runs on request (dashboard button) or while sharing is on.

enum LegacyState : uint8_t { L_WAITING, L_QUEUED, L_JOINING, L_JOINED, L_FAILED };

struct LegacyAp {
  bool used;
  uint8_t bssid[6];
  uint8_t channel;
  int8_t rssi;
  unsigned long lastSeen;
  LegacyState state;
  unsigned long stateAt;
  bool autoTried;
  char name[NAME_FIELD_MAX + 1];
};

// The name every module's setup AP has always had. Fixed here (not apSSID):
// a bench build may rename its own AP, the modules it sets up don't.
const char* LEGACY_AP_SSID = "SmartModule_Setup";
const int MAX_LEGACY = 8;
LegacyAp legacy[MAX_LEGACY];
bool scanRunning = false;
unsigned long lastScanAt = 0;
int16_t lastScanResult = -3;   // -3 never, -2 failed, >=0 networks seen
int16_t lastScanSetupAps = 0;  // of which "SmartModule_Setup"
int lastScanErr = 0;           // esp_wifi_scan_start() result
unsigned long scanStartedAt = 0;
const unsigned long SCAN_TIMEOUT_MS = 10000;
volatile unsigned long dashboardSeenAt = 0;  // GET /provision keeps scans going

const unsigned long SCAN_EVERY_MS = 30000;
const unsigned long DASHBOARD_IDLE_MS = 15000;
const unsigned long LEGACY_GONE_MS = 120000;
const unsigned long LEGACY_BATCH_SETTLE_MS = 1500;  // "Подключить все" clicks land in one batch
const int8_t AUTO_MIN_RSSI = -80;                   // auto-share skips far-away (maybe not ours) APs

// The module's STA MAC is its AP BSSID minus one (ESP32 default MAC layout);
// that's what the ESP-NOW list and the module's own name use.
void bssidToStaMac(const uint8_t* bssid, uint8_t out[6]) {
  uint64_t v = 0;
  for (int i = 0; i < 6; i++) v = (v << 8) | bssid[i];
  v = (v - 1) & 0xFFFFFFFFFFFFULL;
  for (int i = 5; i >= 0; i--) {
    out[i] = v & 0xFF;
    v >>= 8;
  }
}

LegacyAp* findLegacy(const uint8_t* bssid) {
  for (auto& l : legacy)
    if (l.used && memcmp(l.bssid, bssid, 6) == 0) return &l;
  return nullptr;
}

void legacyScanTick() {
  unsigned long now = millis();
  bool watching = dashboardSeenAt && now - dashboardSeenAt < DASHBOARD_IDLE_MS;

  if (!scanRunning) {
    if ((watching || shareActive()) && (lastScanAt == 0 || now - lastScanAt >= SCAN_EVERY_MS)) {
      // Straight to ESP-IDF: WiFi.scanNetworks() hides why a start failed.
      // Arduino's own SCAN_DONE handler still collects the results, so
      // WiFi.scanComplete()/SSID(i)/... work as usual afterwards.
      WiFi.scanDelete();
      wifi_scan_config_t cfg = {};
      cfg.show_hidden = false;
      cfg.scan_type = WIFI_SCAN_TYPE_ACTIVE;
      cfg.scan_time.active.min = 60;
      cfg.scan_time.active.max = 120;
      lastScanErr = esp_wifi_scan_start(&cfg, false);
      if (lastScanErr == ESP_OK) {
        scanRunning = true;
        scanStartedAt = now;
      } else {
        lastScanResult = -2;
      }
      lastScanAt = now;
    }
    return;
  }

  int16_t n = WiFi.scanComplete();
  if (n < 0 && now - scanStartedAt < SCAN_TIMEOUT_MS) return;  // not done yet
  scanRunning = false;
  lastScanResult = n;
  lastScanSetupAps = 0;
  if (n < 0) return;

  Guard g(pdMS_TO_TICKS(50));
  if (g.ok) {
    for (int16_t i = 0; i < n; i++) {
      if (WiFi.SSID(i) != LEGACY_AP_SSID) continue;
      lastScanSetupAps++;
      const uint8_t* bssid = WiFi.BSSID(i);
      if (!bssid) continue;
      uint8_t sta[6];
      bssidToStaMac(bssid, sta);
      if (findNewcomer(sta)) continue;  // new firmware: handled over ESP-NOW
      LegacyAp* l = findLegacy(bssid);
      if (!l) {
        LegacyAp* slot = nullptr;
        for (auto& x : legacy) {
          if (!x.used) {
            slot = &x;
            break;
          }
          if (!slot || x.lastSeen < slot->lastSeen) slot = &x;
        }
        memset(slot, 0, sizeof(*slot));
        slot->used = true;
        memcpy(slot->bssid, bssid, 6);
        slot->state = L_WAITING;
        l = slot;
        PLOG("[share] setup AP %s (old firmware?) ch %d %d dBm\n", macToString(bssid).c_str(), WiFi.channel(i), WiFi.RSSI(i));
      }
      l->channel = WiFi.channel(i);
      l->rssi = WiFi.RSSI(i);
      l->lastSeen = now;
      if (l->state == L_FAILED && now - l->stateAt > SCAN_EVERY_MS) l->state = L_WAITING;
      if (l->state == L_WAITING && shareActive() && !l->autoTried && l->rssi >= AUTO_MIN_RSSI) {
        l->autoTried = true;
        l->name[0] = 0;
        l->state = L_QUEUED;
        l->stateAt = now;
      }
    }
    for (auto& l : legacy) {
      if (!l.used) continue;
      bool gone = l.state == L_JOINED ? now - l.stateAt > JOINED_KEEP_MS : now - l.lastSeen > LEGACY_GONE_MS;
      if (gone && l.state != L_JOINING) l.used = false;
    }
  }
  WiFi.scanDelete();
}

bool waitWifi(wl_status_t want, unsigned long ms) {
  unsigned long t0 = millis();
  while (WiFi.status() != want && millis() - t0 < ms) {
    delay(100);
    healthFeedWatchdog();
  }
  return WiFi.status() == want;
}

String formField(const char* k, const String& v) {
  return String(k) + "=" + urlEncode(v);
}

void runLegacyBatch() {
  if (scanRunning) return;
  struct Job {
    uint8_t bssid[6];
    uint8_t channel;
    char name[NAME_FIELD_MAX + 1];
    bool ok;
  } jobs[MAX_LEGACY];
  int nj = 0;
  {
    Guard g(pdMS_TO_TICKS(20));
    if (!g.ok) return;
    unsigned long now = millis();
    for (auto& l : legacy)
      if (l.used && l.state == L_QUEUED && now - l.stateAt < LEGACY_BATCH_SETTLE_MS) return;  // more clicks coming
    for (auto& l : legacy) {
      if (!l.used || l.state != L_QUEUED) continue;
      Job& j = jobs[nj++];
      memcpy(j.bssid, l.bssid, 6);
      j.channel = l.channel;
      memcpy(j.name, l.name, sizeof(j.name));
      j.ok = false;
      l.state = L_JOINING;
      l.stateAt = now;
    }
  }
  if (!nj) return;

  String homeSsid = prefs.getString("ssid", "");
  String homePass = prefs.getString("pass", "");
  String key = otaKey();
  PLOG("[share] leaving \"%s\" to set up %d module(s) through their setup AP\n", homeSsid.c_str(), nj);

  healthSuspendWatchdogForLongOp();
  WiFi.persistent(false);
  for (int i = 0; i < nj; i++) {
    Job& j = jobs[i];
    WiFi.disconnect(false, false);
    waitWifi(WL_DISCONNECTED, 1500);
    WiFi.begin(LEGACY_AP_SSID, nullptr, j.channel, j.bssid, true);
    if (!waitWifi(WL_CONNECTED, 10000)) {
      PLOG("[share]   %s: could not join its AP\n", macToString(j.bssid).c_str());
      continue;
    }
    uint8_t sta[6];
    bssidToStaMac(j.bssid, sta);
    char id[5];
    snprintf(id, sizeof(id), "%02X%02X", sta[4], sta[5]);
    String name = j.name[0] ? String(j.name) : String("Модуль ") + id;

    String body = formField("ssid", homeSsid) + "&" + formField("pass", homePass) + "&" + formField("name", name) +
                  "&role=slave&type=relay";
    if (key.length()) body += "&" + formField("otakey", key) + "&" + formField("key", key);
    // Old firmware read the admin key from the query string only.
    String url = "http://192.168.4.1/save";
    if (key.length()) url += "?key=" + urlEncode(key);

    HTTPClient http;
    http.setTimeout(4000);
    int code = -1;
    if (http.begin(url)) {
      http.addHeader("Content-Type", "application/x-www-form-urlencoded");
      code = http.POST(body);
      http.end();
    }
    j.ok = code == 200;
    PLOG("[share]   %s \"%s\": /save -> %d\n", macToString(j.bssid).c_str(), name.c_str(), code);
  }

  WiFi.disconnect(false, false);
  waitWifi(WL_DISCONNECTED, 1500);
  netAllowOldWpa();
  WiFi.begin(homeSsid.c_str(), homePass.c_str());
  bool back = waitWifi(WL_CONNECTED, 20000);
  WiFi.persistent(true);
  healthResumeWatchdogAfterLongOp();
  if (back) netComputeBroadcastIP();
  PLOG("[share] back on \"%s\": %s, IP %s\n", homeSsid.c_str(), back ? "ok" : "NOT CONNECTED", WiFi.localIP().toString().c_str());

  Guard g(pdMS_TO_TICKS(200));
  if (!g.ok) return;
  unsigned long now = millis();
  for (int i = 0; i < nj; i++) {
    LegacyAp* l = findLegacy(jobs[i].bssid);
    if (!l) continue;
    l->state = jobs[i].ok ? L_JOINED : L_FAILED;
    l->stateAt = now;
  }
}

}  // namespace

// ════════════════════ Public API ════════════════════

void provisionShareAfterReboot() {
  prefs.putBool("shareboot", true);
}

void provisionBeginNewcomer() {
  newcomerMode = true;
  if (!haveKeypair) haveKeypair = genKeypair();
  if (!haveKeypair) {
    PLOG("[share] keypair failed, Wi-Fi sharing off\n");
    return;
  }
  if (!startEspNow()) return;
  curChan = HOME_CHANNEL;
  phaseAt = millis();
  PLOG("[share] newcomer %s waiting for a configured module\n", WiFi.macAddress().c_str());
}

void provisionBeginStation() {
  newcomerMode = false;
  if (!lock) lock = xSemaphoreCreateMutex();
  if (prefs.getBool("shareboot", false)) {
    prefs.remove("shareboot");
    shareUntil = millis() + SHARE_AFTER_JOIN_MIN * 60000UL;
    if (!shareUntil) shareUntil = 1;
  }
  if (!haveKeypair) haveKeypair = genKeypair();
  if (!haveKeypair) {
    PLOG("[share] keypair failed, Wi-Fi sharing off\n");
    return;
  }
  startEspNow();
  PLOG("[share] station ready, channel %d, sharing %s\n", WiFi.channel(), shareActive() ? "ON" : "off");
}

void provisionLoop() {
  if (!espNowUp) return;
  if (newcomerMode) {
    newcomerLoop();
    return;
  }
  stationLoop();
  legacyScanTick();
  runLegacyBatch();
}

void provisionRegisterRoutes() {
  server.on("/provision", HTTP_GET, [](AsyncWebServerRequest* r) {
    JsonDocument doc;
    dashboardSeenAt = millis();  // keep scanning for old-firmware setup APs while someone looks
    doc["ready"] = espNowUp;
    doc["scanning"] = scanRunning;
    doc["scan"] = lastScanResult;
    doc["scanSetupAps"] = lastScanSetupAps;
    doc["scanErr"] = lastScanErr;
    doc["share"] = shareActive();
    doc["shareLeft"] = shareActive() ? (long)(shareUntil - millis()) / 1000 : 0;
    doc["canShare"] = canShare();
    JsonArray arr = doc["newcomers"].to<JsonArray>();
    {
      Guard g(pdMS_TO_TICKS(200));
      if (g.ok) {
        unsigned long now = millis();
        for (auto& n : newcomers) {
          if (!n.used) continue;
          JsonObject o = arr.add<JsonObject>();
          char id[5];
          snprintf(id, sizeof(id), "%02X%02X", n.mac[4], n.mac[5]);
          o["mac"] = macToString(n.mac);
          o["id"] = id;
          o["type"] = n.rgb ? "rgb" : "relay";
          o["age"] = (now - n.lastSeen) / 1000;
          o["state"] = n.joined ? "joined" : (n.credsLeft ? "sending" : "waiting");
          if (n.name[0]) o["name"] = n.name;
        }
        JsonArray la = doc["legacy"].to<JsonArray>();
        static const char* LSTATE[] = {"waiting", "queued", "joining", "joined", "failed"};
        for (auto& l : legacy) {
          if (!l.used) continue;
          JsonObject o = la.add<JsonObject>();
          uint8_t sta[6];
          bssidToStaMac(l.bssid, sta);
          char id[5];
          snprintf(id, sizeof(id), "%02X%02X", sta[4], sta[5]);
          o["mac"] = macToString(l.bssid);
          o["id"] = id;
          o["rssi"] = l.rssi;
          o["state"] = LSTATE[l.state];
          if (l.name[0]) o["name"] = l.name;
        }
      }
    }
    String buf;
    serializeJson(doc, buf);
    r->send(200, "application/json; charset=utf-8", buf);
  });

  server.on("/provision/share", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!adminKeyOk(r)) {
      r->send(401, "text/plain; charset=utf-8", "Неверный ключ OTA");
      return;
    }
    long minutes = SHARE_AFTER_JOIN_MIN;
    if (r->hasParam("min", true)) minutes = r->getParam("min", true)->value().toInt();
    if (minutes < 0) minutes = 0;
    if (minutes > 120) minutes = 120;
    if (minutes == 0) {
      shareUntil = 0;
    } else {
      shareUntil = millis() + minutes * 60000UL;
      if (!shareUntil) shareUntil = 1;
      // Newcomers already listed get the Wi-Fi now, not only new ones.
      Guard g(pdMS_TO_TICKS(200));
      if (g.ok) {
        for (auto& n : newcomers)
          if (n.used && !n.joined) n.autoTried = false;
        for (auto& l : legacy)
          if (l.used && l.state == L_WAITING) l.autoTried = false;
      }
      lastScanAt = 0;  // look for old-firmware setup APs right away
    }
    r->send(200, "text/plain; charset=utf-8", "OK");
  });

  // mac=AA:BB:..  or  mac=all ; name= optional (only with a single mac)
  server.on("/provision/join", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!adminKeyOk(r)) {
      r->send(401, "text/plain; charset=utf-8", "Неверный ключ OTA");
      return;
    }
    if (!canShare()) {
      r->send(409, "text/plain; charset=utf-8", "Wi-Fi этого модуля нельзя раздать (слишком длинный пароль или ключ)");
      return;
    }
    String macStr = r->hasParam("mac", true) ? r->getParam("mac", true)->value() : "";
    String name = r->hasParam("name", true) ? r->getParam("name", true)->value() : "";
    name.trim();
    name = utf8Truncate(name, NAME_FIELD_MAX);
    bool all = macStr == "all";
    uint8_t mac[6];
    if (!all && !parseMac(macStr, mac)) {
      r->send(400, "text/plain; charset=utf-8", "Нужен mac");
      return;
    }
    Guard g(pdMS_TO_TICKS(200));
    if (!g.ok) {
      r->send(503, "text/plain; charset=utf-8", "Занято, повторите");
      return;
    }
    int queued = 0;
    for (auto& n : newcomers) {
      if (!n.used || n.joined) continue;
      if (!all && memcmp(n.mac, mac, 6) != 0) continue;
      if (!all) {
        memset(n.name, 0, sizeof(n.name));
        memcpy(n.name, name.c_str(), name.length());
      }
      n.credsLeft = CREDS_TRIES;
      n.lastCredsAt = 0;
      queued++;
    }
    for (auto& l : legacy) {
      if (!l.used || (l.state != L_WAITING && l.state != L_FAILED)) continue;
      if (!all && memcmp(l.bssid, mac, 6) != 0) continue;
      memset(l.name, 0, sizeof(l.name));
      if (!all) memcpy(l.name, name.c_str(), name.length());
      l.state = L_QUEUED;
      l.stateAt = millis();
      queued++;
    }
    if (!queued) {
      r->send(404, "text/plain; charset=utf-8", "Модуль больше не слышно");
      return;
    }
    r->send(200, "text/plain; charset=utf-8", "OK");
  });

  // Harmless (blinks a not-yet-configured module), so no key.
  server.on("/provision/blink", HTTP_POST, [](AsyncWebServerRequest* r) {
    uint8_t mac[6];
    String macStr = r->hasParam("mac", true) ? r->getParam("mac", true)->value() : "";
    if (!parseMac(macStr, mac)) {
      r->send(400, "text/plain; charset=utf-8", "Нужен mac");
      return;
    }
    Guard g(pdMS_TO_TICKS(200));
    Newcomer* n = g.ok ? findNewcomer(mac) : nullptr;
    if (!n) {
      r->send(404, "text/plain; charset=utf-8", "Модуль больше не слышно");
      return;
    }
    n->blinkLeft = BLINK_COPIES;
    n->lastBlinkAt = 0;
    r->send(200, "text/plain; charset=utf-8", "OK");
  });
}
void provisionSendFrame(const uint8_t* mac, uint8_t type, const uint8_t* body, size_t bodyLen) {
  sendFrame(mac, (FrameType)type, body, bodyLen);
}