#include <WiFi.h>
#include <WebSocketsClient.h>
#include <ESP32Servo.h>
#include "esp_camera.h"
#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"

// ===== WIFI =====
const char* ssid = "Xom Tro";
const char* password = "12346789";

const char* ws_host = "192.168.1.222";
const uint16_t ws_port = 5001;

// ===== PIN =====
#define SERVO_PIN  14
#define IR_IN      13
#define IR_OUT     15

WebSocketsClient webSocket;
Servo barrier;

// ===== SYSTEM =====
int vehicleCount = 0;
bool barrierOpen = false;
bool systemInitialized = false;

// 👉 hướng xe
bool isExiting = false;

// ===== SENSOR =====
unsigned long lastReadTime = 0;
const int READ_INTERVAL = 60;

// nhớ trạng thái trước
int lastInState = HIGH;
int lastOutState = HIGH;

// ===== CAMERA =====
void initCamera() {
    camera_config_t config;

    config.ledc_channel = LEDC_CHANNEL_0;
    config.ledc_timer = LEDC_TIMER_0;

    config.pin_d0 = 5; config.pin_d1 = 18; config.pin_d2 = 19; config.pin_d3 = 21;
    config.pin_d4 = 36; config.pin_d5 = 39; config.pin_d6 = 34; config.pin_d7 = 35;
    config.pin_xclk = 0; config.pin_pclk = 22;
    config.pin_vsync = 25; config.pin_href = 23;
    config.pin_sscb_sda = 26; config.pin_sscb_scl = 27;
    config.pin_pwdn = 32; config.pin_reset = -1;

    config.xclk_freq_hz = 10000000;
    config.pixel_format = PIXFORMAT_JPEG;
    config.frame_size = FRAMESIZE_QVGA;
    config.jpeg_quality = 12;
    config.fb_count = 2;

    if (esp_camera_init(&config) != ESP_OK) {
        Serial.println("❌ Camera lỗi → restart");
        ESP.restart();
    }

    Serial.println("✅ Camera OK");
}

void captureAndSend() {
    camera_fb_t * fb = esp_camera_fb_get();

    if (fb) {
        webSocket.sendBIN(fb->buf, fb->len);
        esp_camera_fb_return(fb);
    }
}

void setBarrier(bool open) {
    if (barrierOpen == open) return;

    barrier.attach(SERVO_PIN, 500, 2400);
    barrier.write(open ? 90 : 0);
    delay(400);
    barrier.detach();

    barrierOpen = open;
}

// ===== WEBSOCKET =====
void webSocketEvent(WStype_t type, uint8_t * payload, size_t length) {
    switch(type) {
        case WStype_CONNECTED:
            webSocket.sendTXT("{\"type\":\"IDENTIFY\",\"role\":\"ESP32\"}");
            break;

        case WStype_TEXT: {
            String msg = (char*)payload;

            if (msg.indexOf("\"count\":") >= 0) {
                int start = msg.indexOf("\"count\":") + 8;
                int end = msg.indexOf(",", start);
                if (end == -1) end = msg.indexOf("}", start);
                vehicleCount = msg.substring(start, end).toInt();
            }

            if (msg.indexOf("OPEN_BARRIER") >= 0) {
                setBarrier(true);
                captureAndSend();
            }
            else if (msg.indexOf("CLOSE_BARRIER") >= 0) {
                setBarrier(false);
            }
            break;
        }
    }
}

// ===== SETUP =====
void setup() {
    WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0);

    Serial.begin(115200);

    pinMode(IR_IN, INPUT);
    pinMode(IR_OUT, INPUT);

    WiFi.begin(ssid, password);
    while (WiFi.status() != WL_CONNECTED) delay(500);

    initCamera();

    ESP32PWM::allocateTimer(1);
    setBarrier(false);

    webSocket.begin(ws_host, ws_port, "/");
    webSocket.onEvent(webSocketEvent);
    webSocket.setReconnectInterval(3000);
}

// ===== LOOP =====
void loop() {
    webSocket.loop();

    if (webSocket.isConnected() && !systemInitialized) {
        webSocket.sendTXT("{\"type\":\"START\"}");
        systemInitialized = true;
    }

    // đọc sensor chậm
    if (millis() - lastReadTime < READ_INTERVAL) return;
    lastReadTime = millis();

    int inState = digitalRead(IR_IN);
    int outState = digitalRead(IR_OUT);

    // ===== CHƯA MỞ CỔNG =====
    if (!barrierOpen) {

        // XE VÀO
        if (inState == LOW && lastInState == HIGH && vehicleCount < 4) {
            Serial.println("🚗 VÀO");

            isExiting = false;

            webSocket.sendTXT("{\"type\":\"ENTRY\"}");
            captureAndSend();

            setBarrier(true);
        }

        // XE RA
        else if (outState == LOW && lastOutState == HIGH && vehicleCount > 0) {
            Serial.println("🚗 RA");

            isExiting = true;

            webSocket.sendTXT("{\"type\":\"EXIT\"}");
            captureAndSend();

            setBarrier(true);
        }
    }

    // ===== ĐANG MỞ CỔNG =====
    else {

        // xe vào → chờ IR_OUT
        if (!isExiting &&  barrierOpen && outState == LOW && lastOutState == HIGH) {
            Serial.println("🚧 Xe vào qua → đóng");
            setBarrier(false);
        }

        // xe ra → chờ IR_IN
        else if (isExiting && barrierOpen && inState == LOW && lastInState == HIGH) {
            Serial.println("🚧 Xe ra qua → đóng");
            setBarrier(false);
        }
    }

    // update trạng thái
    lastInState = inState;
    lastOutState = outState;
}