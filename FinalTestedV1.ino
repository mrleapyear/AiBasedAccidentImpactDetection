#define BLYNK_TEMPLATE_ID "TMPL3UuHiqiQy"

#define BLYNK_TEMPLATE_NAME "NCD Environmental Air Quality Free"
#define BLYNK_AUTH_TOKEN "cVJBHxj9y3jSTq5EsSP85kmxRorXCfr_"

#include <WiFi.h>
#include <BlynkSimpleEsp32.h>
#include <esp_now.h>
#include <Wire.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include <TinyGPS++.h>
#include <UniversalTelegramBot.h>
#include <WiFiClientSecure.h>
#include <WebServer.h>

// ========== CONFIGURATION ==========
char ssid[] = "Yadhronics";
char pass[] = "Yadh#2902";

#define BOT_TOKEN "8152790490:AAGv5QOfMIUQ00eNyWlhP-wcIJVjuhS1lzY"
#define CHAT_ID "1022699272"

// DEFAULT LOCATION (UPDATE WITH YOUR LOCATION!)
#define DEFAULT_LATITUDE 12.9716   // Example: Bangalore
#define DEFAULT_LONGITUDE 77.5946
#define DEFAULT_LOCATION_NAME "Current Location"

// MAC ADDRESSES
uint8_t joystickMac[] = {0x28, 0x05, 0xA5, 0x32, 0xA7, 0xB8};

// ========== PIN DEFINITIONS ==========
#define IN1 27
#define IN2 26
#define IN3 25
#define IN4 33
#define FSR_PIN 34
#define FLAME_SENSOR_PIN 35
#define LED_GREEN 13
#define LED_RED 12

// ========== ACCIDENT THRESHOLDS ==========
#define MINOR_COLLISION_THRESHOLD 10
#define MODERATE_ACCIDENT_THRESHOLD 50
#define HEAVY_ACCIDENT_ANGLE 100
#define ACCIDENT_COOLDOWN 30000

// ========== WATCHDOG & TIMING ==========
#define WDT_TIMEOUT 10
#define TASK_DELAY_MS 5
#define SENSOR_READ_INTERVAL 50
#define TELEGRAM_CHECK_INTERVAL 2000
#define GPS_TIMEOUT_MS 5000

// ========== GLOBAL VARIABLES ==========
typedef struct struct_message {
  char command;
} struct_message;

struct_message joystickData;
Adafruit_MPU6050 mpu;
TinyGPSPlus gps;
HardwareSerial gpsSerial(2);
WiFiClientSecure secured_client;
UniversalTelegramBot bot(BOT_TOKEN, secured_client);
BlynkTimer timer;
WebServer server(80);

String currentCommand = "STOP";
bool emergencyStop = false;
bool mpuWorking = false;
bool accidentDetected = false;
unsigned long lastAccidentTime = 0;
unsigned long lastTelegramCheck = 0;
unsigned long lastSensorPrint = 0;
unsigned long lastTelegramCallTime = 0;
unsigned long lastMpuRetry = 0;
unsigned long lastGpsCheck = 0;
unsigned long lastWifiCheck = 0;
unsigned long lastWDTFeed = 0;

bool minorAccidentTriggered = false;
bool moderateAccidentTriggered = false;
bool heavyAccidentTriggered = false;
bool fireTriggered = false;
bool gpsValid = false;
bool telegramAlertSentForNoGPS = false;

// GPS Data with defaults
double currentLat = DEFAULT_LATITUDE;
double currentLng = DEFAULT_LONGITUDE;
String currentLocationName = DEFAULT_LOCATION_NAME;
unsigned long lastGpsDataTime = 0;

// ========== HELPER FUNCTIONS ==========
void feedWatchdog() {
  yield();
  
  if(millis() - lastWDTFeed > 1000) {
    lastWDTFeed = millis();
    if(!mpuWorking && millis() - lastMpuRetry > 30000) {
      initMPU6050();
    }
  }
}

// ========== LED CONTROL ==========
void updateLEDs() {
  if(emergencyStop || accidentDetected) {
    digitalWrite(LED_RED, HIGH);
    digitalWrite(LED_GREEN, LOW);
  } else {
    digitalWrite(LED_RED, LOW);
    digitalWrite(LED_GREEN, HIGH);
  }
}

// ========== IMMEDIATE MOTOR CONTROL ==========
void executeCommand(char cmd) {
  switch(cmd) {
    case 'F':
      if(emergencyStop) emergencyStop = false;
      digitalWrite(IN1, HIGH); digitalWrite(IN2, LOW);
      digitalWrite(IN3, HIGH); digitalWrite(IN4, LOW);
      currentCommand = "FORWARD";
      Serial.println("▶ FORWARD");
      break;
      
    case 'B':
      if(emergencyStop) emergencyStop = false;
      digitalWrite(IN1, LOW); digitalWrite(IN2, HIGH);
      digitalWrite(IN3, LOW); digitalWrite(IN4, HIGH);
      currentCommand = "BACKWARD";
      Serial.println("◀ BACKWARD");
      break;
      
    case 'L':
      if(emergencyStop) emergencyStop = false;
      digitalWrite(IN1, LOW); digitalWrite(IN2, HIGH);
      digitalWrite(IN3, HIGH); digitalWrite(IN4, LOW);
      currentCommand = "LEFT";
      Serial.println("← LEFT");
      break;
      
    case 'R':
      if(emergencyStop) emergencyStop = false;
      digitalWrite(IN1, HIGH); digitalWrite(IN2, LOW);
      digitalWrite(IN3, LOW); digitalWrite(IN4, HIGH);
      currentCommand = "RIGHT";
      Serial.println("→ RIGHT");
      break;
      
    case 'S':
      digitalWrite(IN1, LOW); digitalWrite(IN2, LOW);
      digitalWrite(IN3, LOW); digitalWrite(IN4, LOW);
      currentCommand = "STOP";
      Serial.println("■ STOP");
      break;
      
    case 'E':
      if(!emergencyStop) {
        emergencyStop = true;
        accidentDetected = true;
        digitalWrite(IN1, LOW); digitalWrite(IN2, LOW);
        digitalWrite(IN3, LOW); digitalWrite(IN4, LOW);
        currentCommand = "EMERGENCY";
        Serial.println("🔴 EMERGENCY STOP!");
        updateLEDs();
      }
      break;
  }
  updateLEDs();
}

// ========== GPS WITH DEFAULT LOCATION ==========
void updateGPS() {
  while(gpsSerial.available() > 0) {
    char c = gpsSerial.read();
    gps.encode(c);
    feedWatchdog();
  }
  
  if(gps.location.isValid() && gps.location.age() < GPS_TIMEOUT_MS) {
    currentLat = gps.location.lat();
    currentLng = gps.location.lng();
    gpsValid = true;
    lastGpsDataTime = millis();
    telegramAlertSentForNoGPS = false;
  } 
  else {
    gpsValid = false;
    
    if(!telegramAlertSentForNoGPS && millis() > 10000) {
      Serial.println("\n⚠️ GPS NOT CONNECTED - Using default location");
      telegramAlertSentForNoGPS = true;
      
      if(millis() - lastTelegramCallTime > 60000) {
        String msg = "📍 GPS Signal Lost!\nUsing default location: " + String(DEFAULT_LOCATION_NAME);
        sendTelegramAlert(msg, false);
      }
    }
  }
  
  if(!gpsValid && (millis() - lastGpsDataTime > 10000)) {
    currentLat = DEFAULT_LATITUDE;
    currentLng = DEFAULT_LONGITUDE;
    currentLocationName = DEFAULT_LOCATION_NAME;
  }
}

String getLocation() {
  updateGPS();
  
  if(gpsValid) {
    currentLocationName = "Vehicle Location";
    String lat = String(currentLat, 6);
    String lng = String(currentLng, 6);
    return "https://maps.google.com/?q=" + lat + "," + lng;
  } else {
    String lat = String(DEFAULT_LATITUDE, 6);
    String lng = String(DEFAULT_LONGITUDE, 6);
    return "📍 " + String(DEFAULT_LOCATION_NAME) + " (Emergency)\nhttps://maps.google.com/?q=" + lat + "," + lng;
  }
}

String getLocationShort() {
  updateGPS();
  
  if(gpsValid) {
    return "✓ Fixed";
  } else {
    return "📍 Default";
  }
}

// ========== MPU6050 INIT WITH RETRY ==========
void initMPU6050() {
  Serial.print("MPU6050: ");
  Wire.begin();
  delay(50);
  
  if(!mpu.begin(0x68, &Wire)) {
    mpuWorking = false;
    Serial.println("FAILED - Check wiring");
    lastMpuRetry = millis();
  } else {
    mpu.setAccelerometerRange(MPU6050_RANGE_8_G);
    mpu.setGyroRange(MPU6050_RANGE_500_DEG);
    mpu.setFilterBandwidth(MPU6050_BAND_21_HZ);
    mpuWorking = true;
    Serial.println("OK ✓");
  }
}

// ========== SENSOR READINGS ==========
int readFSR() {
  int value = analogRead(FSR_PIN);
  return constrain(value, 0, 4095);
}

float getAngle() {
  if(!mpuWorking) return 0;
  
  sensors_event_t a, g, temp;
  if(mpu.getEvent(&a, &g, &temp)) {
    float angle = atan2(a.acceleration.y, a.acceleration.z) * 180 / PI;
    return abs(angle);
  }
  return 0;
}

// ========== CLEAN MODERN WEB PAGE HTML ==========
const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0, user-scalable=no">
    <title>Smart Car Control</title>
    <style>
        * {
            margin: 0;
            padding: 0;
            box-sizing: border-box;
            user-select: none;
            -webkit-tap-highlight-color: transparent;
        }

        body {
            font-family: -apple-system, 'Segoe UI', Roboto, Helvetica, Arial, sans-serif;
            background: linear-gradient(135deg, #1a1a2e 0%, #16213e 100%);
            min-height: 100vh;
            padding: 20px;
        }

        .container {
            max-width: 500px;
            margin: 0 auto;
            background: rgba(255,255,255,0.05);
            backdrop-filter: blur(10px);
            border-radius: 40px;
            padding: 24px;
            box-shadow: 0 25px 50px -12px rgba(0,0,0,0.5);
            border: 1px solid rgba(255,255,255,0.1);
        }

        .header {
            text-align: center;
            margin-bottom: 24px;
        }
        .header h1 {
            font-size: 28px;
            font-weight: 700;
            background: linear-gradient(135deg, #fff, #a8b2ff);
            -webkit-background-clip: text;
            background-clip: text;
            color: transparent;
            margin-bottom: 4px;
        }
        .header p {
            color: #8892b0;
            font-size: 12px;
            letter-spacing: 1px;
        }

        .status-grid {
            display: grid;
            grid-template-columns: repeat(3, 1fr);
            gap: 12px;
            margin-bottom: 30px;
        }
        .status-card {
            background: rgba(255,255,255,0.08);
            border-radius: 20px;
            padding: 12px 8px;
            text-align: center;
            backdrop-filter: blur(5px);
            border: 1px solid rgba(255,255,255,0.05);
        }
        .status-label {
            font-size: 11px;
            color: #8892b0;
            text-transform: uppercase;
            letter-spacing: 1px;
            margin-bottom: 6px;
        }
        .status-value {
            font-size: 20px;
            font-weight: 700;
            color: #ccd6f6;
        }
        .status-badge {
            display: inline-block;
            width: 10px;
            height: 10px;
            border-radius: 50%;
            margin-left: 6px;
            vertical-align: middle;
        }
        .badge-green { background: #00ff88; box-shadow: 0 0 8px #00ff88; }
        .badge-red { background: #ff4444; box-shadow: 0 0 8px #ff4444; }
        .badge-orange { background: #ffaa00; box-shadow: 0 0 8px #ffaa00; }

        .dpad-container {
            background: rgba(0,0,0,0.3);
            border-radius: 80px;
            padding: 20px;
            margin-bottom: 24px;
        }
        .dpad {
            display: grid;
            grid-template-columns: repeat(3, 1fr);
            gap: 12px;
            max-width: 280px;
            margin: 0 auto;
        }
        .dpad-btn {
            aspect-ratio: 1;
            border: none;
            border-radius: 30px;
            font-size: 32px;
            background: rgba(255,255,255,0.1);
            backdrop-filter: blur(5px);
            cursor: pointer;
            transition: all 0.1s ease;
            color: #ccd6f6;
            box-shadow: 0 4px 15px rgba(0,0,0,0.2);
            border: 1px solid rgba(255,255,255,0.1);
        }
        .dpad-btn:active {
            transform: scale(0.92);
            background: rgba(100,108,255,0.4);
        }
        .dpad-center {
            background: rgba(255,255,255,0.15);
            font-size: 24px;
        }
        .dpad-center:active {
            background: rgba(255,68,68,0.5);
        }

        .action-buttons {
            display: flex;
            gap: 12px;
            margin-bottom: 24px;
        }
        .btn {
            flex: 1;
            padding: 14px;
            border: none;
            border-radius: 60px;
            font-size: 16px;
            font-weight: 600;
            cursor: pointer;
            transition: all 0.2s ease;
            text-transform: uppercase;
            letter-spacing: 1px;
        }
        .btn-emergency {
            background: linear-gradient(135deg, #ff4444, #cc0000);
            color: white;
            box-shadow: 0 4px 15px rgba(255,68,68,0.3);
        }
        .btn-reset {
            background: linear-gradient(135deg, #00c853, #009624);
            color: white;
            box-shadow: 0 4px 15px rgba(0,200,83,0.3);
        }
        .btn:active { transform: scale(0.97); }

        .sensors {
            background: rgba(255,255,255,0.05);
            border-radius: 28px;
            padding: 20px;
            border: 1px solid rgba(255,255,255,0.05);
        }
        .sensors-title {
            font-size: 14px;
            font-weight: 600;
            color: #8892b0;
            margin-bottom: 16px;
            letter-spacing: 1px;
            display: flex;
            align-items: center;
            gap: 8px;
        }
        .sensor-grid {
            display: grid;
            grid-template-columns: repeat(2, 1fr);
            gap: 12px;
        }
        .sensor-item {
            background: rgba(0,0,0,0.3);
            border-radius: 20px;
            padding: 14px;
            text-align: center;
        }
        .sensor-icon {
            font-size: 24px;
            margin-bottom: 6px;
        }
        .sensor-name {
            font-size: 11px;
            color: #8892b0;
            text-transform: uppercase;
            margin-bottom: 6px;
        }
        .sensor-reading {
            font-size: 22px;
            font-weight: 700;
            color: #64ffda;
        }
        .sensor-unit {
            font-size: 10px;
            color: #8892b0;
        }
        .warning {
            color: #ff4444;
        }
        .safe {
            color: #00ff88;
        }

        .footer {
            text-align: center;
            margin-top: 20px;
            font-size: 10px;
            color: #4a5568;
        }

        @keyframes pulse {
            0%, 100% { opacity: 1; }
            50% { opacity: 0.5; }
        }
        .emergency-pulse {
            animation: pulse 0.5s ease-in-out infinite;
        }
    </style>
</head>
<body>
    <div class="container">
        <div class="header">
            <h1>🚗 SMART CAR</h1>
            <p>ESP32 CONTROLLER</p>
        </div>

        <div class="status-grid">
            <div class="status-card">
                <div class="status-label">DRIVE MODE</div>
                <div class="status-value" id="driveMode">STOP</div>
            </div>
            <div class="status-card">
                <div class="status-label">EMERGENCY</div>
                <div class="status-value" id="emergencyStatus">
                    NORMAL
                    <span class="status-badge badge-green"></span>
                </div>
            </div>
            <div class="status-card">
                <div class="status-label">SYSTEM</div>
                <div class="status-value" id="systemStatus">
                    ONLINE
                    <span class="status-badge badge-green"></span>
                </div>
            </div>
        </div>

        <div class="dpad-container">
            <div class="dpad">
                <div></div>
                <button class="dpad-btn" onclick="sendCommand('F')">▲</button>
                <div></div>
                <button class="dpad-btn" onclick="sendCommand('L')">◀</button>
                <button class="dpad-btn dpad-center" onclick="sendCommand('S')">●</button>
                <button class="dpad-btn" onclick="sendCommand('R')">▶</button>
                <div></div>
                <button class="dpad-btn" onclick="sendCommand('B')">▼</button>
                <div></div>
            </div>
        </div>

        <div class="action-buttons">
            <button class="btn btn-emergency" onclick="sendCommand('E')">🔴 EMERGENCY</button>
            <button class="btn btn-reset" onclick="sendCommand('X')">🟢 RESET</button>
        </div>

        <div class="sensors">
            <div class="sensors-title">
                <span>📡 LIVE SENSORS</span>
            </div>
            <div class="sensor-grid">
                <div class="sensor-item">
                    <div class="sensor-icon">💥</div>
                    <div class="sensor-name">IMPACT FORCE</div>
                    <div class="sensor-reading" id="force">0</div>
                    <div class="sensor-unit">RAW</div>
                </div>
                <div class="sensor-item">
                    <div class="sensor-icon">📐</div>
                    <div class="sensor-name">TILT ANGLE</div>
                    <div class="sensor-reading" id="angle">0°</div>
                    <div class="sensor-unit">DEGREES</div>
                </div>
                <div class="sensor-item">
                    <div class="sensor-icon">🔥</div>
                    <div class="sensor-name">FLAME DETECTOR</div>
                    <div class="sensor-reading" id="flame">SAFE</div>
                    <div class="sensor-unit">STATUS</div>
                </div>
                <div class="sensor-item">
                    <div class="sensor-icon">📍</div>
                    <div class="sensor-name">GPS STATUS</div>
                    <div class="sensor-reading" id="gps">--</div>
                    <div class="sensor-unit">LOCATION</div>
                </div>
            </div>
        </div>

        <div class="footer">
            <span id="ipAddress">Connected</span> • Live Telemetry
        </div>
    </div>

    <script>
        function sendCommand(cmd) {
            fetch('/control?cmd=' + cmd)
                .then(response => response.text())
                .then(data => {
                    console.log('Command:', cmd, '→', data);
                    if(cmd === 'E') {
                        document.getElementById('emergencyStatus').innerHTML = 'ACTIVE <span class="status-badge badge-red emergency-pulse"></span>';
                        document.getElementById('systemStatus').innerHTML = 'EMERGENCY <span class="status-badge badge-red emergency-pulse"></span>';
                    } else if(cmd === 'X') {
                        document.getElementById('emergencyStatus').innerHTML = 'NORMAL <span class="status-badge badge-green"></span>';
                        document.getElementById('systemStatus').innerHTML = 'ONLINE <span class="status-badge badge-green"></span>';
                    }
                })
                .catch(err => console.error('Send error:', err));
        }

        function updateData() {
            fetch('/status')
                .then(response => response.json())
                .then(data => {
                    document.getElementById('driveMode').innerHTML = data.command;
                    
                    if(data.emergency === 'ACTIVE') {
                        document.getElementById('emergencyStatus').innerHTML = 'ACTIVE <span class="status-badge badge-red emergency-pulse"></span>';
                        document.getElementById('systemStatus').innerHTML = 'EMERGENCY <span class="status-badge badge-red emergency-pulse"></span>';
                    } else {
                        document.getElementById('emergencyStatus').innerHTML = 'NORMAL <span class="status-badge badge-green"></span>';
                        document.getElementById('systemStatus').innerHTML = 'ONLINE <span class="status-badge badge-green"></span>';
                    }
                    
                    document.getElementById('force').innerHTML = data.force;
                    document.getElementById('angle').innerHTML = data.angle + '°';
                    
                    const flameEl = document.getElementById('flame');
                    if(data.flame.includes('DETECTED')) {
                        flameEl.innerHTML = '⚠️ FIRE!';
                        flameEl.style.color = '#ff4444';
                    } else {
                        flameEl.innerHTML = '✓ SAFE';
                        flameEl.style.color = '#64ffda';
                    }
                    
                    const gpsEl = document.getElementById('gps');
                    if(data.gps.includes('Fixed')) {
                        gpsEl.innerHTML = '✓ FIXED';
                        gpsEl.style.color = '#00ff88';
                    } else {
                        gpsEl.innerHTML = '📍 DEFAULT';
                        gpsEl.style.color = '#ffaa00';
                    }
                })
                .catch(err => {
                    console.error('Status error:', err);
                    document.getElementById('systemStatus').innerHTML = 'OFFLINE <span class="status-badge badge-red"></span>';
                });
        }

        setInterval(updateData, 500);
        updateData();

        fetch('/ip')
            .then(res => res.text())
            .then(ip => {
                document.getElementById('ipAddress').innerHTML = ip;
            })
            .catch(() => {});
    </script>
</body>
</html>
)rawliteral";

// ========== WEB SERVER HANDLERS ==========
void handleRoot() {
  server.send(200, "text/html", index_html);
}

void handleControl() {
  if(server.hasArg("cmd")) {
    String cmd = server.arg("cmd");
    if(cmd.length() > 0) {
      char command = cmd.charAt(0);
      
      if(command == 'X') {
        emergencyStop = false;
        accidentDetected = false;
        minorAccidentTriggered = false;
        moderateAccidentTriggered = false;
        heavyAccidentTriggered = false;
        fireTriggered = false;
        updateLEDs();
        server.send(200, "text/plain", "RESET");
        Serial.println("🟢 Emergency reset via web");
      } else {
        executeCommand(command);
        server.send(200, "text/plain", "OK");
      }
    }
  }
}

void handleStatus() {
  updateGPS();
  
  String json = "{";
  json += "\"command\":\"" + currentCommand + "\",";
  json += "\"emergency\":\"" + String(emergencyStop ? "ACTIVE" : "NORMAL") + "\",";
  json += "\"force\":" + String(readFSR()) + ",";
  json += "\"angle\":" + String(getAngle(), 0) + ",";
  json += "\"flame\":\"" + String(digitalRead(FLAME_SENSOR_PIN) == LOW ? "🔥 DETECTED" : "✓ Safe") + "\",";
  json += "\"gps\":\"" + getLocationShort() + "\"";
  json += "}";
  server.send(200, "application/json", json);
}

void handleIP() {
  server.send(200, "text/plain", WiFi.localIP().toString());
}

// ========== ESP-NOW CALLBACK ==========
void OnDataRecv(const uint8_t *mac, const uint8_t *incomingData, int len) {
  if(mac[0] != joystickMac[0] || mac[1] != joystickMac[1] || 
     mac[2] != joystickMac[2] || mac[3] != joystickMac[3] || 
     mac[4] != joystickMac[4] || mac[5] != joystickMac[5]) {
    return;
  }
  
  if(len != sizeof(joystickData)) return;
  
  memcpy(&joystickData, incomingData, sizeof(joystickData));
  executeCommand(joystickData.command);
}

// ========== TELEGRAM ALERTS ==========
void sendTelegramAlert(String message, bool isEmergency) {
  if(WiFi.status() != WL_CONNECTED) return;
  if(millis() - lastTelegramCallTime < 5000) return;
  lastTelegramCallTime = millis();
  
  String fullMessage = isEmergency ? "🚨 **EMERGENCY ALERT** 🚨\n\n" : "⚠️ **WARNING** ⚠️\n\n";
  fullMessage += message;
  fullMessage += "\n\n📍 " + getLocation();
  fullMessage += "\n⏰ " + String(millis() / 1000) + "s";
  
  if(bot.sendMessage(CHAT_ID, fullMessage, "Markdown")) {
    Serial.println("\n📱 Alert sent");
  } else {
    Serial.println("\n❌ Failed to send alert");
  }
}

// ========== ACCIDENT DETECTION ==========
void checkAccident() {
  feedWatchdog();
  
  int force = readFSR();
  float angle = getAngle();
  bool fireDetected = (digitalRead(FLAME_SENSOR_PIN) == LOW);
  
  if(millis() - lastAccidentTime < ACCIDENT_COOLDOWN) return;
  
  // Level 4: Critical - Fire + Rollover
  if(fireDetected && angle > HEAVY_ACCIDENT_ANGLE && !fireTriggered) {
    String msg = "🔴🔴 **LEVEL 4 - CRITICAL!**\n🔥 FIRE + FLIPPED!\n💥 Force: " + String(force) + "\n📐 Angle: " + String(angle, 1) + "°";
    sendTelegramAlert(msg, true);
    accidentDetected = true;
    emergencyStop = true;
    executeCommand('S');
    fireTriggered = true;
    heavyAccidentTriggered = true;
    lastAccidentTime = millis();
    updateLEDs();
    Serial.println("🔴🔴 LEVEL 4 - CRITICAL ACCIDENT DETECTED!");
  }
  // Level 3: Fire
  else if(fireDetected && !fireTriggered) {
    String msg = "🔥🔥 **LEVEL 3 - FIRE!**\n💥 Force: " + String(force);
    sendTelegramAlert(msg, true);
    accidentDetected = true;
    emergencyStop = true;
    executeCommand('S');
    fireTriggered = true;
    lastAccidentTime = millis();
    updateLEDs();
    Serial.println("🔥 LEVEL 3 - FIRE DETECTED!");
  }
  // Level 3: Rollover
  else if(angle > HEAVY_ACCIDENT_ANGLE && !heavyAccidentTriggered && mpuWorking) {
    String msg = "🚨 **LEVEL 3 - FLIPPED!**\n📐 Angle: " + String(angle, 1) + "°\n💥 Force: " + String(force);
    sendTelegramAlert(msg, true);
    accidentDetected = true;
    emergencyStop = true;
    executeCommand('S');
    heavyAccidentTriggered = true;
    lastAccidentTime = millis();
    updateLEDs();
    Serial.println("🚨 LEVEL 3 - VEHICLE FLIPPED!");
  }
  // Level 2: Moderate Accident
  else if(force > MODERATE_ACCIDENT_THRESHOLD && !moderateAccidentTriggered) {
    String msg = "⚠️ **LEVEL 2 - MODERATE ACCIDENT**\n💥 Force: " + String(force) + "\n📐 Angle: " + String(angle, 1) + "°";
    sendTelegramAlert(msg, true);
    accidentDetected = true;
    emergencyStop = true;
    executeCommand('S');
    moderateAccidentTriggered = true;
    lastAccidentTime = millis();
    updateLEDs();
    Serial.println("⚠️ LEVEL 2 - MODERATE ACCIDENT!");
  }
  // Level 1: Minor Collision - NOW SENDS TELEGRAM MESSAGE
  else if(force > MINOR_COLLISION_THRESHOLD && !minorAccidentTriggered) {
    String msg = "ℹ️ **LEVEL 1 - MINOR IMPACT**\n💥 Force: " + String(force) + "\n📐 Angle: " + String(angle, 1) + "°\n⚠️ No emergency stop - Vehicle operating normally";
    sendTelegramAlert(msg, false);  // false = warning, not emergency
    minorAccidentTriggered = true;
    lastAccidentTime = millis();
    Serial.println("ℹ️ LEVEL 1 - MINOR IMPACT (Alert sent, no stop)");
  }
  
  // Reset flags when safe
  if(angle < 30 && force < 400 && !fireDetected) {
    if(minorAccidentTriggered || moderateAccidentTriggered || heavyAccidentTriggered || fireTriggered) {
      minorAccidentTriggered = false;
      moderateAccidentTriggered = false;
      heavyAccidentTriggered = false;
      fireTriggered = false;
      accidentDetected = false;
      emergencyStop = false;
      updateLEDs();
      Serial.println("\n✅ System normal - All flags reset");
      
      // Optional: Send reset notification
      if(millis() - lastTelegramCallTime > 30000) {
        sendTelegramAlert("✅ System - Vehicle ready", false);
      }
    }
  }
  
  // Print sensors every 5 seconds
  if(millis() - lastSensorPrint > 5000) {
    Serial.println("\n┌────────────────────────────────────┐");
    Serial.printf("│ Force: %4d  Angle: %4.0f°          │\n", force, angle);
    Serial.printf("│ Flame: %-7s GPS: %-15s │\n", 
                  fireDetected ? "🔥YES" : "✓NO", 
                  gpsValid ? "✓ Fixed" : "📍 Default");
    Serial.printf("│ LED: %-7s                     │\n", emergencyStop ? "🔴 RED" : "🟢 GREEN");
    Serial.println("└────────────────────────────────────┘");
    lastSensorPrint = millis();
  }
}

// ========== TELEGRAM COMMANDS ==========
void handleTelegramMessages() {
  if(WiFi.status() != WL_CONNECTED) return;
  if(millis() - lastTelegramCheck < TELEGRAM_CHECK_INTERVAL) return;
  lastTelegramCheck = millis();
  
  int numNewMessages = bot.getUpdates(bot.last_message_received + 1);
  
  for(int i = 0; i < numNewMessages; i++) {
    String chat_id = String(bot.messages[i].chat_id);
    String text = bot.messages[i].text;
    
    if(chat_id != CHAT_ID) continue;
    text.toLowerCase();
    
    if(text == "/start") {
      bot.sendMessage(chat_id, "🤖 Smart Car Online\n🌐 Web: http://" + WiFi.localIP().toString(), "Markdown");
    }
    else if(text == "/status") {
      int force = readFSR();
      float angle = getAngle();
      updateGPS();
      
      String status = "📊 *VEHICLE STATUS*\n";
      status += "Command: " + currentCommand + "\n";
      status += "Emergency: " + String(emergencyStop ? "ACTIVE" : "Normal") + "\n";
      status += "Force: " + String(force) + "\n";
      status += "Angle: " + String(angle, 0) + "°\n";
      status += "GPS: " + String(gpsValid ? "Fixed ✓" : "Default Location") + "\n";
      status += "LED: " + String(emergencyStop ? "🔴 RED" : "🟢 GREEN");
      bot.sendMessage(chat_id, status, "Markdown");
    }
    else if(text == "/location") {
      bot.sendMessage(chat_id, "📍 " + getLocation(), "Markdown");
    }
    else if(text == "/stop") {
      executeCommand('S');
      bot.sendMessage(chat_id, "⏹️ Car stopped", "Markdown");
    }
    else if(text == "/reset") {
      emergencyStop = false;
      accidentDetected = false;
      minorAccidentTriggered = moderateAccidentTriggered = heavyAccidentTriggered = fireTriggered = false;
      updateLEDs();
      bot.sendMessage(chat_id, "✅ Emergency reset", "Markdown");
    }
    else if(text == "/help") {
      String help = "*COMMANDS*\n";
      help += "/status - Vehicle status\n";
      help += "/location - Current location\n";
      help += "/stop - Emergency stop\n";
      help += "/reset - Reset emergency\n";
      help += "/help - This menu\n\n";
      help += "🌐 *Web Control:* http://" + WiFi.localIP().toString();
      bot.sendMessage(chat_id, help, "Markdown");
    }
  }
}

// ========== CHECK WIFI AND RECONNECT ==========
void checkWiFi() {
  if(millis() - lastWifiCheck < 30000) return;
  lastWifiCheck = millis();
  
  if(WiFi.status() != WL_CONNECTED) {
    Serial.println("\n📡 WiFi disconnected! Reconnecting...");
    WiFi.disconnect();
    WiFi.begin(ssid, pass);
    
    int attempts = 0;
    while(WiFi.status() != WL_CONNECTED && attempts < 20) {
      delay(500);
      attempts++;
      feedWatchdog();
    }
    
    if(WiFi.status() == WL_CONNECTED) {
      Serial.println("WiFi reconnected ✓");
      Serial.print("New IP: ");
      Serial.println(WiFi.localIP());
    }
  }
}

// ========== SETUP ==========
void setup() {
  Serial.begin(115200);
  delay(1000);
  
  Serial.println("\n╔════════════════════════════════════╗");
  Serial.println("║     SMART CAR SYSTEM BOOTING       ║");
  Serial.println("╚════════════════════════════════════╝\n");
  
  // Initialize pins
  pinMode(LED_GREEN, OUTPUT);
  pinMode(LED_RED, OUTPUT);
  pinMode(IN1, OUTPUT); 
  pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT); 
  pinMode(IN4, OUTPUT);
  pinMode(FLAME_SENSOR_PIN, INPUT);
  pinMode(FSR_PIN, INPUT);
  
  // Stop motors initially
  executeCommand('S');
  updateLEDs();
  Serial.println("✓ Motors & LEDs initialized");
  
  // Initialize I2C for MPU6050
  Wire.begin();
  delay(100);
  initMPU6050();
  
  // Initialize GPS
  gpsSerial.begin(9600, SERIAL_8N1, 16, 17);
  Serial.println("✓ GPS initialized (Using default location until fix)");
  
  // Connect to WiFi
  Serial.print("WiFi: Connecting");
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, pass);
  int attempts = 0;
  while(WiFi.status() != WL_CONNECTED && attempts < 30) {
    delay(500);
    Serial.print(".");
    attempts++;
    feedWatchdog();
  }
  
  if(WiFi.status() == WL_CONNECTED) {
    Serial.println(" Connected ✓");
    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println(" Failed! Running offline mode");
  }
  
  // Initialize ESP-NOW
  Serial.print("ESP-NOW: ");
  if(esp_now_init() == ESP_OK) {
    esp_now_register_recv_cb(OnDataRecv);
    Serial.println("Ready ✓");
  } else {
    Serial.println("Failed!");
  }
  
  // Initialize Web Server
  server.on("/", handleRoot);
  server.on("/control", handleControl);
  server.on("/status", handleStatus);
  server.on("/ip", handleIP);
  server.begin();
  Serial.println("✓ Web server started");
  
  if(WiFi.status() == WL_CONNECTED) {
    Serial.print("🌐 Web Control: http://");
    Serial.println(WiFi.localIP());
  }
  
  // Initialize Blynk & Telegram
  Blynk.config(BLYNK_AUTH_TOKEN);
  Blynk.connect(1000);
  secured_client.setInsecure();
  Serial.println("✓ Telegram ready");
  
  // Set timers
  timer.setInterval(300L, checkAccident);
  
  // Initial GPS read
  updateGPS();
  
  Serial.println("\n╔════════════════════════════════════╗");
  Serial.println("║        SYSTEM READY!               ║");
  Serial.println("╠════════════════════════════════════╣");
  Serial.println("║ 🎮 Joystick Connected              ║");
  Serial.println("║ 🌐 Web Control Available           ║");
  Serial.println("║ 📱 Telegram: /help                 ║");
  Serial.println("║ 🟢 GREEN LED - Normal              ║");
  Serial.println("║ 🔴 RED LED - Emergency             ║");
  Serial.println("║ 📍 GPS: Using default if needed    ║");
  Serial.println("║ ⚠️ Minor impacts send alerts       ║");
  Serial.println("╚════════════════════════════════════╝\n");
  
  delay(1000);
  
  if(WiFi.status() == WL_CONNECTED) {
    String msg = "✅ Car System Online\n";
    msg += "🌐 Web: http://" + WiFi.localIP().toString() + "\n";
    msg += "📍 GPS: " + String(gpsValid ? "Fixed ✓" : "Using default location") + "\n";
    msg += "🎮 Ready to drive\n";
    msg += "⚠️ Minor impacts will send alerts";
    sendTelegramAlert(msg, false);
  }
}

// ========== MAIN LOOP ==========
void loop() {
  feedWatchdog();
  Blynk.run();
  timer.run();
  handleTelegramMessages();
  server.handleClient();
  updateGPS();
  checkWiFi();
  
  delay(TASK_DELAY_MS);
}