#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>

// ── Wireless helpers ─────────────────────────────────────────────────────────
void setupWiFi(const char *ssid, const char *password);
void printWiFiStatus();

// ── Credential storage (ESP32 NVS via Preferences) ──────────────────────────
// loadCredentials – fills ssid/password from NVS.
//   Returns true when valid credentials were found; false on first boot or
//   after clearCredentials().
bool loadCredentials(char *ssid, size_t ssid_len,
                     char *password, size_t pass_len);

// saveCredentials – persists credentials to NVS (survives power-cycles).
void saveCredentials(const char *ssid, const char *password);

// clearCredentials – erases stored credentials so the device re-provisions
// on next boot (useful for a factory-reset button, etc.).
void clearCredentials();

// ── Dashboard auth credentials (HTTP Basic Auth) ─────────────────────────────
bool loadAuthCredentials(char *user, size_t user_len,
                         char *pass, size_t pass_len);
void saveAuthCredentials(const char *user, const char *pass);
void clearAuthCredentials();
