#include <Arduino.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <map>

#include <common.h>
#include <protocol.h>

static const uint16_t WEB_PORT = 80;
static const unsigned long CAMERA_TIMEOUT_MS = 15000UL;
static const char *AUTH_REALM = "Camera Controller";

struct CameraEntry
{
    char camera_id[16];
    String ip;
    uint8_t battery_pct;
    uint16_t web_port;
    unsigned long last_seen_ms;
};

static std::map<String, CameraEntry> cameras;
static char authUser[32] = {};
static char authPass[32] = {};

static WiFiUDP udp;
static WebServer server(WEB_PORT);

static inline bool isCameraOnline(const CameraEntry &cam)
{
    return (millis() - cam.last_seen_ms) < CAMERA_TIMEOUT_MS;
}

static bool requireAuth()
{
    if (!server.authenticate(authUser, authPass))
    {
        server.requestAuthentication(BASIC_AUTH, AUTH_REALM, "Authentication required");
        return false;
    }
    return true;
}

static String contentTypeFor(const String &path)
{
    if (path.endsWith(".html"))
        return "text/html";
    if (path.endsWith(".css"))
        return "text/css";
    if (path.endsWith(".js"))
        return "application/javascript";
    if (path.endsWith(".json"))
        return "application/json";
    if (path.endsWith(".ico"))
        return "image/x-icon";
    if (path.endsWith(".png"))
        return "image/png";
    if (path.endsWith(".svg"))
        return "image/svg+xml";
    return "text/plain";
}

static void serveFile(const String &path)
{
    File f = LittleFS.open(path, "r");
    if (!f)
    {
        server.send(404, "text/plain", "File not found: " + path);
        return;
    }
    server.streamFile(f, contentTypeFor(path));
    f.close();
}

static void handleApiCameras()
{
    if (!requireAuth())
        return;

    String json = "{\"cameras\":[";
    bool first = true;
    for (auto &kv : cameras)
    {
        const CameraEntry &e = kv.second;
        bool online = isCameraOnline(e);
        unsigned long ago = (millis() - e.last_seen_ms) / 1000UL;

        if (!first)
            json += ",";
        first = false;

        json += "{\"id\":\"";
        json += e.camera_id;
        json += "\",\"ip\":\"";
        json += e.ip;
        json += "\",\"battery_pct\":";
        json += e.battery_pct;
        json += ",\"web_port\":";
        json += e.web_port;
        json += ",\"online\":";
        json += online ? "true" : "false";
        json += ",\"last_seen_ago\":";
        json += ago;
        json += "}";
    }
    json += "]}";

    server.sendHeader("Cache-Control", "no-cache");
    server.send(200, "application/json", json);
}

static void handleRoot()
{
    if (!requireAuth())
        return;
    serveFile("/index.html");
}

static void handleNotFound()
{
    if (!requireAuth())
        return;
    const String path = server.uri();
    if (LittleFS.exists(path))
    {
        serveFile(path);
        return;
    }
    server.send(404, "text/plain", "Not found");
}

static void processUdpPackets()
{
    int pktSize = 0;
    while ((pktSize = udp.parsePacket()) > 0)
    {
        IPAddress remote = udp.remoteIP();
        uint16_t remotePort = udp.remotePort();

        if (pktSize != (int)sizeof(CameraAnnouncement))
        {
            // Always consume bytes from unexpected datagrams so the UDP parser
            // can advance to the next packet.
            while (udp.available())
                udp.read();

            Serial.printf("[UDP] Ignored packet from %s:%u (size=%d, expected=%u)\n",
                          remote.toString().c_str(),
                          (unsigned)remotePort,
                          pktSize,
                          (unsigned)sizeof(CameraAnnouncement));
            continue;
        }

        CameraAnnouncement pkt = {};
        int readLen = udp.read(reinterpret_cast<uint8_t *>(&pkt), sizeof(pkt));
        if (readLen != (int)sizeof(pkt))
        {
            while (udp.available())
                udp.read();
            Serial.printf("[UDP] Short read from %s:%u (%d/%u)\n",
                          remote.toString().c_str(),
                          (unsigned)remotePort,
                          readLen,
                          (unsigned)sizeof(pkt));
            continue;
        }

        if (pkt.magic != CAMERA_ANNOUNCE_MAGIC)
        {
            Serial.printf("[UDP] Ignored packet from %s:%u (magic=0x%04X)\n",
                          remote.toString().c_str(),
                          (unsigned)remotePort,
                          (unsigned)pkt.magic);
            continue;
        }
        if (pkt.version != CAMERA_PROTO_VERSION)
        {
            Serial.printf("[UDP] Ignored packet from %s:%u (version=%u)\n",
                          remote.toString().c_str(),
                          (unsigned)remotePort,
                          (unsigned)pkt.version);
            continue;
        }

        pkt.camera_id[sizeof(pkt.camera_id) - 1] = '\0';

        String id = String(pkt.camera_id);
        CameraEntry &e = cameras[id];
        memcpy(e.camera_id, pkt.camera_id, sizeof(e.camera_id));
        e.ip = remote.toString();
        e.battery_pct = pkt.battery_pct;
        e.web_port = pkt.web_port;
        e.last_seen_ms = millis();

        Serial.printf("[UDP] Camera '%s' @ %s battery=%u%% web_port=%u\n",
                      e.camera_id,
                      e.ip.c_str(),
                      (unsigned)e.battery_pct,
                      (unsigned)e.web_port);
    }
}

static String readSerialLine(const char *prompt)
{
    Serial.print(prompt);
    Serial.flush();

    String line;
    const unsigned long deadline = millis() + 120000UL;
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

    Serial.println(line);
    return line;
}

static void provisionWiFi(char *ssid, char *password)
{
    Serial.println();
    Serial.println("=== Wi-Fi Setup ===");
    Serial.println("No credentials stored. Enter them below.");

    readSerialLine("SSID     : ").toCharArray(ssid, 64);
    readSerialLine("Password : ").toCharArray(password, 64);

    saveCredentials(ssid, password);
    Serial.println("Wi-Fi credentials saved.");
}

static void provisionAuth(char *user, char *pass)
{
    Serial.println();
    Serial.println("=== Dashboard Auth Setup ===");
    Serial.println("Set username/password for the web interface.");

    readSerialLine("Username : ").toCharArray(user, 32);
    readSerialLine("Password : ").toCharArray(pass, 32);

    saveAuthCredentials(user, pass);
    Serial.println("Auth credentials saved.");
}

static bool shouldResetStoredCredentials()
{
    Serial.println();
    Serial.println("Type RESET within 8 seconds to clear stored Wi-Fi/auth credentials.");
    Serial.print("> ");

    String line;
    unsigned long deadline = millis() + 8000UL;
    while (millis() < deadline)
    {
        while (Serial.available())
        {
            char c = (char)Serial.read();
            if (c == '\r')
                continue;
            if (c == '\n')
            {
                line.trim();
                if (line.equalsIgnoreCase("RESET"))
                {
                    Serial.println("RESET command received.");
                    return true;
                }
                line = "";
                Serial.print("> ");
            }
            else
            {
                line += c;
            }
        }
        delay(20);
    }

    Serial.println("(keeping stored credentials)");
    return false;
}

void setup()
{
    Serial.begin(115200);
    Serial.setTimeout(120000);
    delay(1000);
    Serial.println("Controller booting...");

    if (!LittleFS.begin())
    {
        Serial.println("[FS] LittleFS mount failed. Run uploadfs first.");
    }
    else
    {
        Serial.println("[FS] LittleFS mounted OK.");
    }

    char ssid[64] = {};
    char password[64] = {};
    if (shouldResetStoredCredentials())
    {
        clearCredentials();
        clearAuthCredentials();
    }

    if (!loadCredentials(ssid, sizeof(ssid), password, sizeof(password)))
    {
        provisionWiFi(ssid, password);
    }

    if (!loadAuthCredentials(authUser, sizeof(authUser), authPass, sizeof(authPass)))
    {
        provisionAuth(authUser, authPass);
    }

    setupWiFi(ssid, password);

    udp.begin(CAMERA_ANNOUNCE_PORT);
    Serial.printf("[UDP] Listening on port %u\n", (unsigned)CAMERA_ANNOUNCE_PORT);

    server.on("/", HTTP_GET, handleRoot);
    server.on("/api/cameras", HTTP_GET, handleApiCameras);
    server.onNotFound(handleNotFound);
    server.begin();

    Serial.printf("[WEB] Dashboard: http://%s:%u\n",
                  WiFi.localIP().toString().c_str(),
                  (unsigned)WEB_PORT);
}

void loop()
{
    processUdpPackets();
    server.handleClient();
}
