#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <WebServer.h>
#include <map>
#include <common.h>
#include <protocol.h>

// ── Configuration ─────────────────────────────────────────────────────────────
static const uint16_t WEB_PORT = 80;
static const unsigned long CAMERA_TIMEOUT_MS = 15000UL; // offline after 15 s

// ── Camera registry ───────────────────────────────────────────────────────────
struct CameraEntry
{
    char camera_id[16];
    String ip;
    uint8_t battery_pct;
    uint16_t web_port;
    unsigned long last_seen_ms;
};

// Keyed by camera_id string; cameras are never removed so stale entries show
// as "Offline" rather than disappearing silently.
static std::map<String, CameraEntry> cameras;

// ── Services ──────────────────────────────────────────────────────────────────
static WiFiUDP udp;
static WebServer server(WEB_PORT);

// ── Helpers ───────────────────────────────────────────────────────────────────
static inline bool isCameraOnline(const CameraEntry &cam)
{
    return (millis() - cam.last_seen_ms) < CAMERA_TIMEOUT_MS;
}

// ── Credential provisioning ───────────────────────────────────────────────────
// On first boot (no credentials in NVS) we wait for the user to type them
// over the serial monitor, then persist them.  Subsequent boots use NVS.

static String readSerialLine(const char *prompt)
{
    Serial.print(prompt);
    Serial.flush();
    String line;
    const unsigned long deadline = millis() + 120000UL; // 2-minute window
    while (millis() < deadline)
    {
        if (Serial.available())
        {
            line = Serial.readStringUntil('\n');
            line.trim();
            break;
        }
        delay(50);
    }
    // Echo the received value (password will also be echoed – acceptable for
    // a local serial setup session).
    Serial.println(line);
    return line;
}

static void provisionCredentials(char *ssid, char *password)
{
    Serial.println();
    Serial.println("=== Wi-Fi Setup ===");
    Serial.println("No credentials stored.  Enter them below.");
    Serial.println("(Open the Serial Monitor, set line ending to Newline.)");

    String s = readSerialLine("SSID     : ");
    String p = readSerialLine("Password : ");

    s.toCharArray(ssid, 64);
    p.toCharArray(password, 64);
    saveCredentials(ssid, password);
    Serial.println("Credentials saved to flash.  Continuing...");
}

// ── Web dashboard ─────────────────────────────────────────────────────────────
static String buildDashboard()
{
    String html =
        "<!DOCTYPE html><html><head>"
        "<meta charset='utf-8'>"
        "<title>Camera Controller</title>"
        "<style>"
        "body{font-family:sans-serif;margin:2em;background:#1a1a2e;color:#eee}"
        "h1{color:#e94560;margin-bottom:.2em}"
        "p.sub{color:#666;margin-top:0;font-size:.9em}"
        "table{border-collapse:collapse;width:100%;margin-top:1em}"
        "th,td{padding:10px 14px;text-align:left;border-bottom:1px solid #2a2a4a}"
        "th{background:#16213e;color:#aaa;font-weight:600}"
        ".pill{padding:3px 10px;border-radius:12px;font-size:.8em;font-weight:700}"
        ".online{background:#145a32;color:#2ecc71}"
        ".offline{background:#4a0e0e;color:#e74c3c}"
        "a.btn{display:inline-block;padding:4px 12px;background:#e94560;"
        "color:#fff;text-decoration:none;border-radius:4px;font-size:.85em}"
        "a.btn:hover{background:#c73652}"
        "</style>"
        "<meta http-equiv='refresh' content='5'>"
        "</head><body>"
        "<h1>Camera Controller</h1>"
        "<p class='sub'>Auto-refreshes every 5 s &nbsp;|&nbsp; "
        "Listening for broadcasts on UDP port " +
        String(CAMERA_ANNOUNCE_PORT) + "</p>";

    if (cameras.empty())
    {
        html += "<p>No cameras detected yet.  Waiting for UDP broadcasts...</p>";
    }
    else
    {
        html +=
            "<table>"
            "<tr>"
            "<th>Camera ID</th><th>IP</th><th>Battery</th>"
            "<th>Status</th><th>Interface</th>"
            "</tr>";

        for (auto &kv : cameras)
        {
            const CameraEntry &cam = kv.second;
            bool online = isCameraOnline(cam);
            String bat = (cam.battery_pct == BATTERY_WIRED)
                             ? "Wired"
                             : (String(cam.battery_pct) + "%");

            html += "<tr>";
            html += "<td>" + String(cam.camera_id) + "</td>";
            html += "<td>" + cam.ip + "</td>";
            html += "<td>" + bat + "</td>";
            html += "<td><span class='pill " +
                    String(online ? "online" : "offline") + "'>" +
                    String(online ? "Online" : "Offline") + "</span></td>";
            if (online)
            {
                html += "<td><a class='btn' href='http://" + cam.ip + ":" +
                        String(cam.web_port) + "' target='_blank'>Open</a></td>";
            }
            else
            {
                html += "<td>&mdash;</td>";
            }
            html += "</tr>";
        }
        html += "</table>";
    }

    html += "</body></html>";
    return html;
}

static void handleRoot() { server.send(200, "text/html", buildDashboard()); }
static void handleNotFound() { server.send(404, "text/plain", "Not found"); }

// ── UDP listener ──────────────────────────────────────────────────────────────
static void processUdpPackets()
{
    int pktSize = udp.parsePacket();
    if (pktSize < (int)sizeof(CameraAnnouncement))
        return;

    CameraAnnouncement pkt;
    udp.read(reinterpret_cast<uint8_t *>(&pkt), sizeof(pkt));

    if (pkt.magic != CAMERA_ANNOUNCE_MAGIC)
        return;
    if (pkt.version != CAMERA_PROTO_VERSION)
        return;

    // Guarantee null-termination before treating as C-string
    pkt.camera_id[sizeof(pkt.camera_id) - 1] = '\0';

    String id = String(pkt.camera_id);
    CameraEntry &e = cameras[id];
    memcpy(e.camera_id, pkt.camera_id, sizeof(e.camera_id));
    e.ip = udp.remoteIP().toString();
    e.battery_pct = pkt.battery_pct;
    e.web_port = pkt.web_port;
    e.last_seen_ms = millis();

    Serial.printf("[UDP] Camera '%s' @ %s  battery=%u%%  web_port=%u\n",
                  e.camera_id, e.ip.c_str(),
                  (unsigned)e.battery_pct, (unsigned)e.web_port);
}

// ── Arduino entry points ──────────────────────────────────────────────────────
void setup()
{
    Serial.begin(115200);
    Serial.setTimeout(120000); // allow time for serial credential entry
    delay(1000);
    Serial.println("Controller booting...");

    char ssid[64] = {};
    char password[64] = {};
    if (!loadCredentials(ssid, sizeof(ssid), password, sizeof(password)))
    {
        provisionCredentials(ssid, password);
    }

    setupWiFi(ssid, password);

    udp.begin(CAMERA_ANNOUNCE_PORT);
    Serial.printf("Listening for camera broadcasts on UDP port %u\n",
                  (unsigned)CAMERA_ANNOUNCE_PORT);

    server.on("/", handleRoot);
    server.onNotFound(handleNotFound);
    server.begin();

    Serial.printf("Dashboard: http://%s:%u\n",
                  WiFi.localIP().toString().c_str(), (unsigned)WEB_PORT);
}

void loop()
{
    processUdpPackets();
    server.handleClient();
}
