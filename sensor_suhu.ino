/*********
    Rui Santos
    Complete project details at https://randomnerdtutorials.com  
  *********/

#define ENABLE_USER_AUTH
#define ENABLE_DATABASE

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME280.h>
#include <WiFi.h>
#include <WebSocketsClient.h>
#include <WiFiClientSecure.h>
#include <time.h>
#include <FirebaseClient.h>

// Firebase Configuration 
#define Web_API_KEY "YOUR_FIREBASE_API_KEY"
#define DATABASE_URL "YOUR_DATABASE_URL"
#define USER_EMAIL "YOUR_EMAIL"
#define USER_PASS "YOUR_PASSWORD"

#define SCREEN_WIDTH 128 // OLED display width, in pixels
#define SCREEN_HEIGHT 32 // OLED display height, in pixels

#define SEALEVELPRESSURE_HPA (1013.25)

// Declaration for an SSD1306 display connected to I2C (SDA, SCL pins)
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
Adafruit_BME280 bme; // I2C

const char* ssid = "YOUR_SSID";
const char* password = "YOUR_PASSWORD";

// NTP Configuration
const char* ntpServer = "pool.ntp.org";
const long gmtOffset_sec = 7 * 3600; // WIB (Western Indonesia Time) GMT+7
const int daylightOffset_sec = 0; // Indonesia does not observe DST

WebSocketsClient webSocket;

// Soketi Configuration
//Konfigurasi Web Socket
const char* host = "";
const int port = ;
const char* appKey = "";
const char* channel = "";
const char* eventName = "";

// Broadcast timing
unsigned long lastBroadcast = 0;
const unsigned long broadcastInterval = 1000; // 1 second

float prevTemp = 0;
float prevHumidity = 0;

const float tempThreshold = 0.5;
const float humidityThreshold = 1.0;  

// Firebase components
void processData(AsyncResult &aResult);
UserAuth user_auth(Web_API_KEY, USER_EMAIL, USER_PASS);
FirebaseApp app;
WiFiClientSecure ssl_client;
using AsyncClient = AsyncClientClass;
AsyncClient aClient(ssl_client);
RealtimeDatabase Database;
DatabaseOptions options;

// Timer variables for sending data every hour
unsigned long lastSendTime = 0;
static unsigned long lastGet = 0;
// 1 hour in milliseconds
const unsigned long sendInterval = 3600000; 

int fanPin = 18;
int pwmChannel = 0;
int pwmFrequency = 25000;
int pwmResolution = 8;

int sensData = 30;

bool sensDataStreamStarted = false;

// Helper function to get formatted date and time
String getFormattedDate() {
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo)) {
    Serial.println("Failed to obtain time");
    return "";
  }
  
  char dateStr[11];
  strftime(dateStr, sizeof(dateStr), "%Y-%m-%d", &timeinfo);
  return String(dateStr);
}

String getFormattedHour() {
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo)) {
    Serial.println("Failed to obtain time");
    return "";
  }
  
  char hourStr[3];
  strftime(hourStr, sizeof(hourStr), "%H", &timeinfo);
  return String(hourStr);
}

void webSocketEvent(WStype_t type, uint8_t * payload, size_t length) {
  switch(type) {
    case WStype_DISCONNECTED:
      Serial.println("⚠️ Disconnected from Soketi");
      break;

    case WStype_CONNECTED:
      Serial.println("✅ Connected to Soketi");
      
      // Subscribe to channel
      {
        String msg = "{\"event\":\"pusher:subscribe\",\"data\":{\"channel\":\"" + String(channel) + "\"}}";
        webSocket.sendTXT(msg);
        Serial.println("📡 Subscribed to channel: " + String(channel));
      }

      // Send initial connection message
      {
        String payload = "{\\\"message\\\":\\\"ESP32 Connected and Ready\\\"}";
        String msg = "{\"event\":\"" + String(eventName) + "\",\"data\":\"" + payload + "\",\"channel\":\"" + String(channel) + "\"}";
        webSocket.sendTXT(msg);
        Serial.println("📤 Sent initial connection message");
      }

      // Broadcast initial weather data

      break;

    case WStype_TEXT:
      Serial.printf("📩 Message received: %s\n", payload);
      break;

    case WStype_ERROR:
      Serial.println("❌ WebSocket Error occurred");
      break;
  }
}

void broadcastWeatherData() {
  // Check connection first
  if (!webSocket.isConnected()) {
    return; // Skip silently, no need to spam logs
  }

  float currentTemp = bme.readTemperature();
  float currentHumidity = bme.readHumidity();

  // Check if values are valid
  if (isnan(currentTemp) || isnan(currentHumidity)) {
    return; // Skip silently
  }

  // Build proper JSON payload
  String payload = "{\\\"temperature\\\":";
  payload += String(currentTemp, 2);
  payload += ",\\\"humidity\\\":";
  payload += String(currentHumidity, 2);
  payload += "}";

  // Build complete WebSocket message
  String msg = "{\"event\":\"" + String(eventName) + "\",\"data\":\"" + payload + "\",\"channel\":\"" + String(channel) + "\"}";
  
  webSocket.sendTXT(msg);

  // Update previous values
  prevTemp = currentTemp;
  prevHumidity = currentHumidity;
}

void setup() {
  Serial.begin(9600);
  
  ledcAttach(fanPin, pwmFrequency, pwmResolution);
  // Initialize I2C with explicit pins
  Wire.begin(21, 22); // SDA, SCL
  Wire.setClock(100000); // 100kHz for stability
  delay(100);
  
  // Connect to WiFi
  WiFi.begin(ssid, password);
  Serial.println("Connecting to WiFi....");
  while(WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println("\n✅ WiFi connected");
  Serial.println("IP Address: " + WiFi.localIP().toString());

  // Configure NTP time
  Serial.println("🕐 Configuring time...");
  configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);
  
  // Wait for time to be set
  struct tm timeinfo;
  int retries = 0;
  while (!getLocalTime(&timeinfo) && retries < 10) {
    Serial.print(".");
    delay(1000);
    retries++;
  }
  
  if (getLocalTime(&timeinfo)) {
    Serial.println("\n✅ Time synchronized");
    Serial.print("Current time: ");
    Serial.println(&timeinfo, "%Y-%m-%d %H:%M:%S");
  } else {
    Serial.println("\n⚠️ Failed to sync time, will use default");
  }
  
  // Configure SSL client  
  ssl_client.setInsecure();
  ssl_client.setConnectionTimeout(1000);
  ssl_client.setHandshakeTimeout(5);

  // Setup BME280
  delay(100);
  bool status = bme.begin(0x76);
  if (!status) {
    Serial.println("❌ Could not find a valid BME280 sensor, check wiring!");
    while (1);
  }
  Serial.println("✅ BME280 sensor initialized");
  
  // Setup OLED
  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("❌ SSD1306 allocation failed"));
    for(;;);
  }
  Serial.println("✅ OLED display initialized");


  // Initialize Firebase
  Serial.println("Initializing Firebase...");
  initializeApp(aClient, app, getAuth(user_auth), processData, "authTask");
  app.getApp<RealtimeDatabase>(Database);
  Database.url(DATABASE_URL);
  Serial.println("✅ Firebase initialized");



  // Connect to Soketi WebSocket
  String path = "/app/" + String(appKey) + "?protocol=7&client=arduino&version=1.0&flash=false";
  Serial.println("Connecting to Soketi: " + String(host) + ":" + String(port) + path);
  
  webSocket.beginSSL(host, port, path.c_str());
  webSocket.onEvent(webSocketEvent);
  webSocket.setReconnectInterval(5000);

  Serial.println("⏳ Waiting for WebSocket connection...");
}

void loop() {
  app.loop();
  webSocket.loop();
  
  unsigned long currentMillis = millis();
  
  // Handle WebSocket broadcasts (every 1 second)
  if (webSocket.isConnected() && (currentMillis - lastBroadcast >= broadcastInterval)) {
    printValues();
    broadcastWeatherData();
    lastBroadcast = currentMillis;
  } else if (!webSocket.isConnected()) {
    // Show disconnected status on display
    static unsigned long lastDisplayUpdate = 0;
    if (currentMillis - lastDisplayUpdate >= 2000) {
      display.clearDisplay();
      printValues();
      display.setCursor(0, 20);
      display.println("WS: Disconnected");
      display.display();
      lastDisplayUpdate = currentMillis;
      Serial.println("⚠️ WebSocket NOT connected - waiting...");
    }
  }

    if (app.ready() && !sensDataStreamStarted) {
    sensDataStreamStarted = true;
    
    if (millis() - lastGet > 5000) {
      lastGet = millis();
      sensData = Database.get<int>(aClient, "/sensor/sensData", options);
      
    }
    Serial.print(sensData);
    Serial.println("👂 Listening to Firebase for sensData changes");
  }

    if (webSocket.isConnected() && (currentMillis - lastBroadcast >= broadcastInterval)) {
    printValues();
    broadcastWeatherData();
    
    // Fan control logic
    float currentTemp = bme.readTemperature();
    if (!isnan(currentTemp)) {
      if (currentTemp >= sensData) {
        ledcWrite(fanPin, 255); // Fan ON
        Serial.printf("🌀 Fan ON - %.1f°C >= %d°C\n", currentTemp, sensData);
      } else {
        ledcWrite(fanPin, 0); // Fan OFF
        Serial.printf("⭕ Fan OFF - %.1f°C < %d°C\n", currentTemp, sensData);
      }
    }
    
    lastBroadcast = currentMillis;
  }

  // Handle Firebase data sending (hourly with date-based structure)
  if (app.ready()) { 
    if (currentMillis - lastSendTime >= sendInterval) {
      lastSendTime = currentMillis;
      
      float currentTemp = bme.readTemperature();
      float currentHumidity = bme.readHumidity();

      if(currentTemp >= sensData) {
          ledcWrite(fanPin, 255);
      }
      
      // Check if values are valid before sending
      if (!isnan(currentTemp) && !isnan(currentHumidity)) {
        // Get current date and hour
        String dateStr = getFormattedDate(); // e.g., "2024-12-21"
        String hourStr = getFormattedHour(); // e.g., "14" for 2 PM
        String formatTime = dateStr + hourStr;
        
        if (dateStr != "" && hourStr != "") {
          Serial.println("\n🔥 Hourly Firebase Update");
          Serial.println("📅 Date: " + dateStr + " | Hour: " + hourStr);
          Serial.printf("🌡️  Temp: %.2f°C | 💧 Humidity: %.2f%%\n", currentTemp, currentHumidity);
          
          // Update current values (latest reading)
          Database.set<float>(aClient, "/sensor/current/temperature", currentTemp, processData, "Current_Temp");
          Database.set<float>(aClient, "/sensor/current/humidity", currentHumidity, processData, "Current_Hum");
          
          // Store in date-based structure: /sensor/logs/YYYY-MM-DD/HH/
          String logPath = "/sensor/logs/" + dateStr + "/" + hourStr;
          
          Database.set<float>(aClient, logPath + "/temperature", currentTemp, processData, "Log_Temp");
          Database.set<float>(aClient, logPath + "/humidity", currentHumidity, processData, "Log_Hum");
  Database.set<String>(aClient, logPath + "/timestamp", formatTime, processData, "Log_TimeStamp"); // Change to <String>
          
          
          Serial.println("✅ Firebase data sent");
          Serial.println("📝 Path: " + logPath);
          Serial.println("⏰ Next update in 1 hour");
        } else {
          Serial.println("❌ Failed to get time, skipping Firebase upload");
        }
      } else {
        Serial.println("❌ Invalid sensor readings, skipping Firebase upload");
      }
    }
  } else {
    static unsigned long lastFirebaseWarn = 0;
    if (currentMillis - lastFirebaseWarn >= 5000) {
      Serial.println("⏳ Firebase not ready yet...");
      lastFirebaseWarn = currentMillis;
    }
  }

  delay(100);
}

void printValues() {
  delay(10);
  
  float temp = bme.readTemperature();
  float humidity = bme.readHumidity();
  
  if (isnan(temp) || isnan(humidity)) {
    Serial.println("❌ Failed to read from BME280!");
    return;
  }
  
  delay(10);
  
  struct tm timeinfo;
  bool hasTime = getLocalTime(&timeinfo);
  
  // Display on OLED
  display.clearDisplay();
  display.setTextColor(WHITE);

  // TEMPERATURE
  display.setCursor(0, 0);
  display.print("T:");
  display.print(temp, 1);
  display.print("C ");
  
  // Show fan status
  if (temp >= sensData) {
    display.print("FAN:ON");
  } else {
    display.print("FAN:--");
  }

  // HUMIDITY
  display.setCursor(0, 8);
  display.print("H:");
  display.print(humidity, 1);
  display.print("% ");
  
  // Show threshold
  display.print("TH:");
  display.print(sensData);
  display.print("C");

  // TIME
  if (hasTime) {
    display.setCursor(0, 16);
    char timeStr[9];
    strftime(timeStr, sizeof(timeStr), "%H:%M:%S", &timeinfo);
    display.print(timeStr);
  }

  // Connection status
  display.setCursor(0, 24);
  if (webSocket.isConnected()) display.print("WS ");
  if (app.ready()) display.print("FB");

  display.display();

  // SERIAL MONITOR
  Serial.printf("T:%.1f°C | H:%.1f%% | Threshold:%d°C | Fan:%s\n", 
    temp, humidity, sensData, (temp >= sensData) ? "ON" : "OFF");


  display.display();

  // SERIAL MONITOR
  Serial.print("Temp: ");
  Serial.print(temp, 1);
  Serial.print(" °C | ");
  Serial.print("Humidity: ");
  Serial.print(humidity, 1);
  Serial.println(" %");
}


void processData(AsyncResult &aResult) {
  if (!aResult.isResult())
    return;

  if (aResult.isEvent())
    Firebase.printf("Event: %s, msg: %s, code: %d\n", aResult.uid().c_str(), aResult.eventLog().message().c_str(), aResult.eventLog().code());

  if (aResult.isDebug())
    Firebase.printf("Debug: %s, msg: %s\n", aResult.uid().c_str(), aResult.debug().c_str());

  if (aResult.isError())
    Firebase.printf("❌ Error: %s, msg: %s, code: %d\n", aResult.uid().c_str(), aResult.error().message().c_str(), aResult.error().code());

  if (aResult.available())
    Firebase.printf("✅ Success: %s, payload: %s\n", aResult.uid().c_str(), aResult.c_str());


}
