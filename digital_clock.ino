#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <DHT.h>
#include <time.h>

// Wi-Fi
const char* ssid = "403CLASS";
const char* password = "403CLASS";

// 한국 시간
const long gmtOffset_sec = 9 * 3600;
const int daylightOffset_sec = 0;

// LCD
LiquidCrystal_I2C lcd(0x27, 16, 2);

// DHT11
#define DHTPIN D6
#define DHTTYPE DHT11
DHT dht(DHTPIN, DHTTYPE);

// 부저
#define BUZZER_PIN D5

// 웹 서버
ESP8266WebServer server(80);

// 일반 화면 전환
unsigned long previousMillis = 0;
const unsigned long screenInterval = 5000;
int screenMode = 0;

// 집중 및 휴식 시간 (25분 / 5분)
const unsigned long focusDuration = 25UL * 60UL * 1000UL;
const unsigned long breakDuration = 5UL * 60UL * 1000UL;

// 타이머 상태
enum TimerState {
  TIMER_IDLE,
  TIMER_FOCUS,
  TIMER_BREAK,
  TIMER_BREAK_DONE
};

TimerState timerState = TIMER_IDLE;

unsigned long timerStart = 0;
unsigned long timerDuration = 0;

// LCD 관리
bool timerScreenShown = false;
unsigned long lastTimerDisplaySecond = 999999;

// 집중 종료 부저 관리
bool focusBeepActive = false;
int focusBeepStep = 0;
unsigned long focusBeepMillis = 0;
const unsigned long beepInterval = 200;

// 시간 표시
String formatTime(unsigned long seconds) {
  char buffer[6];

  snprintf(buffer, sizeof(buffer), "%02lu:%02lu",
           seconds / 60, seconds % 60);

  return String(buffer);
}


// 집중 종료 부저 4회
void serviceFocusBeep() {

  if (!focusBeepActive) {
    return;
  }

  unsigned long now = millis();

  if (now - focusBeepMillis < beepInterval) {
    return;
  }

  focusBeepMillis = now;

  if (focusBeepStep % 2 == 0) {
    tone(BUZZER_PIN, 2000);
  } else {
    noTone(BUZZER_PIN);
  }

  focusBeepStep++;

  if (focusBeepStep >= 8) {
    noTone(BUZZER_PIN);
    focusBeepActive = false;
  }
}


// 남은 시간 계산 및 자동 전환
unsigned long getRemainingTime() {

  if (timerState != TIMER_FOCUS &&
      timerState != TIMER_BREAK) {
    return 0;
  }

  unsigned long elapsed = millis() - timerStart;

  if (elapsed >= timerDuration) {

    if (timerState == TIMER_FOCUS) {

      // 집중 종료 → 자동 휴식 시작
      timerState = TIMER_BREAK;
      timerStart = millis();
      timerDuration = breakDuration;

      // 집중 종료 부저 4회 시작
      focusBeepActive = true;
      focusBeepStep = 0;
      focusBeepMillis = millis() - beepInterval;

    }
    else if (timerState == TIMER_BREAK) {

      // 휴식 종료 → 알람 상태 유지
      timerState = TIMER_BREAK_DONE;

      focusBeepActive = false;

      // 부저 계속 울림
      tone(BUZZER_PIN, 2000);
    }

    return timerState == TIMER_BREAK
           ? (timerDuration + 999) / 1000 : 0;
  }

  return (timerDuration - elapsed + 999) / 1000;
}

// 스마트폰 웹페이지
String makePage() {
  String page = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta charset="UTF-8">
<title>Digital Clock</title>

<style>
body {
  font-family: Arial;
  text-align: center;
  background: #f5f2ea;
  color: #294c3b;
  padding: 25px;
}

.card {
  background: white;
  padding: 25px;
  border-radius: 15px;
  max-width: 350px;
  margin: 0 auto 20px auto;
}

button {
  padding: 14px 25px;
  margin: 8px;
  border: none;
  border-radius: 8px;
  background: #294c3b;
  color: white;
  font-size: 17px;
}

#timer {
  font-size: 42px;
  margin: 20px;
}

.help-card {
  text-align: left;
  font-size: 14px;
  line-height: 1.6;
}

.help-card h3 {
  text-align: center;
  margin-top: 0;
  margin-bottom: 15px;
  font-size: 18px;
}

.help-item {
  margin-bottom: 12px;
}

.help-item strong {
  display: block;
  margin-bottom: 2px;
}

.notice-box {
  background: #f5f2ea;
  padding: 12px 15px;
  border-radius: 10px;
  margin-top: 15px;
}

.notice-box strong {
  display: block;
  margin-bottom: 6px;
}

.notice-box ul {
  margin: 0;
  padding-left: 18px;
}

.notice-box li {
  margin-bottom: 4px;
}
</style>
</head>

<body>
<div class="card">
<h2>Digital Clock</h2>
<p id="phase">Ready</p>

<div id="timer">25:00</div>

<button onclick="startTimer()">Start 25 min</button>
<button onclick="stopTimer()">Stop</button>

<p id="status">Ready</p>
</div>

<div class="card help-card">
<h3>웹사이트 사용 도움말</h3>

<div class="help-item">
<strong>1. 타이머 시작</strong>
시작 버튼을 누르면 25분 집중 타이머가 시작됩니다. 타이머의 남은 시간은 웹사이트에서 확인할 수 있습니다.
</div>

<div class="help-item">
<strong>2. 집중 시간 종료</strong>
집중 시간이 끝나면 부저가 4회 울리고, 별도의 조작 없이 5분 휴식 타이머가 자동으로 시작됩니다.
</div>

<div class="help-item">
<strong>3. 휴식 시간 종료</strong>
휴식 시간이 끝나면 부저가 계속 울립니다. 스마트폰 웹사이트에서 정지 버튼을 눌러 알림을 종료할 수 있습니다.
</div>

<div class="help-item">
<strong>4. 타이머 정지</strong>
진행 중인 타이머를 중단하고 싶을 때 정지 버튼을 누르면 타이머가 종료되고 일반 시계 화면으로 돌아갑니다.
</div>

<div class="help-item">
<strong>5. 연결 안내</strong>
스마트폰과 디지털 시계가 동일한 Wi-Fi 네트워크에 연결되어 있어야 웹사이트에서 타이머를 제어할 수 있습니다.
</div>

<div class="notice-box">
<strong>사용 전 확인사항</strong>
<ul>
<li>타이머를 사용하기 전에 Wi-Fi 연결 상태를 확인해 주세요.</li>
<li>집중 시간은 25분, 휴식 시간은 5분으로 설정되어 있습니다.</li>
<li>휴식 종료 후에는 정지 버튼을 눌러야 부저가 꺼집니다.</li>
</ul>
</div>
</div>

<script>
async function updateStatus() {
  try {
    const response = await fetch('/status');
    const data = await response.json();

    document.getElementById('timer').innerText = data.time;
    document.getElementById('status').innerText = data.status;
    document.getElementById('phase').innerText = data.phase;
  } catch (error) {
    document.getElementById('status').innerText = 'Connection Error';
  }
}

async function startTimer() {
  await fetch('/start');
  updateStatus();
}

async function stopTimer() {
  await fetch('/stop');
  updateStatus();
}

setInterval(updateStatus, 500);
updateStatus();
</script>

</body>
</html>
)rawliteral";

  return page;
}

// 메인 페이지
void handleRoot() {
  server.send(200, "text/html; charset=utf-8", makePage());
}

// 타이머 시작
void handleStart() {

  noTone(BUZZER_PIN);
  digitalWrite(BUZZER_PIN, LOW);

  focusBeepActive = false;
  focusBeepStep = 0;

  timerStart = millis();
  timerDuration = focusDuration;
  timerState = TIMER_FOCUS;

  timerScreenShown = false;
  lastTimerDisplaySecond = 999999;

  server.send(200, "text/plain", "Started");
}

// 타이머 정지
void handleStop() {

  timerState = TIMER_IDLE;

  focusBeepActive = false;
  focusBeepStep = 0;

  noTone(BUZZER_PIN);
  digitalWrite(BUZZER_PIN, LOW);

  timerScreenShown = false;
  lastTimerDisplaySecond = 999999;

  server.send(200, "text/plain", "Stopped");
}

// 스마트폰 상태 전송
void handleStatus() {

  unsigned long remaining = 25 * 60;

  if (timerState == TIMER_FOCUS ||
      timerState == TIMER_BREAK) {
    remaining = getRemainingTime();
  }

  String phase = "Ready";
  String status = "Ready";

  if (timerState == TIMER_FOCUS) {
    phase = "Focus Time";
    status = "Focusing...";
  }
  else if (timerState == TIMER_BREAK) {
    phase = "Break Time";
    status = "Take a break!";
  }
  else if (timerState == TIMER_BREAK_DONE) {
    phase = "Break Complete";
    status = "Press STOP on phone";
  }

  String json = "{\"time\":\"" + formatTime(remaining) +
                "\",\"phase\":\"" + phase +
                "\",\"status\":\"" + status + "\"}";

  server.send(200, "application/json", json);
}

// 초기 설정
void setup() {

  Serial.begin(115200);

  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  Wire.begin(D2, D1);

  lcd.init();
  lcd.backlight();

  dht.begin();

  lcd.setCursor(0, 0);
  lcd.print("Digital Clock");

  lcd.setCursor(0, 1);
  lcd.print("Connecting...");

  WiFi.begin(ssid, password);

  unsigned long wifiStart = millis();

  while (WiFi.status() != WL_CONNECTED &&
         millis() - wifiStart < 20000) {
    delay(500);
    Serial.print(".");
  }

  if (WiFi.status() == WL_CONNECTED) {

    Serial.println();
    Serial.println("WiFi Connected!");

    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());

    configTime(gmtOffset_sec, daylightOffset_sec,
               "time.google.com",
               "time.cloudflare.com");

    server.on("/", handleRoot);
    server.on("/start", handleStart);
    server.on("/stop", handleStop);
    server.on("/status", handleStatus);

    server.begin();

    Serial.println("Web Server Started!");

  } else {
    Serial.println("WiFi Connection Failed!");
  }

  lcd.clear();

  // 시작 화면을 날짜와 시간으로 설정
  screenMode = 0;
  previousMillis = millis();

  // LCD 첫 화면 표시
  time_t now = time(nullptr);

  if (now >= 1700000000) {

    struct tm timeinfo;
    localtime_r(&now, &timeinfo);

    char dateBuffer[17];
    char timeBuffer[17];

    snprintf(dateBuffer, sizeof(dateBuffer),
      "%04d-%02d-%02d",
      timeinfo.tm_year + 1900,
      timeinfo.tm_mon + 1,
      timeinfo.tm_mday);

    snprintf(timeBuffer, sizeof(timeBuffer),
      "%02d:%02d:%02d",
      timeinfo.tm_hour,
      timeinfo.tm_min,
      timeinfo.tm_sec);

    lcd.setCursor(0, 0);
    lcd.print(dateBuffer);

    lcd.setCursor(0, 1);
    lcd.print(timeBuffer);
  }
}

// 반복 실행
void loop() {

  server.handleClient();

  // 집중 또는 휴식 타이머
  if (timerState == TIMER_FOCUS ||
      timerState == TIMER_BREAK ||
      timerState == TIMER_BREAK_DONE) {

    unsigned long remaining = getRemainingTime();

    // 집중 종료 부저 처리
    serviceFocusBeep();

    if (!timerScreenShown) {
      lcd.clear();
      timerScreenShown = true;
      lastTimerDisplaySecond = 999999;
    }

    // 휴식 완료 알람 화면
    if (timerState == TIMER_BREAK_DONE) {

      if (lastTimerDisplaySecond != 999998) {

        lcd.clear();

        lcd.setCursor(0, 0);
        lcd.print("BREAK TIME OVER");

        lcd.setCursor(0, 1);
        lcd.print("STOP ON PHONE");

        lastTimerDisplaySecond = 999998;
      }
    }

    // 집중 또는 휴식 시간 표시
    else if (remaining != lastTimerDisplaySecond) {

      lastTimerDisplaySecond = remaining;

      lcd.setCursor(0, 0);

      if (timerState == TIMER_FOCUS) {
        lcd.print("FOCUS TIMER    ");
      } else {
        lcd.print("BREAK TIMER    ");
      }

      lcd.setCursor(0, 1);
      lcd.print("Time: ");
      lcd.print(formatTime(remaining));
      lcd.print("   ");
    }

    delay(10);
    return;
  }

  // 일반 화면 복귀
  if (timerScreenShown) {
    lcd.clear();
    timerScreenShown = false;
    previousMillis = millis();

    screenMode = 0;
  }

  unsigned long currentMillis = millis();

  if (currentMillis - previousMillis >= screenInterval) {
    previousMillis = currentMillis;
    screenMode = (screenMode + 1) % 3;
    lcd.clear();
  }

  // 날짜와 시간
  if (screenMode == 0) {

    time_t now = time(nullptr);

    if (now >= 1700000000) {

      struct tm timeinfo;
      localtime_r(&now, &timeinfo);

      char dateBuffer[17];
      char timeBuffer[17];

      snprintf(dateBuffer, sizeof(dateBuffer),
        "%04d-%02d-%02d",
        timeinfo.tm_year + 1900,
        timeinfo.tm_mon + 1,
        timeinfo.tm_mday);

      snprintf(timeBuffer, sizeof(timeBuffer),
        "%02d:%02d:%02d",
        timeinfo.tm_hour,
        timeinfo.tm_min,
        timeinfo.tm_sec);

      lcd.setCursor(0, 0);
      lcd.print(dateBuffer);

      lcd.setCursor(0, 1);
      lcd.print(timeBuffer);
    }
  }

  // 온도와 습도
  else if (screenMode == 1) {

    float humidity = dht.readHumidity();
    float temperature = dht.readTemperature();

    lcd.setCursor(0, 0);

    if (isnan(humidity) || isnan(temperature)) {
      lcd.print("Sensor Error");
    } else {
      lcd.print("Temp: ");
      lcd.print(temperature, 1);
      lcd.print(" C    ");

      lcd.setCursor(0, 1);
      lcd.print("Humidity: ");
      lcd.print(humidity, 1);
      lcd.print("%   ");
    }
  }

  // Wi-Fi 상태
  else if (screenMode == 2) {

    lcd.setCursor(0, 0);

    if (WiFi.status() == WL_CONNECTED) {
      lcd.print("WiFi: CONNECTED");

      lcd.setCursor(0, 1);
      lcd.print(WiFi.localIP());
    } else {
      lcd.print("WiFi: OFF");

      lcd.setCursor(0, 1);
      lcd.print("No Connection");
    }
  }

  delay(10);
}
