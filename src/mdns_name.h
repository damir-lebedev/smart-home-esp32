#pragma once

#include <Arduino.h>

// Every module answers on <name>.local (mDNS), e.g. "Спальня" ->
// http://spalnya.local. iPhone Shortcuts, browsers and phones resolve .local
// on the LAN, so a shortcut keeps working when the router hands out a
// different IP (it reshuffled them after a firmware update on 2026-11-30,
// and the bedroom shortcut ended up toggling another module).
//
// The host is the transliterated name; for an empty / generic name
// ("Module", "Модуль 7D08") it is smart-<last 4 MAC hex digits>, which is
// unique. Two modules given the same name would fight over one host, so
// keep room names distinct.

// Host name without ".local".
String mdnsHostFor(const String& name);
String mdnsHost();

// Call once STA is up.
void mdnsBegin();

// After a rename (from any task): re-announce under the new name on the
// next mdnsLoop().
void mdnsRefreshSoon();
void mdnsLoop();
