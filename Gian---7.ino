#define ENABLE_USER_AUTH
#define ENABLE_DATABASE

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <FirebaseClient.h>
#include <DHT.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <Preferences.h>
#include <time.h>

// =====================================================
// GIAN FIREBASE CONFIGURATION
// =====================================================

#define API_KEY "AIzaSyA2asUvUStpwcfK0Sk710jhHSHvUcS1Cs4"
#define USER_EMAIL "gianarvexcerbas@gmail.com"

// IMPORTANT: Put your NEW Firebase password here.
#define USER_PASSWORD "Giancerbas123"

#define DATABASE_URL \
  "https://gian-8f559-default-rtdb.europe-west1.firebasedatabase.app"

// =====================================================
// HARDWARE PINS
// =====================================================

#define DHT_PIN 4
#define DHT_TYPE DHT11

#define PIR_PIN 27

#define LED1_PIN 25
#define LED2_PIN 26

// Direct LEDs: ACTIVE HIGH
const int LED_ON = HIGH;
const int LED_OFF = LOW;

// =====================================================
// TIMING
// =====================================================

const unsigned long SAMPLE_INTERVAL = 10000;
const unsigned long WIFI_TIMEOUT = 20000;
const unsigned long PIR_CHECK_INTERVAL = 50;

const long GMT_OFFSET_SEC = 8L * 60L * 60L;
const int DAYLIGHT_OFFSET_SEC = 0;

// =====================================================
// OBJECTS
// =====================================================

DHT dht(DHT_PIN, DHT_TYPE);

WebServer server(80);
Preferences preferences;

// Separate SSL clients
WiFiClientSecure sslClient;
WiFiClientSecure led1SSLClient;
WiFiClientSecure led2SSLClient;

using AsyncClient = AsyncClientClass;

AsyncClient aClient(sslClient);
AsyncClient led1Client(led1SSLClient);
AsyncClient led2Client(led2SSLClient);

UserAuth user_auth(
  API_KEY,
  USER_EMAIL,
  USER_PASSWORD
);

FirebaseApp app;
RealtimeDatabase Database;

// =====================================================
// GLOBAL STATES
// =====================================================

// Manual settings from Firebase
bool manualLED1 = false;
bool manualLED2 = false;

// Actual LED output states
bool actualLED1 = false;
bool actualLED2 = false;

// PIR state
bool motionDetected = false;
bool previousPIRReading = false;

// Firebase states
bool firebaseStarted = false;
bool firebaseReadyMessageShown = false;

bool controlNodesInitialized = false;
bool ledStreamsStarted = false;

bool wifiConfigured = false;

// Timing variables
unsigned long lastSampleTime = 0;
unsigned long wifiConnectStart = 0;
unsigned long lastPIRCheck = 0;

// WiFi credentials
String savedSSID;
String savedPassword;

// =====================================================
// WIFI MANAGER FALLBACK PAGE
// =====================================================

const char WIFI_FALLBACK[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Gian WiFi Manager</title>
<style>
*{box-sizing:border-box;margin:0;padding:0}
body{min-height:100vh;display:flex;align-items:center;justify-content:center;
padding:20px;font-family:Arial;background:#101419;color:white}
.container{width:100%;max-width:450px;background:#171c21;
border:1px solid #2a323a;padding:30px}
.logo{width:60px;height:60px;margin:0 auto 18px;display:flex;
align-items:center;justify-content:center;background:#4c9fff;
color:#101419;font-size:28px;font-weight:bold}
h1{text-align:center;font-size:25px;margin-bottom:8px}
.subtitle{text-align:center;color:#8995a1;font-size:14px;margin-bottom:28px}
label{display:block;margin-bottom:8px;color:#b7c1c9;font-size:14px}
input{width:100%;padding:13px;margin-bottom:18px;
border:1px solid #343e47;background:#0e1216;color:white}
button{width:100%;padding:14px;border:0;background:#4c9fff;
color:#07111c;font-weight:bold;font-size:15px;cursor:pointer}
.note{margin-top:20px;padding:13px;background:#1d252c;
color:#94a3b8;font-size:12px;line-height:1.6;text-align:center}
</style>
</head>
<body>
<div class="container">
<div class="logo">G</div>
<h1>Gian WiFi Manager</h1>
<p class="subtitle">Connect your ESP32 to your WiFi network</p>
<form method="POST" action="/save">
<label for="ssid">WiFi Name (SSID)</label>
<input id="ssid" name="ssid" type="text"
placeholder="Enter WiFi name" required>
<label for="pass">WiFi Password</label>
<input id="pass" name="pass" type="password"
placeholder="Enter WiFi password">
<button type="submit">SAVE WIFI SETTINGS</button>
</form>
<div class="note">
After saving, the ESP32 will restart and connect to your WiFi.
Open the IP address shown in Serial Monitor to access the dashboard.
</div>
</div>
</body>
</html>
)rawliteral";

// =====================================================
// APPLY ACTUAL LED OUTPUTS
// =====================================================

void applyLEDOutputs() {

  // Motion has priority over manual commands.
  if (motionDetected) {
    actualLED1 = true;
    actualLED2 = true;
  } else {
    actualLED1 = manualLED1;
    actualLED2 = manualLED2;
  }

  digitalWrite(
    LED1_PIN,
    actualLED1 ? LED_ON : LED_OFF
  );

  digitalWrite(
    LED2_PIN,
    actualLED2 ? LED_ON : LED_OFF
  );

  Serial.printf(
    "[LED STATUS] LED1: %s | LED2: %s\n",
    actualLED1 ? "ON" : "OFF",
    actualLED2 ? "ON" : "OFF"
  );
}

// =====================================================
// UPDATE FIREBASE ACTUAL STATUS
// =====================================================

void uploadLEDStatus() {

  if (!app.ready()) {
    return;
  }

  Database.set<bool>(
    aClient,
    "/LED_Status/LED1",
    actualLED1
  );

  Database.set<bool>(
    aClient,
    "/LED_Status/LED2",
    actualLED2
  );

  Serial.println("[FIREBASE] Actual LED status updated.");
}

// =====================================================
// UPDATE FIREBASE MOTION STATUS
// =====================================================

void uploadMotionStatus() {

  if (!app.ready()) {
    return;
  }

  Database.set<bool>(
    aClient,
    "/Motion_Status/detected",
    motionDetected
  );

  Serial.printf(
    "[FIREBASE PIR] Motion: %s\n",
    motionDetected ? "DETECTED" : "NO MOTION"
  );
}

// =====================================================
// UPDATE ALL HARDWARE STATUS
// =====================================================

void updateHardwareStatus() {
  applyLEDOutputs();

  uploadLEDStatus();
  uploadMotionStatus();
}

// =====================================================
// SET MANUAL LED STATE
// =====================================================

void setManualLED(int led, bool turnOn) {

  if (led == 1) {
    manualLED1 = turnOn;

    Serial.printf(
      "[MANUAL LED 1] %s\n",
      turnOn ? "ON" : "OFF"
    );
  }

  else if (led == 2) {
    manualLED2 = turnOn;

    Serial.printf(
      "[MANUAL LED 2] %s\n",
      turnOn ? "ON" : "OFF"
    );
  }

  // Motion override is applied here.
  updateHardwareStatus();
}

// =====================================================
// FIREBASE LED 1 STREAM CALLBACK
// =====================================================

void processLED1Stream(AsyncResult &aResult) {

  if (aResult.isError()) {
    Serial.println("[LED 1 STREAM] Firebase error.");
    return;
  }

  if (!aResult.available()) {
    return;
  }

  RealtimeDatabaseResult &stream =
    aResult.to<RealtimeDatabaseResult>();

  if (!stream.isStream()) {
    return;
  }

  String value = stream.to<String>();
  value.trim();

  Serial.printf(
    "[LED 1 COMMAND] Received: %s\n",
    value.c_str()
  );

  if (value == "true") {
    setManualLED(1, true);
  }

  else if (value == "false") {
    setManualLED(1, false);
  }
}

// =====================================================
// FIREBASE LED 2 STREAM CALLBACK
// =====================================================

void processLED2Stream(AsyncResult &aResult) {

  if (aResult.isError()) {
    Serial.println("[LED 2 STREAM] Firebase error.");
    return;
  }

  if (!aResult.available()) {
    return;
  }

  RealtimeDatabaseResult &stream =
    aResult.to<RealtimeDatabaseResult>();

  if (!stream.isStream()) {
    return;
  }

  String value = stream.to<String>();
  value.trim();

  Serial.printf(
    "[LED 2 COMMAND] Received: %s\n",
    value.c_str()
  );

  if (value == "true") {
    setManualLED(2, true);
  }

  else if (value == "false") {
    setManualLED(2, false);
  }
}

// =====================================================
// INITIALIZE FIREBASE CONTROL NODES
// =====================================================

void initializeControlNodes() {

  if (!app.ready()) {
    return;
  }

  Serial.println();
  Serial.println("[FIREBASE] Checking Activity 7 nodes...");

  // Manual LED commands
  if (!Database.exists(aClient, "/LED_Control/LED1")) {
    Database.set<bool>(
      aClient,
      "/LED_Control/LED1",
      false
    );
  }

  if (!Database.exists(aClient, "/LED_Control/LED2")) {
    Database.set<bool>(
      aClient,
      "/LED_Control/LED2",
      false
    );
  }

  // Actual LED statuses
  if (!Database.exists(aClient, "/LED_Status/LED1")) {
    Database.set<bool>(
      aClient,
      "/LED_Status/LED1",
      false
    );
  }

  if (!Database.exists(aClient, "/LED_Status/LED2")) {
    Database.set<bool>(
      aClient,
      "/LED_Status/LED2",
      false
    );
  }

  // PIR status
  if (!Database.exists(aClient, "/Motion_Status/detected")) {
    Database.set<bool>(
      aClient,
      "/Motion_Status/detected",
      false
    );
  }

  controlNodesInitialized = true;

  Serial.println("[FIREBASE] Activity 7 nodes ready.");
}

// =====================================================
// START FIREBASE LED STREAMS
// =====================================================

void startLEDStreams() {

  if (!app.ready() ||
      !controlNodesInitialized ||
      ledStreamsStarted) {
    return;
  }

  Serial.println("[FIREBASE] Starting LED streams...");

  led1SSLClient.setInsecure();
  led2SSLClient.setInsecure();

  led1Client.setSSEFilters(
    "get,put,patch,keep-alive,cancel,auth_revoked"
  );

  led2Client.setSSEFilters(
    "get,put,patch,keep-alive,cancel,auth_revoked"
  );

  Database.get(
    led1Client,
    "/LED_Control/LED1",
    processLED1Stream,
    true,
    "led1Stream"
  );

  Database.get(
    led2Client,
    "/LED_Control/LED2",
    processLED2Stream,
    true,
    "led2Stream"
  );

  ledStreamsStarted = true;

  Serial.println("[FIREBASE] LED 1 stream started.");
  Serial.println("[FIREBASE] LED 2 stream started.");
}

// =====================================================
// PIR SENSOR CHECK
// =====================================================

void checkPIRSensor() {

  if (millis() - lastPIRCheck < PIR_CHECK_INTERVAL) {
    return;
  }

  lastPIRCheck = millis();

  bool currentPIRReading =
    digitalRead(PIR_PIN) == HIGH;

  if (currentPIRReading != previousPIRReading) {

    previousPIRReading = currentPIRReading;

    motionDetected = currentPIRReading;

    Serial.println();
    Serial.println("========== PIR STATUS ==========");

    if (motionDetected) {
      Serial.println("[PIR] MOTION DETECTED");
      Serial.println("[AUTO] LED 1 ON");
      Serial.println("[AUTO] LED 2 ON");
    } else {
      Serial.println("[PIR] NO MOTION");
      Serial.println("[AUTO] RESTORING MANUAL LED SETTINGS");
    }

    updateHardwareStatus();

    Serial.println("================================");
  }
}

// =====================================================
// LOCAL LED STATUS ENDPOINT
// =====================================================

void handleLEDStatus() {

  String json = "{\"LED1\":";
  json += actualLED1 ? "true" : "false";

  json += ",\"LED2\":";
  json += actualLED2 ? "true" : "false";

  json += ",\"motion\":";
  json += motionDetected ? "true" : "false";

  json += "}";

  server.sendHeader("Cache-Control", "no-store");

  server.send(
    200,
    "application/json",
    json
  );
}

// =====================================================
// LOCAL LED CONTROL ENDPOINT
// =====================================================

void handleLEDControl() {

  if (!server.hasArg("led") || !server.hasArg("state")) {

    server.send(
      400,
      "application/json",
      "{\"success\":false,\"message\":\"Missing LED or state\"}"
    );

    return;
  }

  int led = server.arg("led").toInt();

  String state = server.arg("state");
  state.toLowerCase();

  if ((led != 1 && led != 2) ||
      (state != "on" && state != "off")) {

    server.send(
      400,
      "application/json",
      "{\"success\":false,\"message\":\"Invalid LED or state\"}"
    );

    return;
  }

  bool turnOn = (state == "on");

  if (app.ready() && controlNodesInitialized) {

    String path = led == 1
      ? "/LED_Control/LED1"
      : "/LED_Control/LED2";

    if (!Database.set<bool>(aClient, path, turnOn)) {

      server.send(
        500,
        "application/json",
        "{\"success\":false,\"message\":\"Firebase update failed\"}"
      );

      return;
    }

  } else {

    setManualLED(led, turnOn);
  }

  server.send(
    200,
    "application/json",
    "{\"success\":true}"
  );

  Serial.printf(
    "[LOCAL CONTROL] LED %d: %s\n",
    led,
    turnOn ? "ON" : "OFF"
  );
}

// =====================================================
// FILE CONTENT TYPE
// =====================================================

String contentType(String filename) {

  if (filename.endsWith(".html")) return "text/html";
  if (filename.endsWith(".css")) return "text/css";
  if (filename.endsWith(".js")) return "application/javascript";
  if (filename.endsWith(".json")) return "application/json";
  if (filename.endsWith(".png")) return "image/png";
  if (filename.endsWith(".jpg")) return "image/jpeg";
  if (filename.endsWith(".ico")) return "image/x-icon";

  return "text/plain";
}

// =====================================================
// SERVE LITTLEFS FILES
// =====================================================

void serveFile(String path) {

  if (!wifiConfigured || WiFi.status() != WL_CONNECTED) {

    if (LittleFS.exists("/wifi.html")) {

      File file = LittleFS.open("/wifi.html", "r");

      server.streamFile(file, "text/html");

      file.close();

    } else {

      server.send(
        200,
        "text/html",
        WIFI_FALLBACK
      );
    }

    return;
  }

  if (path == "/") {
    path = "/index.html";
  }

  if (!LittleFS.exists(path)) {

    server.send(
      404,
      "text/plain",
      "File not found: " + path
    );

    return;
  }

  File file = LittleFS.open(path, "r");

  server.streamFile(
    file,
    contentType(path)
  );

  file.close();
}

// =====================================================
// ROOT AND STATIC FILE HANDLERS
// =====================================================

void handleRoot() {
  serveFile("/");
}

void handleStaticFile() {
  serveFile(server.uri());
}

// =====================================================
// SAVE WIFI SETTINGS
// =====================================================

void handleSaveWiFi() {

  if (!server.hasArg("ssid")) {

    server.send(
      400,
      "text/plain",
      "WiFi SSID is required."
    );

    return;
  }

  String newSSID = server.arg("ssid");
  String newPassword = server.arg("pass");

  newSSID.trim();

  if (newSSID.length() == 0) {

    server.send(
      400,
      "text/plain",
      "WiFi SSID cannot be empty."
    );

    return;
  }

  preferences.begin("gian-wifi", false);

  preferences.putString("ssid", newSSID);
  preferences.putString("pass", newPassword);

  preferences.end();

  server.send(
    200,
    "text/html",
    "<!DOCTYPE html><html><head>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<style>body{font-family:Arial;background:#101419;color:white;"
    "text-align:center;padding:50px}h2{color:#4c9fff}</style>"
    "</head><body><h2>WiFi Settings Saved!</h2>"
    "<p>ESP32 is restarting. Connect your device to the same WiFi network.</p>"
    "</body></html>"
  );

  Serial.println("[WIFI MANAGER] New WiFi credentials saved.");

  delay(1500);

  ESP.restart();
}

// =====================================================
// LOAD WIFI CREDENTIALS
// =====================================================

void loadWiFiCredentials() {

  preferences.begin("gian-wifi", true);

  savedSSID = preferences.getString("ssid", "");
  savedPassword = preferences.getString("pass", "");

  preferences.end();

  wifiConfigured = savedSSID.length() > 0;
}

// =====================================================
// START WIFI
// =====================================================

void startWiFi() {

  WiFi.mode(WIFI_AP_STA);

  WiFi.setAutoReconnect(true);

  WiFi.softAP("Gian esp");

  Serial.println("[WIFI MANAGER] Access Point started.");

  Serial.print("[WIFI MANAGER] Portal: http://");
  Serial.println(WiFi.softAPIP());

  loadWiFiCredentials();

  if (wifiConfigured) {

    Serial.print("[WIFI] Connecting to: ");
    Serial.println(savedSSID);

    WiFi.begin(
      savedSSID.c_str(),
      savedPassword.c_str()
    );

    wifiConnectStart = millis();

  } else {

    Serial.println("[WIFI] No saved WiFi.");
    Serial.println("[WIFI] Open http://192.168.4.1");
  }
}

// =====================================================
// CHECK WIFI AND INITIALIZE FIREBASE
// =====================================================

void checkWiFiConnection() {

  if (!wifiConfigured) {
    return;
  }

  if (WiFi.status() == WL_CONNECTED) {

    if (!firebaseStarted) {

      Serial.println("[WIFI] Connected successfully!");

      Serial.print("[WIFI] Dashboard IP: http://");
      Serial.println(WiFi.localIP());

      configTime(
        GMT_OFFSET_SEC,
        DAYLIGHT_OFFSET_SEC,
        "pool.ntp.org",
        "time.google.com",
        "time.nist.gov"
      );

      sslClient.setInsecure();
      led1SSLClient.setInsecure();
      led2SSLClient.setInsecure();

      Serial.println("[FIREBASE] Initializing...");

      initializeApp(
        aClient,
        app,
        getAuth(user_auth)
      );

      app.getApp<RealtimeDatabase>(Database);

      Database.url(DATABASE_URL);

      firebaseStarted = true;
    }

    return;
  }

  if (millis() - wifiConnectStart >= WIFI_TIMEOUT) {

    Serial.println("[WIFI] Could not connect.");
    Serial.println("[WIFI] WiFi Manager remains available.");

    wifiConfigured = false;

    WiFi.disconnect();
  }
}

// =====================================================
// GET CURRENT DATE AND TIME
// =====================================================

bool getCurrentDateTime(String &date, String &clock) {

  struct tm timeinfo;

  if (!getLocalTime(&timeinfo, 1000)) {
    return false;
  }

  char dateBuffer[16];
  char timeBuffer[16];

  strftime(
    dateBuffer,
    sizeof(dateBuffer),
    "%Y-%m-%d",
    &timeinfo
  );

  strftime(
    timeBuffer,
    sizeof(timeBuffer),
    "%H:%M:%S",
    &timeinfo
  );

  date = String(dateBuffer);
  clock = String(timeBuffer);

  return true;
}

// =====================================================
// FIREBASE SENSOR UPLOAD
// =====================================================

void uploadSensorReading() {

  if (!firebaseStarted ||
      !app.ready() ||
      WiFi.status() != WL_CONNECTED) {
    return;
  }

  float temperature = dht.readTemperature();
  float humidity = dht.readHumidity();

  if (isnan(temperature) || isnan(humidity)) {

    Serial.println("[DHT11 ERROR] Failed to read sensor.");

    return;
  }

  String date;
  String clock;

  if (!getCurrentDateTime(date, clock)) {

    Serial.println("[TIME ERROR] No valid time. Reading not uploaded.");

    return;
  }

  String path = "/ESP32_Data/" + date + "/" + clock;

  String json =
    "{\"temperature\":" + String(temperature, 1) +
    ",\"humidity\":" + String(humidity, 1) + "}";

  Database.set<object_t>(
    aClient,
    path,
    object_t(json)
  );

  Serial.printf(
    "[%s %s] Temperature: %.1f C | Humidity: %.1f %%\n",
    date.c_str(),
    clock.c_str(),
    temperature,
    humidity
  );
}

// =====================================================
// WEB SERVER ROUTES
// =====================================================

void startWebServer() {

  server.on("/", HTTP_GET, handleRoot);

  server.on(
    "/save",
    HTTP_POST,
    handleSaveWiFi
  );

  server.on(
    "/led-status",
    HTTP_GET,
    handleLEDStatus
  );

  server.on(
    "/led",
    HTTP_GET,
    handleLEDControl
  );

  server.on(
    "/index.html",
    HTTP_GET,
    []() {
      serveFile("/index.html");
    }
  );

  server.on(
    "/wifi.html",
    HTTP_GET,
    []() {
      serveFile("/wifi.html");
    }
  );

  server.on(
    "/style.css",
    HTTP_GET,
    []() {
      serveFile("/style.css");
    }
  );

  server.on(
    "/script.js",
    HTTP_GET,
    []() {
      serveFile("/script.js");
    }
  );

  server.onNotFound(handleStaticFile);

  server.begin();

  Serial.println("[WEB SERVER] Started on port 80.");
}

// =====================================================
// SETUP
// =====================================================

void setup() {

  Serial.begin(115200);

  delay(500);

  Serial.println();

  Serial.println("======================================");
  Serial.println(" GIAN ACTIVITY 7");
  Serial.println(" ESP32 DHT11 + PIR MONITOR");
  Serial.println(" FIREBASE LED CONTROL");
  Serial.println("======================================");

  // Initialize LEDs
  pinMode(LED1_PIN, OUTPUT);
  pinMode(LED2_PIN, OUTPUT);

  digitalWrite(LED1_PIN, LED_OFF);
  digitalWrite(LED2_PIN, LED_OFF);

  // Initialize PIR
  pinMode(PIR_PIN, INPUT);

  Serial.println("[PIR] Warming up for 10 seconds...");

unsigned long pirStart = millis();

while (millis() - pirStart < 10000) {
  server.handleClient();
  delay(10);
}

motionDetected = false;
previousPIRReading = digitalRead(PIR_PIN) == HIGH;

applyLEDOutputs();

Serial.println("[PIR] Warm-up complete. Motion detection enabled.");

  // Initialize DHT11
  dht.begin();

  Serial.println("[DHT11] Sensor initialized.");
  Serial.println("[PIR] Sensor initialized.");

  // Initialize LittleFS
  if (!LittleFS.begin(true)) {

    Serial.println("[LittleFS ERROR] Mount failed.");

  } else {

    Serial.println("[LittleFS] Mounted successfully.");
  }

  // Start WiFi and Web Server
  startWiFi();

  startWebServer();

  // Apply initial hardware states
  applyLEDOutputs();

  Serial.println("[SYSTEM] Setup complete.");
}

// =====================================================
// MAIN LOOP
// =====================================================

void loop() {

  server.handleClient();

  checkWiFiConnection();

  // Check PIR continuously
  checkPIRSensor();

  // Firebase tasks
  if (firebaseStarted) {

    app.loop();

    if (app.ready()) {

      if (!firebaseReadyMessageShown) {

        Serial.println("[FIREBASE] Connected and ready.");

        firebaseReadyMessageShown = true;
      }

      // Initialize database nodes
      if (!controlNodesInitialized) {
        initializeControlNodes();
      }

      // Start LED command streams
      if (controlNodesInitialized && !ledStreamsStarted) {
        startLEDStreams();
      }

    } else {

      firebaseReadyMessageShown = false;
    }
  }

  // Upload sensor readings every 10 seconds
  if (firebaseStarted &&
      app.ready() &&
      millis() - lastSampleTime >= SAMPLE_INTERVAL) {

    lastSampleTime = millis();

    uploadSensorReading();
  }

  delay(2);
}