#include <Arduino.h>
#include <WiFi.h>
#include <esp_camera.h>
#include <esp_https_server.h>
#include <WiFiUdp.h>
#include <ESP_Mail_Client.h>

#include "smtp_config.h"
#include "cert.h"
#include "key.h"
#include "common.h"
#include "protocol.h"

// #define SERVER_SECURE

#ifdef SERVER_SECURE
#define SERVER_PORT 443
#define CTRL_SERVER_PORT 8080
#else
#define SERVER_PORT 80
#define CTRL_SERVER_PORT 8080
#endif

#define CAMERA_ID "cam67"

#define BATTERY_PIN 33

// ESP32-CAM pin definitions (AI-Thinker module)
#define PWDN_GPIO_NUM 32
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM 0
#define SIOD_GPIO_NUM 26
#define SIOC_GPIO_NUM 27
#define Y9_GPIO_NUM 35
#define Y8_GPIO_NUM 34
#define Y7_GPIO_NUM 39
#define Y6_GPIO_NUM 36
#define Y5_GPIO_NUM 21
#define Y4_GPIO_NUM 19
#define Y3_GPIO_NUM 18
#define Y2_GPIO_NUM 5
#define VSYNC_GPIO_NUM 25
#define HREF_GPIO_NUM 23
#define PCLK_GPIO_NUM 22

#define UDP_BROADCAST_INTERVAL 5 * 1000 /* ms */

// FreeRTOS task and timer for UDP broadcast
TaskHandle_t udpBroadcastTaskHandle = NULL;
TimerHandle_t udpBroadcastTimer = NULL;
volatile bool udpBroadcastFlag = false;

volatile bool streamActive = false;
volatile bool flashlightActive = false;
volatile bool motionDetected = false;
bool wifiConnected = false;

bool enableEmailOnMotion = false;

httpd_handle_t stream_server = NULL;
httpd_handle_t ctrl_server = NULL;
WiFiUDP udp;
unsigned long lastUdpBroadcast = 0;

SMTPSession smtp;

// Protocol macro for embedded HTML
#ifdef SERVER_SECURE
#define HTML_PROTOCOL "https"
#else
#define HTML_PROTOCOL "http"
#endif

// HTML page embedded
const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ESP32-CAM</title>
<style>
body{font-family:sans-serif;background:#1a1a2e;color:#eee;display:flex;flex-direction:column;align-items:center;margin:0;padding:20px}
h1{color:#0f3460}
#stream-container{width:100%;max-width:640px;background:#000;border-radius:8px;overflow:hidden;min-height:240px;display:flex;align-items:center;justify-content:center;margin:10px 0}
#stream-container img{width:100%;display:block}
#stream-container p{color:#666;width:640px;height:480px;text-align:center;line-height:480px;font-size:24px}
.controls{display:flex;gap:10px;margin:10px 0}
button{padding:12px 24px;border:none;border-radius:6px;font-size:16px;cursor:pointer;font-weight:bold;transition:background 0.2s}
#btn-stream{background:#e94560;color:#fff}
#btn-stream.active{background:#0f3460}
#btn-flash{background:#f5a623;color:#fff}
#btn-flash.active{background:#0f3460}
</style>
</head>
<body>
<h1>ESP32-CAM Live</h1>
<div id="stream-container"><p>Stream OFF</p></div>
<div class="controls">
<button id="btn-stream" onclick="toggleStream()">Start Stream</button>
<button id="btn-flash" onclick="toggleFlash()">Flashlight ON</button>
</div>
<script>
let streaming=false,flash=false;
const CTRL='%s://'+location.hostname+':8080';
function setStream(state){
  fetch(CTRL+'/stream_set?state='+(state?'1':'0'),{method:'POST'}).then(r=>r.text()).then(t=>{
    streaming=state;
    const c=document.getElementById('stream-container');
    const b=document.getElementById('btn-stream');
    if(streaming){
      // Add cache-busting query param
      c.innerHTML='<img src="/stream?ts='+Date.now()+'">';
      b.textContent='Stop Stream';b.classList.add('active');
    }else{
      c.innerHTML='<p>Stream OFF</p>';
      b.textContent='Start Stream';b.classList.remove('active');
    }
  });
}
function setFlash(state){
  fetch(CTRL+'/flash_set?state='+(state?'1':'0'),{method:'POST'}).then(r=>r.text()).then(t=>{
    flash=state;
    const b=document.getElementById('btn-flash');
    if(flash){b.textContent='Flashlight OFF';b.classList.add('active');}
    else{b.textContent='Flashlight ON';b.classList.remove('active');}
  });
}
function toggleStream(){setStream(!streaming);}
function toggleFlash(){setFlash(!flash);}
window.addEventListener('beforeunload',function(){
  navigator.sendBeacon(CTRL+'/stream_set?state=0');
  navigator.sendBeacon(CTRL+'/flash_set?state=0');
});
</script>
</body>
</html>
)rawliteral";

void IRAM_ATTR onMotion()
{
    motionDetected = true;
}

void initCamera()
{
    camera_config_t config;
    config.ledc_channel = LEDC_CHANNEL_0;
    config.ledc_timer = LEDC_TIMER_0;
    config.pin_d0 = Y2_GPIO_NUM;
    config.pin_d1 = Y3_GPIO_NUM;
    config.pin_d2 = Y4_GPIO_NUM;
    config.pin_d3 = Y5_GPIO_NUM;
    config.pin_d4 = Y6_GPIO_NUM;
    config.pin_d5 = Y7_GPIO_NUM;
    config.pin_d6 = Y8_GPIO_NUM;
    config.pin_d7 = Y9_GPIO_NUM;
    config.pin_xclk = XCLK_GPIO_NUM;
    config.pin_pclk = PCLK_GPIO_NUM;
    config.pin_vsync = VSYNC_GPIO_NUM;
    config.pin_href = HREF_GPIO_NUM;
    config.pin_sccb_sda = SIOD_GPIO_NUM;
    config.pin_sscb_scl = SIOC_GPIO_NUM;
    config.pin_pwdn = PWDN_GPIO_NUM;
    config.pin_reset = RESET_GPIO_NUM;
    config.xclk_freq_hz = 20000000;
    config.pixel_format = PIXFORMAT_JPEG;

    if (psramFound())
    {
        config.frame_size = FRAMESIZE_VGA;
        config.jpeg_quality = 12;
        config.fb_count = 2;
        config.fb_location = CAMERA_FB_IN_PSRAM;
        config.grab_mode = CAMERA_GRAB_LATEST;
    }
    else
    {
        config.frame_size = FRAMESIZE_QVGA;
        config.jpeg_quality = 15;
        config.fb_count = 1;
        config.fb_location = CAMERA_FB_IN_DRAM;
    }

    esp_err_t err = esp_camera_init(&config);
    if (err != ESP_OK)
    {
        Serial.printf("Camera init failed: 0x%x\n", err);
    }
}

// HTTPS handlers
esp_err_t index_handler(httpd_req_t *req)
{
    enableEmailOnMotion = true; // enable email only after server has been accessed
    char html_buf[sizeof(index_html) + 16];
    snprintf(html_buf, sizeof(html_buf), index_html, HTML_PROTOCOL);
    httpd_resp_set_type(req, "text/html");
    httpd_resp_send(req, html_buf, strlen(html_buf));
    return ESP_OK;
}

esp_err_t stream_handler(httpd_req_t *req)
{
    if (!streamActive)
    {
        httpd_resp_send(req, "Stream not active", HTTPD_RESP_USE_STRLEN);
        return ESP_OK;
    }

    httpd_resp_set_type(req, "multipart/x-mixed-replace; boundary=frame");

    while (streamActive)
    {
        // Check if client is still connected
        int sock = httpd_req_to_sockfd(req);
        if (sock < 0)
            break;
        struct timeval tv = {0, 0};
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(sock, &rfds);
        int sel = select(sock + 1, &rfds, NULL, NULL, &tv);
        if (sel > 0)
        {
            char tmp[1];
            int r = recv(sock, tmp, 1, MSG_PEEK | MSG_DONTWAIT);
            if (r == 0)
                break; // client closed
        }

        camera_fb_t *fb = esp_camera_fb_get();
        if (!fb)
        {
            Serial.println("Capture failed");
            break;
        }

        char hdr[64];
        size_t hlen = snprintf(hdr, 64, "--frame\r\nContent-Type: image/jpeg\r\nContent-Length: %zu\r\n\r\n", fb->len);

        if (httpd_resp_send_chunk(req, hdr, hlen) != ESP_OK ||
            httpd_resp_send_chunk(req, (const char *)fb->buf, fb->len) != ESP_OK ||
            httpd_resp_send_chunk(req, "\r\n", 2) != ESP_OK)
        {
            esp_camera_fb_return(fb);
            break;
        }
        esp_camera_fb_return(fb);
    }
    httpd_resp_send_chunk(req, NULL, 0); // End response
    return ESP_OK;
}

void set_cors_headers(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Methods", "POST, OPTIONS");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Headers", "Content-Type");
}

esp_err_t cors_preflight_handler(httpd_req_t *req)
{
    set_cors_headers(req);
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
}

esp_err_t stream_set_handler(httpd_req_t *req)
{
    set_cors_headers(req);
    char buf[32];
    size_t len = httpd_req_get_url_query_len(req) + 1;
    if (len > 1 && len < sizeof(buf))
    {
        httpd_req_get_url_query_str(req, buf, len);
        char val[4];
        if (httpd_query_key_value(buf, "state", val, sizeof(val)) == ESP_OK)
        {
            streamActive = (val[0] == '1');
        }
    }
    const char *msg = streamActive ? "on" : "off";
    httpd_resp_send(req, msg, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

esp_err_t flash_set_handler(httpd_req_t *req)
{
    set_cors_headers(req);
    char buf[32];
    size_t len = httpd_req_get_url_query_len(req) + 1;
    if (len > 1 && len < sizeof(buf))
    {
        httpd_req_get_url_query_str(req, buf, len);
        char val[4];
        if (httpd_query_key_value(buf, "state", val, sizeof(val)) == ESP_OK)
        {
            flashlightActive = (val[0] == '1');
            digitalWrite(FLASHLIGHT_PIN, flashlightActive ? HIGH : LOW);
        }
    }
    const char *msg = flashlightActive ? "on" : "off";
    httpd_resp_send(req, msg, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

void startHttpsServer()
{
    // Stream server on port 443
#ifdef SERVER_SECURE
    httpd_ssl_config_t stream_conf = HTTPD_SSL_CONFIG_DEFAULT();
    stream_conf.servercert = (const uint8_t *)cert_pem;
    stream_conf.servercert_len = cert_pem_len;
    stream_conf.prvtkey_pem = (const uint8_t *)key_pem;
    stream_conf.prvtkey_len = key_pem_len;
    stream_conf.httpd.max_uri_handlers = 4;
    stream_conf.httpd.stack_size = 8192;
    stream_conf.httpd.max_open_sockets = 2;
    stream_conf.port_secure = SERVER_PORT;
    stream_conf.httpd.ctrl_port = 32770;
    if (httpd_ssl_start(&stream_server, &stream_conf) == ESP_OK)
    {
#else
    httpd_config_t stream_conf = HTTPD_DEFAULT_CONFIG();
    stream_conf.max_uri_handlers = 4;
    stream_conf.stack_size = 8192;
    stream_conf.max_open_sockets = 2;
    stream_conf.server_port = SERVER_PORT;
    stream_conf.ctrl_port = 32770;
    if (httpd_start(&stream_server, &stream_conf) == ESP_OK)
    {
#endif
        httpd_uri_t uri_index = {.uri = "/", .method = HTTP_GET, .handler = index_handler, .user_ctx = NULL};
        httpd_uri_t uri_stream = {.uri = "/stream", .method = HTTP_GET, .handler = stream_handler, .user_ctx = NULL};
        httpd_register_uri_handler(stream_server, &uri_index);
        httpd_register_uri_handler(stream_server, &uri_stream);
        Serial.printf("Stream HTTPS server started on :%d\n", SERVER_PORT);
    }
    else
    {
        Serial.println("Failed to start stream server");
    }

#ifdef SERVER_SECURE
    // Control server on port 8443
    httpd_ssl_config_t ctrl_conf = HTTPD_SSL_CONFIG_DEFAULT();
    ctrl_conf.servercert = (const uint8_t *)cert_pem;
    ctrl_conf.servercert_len = cert_pem_len;
    ctrl_conf.prvtkey_pem = (const uint8_t *)key_pem;
    ctrl_conf.prvtkey_len = key_pem_len;
    ctrl_conf.httpd.max_uri_handlers = 6;
    ctrl_conf.httpd.stack_size = 4096;
    ctrl_conf.httpd.max_open_sockets = 2;
    ctrl_conf.port_secure = SERVER_PORT;
    ctrl_conf.httpd.ctrl_port = 32769;

    if (httpd_ssl_start(&ctrl_server, &ctrl_conf) == ESP_OK)
    {
#else
    // Control server on port 8080
    httpd_config_t ctrl_conf = HTTPD_DEFAULT_CONFIG();
    ctrl_conf.max_uri_handlers = 6;
    ctrl_conf.stack_size = 4096;
    ctrl_conf.max_open_sockets = 2;
    ctrl_conf.server_port = CTRL_SERVER_PORT;
    ctrl_conf.ctrl_port = 32769;
    if (httpd_start(&ctrl_server, &ctrl_conf) == ESP_OK)
    {
#endif
        httpd_uri_t uri_stream_set = {.uri = "/stream_set", .method = HTTP_POST, .handler = stream_set_handler, .user_ctx = NULL};
        httpd_uri_t uri_flash_set = {.uri = "/flash_set", .method = HTTP_POST, .handler = flash_set_handler, .user_ctx = NULL};
        httpd_uri_t uri_stream_set_opt = {.uri = "/stream_set", .method = HTTP_OPTIONS, .handler = cors_preflight_handler, .user_ctx = NULL};
        httpd_uri_t uri_flash_set_opt = {.uri = "/flash_set", .method = HTTP_OPTIONS, .handler = cors_preflight_handler, .user_ctx = NULL};
        httpd_register_uri_handler(ctrl_server, &uri_stream_set);
        httpd_register_uri_handler(ctrl_server, &uri_flash_set);
        httpd_register_uri_handler(ctrl_server, &uri_stream_set_opt);
        httpd_register_uri_handler(ctrl_server, &uri_flash_set_opt);
        Serial.printf("Control HTTPS server started on :%d\n", CTRL_SERVER_PORT);
    }
    else
    {
        Serial.println("Failed to start control server");
    }
}

void sendEmailWithPhoto()
{
    // Capture photo
    digitalWrite(FLASHLIGHT_PIN, HIGH);
    delay(200);

    // Skip a few frames to let auto-exposure settle
    for (int i = 0; i < 4; i++)
    {
        camera_fb_t *fb = esp_camera_fb_get();
        if (fb)
            esp_camera_fb_return(fb);
    }

    camera_fb_t *fb = esp_camera_fb_get();
    digitalWrite(FLASHLIGHT_PIN, LOW);

    if (!fb)
    {
        Serial.println("Capture failed for email");
        return;
    }

    Session_Config config;
    config.server.host_name = SMTP_SERVER;
    config.server.port = SMTP_PORT;
    config.login.email = SMTP_USER;
    config.login.password = SMTP_PASS;
    config.login.user_domain = F("127.0.0.1");
    config.time.ntp_server = F("pool.ntp.org,time.nist.gov");
    config.time.gmt_offset = 3;
    config.time.day_light_offset = 0;

    SMTP_Message message;
    message.sender.name = F("ESP32-CAM");
    message.sender.email = SMTP_USER;
    message.subject = F("Motion Detected!");
    message.addRecipient(F("User"), SMTP_RECIPIENT);

    message.text.content = F("Motion was detected. Photo attached.");
    message.text.charSet = F("us-ascii");
    message.text.transfer_encoding = Content_Transfer_Encoding::enc_7bit;

    SMTP_Attachment att;
    att.descr.filename = F("capture.jpg");
    att.descr.mime = F("image/jpeg");
    att.blob.data = fb->buf;
    att.blob.size = fb->len;
    att.descr.transfer_encoding = Content_Transfer_Encoding::enc_base64;
    message.addAttachment(att);

    if (!smtp.connect(&config))
    {
        Serial.println("SMTP connect failed");
        esp_camera_fb_return(fb);
        return;
    }

    if (!MailClient.sendMail(&smtp, &message))
    {
        Serial.printf("Email send failed: %s\n", smtp.errorReason().c_str());
    }
    else
    {
        Serial.println("Email sent successfully");
    }

    smtp.closeSession();
    esp_camera_fb_return(fb);
}

uint16_t getBatteryPercentage()
{
    return 100;
}

void sendUdpBroadcast()
{
    IPAddress broadcastIP = WiFi.broadcastIP();

    CameraAnnouncement ann = {};
    ann.magic = CAMERA_ANNOUNCE_MAGIC;
    ann.version = CAMERA_PROTO_VERSION;
    strncpy(ann.camera_id, CAMERA_ID, sizeof(ann.camera_id) - 1);
    ann.battery_pct = getBatteryPercentage();
    ann.web_port = SERVER_PORT;

    udp.beginPacket(broadcastIP, CAMERA_ANNOUNCE_PORT);
    udp.write(reinterpret_cast<uint8_t *>(&ann), sizeof(ann));
    udp.endPacket();

    Serial.println("UDP broadcast sent");
}

// FreeRTOS task for UDP broadcast
void udpBroadcastTask(void *pvParameters)
{
    while (1)
    {
        if (udpBroadcastFlag)
        {
            udpBroadcastFlag = false;
            if (wifiConnected)
            {
                sendUdpBroadcast();
            }
        }
        vTaskDelay(1000 / portTICK_PERIOD_MS);
    }
}

// Timer callback (runs in timer service task context, safe for flag set)
void udpBroadcastTimerCallback(TimerHandle_t xTimer)
{
    udpBroadcastFlag = true;
}

void setup()
{
    Serial.begin(115200);

    pinMode(FLASHLIGHT_PIN, OUTPUT);
    pinMode(MOTION_SENSOR_PIN, INPUT_PULLDOWN);
    digitalWrite(FLASHLIGHT_PIN, LOW);

    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASS);

    Serial.print("Connecting to WiFi");
    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 15000)
    {
        delay(500);
        Serial.print(".");
    }
    Serial.println();

    if (WiFi.status() == WL_CONNECTED)
    {
        wifiConnected = true;
        Serial.print("IP: ");
        Serial.println(WiFi.localIP());
    }
    else
    {
        Serial.println("WiFi connection failed");
    }

    initCamera();

    if (wifiConnected)
    {
        startHttpsServer();
        udp.begin(CAMERA_ANNOUNCE_PORT);
    }

    xTaskCreatePinnedToCore(udpBroadcastTask, "udpBroadcastTask", 2048, NULL, 1, &udpBroadcastTaskHandle, tskNO_AFFINITY);

    udpBroadcastTimer = xTimerCreate("udpBroadcastTimer", UDP_BROADCAST_INTERVAL / portTICK_PERIOD_MS, pdTRUE, NULL, udpBroadcastTimerCallback);
    if (udpBroadcastTimer != NULL)
    {
        xTimerStart(udpBroadcastTimer, 0);
    }

    attachInterrupt(digitalPinToInterrupt(MOTION_SENSOR_PIN), onMotion, RISING);
}

void loop()
{
    // Motion detection only matters when not streaming
    if (motionDetected && !streamActive && enableEmailOnMotion)
    {
        motionDetected = false;
        Serial.println("Motion detected! Sending email...");
        if (wifiConnected)
        {
            sendEmailWithPhoto();
        }
    }
    else if (motionDetected)
    {
        motionDetected = false;
    }

    delay(10);
}