#pragma once

#include <Arduino.h>

// Starts AP mode with the setup page (/, POST /save, /config, /test) and
// returns. Used when no WiFi credentials are stored yet, and as a fallback
// when the saved network can't be reached — saved settings are kept, and
// netTick() reboots to retry the network if nobody joins the AP for a while.
void netStartApMode();

// True once netStartApMode() has run (setup AP instead of a WiFi client).
bool netIsApMode();

// Connects to the stored WiFi network. Returns false if the connection didn't
// come up within the timeout.
bool netConnectSTA(const String& ssid, const String& pass);

// Lets the STA join plain-WPA (not only WPA2+) networks. netConnectSTA()
// calls it; anything else that calls WiFi.begin() for the home network must too.
void netAllowOldWpa();

// Computes broadcastIP for the current STA connection. Call after netConnectSTA.
void netComputeBroadcastIP();

// Registers GET/POST /config and GET /test (blink the output 5 times): lets an already-configured module (any role)
// be renamed, re-roled, or re-keyed remotely without USB access. Gated by
// adminKeyOk() when an OTA key is set. Call once STA is up.
void netRegisterConfigRoutes();

// Applies a restart scheduled by the /save or /config handler, and the
// retry-reboot of the fallback setup AP. Call once per loop() iteration. Restarting from loop() instead of from inside the async
// request handler gives AsyncTCP time to actually flush the HTTP response
// before the reboot tears the connection down.
void netTick();
