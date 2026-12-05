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
.badge.ok{color:var(--ok);border-color:#238636}
.badge.err{color:var(--err);border-color:#da3633}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(310px,1fr));gap:12px}
.card{background:var(--card);border:1px solid var(--bd);border-radius:10px;padding:12px}
.card h2{margin:0 0 10px;font-size:14px;color:var(--ac);text-transform:uppercase;letter-spacing:.5px;display:flex;justify-content:space-between;align-items:center}
.row{display:flex;justify-content:space-between;align-items:center;margin:6px 0;gap:8px;font-size:14px}
.val{font-weight:600}
input,select,button{background:#0d1117;color:var(--tx);border:1px solid var(--bd);border-radius:6px;padding:6px 10px;font-size:13px}
input[type=range]{padding:0;flex:1}
input[type=text],input[type=password],input[type=file]{width:100%}
button{background:#21262d;cursor:pointer;font-weight:600}
button:hover{border-color:var(--ac)}
button:disabled{opacity:.5;cursor:not-allowed}
button.pri{background:#1f6feb;border-color:#1f6feb;color:#fff}
button.ok{background:#238636;border-color:#238636;color:#fff}
button.err{background:#da3633;border-color:#da3633;color:#fff}
button.sm{padding:3px 7px;font-size:11px}
.btns{display:flex;gap:6px;flex-wrap:wrap;margin-top:8px}
.ent{display:flex;justify-content:space-between;align-items:center;padding:6px 8px;background:#0d1117;border:1px solid var(--bd);border-radius:6px;margin:5px 0;font-size:13px;gap:8px}
.mut{color:var(--mut);font-size:12px}
.prog{width:100%;height:10px;background:#0d1117;border:1px solid var(--bd);border-radius:99px;overflow:hidden;margin-top:8px}
.prog>div{height:100%;width:0;background:var(--ok);transition:width .2s}
.chg{color:var(--warn)}
.full{color:var(--ok)}
.errtx{color:var(--err)}
.oktx{color:var(--ok)}
.box{background:#0d1117;border:1px solid var(--bd);border-radius:8px;padding:8px;margin:8px 0}
.scroll{max-height:220px;overflow-y:auto;margin-top:6px}
.witem{display:flex;justify-content:space-between;align-items:center;padding:6px 8px;border-bottom:1px solid #21262d;cursor:pointer;font-size:13px;gap:8px}
.witem:last-child{border-bottom:none}
.witem:hover{background:#161b22}
.sig{font-family:monospace;font-size:12px;white-space:nowrap}
.sig-hi{color:var(--ok)}
.sig-md{color:var(--warn)}
.sig-lo{color:var(--err)}
.pitem{display:flex;align-items:center;gap:8px;padding:5px 6px;border-bottom:1px solid #21262d;font-size:12px;cursor:pointer}
.pitem:last-child{border-bottom:none}
.pitem:hover{background:#161b22}
.pitem input[type=checkbox]{width:auto;margin:0;accent-color:var(--ac)}
.pills{display:flex;gap:4px;flex-wrap:wrap;margin:6px 0}
.pill{padding:2px 7px;border-radius:99px;font-size:11px;background:#21262d;border:1px solid var(--bd);color:var(--mut);cursor:pointer}
.pill.act{background:#1f6feb;border-color:#1f6feb;color:#fff}
</style>
</head>
<body>
<h1><span>TS-ESP32-S3 Bảng điều khiển</span><span id="topBadge" class="badge">Đang kết nối...</span></h1>
<div class="grid">

<div class="card">
  <h2>Hệ thống &amp; Nguồn</h2>
  <div class="row"><span>Đồng hồ</span><span id="clk" class="val">--</span></div>
  <div class="row"><span>Pin / Sạc</span><span id="pwr" class="val">--</span></div>
  <div class="row"><span>Wi-Fi</span><span id="wifi" class="val">--</span></div>
  <div class="row"><span>RAM trống / Hoạt động</span><span id="sys" class="val">--</span></div>
  <div class="btns">
    <button onclick="post('/api/wifi',{ntp:true})">Đồng bộ giờ NTP</button>
    <button class="err" onclick="if(confirm('Khởi động lại ESP32?'))post('/api/system',{reboot:true})">Khởi động lại</button>
  </div>
</div>

<div class="card">
  <h2>Cảm biến (Trực tiếp)</h2>
  <div class="row"><span>Nhiệt độ (BMP280)</span><span id="temp" class="val">--</span></div>
  <div class="row"><span>Áp suất (BMP280)</span><span id="press" class="val">--</span></div>
  <div class="row"><span>Gia tốc QMI8658 (g)</span><span id="acc" class="val">--</span></div>
  <div class="row"><span>Con quay QMI8658 (dps)</span><span id="gyr" class="val">--</span></div>
</div>

<div class="card">
  <h2>Màn hình, Xoay &amp; Tự tắt</h2>
  <div class="row"><span>Độ sáng (<b id="blVal">80</b>%)</span><input id="bl" type="range" min="10" max="100" step="10" onchange="post('/api/display',{brightness:+this.value})"></div>
  <div class="row"><span>Xoay màn hình</span>
    <select id="rot" onchange="post('/api/display',{rotation:+this.value})">
      <option value="1">Bình thường (0°)</option>
      <option value="3">Lật ngược (180°)</option>
    </select>
  </div>
  <div class="row"><span>Tự tắt màn hình</span>
    <select id="scrTo" onchange="post('/api/display',{timeout:+this.value})">
      <option value="0">Không tắt</option>
      <option value="15">15 giây</option>
      <option value="30">30 giây</option>
      <option value="60">60 giây</option>
      <option value="120">120 giây</option>
    </select>
  </div>
  <div class="row"><span>Hình nền</span>
    <select id="wall" onchange="post('/api/display',{wallpaper:+this.value})">
      <option value="0">Đêm sao</option>
      <option value="1">Lưới số</option>
      <option value="2">Hoàng hôn</option>
      <option value="3">Tối giản</option>
    </select>
  </div>
  <div class="row"><span>Định dạng giờ</span>
    <select id="clk24" onchange="post('/api/display',{clock24h:this.value==='1'})">
      <option value="1">24 giờ</option>
      <option value="0">12 giờ</option>
    </select>
  </div>
  <div class="btns">
    <button class="ok" onclick="post('/api/display',{wake:true})">Bật màn hình</button>
    <button onclick="post('/api/display',{sleep:true})">Tắt màn hình</button>
    <button class="pri" onclick="post('/api/display',{rotation:g('rot').value==='1'?3:1})">Lật 180°</button>
  </div>
</div>

<div class="card">
  <h2>Cập nhật Firmware (OTA)</h2>
  <div class="mut">Chọn file <code>firmware.bin</code> để nạp không dây qua Wi-Fi (OTA).</div>
  <div class="row"><input id="otaFile" type="file" accept=".bin"></div>
  <div class="btns">
    <button id="otaBtn" class="pri" onclick="uploadOta()">Tải lên &amp; Cập nhật OTA</button>
  </div>
  <div class="prog"><div id="otaBar"></div></div>
  <div id="otaMsg" class="mut" style="margin-top:6px">Sẵn sàng</div>
</div>

<div class="card">
  <h2>Motor rung (GPIO15 PWM)</h2>
  <div class="row"><span>Trạng thái</span>
    <select id="hapEn" onchange="post('/api/haptic',{enabled:this.value==='1'})">
      <option value="1">Bật</option><option value="0">Tắt</option>
    </select>
  </div>
  <div class="row"><span>Lực rung (<b id="hapIntVal">80</b>%)</span><input id="hapInt" type="range" min="20" max="100" step="20" onchange="post('/api/haptic',{intensity:+this.value})"></div>
  <div class="row"><span>Độ dài rung (<b id="hapDurVal">45</b>ms)</span><input id="hapDur" type="range" min="20" max="120" step="20" onchange="post('/api/haptic',{duration:+this.value})"></div>
  <div class="btns">
    <button class="pri" onclick="post('/api/haptic',{test:true})">Thử rung</button>
  </div>
</div>

<div class="card">
  <h2>Bluetooth BLE (TS-ESP32-S3)</h2>
  <div class="row"><span>Trạng thái / ACK</span><span id="bleSt" class="val">--</span></div>
  <div class="row"><span>Gửi / Nhận gần nhất</span><span id="bleMsg" class="mut">--</span></div>
  <div class="row"><input id="bleCmd" type="text" placeholder="Nội dung gửi tới điện thoại..."></div>
  <div class="btns">
    <button class="ok" onclick="post('/api/ble',{enabled:true})">Bật BLE</button>
    <button onclick="post('/api/ble',{enabled:false})">Tắt BLE</button>
    <button class="pri" onclick="post('/api/ble',{send:document.getElementById('bleCmd').value||'PING_WEB'})">Gửi lệnh</button>
  </div>
</div>

<div class="card">
  <h2><span>Home Assistant</span><span id="haCntBadge" class="badge">0/0</span></h2>
  <div class="row"><span>Trạng thái / WS</span><span id="haSt" class="val">--</span></div>
  <div id="haDetail" class="mut" style="margin-bottom:6px">--</div>
  <div class="row"><input id="haUrl" type="text" placeholder="Địa chỉ HA (https://... hoặc http://192.168.1.x:8123)"></div>
  <div class="row"><input id="haTok" type="password" placeholder="Access Token (để trống nếu giữ token cũ)"></div>
  <div class="btns">
    <button class="pri" onclick="saveHa()">Lưu HA</button>
    <button onclick="haAct({test:true},'Đang kiểm tra kết nối HA...')">Kiểm tra</button>
    <button onclick="haAct({reload:true},'Đang tải danh sách thiết bị...')">Tải lại</button>
    <button id="haPickBtn" onclick="togglePicker()">Chọn thiết bị</button>
  </div>
  <div id="haMsg" class="mut" style="margin-top:6px"></div>

  <div id="haPicker" class="box" style="display:none">
    <div class="row" style="margin:0 0 6px">
      <b style="font-size:12px">Chọn thiết bị kích hoạt (<span id="pickCnt">0</span>/32)</b>
      <button class="ok sm" onclick="savePicked()">Lưu danh sách</button>
    </div>
    <input id="haSearch" type="text" placeholder="Tìm theo tên hoặc entity_id..." oninput="renderPicker()">
    <div id="haPills" class="pills"></div>
    <div id="haPickList" class="scroll"><div class="mut">Đang tải...</div></div>
  </div>

  <div class="mut" style="margin-top:8px;font-weight:600">Danh sách đang kích hoạt (hiện trên màn hình ESP32):</div>
  <div id="haList" style="margin-top:4px"></div>
</div>

<div class="card">
  <h2><span>Wi-Fi 2.4GHz (NVS)</span><span id="wBadge" class="badge">--</span></h2>
  <div id="wCurBox" class="box">
    <div class="row" style="margin:0"><span>Đang kết nối</span><span id="wCurSsid" class="val">--</span></div>
    <div class="row" style="margin:4px 0 0"><span class="mut" id="wCurIp">IP: --</span><span id="wCurSig" class="sig">--</span></div>
  </div>
  <div class="btns" style="margin-top:0;margin-bottom:6px">
    <button id="wScanBtn" class="pri" onclick="scanWifi()">Quét Wi-Fi 2.4GHz</button>
  </div>
  <div id="wScanList" class="box scroll" style="display:none"></div>
  <div class="row"><input id="wSsid" type="text" placeholder="Tên mạng Wi-Fi 2.4GHz (SSID)"></div>
  <div class="row"><input id="wPass" type="password" placeholder="Mật khẩu Wi-Fi"></div>
  <div class="btns">
    <button class="ok" onclick="saveWifi()">Lưu &amp; Kết nối</button>
  </div>
  <div id="wMsg" class="mut" style="margin-top:6px"></div>
</div>

</div>
<script>
const g=id=>document.getElementById(id);
const esc=s=>String(s||'').replace(/[&<>"']/g,m=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[m]));
let busy=false, otaRunning=false, pickerOpen=false;
let haCatalog=[], haPicked=new Set(), haDomFilter='all';

function sigInfo(rssi){
  if(!rssi||rssi===0) return {bars:'----',cls:'mut',txt:'--'};
  if(rssi>=-55) return {bars:'▂▄▆█',cls:'sig-hi',txt:rssi+'dBm (Rất mạnh)'};
  if(rssi>=-67) return {bars:'▂▄▆_',cls:'sig-hi',txt:rssi+'dBm (Tốt)'};
  if(rssi>=-78) return {bars:'▂▄__',cls:'sig-md',txt:rssi+'dBm (Trung bình)'};
  return {bars:'▂___',cls:'sig-lo',txt:rssi+'dBm (Yếu)'};
}

async function post(url,body){
  try{
    const r=await fetch(url,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)});
    setTimeout(refresh,300);
    return r.ok;
  }catch(e){console.error(e);return false;}
}

async function saveHa(){
  const url=g('haUrl').value.trim();
  const tok=g('haTok').value.trim();
  if(!url){g('haMsg').textContent='Vui lòng nhập HA URL!';return;}
  const b={url};
  if(tok) b.token=tok;
  g('haMsg').textContent='Đang lưu cấu hình & kết nối lại HA...';
  const ok=await post('/api/ha',b);
  g('haTok').value='';
  g('haMsg').textContent=ok?'Đã lưu HA vào NVS! Đang thử kết nối...':'Lỗi gửi cấu hình!';
}

async function haAct(body,msg){
  g('haMsg').textContent=msg;
  await post('/api/ha',body);
}

async function togglePicker(){
  pickerOpen=!pickerOpen;
  g('haPicker').style.display=pickerOpen?'block':'none';
  if(pickerOpen) await loadCatalog();
}

async function loadCatalog(){
  g('haPickList').innerHTML='<div class="mut">Đang tải danh sách thiết bị từ ESP32...</div>';
  try{
    const r=await fetch('/api/ha/catalog');
    const d=await r.json();
    haCatalog=d.items||[];
    haPicked=new Set(haCatalog.filter(x=>x.selected).map(x=>x.id));
    renderPills();
    renderPicker();
  }catch(e){
    g('haPickList').innerHTML='<div class="errtx">Lỗi tải danh sách!</div>';
  }
}

function renderPills(){
  const doms=['all',...new Set(haCatalog.map(x=>x.domain))];
  g('haPills').innerHTML=doms.map(dm=>`<span class="pill ${haDomFilter===dm?'act':''}" onclick="haDomFilter='${dm}';renderPills();renderPicker()">${dm==='all'?'Tất cả ('+haCatalog.length+')':dm}</span>`).join('');
}

function renderPicker(){
  g('pickCnt').textContent=haPicked.size;
  if(!haCatalog.length){
    g('haPickList').innerHTML='<div class="mut">Chưa có thiết bị nào từ HA. Bấm Reload trước.</div>';
    return;
  }
  const q=(g('haSearch').value||'').trim().toLowerCase();
  const list=haCatalog.filter(x=>{
    if(haDomFilter!=='all'&&x.domain!==haDomFilter) return false;
    if(q && !x.name.toLowerCase().includes(q) && !x.id.toLowerCase().includes(q)) return false;
    return true;
  });
  if(!list.length){
    g('haPickList').innerHTML='<div class="mut">Không khớp thiết bị nào.</div>';
    return;
  }
  g('haPickList').innerHTML=list.map(x=>{
    const chk=haPicked.has(x.id)?'checked':'';
    return `<label class="pitem"><input type="checkbox" ${chk} onchange="onPickChange('${esc(x.id)}',this.checked)"><div style="flex:1;min-width:0"><b>${esc(x.name)}</b><div class="mut" style="overflow:hidden;text-overflow:ellipsis">${esc(x.id)} · ${esc(x.state)}</div></div></label>`;
  }).join('');
}

function onPickChange(id,checked){
  if(checked){
    if(haPicked.size>=32){alert('Tối đa 32 thiết bị kích hoạt!');renderPicker();return;}
    haPicked.add(id);
  }else{
    haPicked.delete(id);
  }
  g('pickCnt').textContent=haPicked.size;
}

async function savePicked(){
  const ids=[...haPicked];
  g('haMsg').textContent='Đang lưu '+ids.length+' thiết bị kích hoạt...';
  const ok=await post('/api/ha',{select:ids});
  g('haMsg').textContent=ok?('Đã lưu '+ids.length+' thiết bị kích hoạt vào NVS!'):'Lưu thất bại!';
  if(ok){pickerOpen=false;g('haPicker').style.display='none';}
}

async function unpickOne(id){
  await post('/api/ha',{pick:{id,enabled:false}});
  haPicked.delete(id);
  if(pickerOpen) renderPicker();
}

async function scanWifi(){
  const btn=g('wScanBtn');
  btn.disabled=true;
  btn.textContent='Đang quét 2.4GHz...';
  g('wMsg').textContent='Đang quét các mạng Wi-Fi 2.4GHz gần nhất...';
  try{
    const r=await fetch('/api/wifi/scan');
    const d=await r.json();
    const nets=d.networks||[];
    const el=g('wScanList');
    el.style.display='block';
    if(!nets.length){
      el.innerHTML='<div class="mut">Không tìm thấy mạng Wi-Fi 2.4GHz nào.</div>';
    }else{
      el.innerHTML=nets.map(n=>{
        const s=sigInfo(n.rssi);
        const lock=n.sec?'🔒':'🔓';
        const tag=n.connected?' <span class="badge ok" style="font-size:10px;padding:1px 6px">CONNECTED</span>':'';
        return `<div class="witem" onclick="pickWifi('${esc(n.ssid)}')"><div><b>${esc(n.ssid)}</b>${tag}<div class="mut">${lock} CH ${n.ch} · ${n.rssi}dBm</div></div><span class="sig ${s.cls}">${s.bars}</span></div>`;
      }).join('');
    }
    g('wMsg').textContent='Tìm thấy '+nets.length+' mạng 2.4GHz. Bấm vào mạng để chọn SSID.';
  }catch(e){
    g('wMsg').textContent='Lỗi quét Wi-Fi!';
  }
  btn.disabled=false;
  btn.textContent='Scan Wi-Fi 2.4GHz';
}

function pickWifi(ssid){
  g('wSsid').value=ssid;
  g('wPass').focus();
  g('wMsg').textContent='Đã chọn SSID "'+ssid+'". Nhập mật khẩu rồi bấm Save & Connect.';
}

async function saveWifi(){
  const ssid=g('wSsid').value.trim();
  const pass=g('wPass').value;
  if(!ssid){g('wMsg').textContent='Vui lòng nhập hoặc chọn Wi-Fi SSID!';return;}
  g('wMsg').textContent='Đang lưu & kết nối tới "'+ssid+'"...';
  await post('/api/wifi',{ssid,pass});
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

    // Wi-Fi status (System card + Wi-Fi card)
    const ws=sigInfo(d.wifi.rssi);
    g('wifi').textContent=(d.wifi.ssid||'--')+' · '+d.wifi.ip+' ('+d.wifi.rssi+'dBm)';
    g('wBadge').textContent=d.wifi.connected?'CONNECTED':'OFFLINE';
    g('wBadge').className='badge '+(d.wifi.connected?'ok':'err');
    g('wCurSsid').textContent=d.wifi.connected?(d.wifi.ssid+' (CH '+d.wifi.channel+')'):'Chưa kết nối';
    g('wCurIp').textContent='IP: '+d.wifi.ip;
    g('wCurSig').textContent=ws.bars+' '+ws.txt;
    g('wCurSig').className='sig '+ws.cls;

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

    // Home Assistant
    g('haSt').textContent=d.ha.state+' · WS:'+(d.ha.ws?'OK':'NO')+' · Tok:'+(d.ha.tokenSet?'SET':'NO');
    g('haSt').className='val '+(d.ha.ws||d.ha.state==='OK'?'oktx':(d.ha.state==='LOAD...'?'chg':'errtx'));
    g('haDetail').textContent=d.ha.detail||'';
    g('haCntBadge').textContent=(d.ha.activeCount||0)+'/'+(d.ha.catalogCount||0)+' active';
    if(document.activeElement!==g('haUrl')&&!g('haUrl').value&&d.ha.url) g('haUrl').value=d.ha.url;
    if(document.activeElement!==g('wSsid')&&!g('wSsid').value&&d.wifi.savedSsid) g('wSsid').value=d.wifi.savedSsid;

    let html='';
    (d.ha.entities||[]).forEach((e,i)=>{
      const on=(e.state==='on'||e.state==='open');
      html+=`<div class="ent"><div style="min-width:0;flex:1"><b>${esc(e.name)}</b><div class="mut" style="overflow:hidden;text-overflow:ellipsis">${esc(e.id)}</div></div><div style="display:flex;gap:4px"><button class="${on?'ok':''} sm" onclick="post('/api/ha',{toggle:${i}})">${esc(e.state).toUpperCase()}</button><button class="sm" title="Bỏ kích hoạt" onclick="unpickOne('${esc(e.id)}')">✕</button></div></div>`;
    });
    if(!html){
      if((d.ha.catalogCount||0)>0){
        html=`<div class="mut">Đã tải <b>${d.ha.catalogCount}</b> thiết bị từ HA. Bấm <b>Chọn thiết bị</b> ở trên để tick chọn các thiết bị muốn kích hoạt!</div>`;
      }else{
        html='<div class="mut">Chưa có thiết bị nào được kích hoạt.</div>';
      }
    }
    g('haList').innerHTML=html;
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
    server_.on("/api/wifi/scan", HTTP_GET, [this]() { handleWifiScan(); });
    server_.on("/api/ha/catalog", HTTP_GET, [this]() { handleHaCatalog(); });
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

    String curSsid = wifi_.connectedSsid();
    doc["wifi"]["connected"] = wifi_.isConnected();
    doc["wifi"]["state"]     = wifi_.stateShort();
    doc["wifi"]["ssid"]      = curSsid.length() ? curSsid : String(cfg.wifiSsid);
    doc["wifi"]["savedSsid"] = cfg.wifiSsid;
    doc["wifi"]["ip"]        = wifi_.ipString();
    doc["wifi"]["rssi"]      = wifi_.rssi();
    doc["wifi"]["channel"]   = wifi_.channel();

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

    char haDet[96];
    ha_.getLastDetail(haDet, sizeof(haDet));
    doc["ha"]["state"]        = ha_.stateShort();
    doc["ha"]["ws"]           = ha_.isWsConnected();
    doc["ha"]["url"]          = cfg.haUrl;
    doc["ha"]["tokenSet"]     = (cfg.haToken[0] != '\0');
    doc["ha"]["detail"]       = haDet;
    doc["ha"]["catalogCount"] = ha_.catalogCount();
    doc["ha"]["activeCount"]  = ha_.entityCount();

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

void WebManager::handleWifiScan() {
    WiFiScanItem items[WiFiManager::MAX_SCAN_RESULTS];
    int count = wifi_.scanNetworks(items, WiFiManager::MAX_SCAN_RESULTS);

    JsonDocument doc;
    doc["connected"] = wifi_.isConnected();
    doc["ssid"]      = wifi_.connectedSsid();
    doc["ip"]        = wifi_.ipString();
    doc["rssi"]      = wifi_.rssi();
    doc["channel"]   = wifi_.channel();

    JsonArray nets = doc["networks"].to<JsonArray>();
    for (int i = 0; i < count; ++i) {
        JsonObject o = nets.add<JsonObject>();
        o["ssid"]      = items[i].ssid;
        o["rssi"]      = items[i].rssi;
        o["ch"]        = items[i].channel;
        o["sec"]       = items[i].secured;
        o["connected"] = items[i].connected;
    }

    String out;
    serializeJson(doc, out);
    server_.send(200, "application/json", out);
}

void WebManager::handleHaCatalog() {
    JsonDocument doc;
    JsonArray items = doc["items"].to<JsonArray>();
    int total = ha_.catalogCount();
    for (int i = 0; i < total; ++i) {
        HaEntity e;
        if (ha_.getCatalogEntity(i, e)) {
            JsonObject o = items.add<JsonObject>();
            o["id"]       = e.entityId;
            o["name"]     = e.friendlyName;
            o["state"]    = e.state;
            o["domain"]   = HAManager::domainName(e.domain);
            o["selected"] = ha_.isEntitySelected(e.entityId);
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
    if (doc["test"] | false) {
        ha_.requestTest();
    }
    if (doc["reload"] | false) {
        ha_.requestReload();
    }
    if (doc["toggle"].is<int>()) {
        ha_.requestToggle(doc["toggle"].as<int>());
    }
    if (doc["select"].is<JsonArray>()) {
        JsonArray arr = doc["select"].as<JsonArray>();
        const char* ptrs[HAManager::MAX_ENTITIES];
        int cnt = 0;
        for (JsonVariant v : arr) {
            if (cnt >= HAManager::MAX_ENTITIES) break;
            if (v.is<const char*>()) {
                ptrs[cnt++] = v.as<const char*>();
            }
        }
        ha_.setSelectedEntities(ptrs, cnt);
    }
    if (doc["pick"].is<JsonObject>()) {
        const char* id = doc["pick"]["id"] | "";
        bool en = doc["pick"]["enabled"] | false;
        if (id[0] != '\0') {
            ha_.toggleEntitySelected(id, en);
        }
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
