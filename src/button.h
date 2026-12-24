#pragma once
#include <Arduino.h>   // String
#include <stdint.h>
#include <stddef.h>

// Типы фреймов протокола "SMH1" (см. provision.cpp):
// F_BTN    кнопка -> модуль: [mac цели 6][seq 2]
// F_BTNACK модуль -> кнопка: [seq 2][state 1]
static const uint8_t F_BTN    = 6;
static const uint8_t F_BTNACK = 7;

#define BTN_PIN 1                          // TTP223 на SuperMini
#define BUTTON_CONFIG_WINDOW_MS (10UL * 60 * 1000)

bool buttonQuickSendIfWoken();             // вызывается в самом начале setup()
void buttonInit();
void buttonLoop();
bool buttonHandleFrame(uint8_t type, const uint8_t* sender, const uint8_t* body, size_t len);
void buttonRegisterRoutes();               // /on /off /toggle /test для модуля-кнопки
void buttonRegisterInfoRoutes();           // /buttoninfo /buttonbind — на всех модулях
String buttonConfigUi();                   // JS+HTML, добавляется в страницу /config