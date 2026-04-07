#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WebSocketsClient.h>
#include <ESP32Servo.h>
#include "esp_camera.h"
#include "base64.h" 

// ===== WIFI =====
const char* ssid = "=.=";
const char* password = "36827725";

// ===== SERVER AI (Circuit Digest) =====
String serverName = "www.circuitdigest.cloud";
String serverPath = "/api/v1/readnumberplate";
String apiKey = "cd_ngt_060426_z5JNp9"; 
const int serverPort = 443;

// ===== WEBSOCKET (Node.js Server) =====
const char* ws_host = "10.174.34.252"; // THAY BẰNG IP MÁY TÍNH CỦA BẠN
const uint16_t ws_port = 5001;

WebSocketsClient webSocket;
WiFiClientSecure client;
Servo barrier;

#define SERVO_PIN 14
#define IR_IN 13
#define IR_OUT 15
#define LED_IN 2
#define LED_OUT 4
#define SERVO_LED 12

int vehicleCount = 0;
int maxSlots = 4;
bool inProcessing = false;
bool outProcessing = false;

void openBarrier() { barrier.write(90); }
void closeBarrier() { barrier.write(0); }

String extractJson(String json, String key) {
  int i = json.indexOf(key);
  if(i == -1) return "";
  int start = json.indexOf(':', i) + 2;
  int end = json.indexOf('"', start);
  return json.substring(start, end);
}

void initCamera() {
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0; config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = 5; config.pin_d1 = 18; config.pin_d2 = 19; config.pin_d3 = 21;
  config.pin_d4 = 36; config.pin_d5 = 39; config.pin_d6 = 34; config.pin_d7 = 35;
  config.pin_xclk = 0; config.pin_pclk = 22; config.pin_vsync = 25; config.pin_href = 23;
  config.pin_sscb_sda = 26; config.pin_sscb_scl = 27;
  config.pin_pwdn = 32; config.pin_reset = -1;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;
  config.frame_size = FRAMESIZE_QVGA; 
  config.jpeg_quality = 12;
  config.fb_count = 1;

  if (esp_camera_init(&config) != ESP_OK) {
    Serial.println("Camera fail");
    ESP.restart();
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(IR_IN, INPUT); pinMode(IR_OUT, INPUT);
  pinMode(LED_IN, OUTPUT); pinMode(LED_OUT, OUTPUT); pinMode(SERVO_LED, OUTPUT);
  
  barrier.attach(SERVO_PIN); closeBarrier();

  WiFi.begin(ssid, password);
  while(WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.println("\nWiFi OK!");

  initCamera();
  webSocket.begin(ws_host, ws_port, "/");
}

void loop() {
  webSocket.loop();
  bool inDetect = (digitalRead(IR_IN) == LOW);
  bool outDetect = (digitalRead(IR_OUT) == LOW);

  // Đèn LED báo trạng thái cảm biến (luôn sáng khi bị che)
  digitalWrite(LED_IN, inDetect);
  digitalWrite(LED_OUT, outDetect);

  // ===== LOGIC XE VÀO =====
  if(inDetect && !inProcessing && vehicleCount < maxSlots){
    inProcessing = true;
    camera_fb_t * fb = esp_camera_fb_get();
    if(fb){
      String plate = "30A-TEST"; // Hoặc gọi sendToAI(fb)
      if(plate != ""){
        vehicleCount++;
        // Gửi dữ liệu web...
        String encodedImg = base64::encode(fb->buf, fb->len);
        String msg = "{\"type\":\"ENTRY\",\"plate\":\"" + plate + "\",\"count\":" + String(vehicleCount) + ",\"image\":\"" + encodedImg + "\"}";
        webSocket.sendTXT(msg);

        // MỞ CỔNG
        openBarrier();
        digitalWrite(SERVO_LED, HIGH);

        // CHỜ XE ĐI QUA HẲN (Đợi cho đến khi IR_IN không còn bị che)
        while(digitalRead(IR_IN) == LOW) {
           delay(100); // Vòng lặp chờ xe đi qua
        }
        
        delay(1000); // Đợi thêm 1 giây cho xe qua hẳn đuôi
        closeBarrier();
        digitalWrite(SERVO_LED, LOW);
      }
      esp_camera_fb_return(fb);
    }
    inProcessing = false; // Reset để nhận xe tiếp theo
  }

  // ===== LOGIC XE RA =====
  // Bỏ vehicleCount > 0 nếu bạn muốn test cổng ra mà không cần xe vào trước
  if(outDetect && !outProcessing){ 
    outProcessing = true;
    
    if(vehicleCount > 0) vehicleCount--; // Chỉ trừ nếu có xe
    
    String msg = "{\"type\":\"EXIT\",\"count\":" + String(vehicleCount) + "}";
    webSocket.sendTXT(msg);

    // MỞ CỔNG
    openBarrier();
    digitalWrite(SERVO_LED, HIGH);

    // CHỜ XE ĐI QUA HẲN IR_OUT
    while(digitalRead(IR_OUT) == LOW) {
       delay(100);
    }

    delay(1000); 
    closeBarrier();
    digitalWrite(SERVO_LED, LOW);
    
    outProcessing = false;
  }
}