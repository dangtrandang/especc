#include "WebManager.h"
#include <ArduinoJson.h>
#include <Update.h>

namespace {
const char INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="vi">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>TS-ESP32-S3 Control Panel</title>
<style>
:root{--bg:#0d1117;--card:#161b22;--bd:#30363d;--tx:#e6edf3;--mut:#8b949e;--ac:#58a6ff;--ok:#3fb950;--warn:#d29922;--err:#f85149}
*{box-sizing:border-box}
body{margin:0;padding:14px;font-family:system-ui,-apple-system,sans-serif;background:var(--bg);color:var(--tx)}
h1{margin:0 0 12px;font-size:20px;display:flex;justify-content:space-between;align-items:center}
.badge{font-size:12px;padding:3px 8px;border-radius:99px;background:#21262d;border:1px solid var(--bd);color:var(--ac)}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(290px,1fr));gap:12px}
.card{background:var(--card);border:1px solid var(--bd);border-radius:10px;padding:12px}
.card h2{margin:0 0 10px;font-size:14px;color:var(--ac);text-transform:uppercase;letter-spacing:.5px}
.row{display:flex;justify-content:space-between;align-items:center;margin:6px 0;gap:8px;font-size:14px}
.val{font-weight:600}
input,select,button{background:#0d1117;color:var(--tx);border:1px solid var(--bd);border-radius:6px;padding:6px 10px;font-size:13px}
input[type=range]{padding:0;flex:1}
input[type=text],input[type=password],input[type=file]{width:100%}
button{background:#21262d;cursor:pointer;font-weight:600}
button:hover{border-color:var(--ac)}
button.pri{background:#1f6feb;border-color:#1f6feb;color:#fff}
button.ok{background:#238636;border-color:#238636;color:#fff}
button.err{background:#da3633;border-color:#da3633;color:#fff}
.btns{display:flex;gap:6px;flex-wrap:wrap;margin-top:8px}
.ent{display:flex;justify-content:space-between;align-items:center;padding:6px 8px;background:#0d1117;border:1px solid var(--bd);border-radius:6px;margin:5px 0;font-size:13px}
.mut{color:var(--mut);font-size:12px}
.prog{width:100%;height:10px;background:#0d1117;border:1px solid var(--bd);border-radius:99px;overflow:hidden;margin-top:8px}
.prog>div{height:100%;width:0;background:var(--ok);transition:width .2s}
.chg{color:var(--warn)}
.full{color:var(--ok)}
</style>
</head>
<body>
<h1><span>TS-ESP32-S3 Webroot</span><span id="topBadge" class="badge">Connecting...</span></h1>
<div class="grid">

<div class="card">
  <h2>System &amp; Power</h2>
  <div class="row"><span>Clock</span><span id="clk" class="val">--</span></div>
  <div class="row"><span>Battery / Charge</span><span id="pwr" class="val">--</span></div>
  <div class="row"><span>Wi-Fi</span><span id="wifi" class="val">--</span></div>
  <div class="row"><span>Free Heap / Uptime</span><span id="sys" class="val">--</span></div>
  <div class="btns">
    <button onclick="post('/api/wifi',{ntp:true})">Sync NTP</button>
    <button class="err" onclick="if(confirm('Reboot ESP32?'))post('/api/system',{reboot:true})">Reboot</button>
  </div>
</div>

<div class="card">
  <h2>Sensors (Live)</h2>
  <div class="row"><span>BMP280 Temp</span><span id="temp" class="val">--</span></div>
  <div class="row"><span>BMP280 Pressure</span><span id="press" class="val">--</span></div>
  <div class="row"><span>QMI8658 Accel (g)</span><span id="acc" class="val">--</span></div>
  <div class="row"><span>QMI8658 Gyro (dps)</span><span id="gyr" class="val">--</span></div>
</div>

<div class="card">
  <h2>Display, Rotate &amp; Timeout</h2>
  <div class="row"><span>Brightness (<b id="blVal">80</b>%)</span><input id="bl" type="range" min="10" max="100" step="10" onchange="post('/api/display',{brightness:+this.value})"></div>
  <div class="row"><span>Screen Rotate</span>
    <select id="rot" onchange="post('/api/display',{rotation:+this.value})">
      <option value="1">Normal (0°)</option>
      <option value="3">Flipped (180°)</option>
    </select>
  </div>
  <div class="row"><span>Screen Timeout</span>
    <select id="scrTo" onchange="post('/api/display',{timeout:+this.value})">
      <option value="0">Never (OFF)</option>
      <option value="15">15 sec</option>
      <option value="30">30 sec</option>
      <option value="60">60 sec</option>
      <option value="120">120 sec</option>
    </select>
  </div>
  <div class="row"><span>Wallpaper</span>
    <select id="wall" onchange="post('/api/display',{wallpaper:+this.value})">
      <option value="0">Night Sky</option>
      <option value="1">Cyber Grid</option>
      <option value="2">Sunset</option>
      <option value="3">Minimal</option>
    </select>
  </div>
  <div class="row"><span>Clock Mode</span>
    <select id="clk24" onchange="post('/api/display',{clock24h:this.value==='1'})">
      <option value="1">24H</option>
      <option value="0">12H</option>
    </select>
  </div>
  <div class="btns">
    <button class="ok" onclick="post('/api/display',{wake:true})">Wake Screen</button>
    <button onclick="post('/api/display',{sleep:true})">Sleep Now</button>
    <button class="pri" onclick="post('/api/display',{rotation:g('rot').value==='1'?3:1})">Flip 180°</button>
  </div>
</div>

<div class="card">
  <h2>Firmware OTA Update</h2>
  <div class="mut">Chọn file <code>firmware.bin</code> để nạp không dây qua Wi-Fi (OTA).</div>
  <div class="row"><input id="otaFile" type="file" accept=".bin"></div>
  <div class="btns">
    <button id="otaBtn" class="pri" onclick="uploadOta()">Upload &amp; Update OTA</button>
  </div>
  <div class="prog"><div id="otaBar"></div></div>
  <div id="otaMsg" class="mut" style="margin-top:6px">Ready</div>
</div>

<div class="card">
  <h2>Haptic Motor (GPIO15 PWM)</h2>
  <div class="row"><span>Enabled</span>
    <select id="hapEn" onchange="post('/api/haptic',{enabled:this.value==='1'})">
      <option value="1">ON</option><option value="0">OFF</option>
    </select>
  </div>
  <div class="row"><span>Power (<b id="hapIntVal">80</b>%)</span><input id="hapInt" type="range" min="20" max="100" step="20" onchange="post('/api/haptic',{intensity:+this.value})"></div>
  <div class="row"><span>Duration (<b id="hapDurVal">45</b>ms)</span><input id="hapDur" type="range" min="20" max="120" step="20" onchange="post('/api/haptic',{duration:+this.value})"></div>
  <div class="btns">
    <button class="pri" onclick="post('/api/haptic',{test:true})">Test Vibrate</button>
  </div>
</div>

<div class="card">
  <h2>BLE (TS-ESP32-S3)</h2>
  <div class="row"><span>Status / ACK</span><span id="bleSt" class="val">--</span></div>
  <div class="row"><span>Last TX / RX</span><span id="bleMsg" class="mut">--</span></div>
  <div class="row"><input id="bleCmd" type="text" placeholder="Payload to send to phone..."></div>
  <div class="btns">
    <button class="ok" onclick="post('/api/ble',{enabled:true})">BLE ON</button>
    <button onclick="post('/api/ble',{enabled:false})">BLE OFF</button>
    <button class="pri" onclick="post('/api/ble',{send:document.getElementById('bleCmd').value||'PING_WEB'})">Send CMD</button>
  </div>
</div>

<div class="card">
  <h2>Home Assistant</h2>
  <div class="row"><span>Status / WS</span><span id="haSt" class="val">--</span></div>
  <div class="row"><input id="haUrl" type="text" placeholder="HA URL (https://... or http://...)"></div>
  <div class="row"><input id="haTok" type="password" placeholder="Access Token (leave blank to keep)"></div>
  <div class="btns">
    <button class="pri" onclick="saveHa()">Save HA</button>
    <button onclick="post('/api/ha',{reload:true})">Reload Entities</button>
  </div>
  <div id="haList" style="margin-top:8px"></div>
</div>

<div class="card">
  <h2>Wi-Fi Settings (NVS)</h2>
  <div class="row"><input id="wSsid" type="text" placeholder="Wi-Fi SSID"></div>
  <div class="row"><input id="wPass" type="password" placeholder="Wi-Fi Password"></div>
  <div class="btns">
    <button class="pri" onclick="post('/api/wifi',{ssid:g('wSsid').value,pass:g('wPass').value})">Save &amp; Connect</button>
  </div>
</div>

</div>
<script>
const g=id=>document.getElementById(id);
let busy=false, otaRunning=false;
async function post(url,body){
  try{
    await fetch(url,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)});
    setTimeout(refresh,250);
  }catch(e){console.error(e);}
}
function saveHa(){
  const b={url:g('haUrl').value.trim()};
  if(g('haTok').value.trim()) b.token=g('haTok').value.trim();
  post('/api/ha',b);
  g('haTok').value='';
}
function uploadOta(){
  const f=g('otaFile').files[0];
  if(!f){alert('Chọn file firmware.bin trước!');return;}
  if(!f.name.endsWith('.bin')){alert('Chỉ hỗ trợ file .bin!');return;}
  otaRunning=true;
  g('otaBtn').disabled=true;
  g('otaBar').style.width='0%';
  g('otaMsg').textContent='Uploading '+f.name+' ('+Math.round(f.size/1024)+' KB)...';
  const fd=new FormData();
  fd.append('firmware',f,f.name);
  const xhr=new XMLHttpRequest();
  xhr.open('POST','/api/ota',true);
  xhr.upload.onprogress=e=>{
    if(e.lengthComputable){
      const p=Math.round((e.loaded/e.total)*100);
      g('otaBar').style.width=p+'%';
      g('otaMsg').textContent='Uploading: '+p+'%';
    }
  };
  xhr.onload=()=>{
    if(xhr.status===200){
      g('otaBar').style.width='100%';
      g('otaMsg').textContent='OTA OK! Device rebooting... reloading in 6s';
      setTimeout(()=>location.reload(),6000);
    }else{
      g('otaMsg').textContent='OTA FAILED: '+xhr.responseText;
      g('otaBtn').disabled=false;
      otaRunning=false;
    }
  };
  xhr.onerror=()=>{
    g('otaMsg').textContent='Upload network error';
    g('otaBtn').disabled=false;
    otaRunning=false;
  };
  xhr.send(fd);
}
async function refresh(){
  if(busy||otaRunning) return;
  busy=true;
  try{
    const r=await fetch('/api/status');
    const d=await r.json();
    g('topBadge').textContent=d.display.sleeping?'SCREEN SLEEP':'ONLINE';
    g('clk').textContent=d.clock.text+(d.clock.ntp?' (NTP)':'');
    const pEl=g('pwr');
    if(d.power.hasMonitor){
      let tag=d.power.chargeState==='CHARGING'?'⚡ Đang sạc':(d.power.chargeState==='FULL'?'✓ Đầy (USB)':'Pin');
      pEl.textContent=tag+' · '+d.power.percent+'% ('+d.power.voltage.toFixed(2)+'V)';
      pEl.className='val '+(d.power.charging?'chg':(d.power.chargeState==='FULL'?'full':''));
    }else{
      pEl.textContent=d.power.label;
      pEl.className='val';
    }
    g('wifi').textContent=d.wifi.ssid+' · '+d.wifi.ip+' ('+d.wifi.rssi+'dBm)';
    g('sys').textContent=Math.round(d.sys.freeHeap/1024)+'KB · '+d.sys.uptime+'s';
    g('temp').textContent=d.sensors.bmpReady?(d.sensors.temp.toFixed(2)+' °C'):'ERR';
    g('press').textContent=d.sensors.bmpReady?(d.sensors.press.toFixed(1)+' hPa'):'ERR';
    g('acc').textContent=d.sensors.qmiReady?(d.sensors.ax.toFixed(2)+', '+d.sensors.ay.toFixed(2)+', '+d.sensors.az.toFixed(2)):'ERR';
    g('gyr').textContent=d.sensors.qmiReady?(d.sensors.gx.toFixed(1)+', '+d.sensors.gy.toFixed(1)+', '+d.sensors.gz.toFixed(1)):'ERR';
    if(document.activeElement!==g('bl')) g('bl').value=d.display.brightness;
    g('blVal').textContent=d.display.brightness;
    if(document.activeElement!==g('rot')) g('rot').value=String(d.display.rotation);
    if(document.activeElement!==g('scrTo')) g('scrTo').value=String(d.display.timeout);
    if(document.activeElement!==g('wall')) g('wall').value=String(d.display.wallpaper);
    if(document.activeElement!==g('clk24')) g('clk24').value=d.clock.mode24h?'1':'0';
    if(document.activeElement!==g('hapEn')) g('hapEn').value=d.haptic.enabled?'1':'0';
    if(document.activeElement!==g('hapInt')) g('hapInt').value=d.haptic.intensity;
    g('hapIntVal').textContent=d.haptic.intensity;
    if(document.activeElement!==g('hapDur')) g('hapDur').value=d.haptic.duration;
    g('hapDurVal').textContent=d.haptic.duration;
    g('bleSt').textContent=d.ble.state+' · ACK:'+d.ble.ack+' ('+d.ble.acks+')';
    g('bleMsg').textContent='TX:'+(d.ble.lastTx||'-')+' | RX:'+(d.ble.lastRx||'-');
    g('haSt').textContent=d.ha.state+' · WS:'+(d.ha.ws?'OK':'NO')+' · Tok:'+(d.ha.tokenSet?'SET':'NO');
    if(document.activeElement!==g('haUrl')&&!g('haUrl').value&&d.ha.url) g('haUrl').value=d.ha.url;
    if(document.activeElement!==g('wSsid')&&!g('wSsid').value&&d.wifi.ssid) g('wSsid').value=d.wifi.ssid;
    let html='';
    (d.ha.entities||[]).forEach((e,i)=>{
      const on=(e.state==='on'||e.state==='open');
      html+=`<div class="ent"><div><b>${e.name}</b><div class="mut">${e.id}</div></div><button class="${on?'ok':''}" onclick="post('/api/ha',{toggle:${i}})">${e.state.toUpperCase()}</button></div>`;
    });
    g('haList').innerHTML=html||'<div class="mut">No entities loaded yet</div>';
  }catch(e){g('topBadge').textContent='OFFLINE';}
  busy=false;
}
refresh();
setInterval(refresh,2000);
</script>
</body>
</html>)rawliteral";
}

WebManager::WebManager(DisplayDriver& display,
                       SensorManager& sensors,
                       HapticManager& haptic,
                       PowerManager& power,
                       SettingsManager& settings,
                       ClockManager& clock,
                       WiFiManager& wifi,
                       BLEManager& ble,
                       HAManager& ha,
                       UIManager& ui)
    : display_(display),
      sensors_(sensors),
      haptic_(haptic),
      power_(power),
      settings_(settings),
      clock_(clock),
      wifi_(wifi),
      ble_(ble),
      ha_(ha),
      ui_(ui) {}

void WebManager::begin() {
    registerRoutes();
}

void WebManager::registerRoutes() {
    server_.on("/", HTTP_GET, [this]() { handleRoot(); });
    server_.on("/api/status", HTTP_GET, [this]() { handleStatus(); });
    server_.on("/api/display", HTTP_POST, [this]() { handleDisplay(); });
    server_.on("/api/haptic", HTTP_POST, [this]() { handleHaptic(); });
    server_.on("/api/ble", HTTP_POST, [this]() { handleBle(); });
    server_.on("/api/wifi", HTTP_POST, [this]() { handleWifi(); });
    server_.on("/api/ha", HTTP_POST, [this]() { handleHa(); });
    server_.on("/api/system", HTTP_POST, [this]() { handleSystem(); });
    server_.on("/api/ota", HTTP_POST,
               [this]() { handleOtaDone(); },
               [this]() { handleOtaUpload(); });
}

void WebManager::update() {
    if (wifi_.isConnected()) {
        if (!running_) {
            server_.begin();
            running_ = true;
            Serial.printf("[WEB] Dashboard + OTA running at http://%s/\n", wifi_.ipString().c_str());
        }
        server_.handleClient();
    } else if (running_) {
        server_.stop();
        running_ = false;
        Serial.println("[WEB] Stopped (Wi-Fi disconnected)");
    }
}

void WebManager::handleRoot() {
    server_.send_P(200, "text/html; charset=utf-8", INDEX_HTML);
}

void WebManager::handleStatus() {
    JsonDocument doc;
    const AppSettings& cfg = settings_.get();
    DateTime dt = clock_.now();
    PowerStatus ps = power_.readStatus();
    const SensorData& sd = sensors_.data();

    char pwrShort[24];
    power_.formatShort(pwrShort, sizeof(pwrShort));

    char clkBuf[28];
    snprintf(clkBuf, sizeof(clkBuf), "%02u:%02u:%02u %02u/%02u/%04u",
             dt.hour, dt.minute, dt.second, dt.day, dt.month, dt.year);

    doc["sys"]["freeHeap"] = ESP.getFreeHeap();
    doc["sys"]["uptime"]   = millis() / 1000;

    doc["clock"]["text"]    = clkBuf;
    doc["clock"]["ntp"]     = wifi_.isNtpSynced();
    doc["clock"]["mode24h"] = cfg.clock24h;

    doc["power"]["hasMonitor"]   = ps.hasBatteryMonitor;
    doc["power"]["usbConnected"] = ps.usbConnected;
    doc["power"]["charging"]     = ps.charging;
    doc["power"]["chargeState"]  = ps.chargeState;
    doc["power"]["voltage"]      = isnan(ps.batteryVoltage) ? 0.0f : ps.batteryVoltage;
    doc["power"]["percent"]      = ps.batteryPercent;
    doc["power"]["label"]        = pwrShort;

    doc["wifi"]["state"] = wifi_.stateShort();
    doc["wifi"]["ssid"]  = cfg.wifiSsid;
    doc["wifi"]["ip"]    = wifi_.ipString();
    doc["wifi"]["rssi"]  = wifi_.rssi();

    doc["display"]["brightness"] = cfg.brightness;
    doc["display"]["rotation"]   = cfg.screenRotation;
    doc["display"]["timeout"]    = cfg.screenTimeoutSec;
    doc["display"]["wallpaper"]  = cfg.wallpaperId;
    doc["display"]["sleeping"]   = display_.isAsleep();

    doc["haptic"]["enabled"]   = cfg.hapticEnabled;
    doc["haptic"]["intensity"] = cfg.hapticIntensity;
    doc["haptic"]["duration"]  = cfg.hapticDurationMs;

    doc["sensors"]["bmpReady"] = sd.bmpReady;
    doc["sensors"]["temp"]     = isnan(sd.temperatureC) ? 0.0f : sd.temperatureC;
    doc["sensors"]["press"]    = isnan(sd.pressureHpa)  ? 0.0f : sd.pressureHpa;
    doc["sensors"]["qmiReady"] = sd.qmiReady;
    doc["sensors"]["ax"]       = isnan(sd.ax) ? 0.0f : sd.ax;
    doc["sensors"]["ay"]       = isnan(sd.ay) ? 0.0f : sd.ay;
    doc["sensors"]["az"]       = isnan(sd.az) ? 0.0f : sd.az;
    doc["sensors"]["gx"]       = isnan(sd.gx) ? 0.0f : sd.gx;
    doc["sensors"]["gy"]       = isnan(sd.gy) ? 0.0f : sd.gy;
    doc["sensors"]["gz"]       = isnan(sd.gz) ? 0.0f : sd.gz;

    doc["ble"]["state"]  = ble_.stateShort();
    doc["ble"]["ack"]    = ble_.ackShort();
    doc["ble"]["acks"]   = ble_.ackCount();
    doc["ble"]["lastTx"] = ble_.lastTx();
    doc["ble"]["lastRx"] = ble_.lastRx();

    doc["ha"]["state"]    = ha_.stateShort();
    doc["ha"]["ws"]       = ha_.isWsConnected();
    doc["ha"]["url"]      = cfg.haUrl;
    doc["ha"]["tokenSet"] = (cfg.haToken[0] != '\0');
    JsonArray arr = doc["ha"]["entities"].to<JsonArray>();
    int cnt = ha_.entityCount();
    for (int i = 0; i < cnt; ++i) {
        HaEntity e;
        if (ha_.getEntity(i, e)) {
            JsonObject obj = arr.add<JsonObject>();
            obj["id"]    = e.entityId;
            obj["name"]  = e.friendlyName;
            obj["state"] = e.state;
        }
    }

    String out;
    serializeJson(doc, out);
    server_.send(200, "application/json", out);
}

void WebManager::handleDisplay() {
    JsonDocument doc;
    if (deserializeJson(doc, server_.arg("plain")) != DeserializationError::Ok) {
        server_.send(400, "application/json", "{\"ok\":false}");
        return;
    }
    AppSettings& cfg = settings_.get();
    bool saveNeeded = false;

    if (doc["brightness"].is<int>()) {
        int v = doc["brightness"].as<int>();
        if (v < 10) v = 10;
        if (v > 100) v = 100;
        cfg.brightness = static_cast<uint8_t>(v);
        display_.setBrightness(cfg.brightness);
        saveNeeded = true;
    }
    if (doc["rotation"].is<int>()) {
        int r = doc["rotation"].as<int>();
        cfg.screenRotation = (r == 3) ? 3 : 1;
        display_.setRotation(cfg.screenRotation);
        ui_.notifyActivity();
        saveNeeded = true;
    }
    if (doc["timeout"].is<int>()) {
        int v = doc["timeout"].as<int>();
        if (v < 0) v = 0;
        if (v > 600) v = 600;
        cfg.screenTimeoutSec = static_cast<uint16_t>(v);
        ui_.notifyActivity();
        saveNeeded = true;
    }
    if (doc["wallpaper"].is<int>()) {
        int v = doc["wallpaper"].as<int>();
        if (v >= 0 && v < SettingsManager::WALLPAPER_COUNT) {
            cfg.wallpaperId = static_cast<uint8_t>(v);
            saveNeeded = true;
        }
    }
    if (doc["clock24h"].is<bool>()) {
        cfg.clock24h = doc["clock24h"].as<bool>();
        saveNeeded = true;
    }
    if (doc["wake"] | false) {
        ui_.notifyActivity();
    }
    if (doc["sleep"] | false) {
        display_.sleep();
    }
    if (saveNeeded) {
        settings_.save();
    }
    ui_.forceRedraw();
    server_.send(200, "application/json", "{\"ok\":true}");
}

void WebManager::handleHaptic() {
    JsonDocument doc;
    if (deserializeJson(doc, server_.arg("plain")) != DeserializationError::Ok) {
        server_.send(400, "application/json", "{\"ok\":false}");
        return;
    }
    AppSettings& cfg = settings_.get();
    bool saveNeeded = false;

    if (doc["enabled"].is<bool>()) {
        cfg.hapticEnabled = doc["enabled"].as<bool>();
        saveNeeded = true;
    }
    if (doc["intensity"].is<int>()) {
        int v = doc["intensity"].as<int>();
        if (v < 20) v = 20;
        if (v > 100) v = 100;
        cfg.hapticIntensity = static_cast<uint8_t>(v);
        saveNeeded = true;
    }
    if (doc["duration"].is<int>()) {
        int v = doc["duration"].as<int>();
        if (v < 20) v = 20;
        if (v > 120) v = 120;
        cfg.hapticDurationMs = static_cast<uint16_t>(v);
        saveNeeded = true;
    }
    if (saveNeeded) {
        haptic_.configure(cfg.hapticEnabled, cfg.hapticIntensity, cfg.hapticDurationMs);
        settings_.save();
    }
    if (doc["test"] | false) {
        haptic_.confirm();
    }
    server_.send(200, "application/json", "{\"ok\":true}");
}

void WebManager::handleBle() {
    JsonDocument doc;
    if (deserializeJson(doc, server_.arg("plain")) != DeserializationError::Ok) {
        server_.send(400, "application/json", "{\"ok\":false}");
        return;
    }
    if (doc["enabled"].is<bool>()) {
        bool en = doc["enabled"].as<bool>();
        settings_.get().bleEnabled = en;
        settings_.save();
        ble_.setEnabled(en);
        ui_.forceRedraw();
    }
    if (doc["send"].is<const char*>()) {
        ble_.sendCommand(doc["send"].as<const char*>());
        ui_.forceRedraw();
    }
    server_.send(200, "application/json", "{\"ok\":true}");
}

void WebManager::handleWifi() {
    JsonDocument doc;
    if (deserializeJson(doc, server_.arg("plain")) != DeserializationError::Ok) {
        server_.send(400, "application/json", "{\"ok\":false}");
        return;
    }
    if (doc["ntp"] | false) {
        if (wifi_.isConnected()) clock_.startNtpSync(7 * 3600);
    }
    if (doc["ssid"].is<const char*>()) {
        const char* ssid = doc["ssid"].as<const char*>();
        const char* pass = doc["pass"] | "";
        if (ssid && ssid[0] != '\0') {
            settings_.setWifiCredentials(ssid, pass);
            settings_.get().wifiEnabled = true;
            settings_.save();
            server_.send(200, "application/json", "{\"ok\":true}");
            delay(150);
            wifi_.applyEnabled(true);
            return;
        }
    }
    server_.send(200, "application/json", "{\"ok\":true}");
}

void WebManager::handleHa() {
    JsonDocument doc;
    if (deserializeJson(doc, server_.arg("plain")) != DeserializationError::Ok) {
        server_.send(400, "application/json", "{\"ok\":false}");
        return;
    }
    bool cfgChanged = false;
    if (doc["url"].is<const char*>()) {
        settings_.setHaUrl(doc["url"].as<const char*>());
        cfgChanged = true;
    }
    if (doc["token"].is<const char*>()) {
        const char* tok = doc["token"].as<const char*>();
        if (tok && tok[0] != '\0') {
            settings_.setHaToken(tok);
            cfgChanged = true;
        }
    }
    if (cfgChanged) {
        settings_.save();
        ha_.onConfigUpdated();
    }
    if (doc["reload"] | false) {
        ha_.requestReload();
    }
    if (doc["toggle"].is<int>()) {
        ha_.requestToggle(doc["toggle"].as<int>());
    }
    ui_.forceRedraw();
    server_.send(200, "application/json", "{\"ok\":true}");
}

void WebManager::handleSystem() {
    JsonDocument doc;
    if (deserializeJson(doc, server_.arg("plain")) == DeserializationError::Ok && (doc["reboot"] | false)) {
        server_.send(200, "application/json", "{\"ok\":true}");
        delay(200);
        ESP.restart();
        return;
    }
    server_.send(400, "application/json", "{\"ok\":false}");
}

void WebManager::handleOtaUpload() {
    HTTPUpload& upload = server_.upload();
    if (upload.status == UPLOAD_FILE_START) {
        otaError_ = false;
        otaErrMsg_ = "";
        ui_.notifyActivity();
        Serial.printf("[OTA] Start upload: %s\n", upload.filename.c_str());
        if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) {
            otaError_ = true;
            otaErrMsg_ = Update.errorString();
            Serial.printf("[OTA] Update.begin failed: %s\n", otaErrMsg_.c_str());
        }
    } else if (upload.status == UPLOAD_FILE_WRITE) {
        if (!otaError_) {
            if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
                otaError_ = true;
                otaErrMsg_ = Update.errorString();
                Serial.printf("[OTA] Update.write failed: %s\n", otaErrMsg_.c_str());
            }
        }
    } else if (upload.status == UPLOAD_FILE_END) {
        if (!otaError_) {
            if (Update.end(true)) {
                Serial.printf("[OTA] Success! Total=%u bytes. Rebooting...\n", upload.totalSize);
            } else {
                otaError_ = true;
                otaErrMsg_ = Update.errorString();
                Serial.printf("[OTA] Update.end failed: %s\n", otaErrMsg_.c_str());
            }
        }
    } else if (upload.status == UPLOAD_FILE_ABORTED) {
        Update.abort();
        otaError_ = true;
        otaErrMsg_ = "Aborted";
        Serial.println("[OTA] Upload aborted.");
    }
}

void WebManager::handleOtaDone() {
    if (otaError_ || Update.hasError()) {
        server_.send(500, "text/plain", otaErrMsg_.length() ? otaErrMsg_ : String(Update.errorString()));
        return;
    }
    server_.send(200, "application/json", "{\"ok\":true,\"reboot\":true}");
    delay(400);
    ESP.restart();
}
