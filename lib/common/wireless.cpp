#include "common.h"

// ── WiFi ─────────────────────────────────────────────────────────────────────

void setupWiFi(const char *ssid, const char *password)
{
    Serial.println();
    Serial.print("Connecting to: ");
    Serial.println(ssid);

    WiFi.begin(ssid, password);
    while (WiFi.status() != WL_CONNECTED)
    {
        delay(500);
        Serial.print(".");
    }

    Serial.println();
    Serial.println("Wi-Fi connected!");
    printWiFiStatus();
}

void printWiFiStatus()
{
    if (WiFi.status() == WL_CONNECTED)
    {
        Serial.print("IP: ");
        Serial.println(WiFi.localIP());
    }
    else
    {
        Serial.println("Wi-Fi disconnected.");
    }
}

// ── Credential storage (NVS) ─────────────────────────────────────────────────

static Preferences _prefs;

bool loadCredentials(char *ssid, size_t ssid_len,
                     char *password, size_t pass_len)
{
    _prefs.begin("wifi", /*readOnly=*/true);
    String s = _prefs.getString("ssid", "");
    String p = _prefs.getString("pass", "");
    _prefs.end();

    if (s.length() == 0)
        return false;

    strncpy(ssid, s.c_str(), ssid_len - 1);
    ssid[ssid_len - 1] = '\0';
    strncpy(password, p.c_str(), pass_len - 1);
    password[pass_len - 1] = '\0';
    return true;
}

void saveCredentials(const char *ssid, const char *password)
{
    _prefs.begin("wifi", /*readOnly=*/false);
    _prefs.putString("ssid", ssid);
    _prefs.putString("pass", password);
    _prefs.end();
}

void clearCredentials()
{
    _prefs.begin("wifi", /*readOnly=*/false);
    _prefs.clear();
    _prefs.end();
}

// ── Dashboard auth credentials ────────────────────────────────────────────────

bool loadAuthCredentials(char *user, size_t user_len,
                         char *pass, size_t pass_len)
{
    _prefs.begin("auth", /*readOnly=*/true);
    String u = _prefs.getString("user", "");
    String p = _prefs.getString("pass", "");
    _prefs.end();

    if (u.length() == 0)
        return false;

    strncpy(user, u.c_str(), user_len - 1);
    user[user_len - 1] = '\0';
    strncpy(pass, p.c_str(), pass_len - 1);
    pass[pass_len - 1] = '\0';
    return true;
}

void saveAuthCredentials(const char *user, const char *pass)
{
    _prefs.begin("auth", /*readOnly=*/false);
    _prefs.putString("user", user);
    _prefs.putString("pass", pass);
    _prefs.end();
}

void clearAuthCredentials()
{
    _prefs.begin("auth", /*readOnly=*/false);
    _prefs.clear();
    _prefs.end();
}
