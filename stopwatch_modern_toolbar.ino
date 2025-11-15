#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <LittleFS.h>
#include <ArduinoJson.h>

// CONFIG
#define WIFI_SSID "Telkomsel 5G"
#define WIFI_PASS "12345678"
#define ADMIN_PASS "hozinking"
#define SAVE_INTERVAL_MS 1000
#define UI_UPDATE_MS 500
#define LED_PIN D4 // onboard LED (active LOW)

ESP8266WebServer server(80);

unsigned long startMillis = 0;
unsigned long savedElapsed = 0;
bool running = false;
unsigned long lastSaveMillis = 0;

// LED blink timing state machine
unsigned long lastBlinkMillis = 0;
int blinkPhase = 0; // 0..3 phases for two quick blinks per second
// phases durations in ms: 100 on, 150 off, 100 on, 650 off (total 1000ms)
const unsigned long phaseDurations[4] = {100, 150, 100, 650};
const bool phaseLedOn[4] = {true, false, true, false};

const char* DATA_FILE = "/stopwatch.json";

void saveData() {
  StaticJsonDocument<256> doc;
  unsigned long currentElapsed = savedElapsed + (running ? (millis() - startMillis) : 0);
  doc["elapsed"] = currentElapsed;
  doc["running"] = running;
  doc["lastSave"] = millis();
  File f = LittleFS.open(DATA_FILE, "w");
  if (!f) return;
  serializeJson(doc, f);
  f.close();
}

void loadData() {
  if (!LittleFS.exists(DATA_FILE)) return;
  File f = LittleFS.open(DATA_FILE, "r");
  if (!f) return;
  StaticJsonDocument<256> doc;
  DeserializationError err = deserializeJson(doc, f);
  if (!err) {
    savedElapsed = doc["elapsed"] | 0UL;
    running = doc["running"] | false;
  }
  f.close();
}

String formatTime(unsigned long ms) {
  unsigned long totalSec = ms / 1000;
  unsigned long days = totalSec / 86400UL;
  unsigned long hours = (totalSec % 86400UL) / 3600UL;
  unsigned long minutes = (totalSec % 3600UL) / 60UL;
  unsigned long seconds = totalSec % 60UL;

  String out = "";
  if (days > 0) {
    out += String(days) + " hari ";
  }
  if (days > 0 || hours > 0) {
    if (hours < 10) out += "0";
    out += String(hours) + ":";
  }
  if (days > 0 || hours > 0 || minutes > 0) {
    if (minutes < 10) out += "0";
    out += String(minutes) + ":";
  }
  if (seconds < 10) out += "0";
  out += String(seconds);
  return out;
}

unsigned long currentElapsedMillis() {
  return savedElapsed + (running ? (millis() - startMillis) : 0);
}

void handleRoot() {
  String html = R"rawliteral(
  <!doctype html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>
  <title>Server Online</title>
  <link href='https://fonts.googleapis.com/css2?family=Poppins:wght@300;400;600;700&display=swap' rel='stylesheet'>
  <style>
    :root{--bg1:#0b0c10;--bg2:#111318;--card:#12151a;--accent:#66fcf1;--muted:#c5c6c7;}
    html,body{height:100%;margin:0;font-family:'Poppins',sans-serif;background:linear-gradient(135deg,var(--bg1),var(--bg2));color:var(--muted);-webkit-font-smoothing:antialiased}
    /* toolbar */
    .topbar{position:fixed;top:0;left:0;right:0;height:64px;display:flex;align-items:center;justify-content:space-between;padding:0 16px;background:rgba(20,24,28,0.55);backdrop-filter:blur(6px);box-shadow:0 6px 18px rgba(0,0,0,0.6);z-index:10}
    .brand{display:flex;align-items:center;gap:12px}
    .logo{width:40px;height:40px;border-radius:8px;background:linear-gradient(135deg,#0f8b8f,#66fcf1);display:flex;align-items:center;justify-content:center;color:#071013;font-weight:700;box-shadow:0 4px 10px rgba(0,0,0,0.4)}
    .title{font-weight:600;font-size:18px;color:var(--muted)}
    .toolbar-right{display:flex;align-items:center;gap:10px}
    .icon-btn{background:transparent;border:1px solid rgba(102,252,241,0.08);padding:8px 10px;border-radius:10px;color:var(--muted);cursor:pointer;transition:all .18s ease}
    .icon-btn:hover{transform:translateY(-2px);box-shadow:0 6px 20px rgba(102,252,241,0.06);border-color:rgba(102,252,241,0.18);color:var(--accent)}
    .led-dot{width:12px;height:12px;border-radius:50%;background:#123;box-shadow:0 0 10px rgba(0,0,0,0.3);display:inline-block;margin-right:6px}
    /* main card */
    .wrap{display:flex;align-items:center;justify-content:center;height:100vh;padding-top:64px;box-sizing:border-box}
    .card{width:min(880px,92%);background:rgba(18,21,26,0.6);border-radius:14px;padding:34px;box-shadow:0 12px 48px rgba(0,0,0,0.6);display:flex;flex-direction:column;align-items:center;gap:18px}
    .time{font-size:64px;color:var(--accent);font-weight:600;letter-spacing:1px}
    .sub{color:rgba(197,198,199,0.8);font-size:14px}
    .admin-btn{position:fixed;top:14px;right:14px;background:transparent;border:none;color:var(--muted);cursor:pointer;padding:8px 10px;border-radius:10px;font-weight:600}
    .admin-btn:hover{color:var(--accent);transform:translateY(-2px)}
    @media(max-width:480px){.time{font-size:40px}.card{padding:20px}}
  </style>
  </head><body>
  <div class="topbar"><div class="brand"><div class="logo">BHTV</div><div class="title">Server uptime online</div></div>
  <div class="toolbar-right"><span id="led" class="led-dot"></span><button class="icon-btn" onclick="location.href='/admin'">Admin</button></div></div>
  <div class="wrap"><div class="card"><div class="time" id="t">--:--</div><div class="sub">Panel Server Uptime</div></div></div>
  <script>
    const UI_UPDATE_MS = )rawliteral" + String(UI_UPDATE_MS) + R"rawliteral(;
    async function upd(){ try{ const r=await fetch('/time'); document.getElementById('t').innerText = await r.text(); }catch(e){ console.log('err',e);} }
    upd(); setInterval(upd, UI_UPDATE_MS);
    // LED dot pulse: request /ledstate for blink sync (or use local animation)
    // We'll poll a simple endpoint that returns "1" if LED is ON, "0" if OFF.
    async function updLed(){ try{ const r=await fetch('/led'); const t=await r.text(); document.getElementById('led').style.background = t.trim()=='1' ? 'radial-gradient(circle at 30% 30%, #66fcf1, #0f8b8f)' : '#123'; }catch(e){} }
    updLed(); setInterval(updLed, 120);
  </script>
  </body></html>
  )rawliteral";
  server.send(200, "text/html", html);
}

void handleTime() {
  unsigned long el = currentElapsedMillis();
  server.send(200, "text/plain", formatTime(el));
}

// returns "1" or "0" depending on LED physical state to sync UI dot
void handleLedState() {
  // determine current led on/off according to blinkPhase and phaseLedOn
  bool ledOn = false;
  // blinkPhase is updated in loop(); we can map led state from blinkPhase
  // but since server runs in same MCU, use millis logic same as loop.
  unsigned long now = millis();
  unsigned long elapsed = (now - lastBlinkMillis);
  // compute virtual phase by advancing from lastBlinkMillis
  unsigned long acc = 0;
  int ph = blinkPhase;
  unsigned long t = now;
  // Simpler: recreate pattern using modulo of 1000
  unsigned long m = now % 1000;
  if (m < 100) ledOn = true;
  else if (m < 250) ledOn = false;
  else if (m < 350) ledOn = true;
  else ledOn = false;
  server.send(200, "text/plain", ledOn ? "1" : "0");
}

void handleAdmin() {
  // admin with fast prompt
  String html;
  html += "<!doctype html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>";
  html += "<title>Admin</title><style>body{background:#0b0c10;color:#c5c6c7;font-family:Poppins, sans-serif;text-align:center} .card{margin:10vh auto;background:#1f2833;padding:20px;border-radius:12px;max-width:420px;} button{padding:10px 14px;margin:6px;border-radius:8px;border:none;background:#45a29e;color:#0b0c10;font-weight:700}</style></head><body>";
  html += "<div class='card'><h2>Stopwatch Admin</h2><div id='status' style='font-size:20px;margin-bottom:10px'>--:--</div>";
  html += "<div id='controls' style='display:none;'><form action='/start' method='POST' style='display:inline'><button>Start</button></form>";
  html += "<form action='/stop' method='POST' style='display:inline'><button>Stop</button></form>";
  html += "<form action='/reset' method='POST' style='display:inline'><button>Reset</button></form></div></div>";
  html += "<script>var p = prompt('Masukkan password admin:'); if(p == '" + String(ADMIN_PASS) + "') { document.getElementById('controls').style.display='block'; } else { alert('Password salah!'); document.body.innerHTML='<h2 style=color:#c5c6c7;margin-top:40vh>⚠️ Password salah</h2>'; }</script>";
  html += "<script>async function upd(){const r=await fetch('/time');document.getElementById('status').innerText = await r.text();}upd();setInterval(upd, " + String(UI_UPDATE_MS) + ");</script></body></html>";
  server.send(200, "text/html", html);
}

void handleStart() {
  if (!running) {
    startMillis = millis();
    running = true;
  }
  server.sendHeader("Location", "/admin");
  server.send(303);
}

void handleStop() {
  if (running) {
    savedElapsed += millis() - startMillis;
    running = false;
    saveData();
  }
  server.sendHeader("Location", "/admin");
  server.send(303);
}

void handleReset() {
  savedElapsed = 0;
  running = false;
  if (LittleFS.exists(DATA_FILE)) LittleFS.remove(DATA_FILE);
  server.sendHeader("Location", "/admin");
  server.send(303);
}

void setup() {
  Serial.begin(115200);
  delay(100);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH); // LED off (active LOW)
  if (!LittleFS.begin()) {
    Serial.println("LittleFS mount failed!");
  }
  WiFi.softAP(WIFI_SSID, WIFI_PASS);
  Serial.print("AP IP: "); Serial.println(WiFi.softAPIP());
  loadData();
  if (running) startMillis = millis();
  server.on("/", HTTP_GET, handleRoot);
  server.on("/time", HTTP_GET, handleTime);
  server.on("/led", HTTP_GET, handleLedState);
  server.on("/admin", HTTP_GET, handleAdmin);
  server.on("/start", HTTP_POST, handleStart);
  server.on("/stop", HTTP_POST, handleStop);
  server.on("/reset", HTTP_POST, handleReset);
  server.begin();
  Serial.println("Server ready");
  lastBlinkMillis = millis();
  blinkPhase = 0;
}

void loop() {
  server.handleClient();
  unsigned long now = millis();
  // LED non-blocking state machine
  if (now - lastBlinkMillis >= phaseDurations[blinkPhase]) {
    lastBlinkMillis = now;
    blinkPhase = (blinkPhase + 1) % 4;
  }
  bool ledOn = phaseLedOn[blinkPhase];
  // LED is active LOW on Wemos -> LOW turns it on
  digitalWrite(LED_PIN, ledOn ? LOW : HIGH);

  // autosave
  if (running && now - lastSaveMillis >= SAVE_INTERVAL_MS) {
    saveData();
    lastSaveMillis = now;
  }
}
