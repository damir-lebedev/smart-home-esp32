#pragma once

#include <Arduino.h>

// Wi-Fi sharing over ESP-NOW: set up ONE module by hand, the rest get the
// network from it.
//
// A factory-fresh module (no Wi-Fi saved) keeps its usual setup AP, and on top
// of it hops over channels 1-13 shouting "hello, I'm new" (with a one-time
// X25519 public key). Every configured module hears that on its router's
// channel and answers "seen" (the newcomer then stops hopping and stays on
// that channel). If sharing is on, it sends the network name, password, OTA
// key and module name, encrypted with AES-256-GCM under the X25519 shared
// secret - nobody sniffing the air gets the password. The newcomer saves it,
// acknowledges and reboots into the home network, and for the next
// SHARE_AFTER_JOIN_MIN minutes shares it further itself, so modules out of
// range of the first one are reached through their neighbours.
//
// Sharing is on: for SHARE_AFTER_JOIN_MIN minutes after a module was set up
// (through the setup page or over the air), or for as long as someone
// switched it on from the dashboard. Otherwise newcomers only show up on the
// dashboard with "Мигнуть" / "Подключить" buttons.

static const unsigned long SHARE_AFTER_JOIN_MIN = 30;

// Factory-fresh module: call after the setup AP is up.
void provisionBeginNewcomer();

// Configured module: call once the home network is connected.
void provisionBeginStation();

// Registers GET /provision and POST /provision/{share,join,blink}
// (configured modules only).
void provisionRegisterRoutes();

// Call once per loop() iteration in both roles.
void provisionLoop();

// The setup page / an over-the-air join call this before rebooting: the
// module then shares Wi-Fi for SHARE_AFTER_JOIN_MIN minutes after it comes up.
void provisionShareAfterReboot();

// Отправка фрейма в уже поднятый ESP-NOW (использует button.cpp)
void provisionSendFrame(const uint8_t* mac, uint8_t type, const uint8_t* body, size_t bodyLen);