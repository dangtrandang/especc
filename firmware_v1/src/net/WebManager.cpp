#include "WebManager.h"
#include <ArduinoJson.h>
#include <Update.h>

namespace {
const char INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="vi">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<title>TS-ESP32-S3 Dashboard</title>
<style>
:root{
  --bg:#0b0f17;--surf:#121823;--elev:#1a2232;--bd:rgba(255,255,255,.08);
  --tx:#e8eef8;--mut:#8c9ab5;--ac:#38bdf8;--ac-bg:rgba(56,189,248,.14);
  --ok:#22c55e;--ok-bg:rgba(34,197,94,.15);--warn:#f59e0b;--warn-bg:rgba(245,158,11,.15);
  --err:#ef4444;--err-bg:rgba(239,68,68,.15);--r:14px;--r-sm:10px;
}
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
html,body{margin:0;padding:0;background:var(--bg);color:var(--tx);font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;font-size:14px;line-height:1.45}
.app{display:flex;min-height:100vh}
/* Sidebar */
.side{width:232px;background:var(--surf);border-right:1px solid var(--bd);padding:18px 12px;display:flex;flex-direction:column;position:fixed;inset:0 auto 0 0;z-index:20}
.brand{display:flex;align-items:center;gap:10px;padding:4px 10px 16px;border-bottom:1px solid var(--bd);margin-bottom:14px}
.brand-ic{width:34px;height:34px;border-radius:10px;background:var(--ac-bg);color:var(--ac);display:grid;place-items:center;flex-shrink:0}
.brand-t{font-weight:700;font-size:15px;letter-spacing:-.2px}
.brand-s{font-size:11px;color:var(--mut)}
.nav{display:flex;flex-direction:column;gap:4px;flex:1}
.nav button{display:flex;align-items:center;gap:10px;width:100%;padding:10px 12px;border:none;border-radius:var(--r-sm);background:transparent;color:var(--mut);font-size:14px;font-weight:500;cursor:pointer;text-align:left;transition:background .15s,color .15s}
.nav button:hover{background:rgba(255,255,255,.04);color:var(--tx)}
.nav button.act{background:var(--ac-bg);color:var(--ac);font-weight:600}
.nav svg{width:18px;height:18px;flex-shrink:0}
.side-foot{padding:12px 10px 4px;border-top:1px solid var(--bd);font-size:12px;color:var(--mut);display:flex;align-items:center;justify-content:space-between}
/* Topbar (mobile + desktop header) */
.main{flex:1;margin-left:232px;padding:24px 28px 40px;max-width:1180px;width:100%}
.hdr{display:flex;align-items:center;justify-content:space-between;gap:12px;margin-bottom:20px;flex-wrap:wrap}
.hdr h1{margin:0;font-size:22px;font-weight:700;letter-spacing:-.3px}
.hdr-sub{font-size:13px;color:var(--mut);margin-top:2px}
.pill{display:inline-flex;align-items:center;gap:6px;padding:5px 11px;border-radius:99px;font-size:12px;font-weight:600;background:var(--elev);color:var(--mut);border:1px solid var(--bd);white-space:nowrap}
.pill.ok{background:var(--ok-bg);color:var(--ok);border-color:rgba(34,197,94,.28)}
.pill.warn{background:var(--warn-bg);color:var(--warn);border-color:rgba(245,158,11,.28)}
.pill.err{background:var(--err-bg);color:var(--err);border-color:rgba(239,68,68,.28)}
.pill.ac{background:var(--ac-bg);color:var(--ac);border-color:rgba(56,189,248,.28)}
.dot{width:7px;height:7px;border-radius:50%;background:currentColor}
/* Sections & Cards */
.sec{display:none}.sec.act{display:block}
.kpis{display:grid;grid-template-columns:repeat(4,1fr);gap:14px;margin-bottom:18px}
.kpi{background:var(--surf);border:1px solid var(--bd);border-radius:var(--r);padding:16px}
.kpi-top{display:flex;align-items:center;justify-content:space-between;color:var(--mut);font-size:12px;font-weight:500;margin-bottom:8px}
.kpi-val{font-size:20px;font-weight:700;letter-spacing:-.3px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.kpi-sub{font-size:12px;color:var(--mut);margin-top:4px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.grid2{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:16px}
.grid3{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:14px}
.card{background:var(--surf);border:1px solid var(--bd);border-radius:var(--r);padding:18px;margin-bottom:16px}
.grid2 .card,.grid3 .card{margin-bottom:0}
.card-h{display:flex;align-items:center;justify-content:space-between;gap:10px;margin-bottom:14px;flex-wrap:wrap}
.card-t{font-size:15px;font-weight:600;margin:0}
.card-s{font-size:12px;color:var(--mut);margin-top:2px}
/* Rows & Form controls */
.kv{display:flex;align-items:center;justify-content:space-between;padding:9px 0;border-bottom:1px solid var(--bd);gap:12px}
.kv:last-child{border-bottom:none}
.kv-l{color:var(--mut);font-size:13px}
.kv-v{font-weight:600;text-align:right}
.field{margin-bottom:12px}
.field label{display:block;font-size:12px;color:var(--mut);margin-bottom:6px;font-weight:500}
input[type=text],input[type=password],input[type=file],select{width:100%;background:var(--bg);color:var(--tx);border:1px solid var(--bd);border-radius:var(--r-sm);padding:10px 12px;font-size:14px;outline:none;transition:border-color .15s}
input:focus,select:focus{border-color:var(--ac)}
input[type=range]{width:100%;accent-color:var(--ac);cursor:pointer}
.btn{display:inline-flex;align-items:center;justify-content:center;gap:6px;padding:9px 14px;min-height:38px;border-radius:var(--r-sm);border:1px solid var(--bd);background:var(--elev);color:var(--tx);font-size:13px;font-weight:600;cursor:pointer;transition:background .15s,border-color .15s,opacity .15s}
.btn:hover{border-color:rgba(255,255,255,.22);background:#232d42}
.btn:disabled{opacity:.45;cursor:not-allowed}
.btn.pri{background:#0284c7;border-color:#0284c7;color:#fff}
.btn.pri:hover{background:#0369a1}
.btn.ok{background:#16a34a;border-color:#16a34a;color:#fff}
.btn.ok:hover{background:#15803d}
.btn.err{background:var(--err-bg);border-color:rgba(239,68,68,.35);color:var(--err)}
.btn.err:hover{background:rgba(239,68,68,.24)}
.btn.sm{padding:6px 10px;min-height:32px;font-size:12px}
.btns{display:flex;gap:8px;flex-wrap:wrap;margin-top:12px}
/* HA Entity Cards */
.ent-grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(260px,1fr));gap:10px}
.ent-list{display:flex;flex-direction:column;gap:8px}
.ent{background:var(--elev);border:1px solid var(--bd);border-radius:var(--r-sm);padding:12px 14px;display:flex;align-items:center;justify-content:space-between;gap:12px;transition:border-color .15s,background .15s,opacity .15s}
.ent.on{border-color:rgba(34,197,94,.4);background:rgba(34,197,94,.08)}
.ent.draggable{cursor:grab}
.ent.drag{opacity:.4}
.ent.over{border-color:var(--ac);border-style:dashed;background:var(--ac-bg)}
.grip{color:var(--mut);font-size:15px;line-height:1;cursor:grab;user-select:none;padding:2px;flex-shrink:0}
.ord{width:24px;height:24px;border-radius:6px;background:var(--bg);border:1px solid var(--bd);color:var(--mut);font-size:11px;font-weight:700;display:grid;place-items:center;flex-shrink:0}
.ent-i{min-width:0;flex:1}
.ent-n{font-weight:600;font-size:14px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.ent-id{font-size:11px;color:var(--mut);white-space:nowrap;overflow:hidden;text-overflow:ellipsis;margin-top:2px}
.ent-act{display:flex;align-items:center;gap:6px;flex-shrink:0}
.tog{min-width:56px;height:32px;border-radius:99px;border:1px solid var(--bd);background:var(--bg);color:var(--mut);font-size:12px;font-weight:700;cursor:pointer;padding:0 12px}
.tog.on{background:var(--ok);border-color:var(--ok);color:#052e16}
.ico-btn{width:30px;height:30px;border-radius:8px;border:1px solid var(--bd);background:transparent;color:var(--mut);cursor:pointer;display:grid;place-items:center;font-size:12px}
.ico-btn:hover{color:var(--err);border-color:rgba(239,68,68,.4)}
/* HA Catalog Picker */
.chips{display:flex;gap:6px;flex-wrap:wrap;margin:10px 0}
.chip{padding:5px 11px;border-radius:99px;font-size:12px;font-weight:500;background:var(--elev);border:1px solid var(--bd);color:var(--mut);cursor:pointer}
.chip.act{background:var(--ac-bg);border-color:rgba(56,189,248,.4);color:var(--ac);font-weight:600}
.scroll{max-height:300px;overflow-y:auto;border:1px solid var(--bd);border-radius:var(--r-sm);background:var(--bg)}
.pick-row{display:flex;align-items:center;gap:10px;padding:10px 12px;border-bottom:1px solid var(--bd);cursor:pointer;transition:background .12s}
.pick-row:last-child{border-bottom:none}
.pick-row:hover{background:rgba(255,255,255,.03)}
.pick-row.sel{background:rgba(56,189,248,.07)}
.pick-row input[type=checkbox]{width:18px;height:18px;accent-color:var(--ac);cursor:pointer;flex-shrink:0}
/* Sensors */
.metric{background:var(--elev);border:1px solid var(--bd);border-radius:var(--r-sm);padding:16px}
.metric-l{font-size:12px;color:var(--mut);margin-bottom:6px}
.metric-v{font-size:28px;font-weight:700;letter-spacing:-.5px}
.metric-u{font-size:14px;color:var(--mut);font-weight:500;margin-left:4px}
.axis{margin:10px 0}
.axis-h{display:flex;justify-content:space-between;font-size:12px;margin-bottom:4px}
.bar-bg{height:8px;background:var(--bg);border-radius:99px;overflow:hidden;border:1px solid var(--bd)}
.bar-f{height:100%;background:var(--ac);border-radius:99px;transition:width .25s}
/* Wi-Fi List */
.w-row{display:flex;align-items:center;justify-content:space-between;padding:10px 12px;border-bottom:1px solid var(--bd);cursor:pointer;gap:10px}
.w-row:last-child{border-bottom:none}
.w-row:hover{background:rgba(255,255,255,.03)}
.sig{font-family:monospace;font-size:13px;font-weight:700}
.sig-hi{color:var(--ok)}.sig-md{color:var(--warn)}.sig-lo{color:var(--err)}
/* Progress & Toast */
.prog{width:100%;height:10px;background:var(--bg);border:1px solid var(--bd);border-radius:99px;overflow:hidden;margin-top:10px}
.prog>div{height:100%;width:0;background:var(--ok);transition:width .2s}
.toast{position:fixed;right:20px;bottom:20px;background:var(--elev);color:var(--tx);border:1px solid var(--bd);padding:11px 16px;border-radius:var(--r-sm);font-size:13px;font-weight:500;box-shadow:0 8px 24px rgba(0,0,0,.45);opacity:0;transform:translateY(8px);pointer-events:none;transition:opacity .2s,transform .2s;z-index:100;max-width:340px}
.toast.show{opacity:1;transform:translateY(0)}
.toast.ok{border-color:rgba(34,197,94,.45);color:var(--ok)}
.toast.err{border-color:rgba(239,68,68,.45);color:var(--err)}
.mut{color:var(--mut);font-size:12px}
/* Tables & Battery Chart */
.tbl{width:100%;border-collapse:collapse;font-size:13px}
.tbl th,.tbl td{padding:9px 10px;border-bottom:1px solid var(--bd);text-align:left;white-space:nowrap}
.tbl th{color:var(--mut);font-size:12px;font-weight:600}
.tbl tr:last-child td{border-bottom:none}
.tbl-wrap{overflow-x:auto}
.chart-box{width:100%;height:190px;background:var(--bg);border:1px solid var(--bd);border-radius:var(--r-sm);padding:10px}
/* Mobile Bottom Nav */
.bnav{display:none}
@media(max-width:960px){.kpis{grid-template-columns:repeat(2,1fr)}.grid2,.grid3{grid-template-columns:1fr}}
@media(max-width:768px){
  .side{display:none}
  .main{margin-left:0;padding:16px 14px 86px}
  .hdr h1{font-size:19px}
  .bnav{display:flex;position:fixed;inset:auto 0 0 0;background:var(--surf);border-top:1px solid var(--bd);z-index:30;padding:6px 4px calc(6px + env(safe-area-inset-bottom))}
  .bnav button{flex:1;display:flex;flex-direction:column;align-items:center;gap:3px;border:none;background:transparent;color:var(--mut);font-size:11px;font-weight:500;padding:6px 2px;cursor:pointer}
  .bnav button.act{color:var(--ac);font-weight:600}
  .bnav svg{width:20px;height:20px}
  .toast{left:14px;right:14px;bottom:76px;max-width:none}
}
</style>
</head>
<body>
<div class="app">

<!-- Desktop Sidebar -->
<aside class="side">
  <div class="brand">
    <div class="brand-ic">
      <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><rect x="4" y="4" width="16" height="16" rx="3"/><path d="M9 9h6v6H9z"/></svg>
    </div>
    <div><div class="brand-t">TS-ESP32-S3</div><div class="brand-s">Bảng điều khiển IoT</div></div>
  </div>
  <nav class="nav" id="sideNav">
    <button data-tab="overview" class="act" onclick="go('overview')"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><rect x="3" y="3" width="7" height="7" rx="1"/><rect x="14" y="3" width="7" height="7" rx="1"/><rect x="3" y="14" width="7" height="7" rx="1"/><rect x="14" y="14" width="7" height="7" rx="1"/></svg>Tổng quan</button>
    <button data-tab="ha" onclick="go('ha')"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M3 10.5L12 3l9 7.5"/><path d="M5 9.5V20h14V9.5"/></svg>Home Assistant</button>
    <button data-tab="sensors" onclick="go('sensors')"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M14 14.76V3.5a2.5 2.5 0 0 0-5 0v11.26a4.5 4.5 0 1 0 5 0z"/></svg>Cảm biến</button>
    <button data-tab="battery" onclick="go('battery')"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><rect x="2" y="7" width="18" height="10" rx="2"/><line x1="22" y1="11" x2="22" y2="13"/></svg>System &amp; Power</button>
    <button data-tab="device" onclick="go('device')"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><rect x="2" y="4" width="20" height="14" rx="2"/><path d="M8 21h8M12 18v3"/></svg>Thiết bị</button>
    <button data-tab="settings" onclick="go('settings')"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 1 1-4 0v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 1 1 0-4h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06a1.65 1.65 0 0 0 1.82.33H9a1.65 1.65 0 0 0 1-1.51V3a2 2 0 1 1 4 0v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82V9c.26.6.85 1 1.51 1H21a2 2 0 1 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1z"/></svg>Cài đặt</button>
  </nav>
  <div class="side-foot">
    <span id="sideIp">--</span>
    <span id="sideHeap">--</span>
  </div>
</aside>

<!-- Main Content -->
<main class="main">
  <header class="hdr">
    <div>
      <h1 id="pageTitle">Tổng quan</h1>
      <div class="hdr-sub" id="pageClock">Đang đồng bộ thời gian...</div>
    </div>
    <div style="display:flex;align-items:center;gap:8px">
      <span id="topBadge" class="pill"><span class="dot"></span>Đang kết nối...</span>
    </div>
  </header>

  <!-- 1. OVERVIEW -->
  <section id="sec-overview" class="sec act">
    <div class="kpis">
      <div class="kpi">
        <div class="kpi-top"><span>Kết nối Wi-Fi</span><span id="ovWifiSig" class="sig">--</span></div>
        <div class="kpi-val" id="ovWifiSsid">--</div>
        <div class="kpi-sub" id="ovWifiSub">IP: --</div>
      </div>
      <div class="kpi">
        <div class="kpi-top"><span>Home Assistant</span><span id="ovHaPill" class="pill">--</span></div>
        <div class="kpi-val" id="ovHaCnt">0 thiết bị</div>
        <div class="kpi-sub" id="ovHaSub">--</div>
      </div>
      <div class="kpi">
        <div class="kpi-top"><span>Pin &amp; Nguồn</span><span id="ovPwrTag" class="mut">--</span></div>
        <div class="kpi-val" id="ovPwrVal">--</div>
        <div class="kpi-sub" id="ovPwrSub">--</div>
      </div>
      <div class="kpi">
        <div class="kpi-top"><span>Hệ thống</span><span class="mut">ESP32-S3</span></div>
        <div class="kpi-val" id="ovHeap">-- KB</div>
        <div class="kpi-sub" id="ovUp">Hoạt động: --</div>
      </div>
    </div>

    <div class="grid2">
      <div class="card">
        <div class="card-h">
          <div><div class="card-t">Thiết bị kích hoạt nhanh</div><div class="card-s">Đồng bộ trực tiếp với màn hình ESP32</div></div>
          <button class="btn sm" onclick="go('ha')">Quản lý</button>
        </div>
        <div id="ovHaList" class="ent-grid"><div class="mut">Đang tải...</div></div>
      </div>

      <div class="card">
        <div class="card-h">
          <div><div class="card-t">Môi trường &amp; Tác vụ nhanh</div><div class="card-s">Cảm biến BMP280 và điều khiển màn hình</div></div>
          <button class="btn sm" onclick="go('sensors')">Chi tiết</button>
        </div>
        <div class="grid2" style="gap:10px;margin-bottom:14px">
          <div class="metric"><div class="metric-l">Nhiệt độ</div><div class="metric-v"><span id="ovTemp">--</span><span class="metric-u">°C</span></div></div>
          <div class="metric"><div class="metric-l">Áp suất</div><div class="metric-v"><span id="ovPress">--</span><span class="metric-u">hPa</span></div></div>
        </div>
        <div class="btns" style="margin-top:0">
          <button class="btn ok sm" onclick="post('/api/display',{wake:true},'Đã bật màn hình')">Bật màn hình</button>
          <button class="btn sm" onclick="post('/api/display',{sleep:true},'Đã tắt màn hình')">Tắt màn hình</button>
          <button class="btn sm" onclick="post('/api/wifi',{ntp:true},'Đã gửi yêu cầu đồng bộ giờ NTP')">Đồng bộ NTP</button>
        </div>
      </div>
    </div>
  </section>

  <!-- 2. HOME ASSISTANT -->
  <section id="sec-ha" class="sec">
    <div class="card">
      <div class="card-h">
        <div>
          <div class="card-t">Trạng thái Home Assistant</div>
          <div class="card-s" id="haDetail">--</div>
        </div>
        <div style="display:flex;align-items:center;gap:8px;flex-wrap:wrap">
          <span id="haPill" class="pill">--</span>
          <button class="btn sm" onclick="post('/api/ha',{test:true},'Đang kiểm tra kết nối HA...')">Kiểm tra</button>
          <button class="btn sm pri" onclick="reloadHa()">Tải lại thiết bị</button>
        </div>
      </div>
    </div>

    <div class="card">
      <div class="card-h">
        <div>
          <div class="card-t">Thiết bị đang kích hoạt (<span id="haActCnt">0</span>)</div>
          <div class="card-s">Kéo thả lên/xuống (hoặc bấm ↑ ↓) để sắp xếp thứ tự ưu tiên trên màn hình ESP32</div>
        </div>
      </div>
      <div id="haList" class="ent-list"><div class="mut">Chưa có thiết bị nào được kích hoạt.</div></div>
    </div>

    <div class="card">
      <div class="card-h">
        <div>
          <div class="card-t">Chọn thiết bị kích hoạt (<span id="pickCnt">0</span>/32)</div>
          <div class="card-s">Tick chọn các thiết bị thường dùng từ danh sách Home Assistant (<span id="haCatCnt">0</span> thiết bị)</div>
        </div>
        <div style="display:flex;gap:8px">
          <button class="btn sm" onclick="loadCatalog(true)">Làm mới danh sách</button>
          <button class="btn sm ok" onclick="savePicked()">Lưu danh sách</button>
        </div>
      </div>
      <input id="haSearch" type="text" placeholder="Tìm thiết bị theo tên hoặc entity_id..." oninput="renderPicker()">
      <div id="haPills" class="chips"></div>
      <div id="haPickList" class="scroll"><div class="mut" style="padding:14px">Đang tải danh sách thiết bị...</div></div>
    </div>
  </section>

  <!-- 3. SENSORS -->
  <section id="sec-sensors" class="sec">
    <div class="card">
      <div class="card-h">
        <div><div class="card-t">Cảm biến môi trường (BMP280)</div><div class="card-s">Ngủ mặc định · Bấm "Đo 10s" để kích hoạt theo yêu cầu</div></div>
        <div style="display:flex;align-items:center;gap:8px">
          <button class="btn sm pri" onclick="post('/api/sensors',{bmp:true,ms:10000},'Đang đo BMP280 trong 10 giây...')">Đo 10s</button>
          <span id="bmpBadge" class="pill">--</span>
        </div>
      </div>
      <div class="grid3">
        <div class="metric"><div class="metric-l">Nhiệt độ</div><div class="metric-v"><span id="sTemp">--</span><span class="metric-u">°C</span></div></div>
        <div class="metric"><div class="metric-l">Áp suất khí quyển</div><div class="metric-v"><span id="sPress">--</span><span class="metric-u">hPa</span></div></div>
        <div class="metric"><div class="metric-l">Độ cao ước tính</div><div class="metric-v"><span id="sAlt">--</span><span class="metric-u">m</span></div></div>
      </div>
    </div>

    <div class="card">
      <div class="card-h">
        <div><div class="card-t">Cảm biến chuyển động 6 trục (QMI8658C)</div><div class="card-s">Ngủ mặc định · Bấm "Đo 10s" để kích hoạt theo yêu cầu</div></div>
        <div style="display:flex;align-items:center;gap:8px">
          <button class="btn sm pri" onclick="post('/api/sensors',{qmi:true,ms:10000},'Đang đo QMI8658C trong 10 giây...')">Đo 10s</button>
          <span id="qmiBadge" class="pill">--</span>
        </div>
      </div>
      <div class="grid2">
        <div class="metric">
          <div class="metric-l">Gia tốc kế (g)</div>
          <div class="axis"><div class="axis-h"><span>Trục X</span><b id="axVal">--</b></div><div class="bar-bg"><div id="axBar" class="bar-f" style="width:50%"></div></div></div>
          <div class="axis"><div class="axis-h"><span>Trục Y</span><b id="ayVal">--</b></div><div class="bar-bg"><div id="ayBar" class="bar-f" style="width:50%"></div></div></div>
          <div class="axis"><div class="axis-h"><span>Trục Z</span><b id="azVal">--</b></div><div class="bar-bg"><div id="azBar" class="bar-f" style="width:50%"></div></div></div>
        </div>
        <div class="metric">
          <div class="metric-l">Con quay hồi chuyển (°/s)</div>
          <div class="axis"><div class="axis-h"><span>Trục X</span><b id="gxVal">--</b></div><div class="bar-bg"><div id="gxBar" class="bar-f" style="width:50%"></div></div></div>
          <div class="axis"><div class="axis-h"><span>Trục Y</span><b id="gyVal">--</b></div><div class="bar-bg"><div id="gyBar" class="bar-f" style="width:50%"></div></div></div>
          <div class="axis"><div class="axis-h"><span>Trục Z</span><b id="gzVal">--</b></div><div class="bar-bg"><div id="gzBar" class="bar-f" style="width:50%"></div></div></div>
        </div>
      </div>
    </div>
  </section>

  <!-- 3B. SYSTEM & POWER -->
  <section id="sec-battery" class="sec">
    <!-- CARD 1: BATTERY -->
    <div class="card">
      <div class="card-h">
        <div><div class="card-t">1. Battery</div><div class="card-s">Theo dõi pin LiPo 450mAh · Cảm biến dòng phần cứng: Không hỗ trợ (mA &amp; thời gian còn lại là ước tính ADC)</div></div>
        <div style="display:flex;gap:8px;align-items:center">
          <span id="bChargePill" class="pill">--</span>
          <button class="btn sm" onclick="loadBattery(true)">Làm mới</button>
          <button class="btn sm err" onclick="clearBattery()">Xóa lịch sử</button>
        </div>
      </div>
      <div class="grid3" style="margin-bottom:12px">
        <div class="metric"><div class="metric-l">Dung lượng còn lại</div><div class="metric-v"><span id="bPct">--</span><span class="metric-u">%</span></div><div class="mut" id="bModeSub" style="margin-top:4px">--</div></div>
        <div class="metric"><div class="metric-l">Điện áp pin</div><div class="metric-v"><span id="bVolt">--</span><span class="metric-u">V</span></div><div class="mut" id="bStateSub" style="margin-top:4px">--</div></div>
        <div class="metric"><div class="metric-l">Dòng TB ước tính (ADC)</div><div class="metric-v"><span id="bMa">--</span><span class="metric-u">mA</span></div><div class="mut" style="margin-top:4px">Không có cảm biến dòng phần cứng</div></div>
      </div>
      <div class="grid2" style="margin-bottom:14px">
        <div class="metric"><div class="metric-l">Thời gian sử dụng (phiên hiện tại)</div><div class="metric-v" style="font-size:20px" id="bCurDur">Đang dùng USB</div><div class="mut" id="bCurInfo" style="margin-top:4px">--</div></div>
        <div class="metric"><div class="metric-l">Ước tính thời gian còn lại</div><div class="metric-v" style="font-size:20px" id="bRem">--</div><div class="mut" style="margin-top:4px">Cần chạy pin ≥ 2 phút và sụt ≥ 1% để tính</div></div>
      </div>
      <div id="bChart" class="chart-box"><div class="mut">Đang tải biểu đồ lịch sử pin...</div></div>
    </div>

    <!-- CARD 2 & 3: CPU & MEMORY + POWER MANAGEMENT -->
    <div class="grid2" style="margin-bottom:16px">
      <div class="card">
        <div class="card-h"><div><div class="card-t">2. CPU &amp; Memory</div><div class="card-s">Đo thực tế từ FreeRTOS Runtime Stats &amp; Heap</div></div><span id="spCpuPill" class="pill ac">-- MHz</span></div>
        <div class="kv"><span class="kv-l">CPU Frequency thực tế</span><span class="kv-v" id="spCpuMhz">--</span></div>
        <div class="kv"><span class="kv-l">CPU Load trung bình</span><span class="kv-v" id="spCpuAvg">--</span></div>
        <div class="axis"><div class="axis-h"><span>Core 0 (Wi-Fi / BLE / HA)</span><b id="spC0Val">--</b></div><div class="bar-bg"><div id="spC0Bar" class="bar-f" style="width:0%"></div></div></div>
        <div class="axis"><div class="axis-h"><span>Core 1 (UI / Loop / Web)</span><b id="spC1Val">--</b></div><div class="bar-bg"><div id="spC1Bar" class="bar-f" style="width:0%;background:var(--ok)"></div></div></div>
        <div class="kv"><span class="kv-l">Free Heap</span><span class="kv-v" id="spFreeHeap">--</span></div>
        <div class="kv"><span class="kv-l">Minimum Free Heap</span><span class="kv-v" id="spMinHeap">--</span></div>
        <div class="kv"><span class="kv-l">Uptime</span><span class="kv-v" id="spUptime">--</span></div>
      </div>

      <div class="card">
        <div class="card-h"><div><div class="card-t">3. Power Management</div><div class="card-s">Trạng thái nguồn, chế độ ngủ và ngoại vi</div></div><span id="spModePill" class="pill">--</span></div>
        <div class="kv"><span class="kv-l">Power Profile</span><span class="kv-v" id="spMode">--</span></div>
        <div class="kv"><span class="kv-l">Power State</span><span class="kv-v" id="spState">--</span></div>
        <div class="kv"><span class="kv-l">CPU Profile</span><span class="kv-v" id="spCpuProf">AUTO</span></div>
        <div class="kv"><span class="kv-l">Light Sleep / Deep Sleep</span><span class="kv-v" id="spSleep">Tắt / Không bật</span></div>
        <div class="kv"><span class="kv-l">Wi-Fi Power Save</span><span class="kv-v" id="spWifiPs">--</span></div>
        <div class="kv"><span class="kv-l">Bluetooth BLE</span><span class="kv-v" id="spBleSt">--</span></div>
        <div class="kv"><span class="kv-l">Cảm biến (BMP280 / QMI8658C)</span><span class="kv-v" id="spSensSt">--</span></div>
      </div>
    </div>

    <!-- CARD 4: POWER CONTROL (FUTURE-READY) -->
    <div class="card">
      <div class="card-h">
        <div><div class="card-t">4. Power Control &amp; Runtime</div><div class="card-s">Cấu hình hiện hành · Khung điều khiển CPU / Power Profile dành cho nâng cấp tiếp theo (không bật Deep Sleep)</div></div>
        <span class="pill">Chỉ xem (Auto)</span>
      </div>
      <div class="grid2">
        <div class="field"><label>CPU Profile (khóa — GĐ nâng cấp sau)</label><select disabled><option selected>AUTO (USB 240MHz · Pin 160MHz)</option><option>240 MHz (Hiệu năng)</option><option>160 MHz (Cân bằng)</option><option>80 MHz (Tiết kiệm)</option></select></div>
        <div class="field"><label>Power Profile (khóa — GĐ nâng cấp sau)</label><select disabled><option selected>AUTO (Tự chuyển theo cáp USB)</option><option>Performance</option><option>Eco Battery</option></select></div>
      </div>
    </div>

    <!-- RUNTIME HISTORY TABLES -->
    <div class="grid2">
      <div class="card">
        <div class="card-h"><div><div class="card-t">Thống kê theo ngày (NVS)</div><div class="card-s">Tổng thời gian chạy pin mỗi ngày (7 ngày gần nhất)</div></div></div>
        <div class="tbl-wrap"><table class="tbl"><thead><tr><th>Ngày</th><th>Chạy pin</th><th>Phiên</th><th>Tiêu hao</th><th>Dòng TB</th></tr></thead><tbody id="bDays"><tr><td colspan="5" class="mut">Chưa có dữ liệu</td></tr></tbody></table></div>
      </div>
      <div class="card">
        <div class="card-h"><div><div class="card-t">Lịch sử từng phiên (Rút → Cắm sạc)</div><div class="card-s">Lưu tự động các phiên ≥ 1 phút (12 phiên gần nhất)</div></div></div>
        <div class="tbl-wrap"><table class="tbl"><thead><tr><th>Ngày</th><th>Giờ</th><th>Thời lượng</th><th>Pin</th><th>Dòng TB</th></tr></thead><tbody id="bSess"><tr><td colspan="5" class="mut">Chưa có phiên hoàn tất</td></tr></tbody></table></div>
      </div>
    </div>
  </section>

  <!-- 4. DEVICE -->
  <section id="sec-device" class="sec">
    <div class="grid2">
      <div class="card">
        <div class="card-h"><div><div class="card-t">Thông tin phần cứng &amp; Hệ thống</div><div class="card-s">Trạng thái vận hành trực tiếp</div></div></div>
        <div class="kv"><span class="kv-l">Thiết bị</span><span class="kv-v">TS-ESP32-S3 (ESP32-S3FH4R2)</span></div>
        <div class="kv"><span class="kv-l">Firmware</span><span class="kv-v">v1 · Arduino-ESP32 3.1.1 (TLS 1.3)</span></div>
        <div class="kv"><span class="kv-l">Đồng hồ hệ thống</span><span class="kv-v" id="devClk">--</span></div>
        <div class="kv"><span class="kv-l">Pin / Nguồn</span><span class="kv-v" id="devPwr">--</span></div>
        <div class="kv"><span class="kv-l">Bộ nhớ RAM trống</span><span class="kv-v" id="devHeap">--</span></div>
        <div class="kv"><span class="kv-l">Thời gian hoạt động</span><span class="kv-v" id="devUp">--</span></div>
        <div class="btns">
          <button class="btn sm" onclick="post('/api/wifi',{ntp:true},'Đã gửi yêu cầu đồng bộ giờ NTP')">Đồng bộ giờ NTP</button>
          <button class="btn sm err" onclick="if(confirm('Bạn có chắc muốn khởi động lại ESP32-S3?'))post('/api/system',{reboot:true},'Thiết bị đang khởi động lại...')">Khởi động lại thiết bị</button>
        </div>
      </div>

      <div class="card">
        <div class="card-h"><div><div class="card-t">Màn hình &amp; Hiển thị</div><div class="card-s">ST7789 1.14&quot; · 240×135 IPS</div></div></div>
        <div class="field"><label>Độ sáng (<b id="blVal">80</b>%)</label><input id="bl" type="range" min="10" max="100" step="10" onchange="post('/api/display',{brightness:+this.value},'Đã cập nhật độ sáng')"></div>
        <div class="grid2" style="gap:10px">
          <div class="field"><label>Xoay màn hình</label><select id="rot" onchange="post('/api/display',{rotation:+this.value},'Đã xoay màn hình')"><option value="1">Bình thường (0°)</option><option value="3">Lật ngược (180°)</option></select></div>
          <div class="field"><label>Tự tắt màn hình</label><select id="scrTo" onchange="post('/api/display',{timeout:+this.value},'Đã lưu thời gian tắt')"><option value="0">Không tắt</option><option value="5">5 giây</option><option value="15">15 giây</option><option value="30">30 giây</option><option value="60">60 giây</option><option value="120">120 giây</option></select></div>
          <div class="field"><label>Hình nền</label><select id="wall" onchange="post('/api/display',{wallpaper:+this.value},'Đã đổi hình nền')"><option value="0">Đêm sao</option><option value="1">Lưới số</option><option value="2">Hoàng hôn</option><option value="3">Tối giản</option><option value="4">Tùy chỉnh (Ảnh / GIF)</option></select></div>
          <div class="field"><label>Định dạng giờ</label><select id="clk24" onchange="post('/api/display',{clock24h:this.value==='1'},'Đã đổi định dạng giờ')"><option value="1">24 giờ</option><option value="0">12 giờ</option></select></div>
        </div>
        <div class="btns" style="margin-top:4px">
          <button class="btn sm ok" onclick="post('/api/display',{wake:true},'Đã bật màn hình')">Bật màn hình</button>
          <button class="btn sm" onclick="post('/api/display',{sleep:true},'Đã tắt màn hình')">Tắt màn hình</button>
          <button class="btn sm pri" onclick="post('/api/display',{rotation:g('rot').value==='1'?3:1},'Đã lật 180°')">Lật 180°</button>
        </div>
      </div>

      <div class="card">
        <div class="card-h">
          <div><div class="card-t">Hình nền tùy chỉnh (Ảnh &amp; GIF động)</div><div class="card-s" id="wallFs">LittleFS: --</div></div>
          <span id="wallBadge" class="pill">Chưa có</span>
        </div>
        <div class="field"><label>Chọn ảnh (JPG, PNG, WebP) hoặc GIF động (≤ 115KB, tự phóng full màn hình)</label><input id="wallFile" type="file" accept="image/*,.gif" onchange="onWallFile(this)"></div>
        <div id="wallDimWrap" class="field" style="display:none"><label>Độ tối nền giúp chữ đồng hồ rõ hơn (<b id="wallDimVal">35</b>%)</label><input id="wallDim" type="range" min="0" max="70" step="5" value="35" oninput="g('wallDimVal').textContent=this.value;drawWallPreview()"></div>
        <div id="wallPrevBox" style="display:none;position:relative;width:240px;height:135px;border-radius:10px;overflow:hidden;border:1px solid var(--bd);margin:10px 0;background:#000">
          <canvas id="wallCv" width="240" height="135" style="display:block;width:240px;height:135px"></canvas>
          <img id="wallGifPrev" style="display:none;width:240px;height:135px;object-fit:cover;background:#000">
          <div style="position:absolute;inset:0;display:flex;flex-direction:column;align-items:center;justify-content:center;pointer-events:none;text-shadow:0 2px 6px rgba(0,0,0,.7)">
            <div style="font-size:38px;font-weight:700;line-height:1;color:#fff">21:05</div>
            <div style="font-size:11px;color:#dbeafe;margin-top:4px">Thứ 7, 05/12/2026</div>
          </div>
        </div>
        <div class="btns" style="margin-top:8px">
          <button id="wallUpBtn" class="btn sm pri" onclick="uploadWall()">Tải lên hình nền</button>
          <button class="btn sm err" onclick="deleteWall()">Xóa hình nền tùy chỉnh</button>
        </div>
        <div id="wallMsg" class="mut" style="margin-top:6px"></div>
      </div>

      <div class="card">
        <div class="card-h"><div><div class="card-t">Motor rung phản hồi</div><div class="card-s">GPIO15 PWM Haptic</div></div></div>
        <div class="field"><label>Trạng thái</label><select id="hapEn" onchange="post('/api/haptic',{enabled:this.value==='1'},'Đã cập nhật motor rung')"><option value="1">Bật</option><option value="0">Tắt</option></select></div>
        <div class="field"><label>Lực rung (<b id="hapIntVal">80</b>%)</label><input id="hapInt" type="range" min="20" max="100" step="20" onchange="post('/api/haptic',{intensity:+this.value},'Đã lưu lực rung')"></div>
        <div class="field"><label>Độ dài xung (<b id="hapDurVal">45</b> ms)</label><input id="hapDur" type="range" min="20" max="120" step="20" onchange="post('/api/haptic',{duration:+this.value},'Đã lưu độ dài rung')"></div>
        <div class="btns"><button class="btn sm pri" onclick="post('/api/haptic',{test:true},'Đang rung thử...')">Thử rung</button></div>
      </div>

      <div class="card">
        <div class="card-h"><div><div class="card-t">Bluetooth BLE</div><div class="card-s">Tên thiết bị: TS-ESP32-S3</div></div><span id="blePill" class="pill">--</span></div>
        <div class="kv"><span class="kv-l">Trạng thái / ACK</span><span class="kv-v" id="bleSt">--</span></div>
        <div class="kv"><span class="kv-l">Gửi / Nhận gần nhất</span><span class="kv-v mut" id="bleMsg">--</span></div>
        <div class="field" style="margin-top:10px"><label>Gửi lệnh kiểm thử tới điện thoại</label><input id="bleCmd" type="text" placeholder="Nhập nội dung lệnh (mặc định: PING_WEB)"></div>
        <div class="btns">
          <button class="btn sm ok" onclick="post('/api/ble',{enabled:true},'Đã bật BLE')">Bật BLE</button>
          <button class="btn sm" onclick="post('/api/ble',{enabled:false},'Đã tắt BLE')">Tắt BLE</button>
          <button class="btn sm pri" onclick="post('/api/ble',{send:g('bleCmd').value||'PING_WEB'},'Đã gửi lệnh BLE')">Gửi lệnh</button>
        </div>
      </div>
    </div>
  </section>

  <!-- 5. SETTINGS -->
  <section id="sec-settings" class="sec">
    <div class="grid2">
      <div class="card">
        <div class="card-h">
          <div><div class="card-t">Cấu hình Wi-Fi 2.4GHz</div><div class="card-s">Lưu thông tin mạng vào bộ nhớ NVS</div></div>
          <span id="wBadge" class="pill">--</span>
        </div>
        <div class="metric" style="margin-bottom:12px">
          <div style="display:flex;justify-content:space-between;align-items:center;gap:8px">
            <div><div class="mut">Đang kết nối</div><div style="font-weight:700;font-size:15px" id="wCurSsid">--</div><div class="mut" id="wCurIp">IP: --</div></div>
            <div id="wCurSig" class="sig" style="text-align:right">--</div>
          </div>
        </div>
        <div class="btns" style="margin-top:0;margin-bottom:12px">
          <button id="wScanBtn" class="btn sm pri" onclick="scanWifi()">Quét mạng 2.4GHz</button>
        </div>
        <div id="wScanList" class="scroll" style="display:none;margin-bottom:12px"></div>
        <div class="field"><label>Tên mạng Wi-Fi (SSID 2.4GHz)</label><input id="wSsid" type="text" placeholder="Nhập hoặc chọn từ danh sách quét"></div>
        <div class="field"><label>Mật khẩu Wi-Fi</label><input id="wPass" type="password" placeholder="Nhập mật khẩu Wi-Fi"></div>
        <div class="btns"><button class="btn ok" onclick="saveWifi()">Lưu &amp; Kết nối</button></div>
      </div>

      <div class="card">
        <div class="card-h">
          <div><div class="card-t">Cấu hình Home Assistant</div><div class="card-s">Kết nối trực tiếp REST HTTPS/HTTP &amp; WebSocket</div></div>
          <span id="setHaTok" class="pill">--</span>
        </div>
        <div class="field"><label>Địa chỉ Home Assistant (URL)</label><input id="haUrl" type="text" placeholder="https://domain-cua-ban hoặc http://192.168.1.x:8123"></div>
        <div class="field"><label>Long-Lived Access Token</label><input id="haTok" type="password" placeholder="Để trống nếu giữ nguyên token đang lưu"></div>
        <div class="mut" id="setHaDetail" style="margin-bottom:12px">--</div>
        <div class="btns">
          <button class="btn pri" onclick="saveHa()">Lưu cấu hình HA</button>
          <button class="btn" onclick="post('/api/ha',{test:true},'Đang kiểm tra kết nối HA...')">Kiểm tra kết nối</button>
          <button class="btn" onclick="reloadHa()">Tải lại thiết bị</button>
        </div>
      </div>
    </div>

    <div class="card" style="margin-top:16px">
      <div class="card-h">
        <div><div class="card-t">Cập nhật Firmware không dây (OTA)</div><div class="card-s">Chọn file <code>firmware.bin</code> để nạp qua Wi-Fi mà không cần cáp USB</div></div>
      </div>
      <div class="field"><input id="otaFile" type="file" accept=".bin"></div>
      <div class="btns" style="margin-top:0"><button id="otaBtn" class="btn pri" onclick="uploadOta()">Tải lên &amp; Cập nhật OTA</button></div>
      <div class="prog"><div id="otaBar"></div></div>
      <div id="otaMsg" class="mut" style="margin-top:8px">Sẵn sàng</div>
    </div>
  </section>
</main>

<!-- Mobile Bottom Navigation -->
<nav class="bnav" id="botNav">
  <button data-tab="overview" class="act" onclick="go('overview')"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><rect x="3" y="3" width="7" height="7" rx="1"/><rect x="14" y="3" width="7" height="7" rx="1"/><rect x="3" y="14" width="7" height="7" rx="1"/><rect x="14" y="14" width="7" height="7" rx="1"/></svg>Tổng quan</button>
  <button data-tab="ha" onclick="go('ha')"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M3 10.5L12 3l9 7.5"/><path d="M5 9.5V20h14V9.5"/></svg>HA</button>
  <button data-tab="sensors" onclick="go('sensors')"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M14 14.76V3.5a2.5 2.5 0 0 0-5 0v11.26a4.5 4.5 0 1 0 5 0z"/></svg>Cảm biến</button>
  <button data-tab="battery" onclick="go('battery')"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><rect x="2" y="7" width="18" height="10" rx="2"/><line x1="22" y1="11" x2="22" y2="13"/></svg>System</button>
  <button data-tab="device" onclick="go('device')"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><rect x="2" y="4" width="20" height="14" rx="2"/><path d="M8 21h8M12 18v3"/></svg>Thiết bị</button>
  <button data-tab="settings" onclick="go('settings')"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 1 1-4 0v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 1 1 0-4h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06a1.65 1.65 0 0 0 1.82.33H9a1.65 1.65 0 0 0 1-1.51V3a2 2 0 1 1 4 0v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82V9c.26.6.85 1 1.51 1H21a2 2 0 1 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1z"/></svg>Cài đặt</button>
</nav>
</div>

<div id="toast" class="toast"></div>

<script>
const g=id=>document.getElementById(id);
const esc=s=>String(s||'').replace(/[&<>"']/g,m=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[m]));
const TITLES={overview:'Tổng quan',ha:'Home Assistant',sensors:'Cảm biến',battery:'System & Power',device:'Thiết bị',settings:'Cài đặt'};
let curTab='overview', busy=false, otaRunning=false, catLoaded=false, dragging=false, dragIdx=-1;
let haCatalog=[], haPicked=new Set(), haActive=[], haDomFilter='all', toastTimer=null;
let wallImgObj=null, wallIsGif=false, wallRawFile=null;

function toast(msg,type=''){
  const el=g('toast');
  el.textContent=msg;
  el.className='toast show '+(type||'');
  clearTimeout(toastTimer);
  toastTimer=setTimeout(()=>el.className='toast',2800);
}

function go(tab){
  curTab=tab;
  g('pageTitle').textContent=TITLES[tab]||'Tổng quan';
  document.querySelectorAll('.sec').forEach(s=>s.classList.toggle('act',s.id==='sec-'+tab));
  document.querySelectorAll('[data-tab]').forEach(b=>b.classList.toggle('act',b.dataset.tab===tab));
  if(tab==='ha' && !catLoaded) loadCatalog(false);
  if(tab==='battery') loadBattery(false);
}

function fmtDur(sec){
  sec=Math.max(0,Math.floor(sec||0));
  const h=Math.floor(sec/3600), m=Math.floor((sec%3600)/60), s=sec%60;
  if(h>0) return h+' giờ '+m+' phút';
  if(m>0) return m+' phút '+s+'s';
  return s+' giây';
}

function renderBatChart(samples){
  const box=g('bChart');
  if(!samples||!samples.length){box.innerHTML='<div class="mut">Chưa có điểm dữ liệu biểu đồ</div>';return;}
  const W=620,H=165,pl=36,pr=12,pt=12,pb=24,cw=W-pl-pr,ch=H-pt-pb;
  const pts=samples.map((p,i)=>{
    const x=samples.length===1?(pl+cw/2):(pl+(i/(samples.length-1))*cw);
    const y=pt+ch-(Math.max(0,Math.min(100,p.pct||0))/100)*ch;
    return {x,y,p};
  });
  const poly=pts.map(o=>o.x.toFixed(1)+','+o.y.toFixed(1)).join(' ');
  const area=`${pl},${pt+ch} ${poly} ${pts[pts.length-1].x.toFixed(1)},${pt+ch}`;
  let grid='';
  [0,25,50,75,100].forEach(v=>{
    const y=pt+ch-(v/100)*ch;
    grid+=`<line x1="${pl}" y1="${y.toFixed(1)}" x2="${W-pr}" y2="${y.toFixed(1)}" stroke="rgba(255,255,255,.08)"/>`;
    grid+=`<text x="${pl-6}" y="${(y+4).toFixed(1)}" fill="#8c9ab5" font-size="10" text-anchor="end">${v}%</text>`;
  });
  let xlbl='';
  const step=Math.max(1,Math.floor(pts.length/5));
  pts.forEach((o,i)=>{
    if(i===0||i===pts.length-1||i%step===0){
      xlbl+=`<text x="${o.x.toFixed(1)}" y="${H-6}" fill="#8c9ab5" font-size="10" text-anchor="middle">${esc(o.p.t)}</text>`;
    }
  });
  const dots=pts.map(o=>`<circle cx="${o.x.toFixed(1)}" cy="${o.y.toFixed(1)}" r="2.8" fill="${o.p.bat?'#22c55e':'#38bdf8'}"><title>${esc(o.p.t)}: ${o.p.pct}% (${(o.p.mv/1000).toFixed(2)}V)</title></circle>`).join('');
  box.innerHTML=`<svg viewBox="0 0 ${W} ${H}" style="width:100%;height:100%;display:block">${grid}<polygon points="${area}" fill="rgba(56,189,248,.12)"/><polyline fill="none" stroke="#38bdf8" stroke-width="2" points="${poly}"/>${dots}${xlbl}</svg>`;
}

async function loadBattery(showToast){
  try{
    const r=await fetch('/api/battery');
    const d=await r.json();
    g('bPct').textContent=d.now.percent>=0?d.now.percent:'--';
    g('bVolt').textContent=d.now.voltage>0?d.now.voltage.toFixed(2):'--';
    g('bModeSub').textContent=(d.now.mode||'--')+' · CPU '+(d.now.cpuMhz||0)+' MHz';
    g('bStateSub').textContent='Trạng thái: '+(d.now.chargeState||'--');
    if(d.active.active){
      g('bCurDur').textContent=fmtDur(d.active.durationSec);
      g('bCurInfo').textContent=`Bắt đầu ${d.active.startTime} · ${d.active.startPct}% → ${d.active.curPct}%`;
      g('bMa').textContent=d.active.avgMaEst>0?Math.round(d.active.avgMaEst):'--';
      g('bRem').textContent=d.active.remainSecEst>0?fmtDur(d.active.remainSecEst):'Đang tính...';
    }else{
      g('bCurDur').textContent='Đang dùng USB';
      g('bCurInfo').textContent='Rút cáp USB để bắt đầu ghi phiên xả pin mới';
      const lastMa=(d.sessions&&d.sessions.length&&d.sessions[0].avgMaEst>0)?d.sessions[0].avgMaEst:0;
      g('bMa').textContent=lastMa>0?lastMa:'--';
      g('bRem').textContent='--';
    }
    renderBatChart(d.samples||[]);
    const days=d.days||[];
    g('bDays').innerHTML=days.length?days.map(x=>{
      const ma=(x.totalSec>=120&&x.dropPct>0)?Math.round((x.dropPct*4.5)/(x.totalSec/3600)):'--';
      return `<tr><td>${esc(x.date)}</td><td><b>${fmtDur(x.totalSec)}</b></td><td>${x.sessions}</td><td>-${x.dropPct}%</td><td>${ma==='--'?'--':('~'+ma+' mA')}</td></tr>`;
    }).join(''):'<tr><td colspan="5" class="mut">Chưa có dữ liệu thống kê theo ngày</td></tr>';
    const sess=d.sessions||[];
    g('bSess').innerHTML=sess.length?sess.map(s=>`<tr><td>${esc(s.date)}</td><td>${esc(s.start)}→${esc(s.end)}</td><td><b>${fmtDur(s.durationSec)}</b></td><td>${s.startPct}%→${s.endPct}%</td><td>${s.avgMaEst>0?('~'+s.avgMaEst+'mA'):'--'}</td></tr>`).join(''):'<tr><td colspan="5" class="mut">Chưa có phiên chạy pin nào được lưu</td></tr>';
    if(showToast) toast('Đã cập nhật thống kê pin','ok');
  }catch(e){
    if(showToast) toast('Lỗi tải thống kê pin','err');
  }
}

async function clearBattery(){
  if(!confirm('Xóa toàn bộ lịch sử phiên & thống kê pin theo ngày trong NVS?')) return;
  const ok=await post('/api/battery/clear',{},'Đã xóa lịch sử pin');
  if(ok) loadBattery(false);
}

function fmtUp(sec){
  sec=Math.max(0,Math.floor(sec||0));
  const d=Math.floor(sec/86400), h=Math.floor((sec%86400)/3600), m=Math.floor((sec%3600)/60), s=sec%60;
  if(d>0) return d+'n '+h+'g '+m+'p';
  if(h>0) return h+'g '+m+'p';
  if(m>0) return m+'p '+s+'s';
  return s+' giây';
}

function sigInfo(rssi){
  if(!rssi||rssi===0) return {bars:'----',cls:'mut',txt:'--'};
  if(rssi>=-55) return {bars:'▂▄▆█',cls:'sig-hi',txt:rssi+' dBm · Rất mạnh'};
  if(rssi>=-67) return {bars:'▂▄▆_',cls:'sig-hi',txt:rssi+' dBm · Tốt'};
  if(rssi>=-78) return {bars:'▂▄__',cls:'sig-md',txt:rssi+' dBm · Trung bình'};
  return {bars:'▂___',cls:'sig-lo',txt:rssi+' dBm · Yếu'};
}

function setPill(id,text,cls){
  const el=g(id);
  if(!el) return;
  el.className='pill '+(cls||'');
  el.innerHTML='<span class="dot"></span>'+esc(text);
}

async function post(url,body,okMsg){
  try{
    const r=await fetch(url,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)});
    if(r.ok){
      if(okMsg) toast(okMsg,'ok');
      setTimeout(refresh,280);
      return true;
    }
    toast('Thao tác thất bại (HTTP '+r.status+')','err');
    return false;
  }catch(e){
    toast('Không thể kết nối tới ESP32','err');
    return false;
  }
}

async function saveHa(){
  const url=g('haUrl').value.trim();
  const tok=g('haTok').value.trim();
  if(!url){toast('Vui lòng nhập địa chỉ Home Assistant','err');return;}
  const b={url};
  if(tok) b.token=tok;
  const ok=await post('/api/ha',b,'Đã lưu cấu hình HA, đang kết nối lại...');
  if(ok){g('haTok').value='';catLoaded=false;}
}

async function reloadHa(){
  catLoaded=false;
  const ok=await post('/api/ha',{reload:true},'Đang tải danh sách thiết bị từ HA...');
  if(ok && curTab==='ha') setTimeout(()=>loadCatalog(true),1500);
}

async function loadCatalog(showToast){
  g('haPickList').innerHTML='<div class="mut" style="padding:14px">Đang tải danh sách thiết bị...</div>';
  try{
    const r=await fetch('/api/ha/catalog');
    const d=await r.json();
    haCatalog=d.items||[];
    haPicked=new Set(haCatalog.filter(x=>x.selected).map(x=>x.id));
    catLoaded=true;
    renderPills();
    renderPicker();
    if(showToast) toast('Đã tải '+haCatalog.length+' thiết bị từ HA','ok');
  }catch(e){
    g('haPickList').innerHTML='<div class="mut" style="padding:14px;color:var(--err)">Lỗi tải danh sách thiết bị!</div>';
  }
}

function renderPills(){
  const doms=['all',...new Set(haCatalog.map(x=>x.domain))];
  g('haPills').innerHTML=doms.map(dm=>`<span class="chip ${haDomFilter===dm?'act':''}" onclick="haDomFilter='${dm}';renderPills();renderPicker()">${dm==='all'?'Tất cả ('+haCatalog.length+')':dm}</span>`).join('');
}

function renderPicker(){
  g('pickCnt').textContent=haPicked.size;
  if(!haCatalog.length){
    g('haPickList').innerHTML='<div class="mut" style="padding:14px">Chưa có thiết bị nào. Bấm <b>Tải lại thiết bị</b> trước.</div>';
    return;
  }
  const q=(g('haSearch').value||'').trim().toLowerCase();
  const list=haCatalog.filter(x=>{
    if(haDomFilter!=='all'&&x.domain!==haDomFilter) return false;
    if(q && !x.name.toLowerCase().includes(q) && !x.id.toLowerCase().includes(q)) return false;
    return true;
  });
  if(!list.length){
    g('haPickList').innerHTML='<div class="mut" style="padding:14px">Không tìm thấy thiết bị phù hợp.</div>';
    return;
  }
  g('haPickList').innerHTML=list.map(x=>{
    const sel=haPicked.has(x.id);
    return `<label class="pick-row ${sel?'sel':''}"><input type="checkbox" ${sel?'checked':''} onchange="onPickChange('${esc(x.id)}',this.checked)"><div class="ent-i"><div class="ent-n">${esc(x.name)}</div><div class="ent-id">${esc(x.id)}</div></div><span class="pill ${sel?'ac':''}">${sel?'Kích hoạt':esc(x.state)}</span></label>`;
  }).join('');
}

function onPickChange(id,checked){
  if(checked){
    if(haPicked.size>=32){toast('Tối đa 32 thiết bị kích hoạt!','err');renderPicker();return;}
    haPicked.add(id);
  }else{
    haPicked.delete(id);
  }
  renderPicker();
}

async function savePicked(){
  const keep=haActive.map(e=>e.id).filter(id=>haPicked.has(id));
  const added=[...haPicked].filter(id=>!keep.includes(id));
  const ids=[...keep,...added];
  const ok=await post('/api/ha',{select:ids},'Đã lưu '+ids.length+' thiết bị kích hoạt!');
  if(ok) renderPicker();
}

async function reorderActive(from,to){
  if(from===to||from<0||to<0||from>=haActive.length||to>=haActive.length) return;
  const [moved]=haActive.splice(from,1);
  haActive.splice(to,0,moved);
  renderEntities(haActive,'haList',true);
  renderEntities(haActive,'ovHaList',false);
  await post('/api/ha',{select:haActive.map(e=>e.id)},'Đã lưu thứ tự hiển thị!');
}

function onDragStart(e,i){
  dragging=true;dragIdx=i;
  e.currentTarget.classList.add('drag');
  e.dataTransfer.effectAllowed='move';
  e.dataTransfer.setData('text/plain',String(i));
}
function onDragOver(e){
  e.preventDefault();
  e.dataTransfer.dropEffect='move';
  e.currentTarget.classList.add('over');
}
function onDragLeave(e){e.currentTarget.classList.remove('over');}
function onDragEnd(e){
  dragging=false;dragIdx=-1;
  document.querySelectorAll('.ent.drag,.ent.over').forEach(x=>x.classList.remove('drag','over'));
}
function onDrop(e,to){
  e.preventDefault();
  e.currentTarget.classList.remove('over');
  const from=dragIdx;
  dragging=false;dragIdx=-1;
  reorderActive(from,to);
}

async function unpickOne(id){
  const ok=await post('/api/ha',{pick:{id,enabled:false}},'Đã bỏ thiết bị khỏi danh sách kích hoạt');
  if(ok){haPicked.delete(id);if(catLoaded) renderPicker();}
}

async function scanWifi(){
  const btn=g('wScanBtn');
  btn.disabled=true;btn.textContent='Đang quét 2.4GHz...';
  try{
    const r=await fetch('/api/wifi/scan');
    const d=await r.json();
    const nets=d.networks||[];
    const el=g('wScanList');
    el.style.display='block';
    if(!nets.length){
      el.innerHTML='<div class="mut" style="padding:12px">Không tìm thấy mạng Wi-Fi 2.4GHz nào.</div>';
    }else{
      el.innerHTML=nets.map(n=>{
        const s=sigInfo(n.rssi);
        const tag=n.connected?' <span class="pill ok" style="padding:2px 7px;font-size:10px">Đang nối</span>':'';
        return `<div class="w-row" onclick="pickWifi('${esc(n.ssid)}')"><div><div style="font-weight:600">${esc(n.ssid)}${tag}</div><div class="mut">${n.sec?'Có mật khẩu':'Mở'} · Kênh ${n.ch} · ${n.rssi} dBm</div></div><span class="sig ${s.cls}">${s.bars}</span></div>`;
      }).join('');
      toast('Tìm thấy '+nets.length+' mạng Wi-Fi 2.4GHz','ok');
    }
  }catch(e){toast('Lỗi quét Wi-Fi!','err');}
  btn.disabled=false;btn.textContent='Quét mạng 2.4GHz';
}

function pickWifi(ssid){
  g('wSsid').value=ssid;
  g('wPass').focus();
  toast('Đã chọn SSID: '+ssid,'ok');
}

async function saveWifi(){
  const ssid=g('wSsid').value.trim(), pass=g('wPass').value;
  if(!ssid){toast('Vui lòng nhập hoặc chọn tên mạng Wi-Fi','err');return;}
  await post('/api/wifi',{ssid,pass},'Đang lưu & kết nối tới '+ssid+'...');
}

function onWallFile(inp){
  const f=inp.files[0];
  wallImgObj=null;wallIsGif=false;wallRawFile=null;
  g('wallMsg').textContent='';
  if(!f){g('wallPrevBox').style.display='none';g('wallDimWrap').style.display='none';return;}
  wallRawFile=f;
  const isGif=f.name.toLowerCase().endsWith('.gif')||f.type==='image/gif';
  wallIsGif=isGif;
  g('wallPrevBox').style.display='block';
  if(isGif){
    g('wallDimWrap').style.display='none';
    g('wallCv').style.display='none';
    g('wallGifPrev').style.display='block';
    g('wallGifPrev').src=URL.createObjectURL(f);
    const kb=Math.round(f.size/1024);
    g('wallMsg').textContent=f.size>163840?('GIF quá lớn ('+kb+' KB > 160 KB). Hãy resize về 240×135!'):('GIF hợp lệ ('+kb+' KB). Bấm "Tải lên hình nền" để áp dụng.');
  }else{
    g('wallDimWrap').style.display='block';
    g('wallGifPrev').style.display='none';
    g('wallCv').style.display='block';
    const img=new Image();
    img.onload=()=>{wallImgObj=img;drawWallPreview();g('wallMsg').textContent='Ảnh đã crop chuẩn 240×135 (63 KB RGB565). Bấm "Tải lên hình nền".';};
    img.onerror=()=>{toast('Không đọc được file ảnh!','err');};
    img.src=URL.createObjectURL(f);
  }
}

function drawWallPreview(){
  if(!wallImgObj) return;
  const cv=g('wallCv'), ctx=cv.getContext('2d');
  const W=240, H=135;
  ctx.fillStyle='#000';ctx.fillRect(0,0,W,H);
  const scale=Math.max(W/wallImgObj.width, H/wallImgObj.height);
  const dw=wallImgObj.width*scale, dh=wallImgObj.height*scale;
  ctx.drawImage(wallImgObj,(W-dw)/2,(H-dh)/2,dw,dh);
  const dim=(+g('wallDim').value||0)/100;
  if(dim>0){ctx.fillStyle='rgba(0,0,0,'+dim+')';ctx.fillRect(0,0,W,H);}
}

async function uploadWall(){
  if(!wallRawFile){toast('Vui lòng chọn ảnh hoặc file GIF trước','err');return;}
  const btn=g('wallUpBtn');
  btn.disabled=true;btn.textContent='Đang tải lên...';
  try{
    const fd=new FormData();
    if(wallIsGif){
      if(wallRawFile.size>117760){toast('File GIF vượt quá 115 KB!','err');btn.disabled=false;btn.textContent='Tải lên hình nền';return;}
      fd.append('wallpaper',wallRawFile,'wall.gif');
    }else{
      if(!wallImgObj){toast('Ảnh chưa sẵn sàng','err');btn.disabled=false;btn.textContent='Tải lên hình nền';return;}
      drawWallPreview();
      const ctx=g('wallCv').getContext('2d');
      const data=ctx.getImageData(0,0,240,135).data;
      const out=new Uint8Array(240*135*2);
      for(let i=0,j=0;i<data.length;i+=4,j+=2){
        const c=((data[i]&0xF8)<<8)|((data[i+1]&0xFC)<<3)|(data[i+2]>>3);
        out[j]=c&0xFF; out[j+1]=(c>>8)&0xFF;
      }
      fd.append('wallpaper',new Blob([out],{type:'application/octet-stream'}),'wall.rgb');
    }
    const r=await fetch('/api/wallpaper',{method:'POST',body:fd});
    if(r.ok){
      toast('Đã áp dụng hình nền tùy chỉnh lên ESP32!','ok');
      g('wallMsg').textContent='Tải lên thành công!';
      setTimeout(refresh,350);
    }else{
      const t=await r.text();
      toast('Tải hình nền thất bại: '+t,'err');
      g('wallMsg').textContent='Lỗi: '+t;
    }
  }catch(e){toast('Lỗi mạng khi tải hình nền!','err');}
  btn.disabled=false;btn.textContent='Tải lên hình nền';
}

async function deleteWall(){
  if(!confirm('Xóa hình nền tùy chỉnh trên ESP32?')) return;
  const ok=await post('/api/wallpaper/delete',{},'Đã xóa hình nền tùy chỉnh');
  if(ok){g('wallPrevBox').style.display='none';g('wallDimWrap').style.display='none';g('wallFile').value='';g('wallMsg').textContent='';}
}

function uploadOta(){
  const f=g('otaFile').files[0];
  if(!f){toast('Vui lòng chọn file firmware.bin trước','err');return;}
  if(!f.name.endsWith('.bin')){toast('Chỉ hỗ trợ file định dạng .bin','err');return;}
  if(!confirm('Bắt đầu nạp firmware "'+f.name+'" ('+Math.round(f.size/1024)+' KB) qua OTA?')) return;
  otaRunning=true;g('otaBtn').disabled=true;g('otaBar').style.width='0%';
  g('otaMsg').textContent='Đang tải lên '+f.name+' ('+Math.round(f.size/1024)+' KB)...';
  const fd=new FormData();fd.append('firmware',f,f.name);
  const xhr=new XMLHttpRequest();xhr.open('POST','/api/ota',true);
  xhr.upload.onprogress=e=>{
    if(e.lengthComputable){
      const p=Math.round((e.loaded/e.total)*100);
      g('otaBar').style.width=p+'%';
      g('otaMsg').textContent='Đang tải lên: '+p+'%';
    }
  };
  xhr.onload=()=>{
    if(xhr.status===200){
      g('otaBar').style.width='100%';
      g('otaMsg').textContent='Cập nhật OTA thành công! Thiết bị đang khởi động lại (tự tải lại trang sau 6s)...';
      toast('Cập nhật OTA thành công!','ok');
      setTimeout(()=>location.reload(),6000);
    }else{
      g('otaMsg').textContent='OTA thất bại: '+xhr.responseText;
      toast('OTA thất bại','err');
      g('otaBtn').disabled=false;otaRunning=false;
    }
  };
  xhr.onerror=()=>{
    g('otaMsg').textContent='Lỗi mạng khi tải lên OTA';
    toast('Lỗi mạng khi tải lên OTA','err');
    g('otaBtn').disabled=false;otaRunning=false;
  };
  xhr.send(fd);
}

function renderEntities(list,targetId,allowManage){
  const el=g(targetId);
  if(!list||!list.length){
    el.innerHTML='<div class="mut">Chưa có thiết bị nào được kích hoạt.</div>';
    return;
  }
  el.innerHTML=list.map((e,i)=>{
    const isTrig=e.id.startsWith('scene.')||e.id.startsWith('script.');
    const isBtn=e.id.startsWith('button.');
    const on=!isTrig&&!isBtn&&(e.state==='on'||e.state==='open');
    const lbl=isTrig?'CHẠY':(isBtn?'BẤM':(e.state==='open'?'MỞ':(e.state==='closed'?'ĐÓNG':(on?'BẬT':'TẮT'))));
    const grip=allowManage?`<span class="grip" title="Kéo để sắp xếp">⠿</span><span class="ord">${i+1}</span>`:'';
    const dragAttr=allowManage?`draggable="true" ondragstart="onDragStart(event,${i})" ondragover="onDragOver(event)" ondragleave="onDragLeave(event)" ondrop="onDrop(event,${i})" ondragend="onDragEnd(event)"`:'';
    const mv=allowManage?`<button class="ico-btn" title="Lên trên" ${i===0?'disabled':''} onclick="reorderActive(${i},${i-1})">↑</button><button class="ico-btn" title="Xuống dưới" ${i===list.length-1?'disabled':''} onclick="reorderActive(${i},${i+1})">↓</button><button class="ico-btn" title="Bỏ kích hoạt" onclick="unpickOne('${esc(e.id)}')">✕</button>`:'';
    return `<div class="ent ${on?'on':''} ${allowManage?'draggable':''}" ${dragAttr}>${grip}<div class="ent-i"><div class="ent-n">${esc(e.name)}</div><div class="ent-id">${esc(e.id)}</div></div><div class="ent-act"><button class="tog ${(on||isTrig||isBtn)?'on':''}" onclick="post('/api/ha',{toggle:${i}},'Đã gửi lệnh: ${esc(e.name)}')">${lbl}</button>${mv}</div></div>`;
  }).join('');
}

function setAxis(valId,barId,val,maxAbs,unit){
  g(valId).textContent=val.toFixed(unit==='g'?2:1)+' '+unit;
  const pct=Math.max(4,Math.min(100,((val+maxAbs)/(2*maxAbs))*100));
  g(barId).style.width=pct+'%';
}

async function refresh(){
  if(busy||otaRunning||dragging) return;
  busy=true;
  try{
    const r=await fetch('/api/status');
    const d=await r.json();

    // Header & Sidebar
    setPill('topBadge',d.display.sleeping?'Màn hình đang tắt':'Trực tuyến',d.display.sleeping?'warn':'ok');
    g('pageClock').textContent=d.clock.text+(d.clock.ntp?' · NTP':'');
    g('sideIp').textContent=d.wifi.ip||'--';
    const heapKb=Math.round(d.sys.freeHeap/1024);
    g('sideHeap').textContent=heapKb+' KB RAM';

    // Overview KPIs
    const ws=sigInfo(d.wifi.rssi);
    g('ovWifiSsid').textContent=d.wifi.connected?(d.wifi.ssid||'--'):'Mất kết nối';
    g('ovWifiSig').textContent=ws.bars;g('ovWifiSig').className='sig '+ws.cls;
    g('ovWifiSub').textContent=d.wifi.ip+' · '+d.wifi.rssi+' dBm · CH '+d.wifi.channel;

    const haOk=(d.ha.state==='REST OK'||d.ha.state==='OK'||d.ha.state==='WS OK');
    setPill('ovHaPill',haOk?'REST OK':d.ha.state,haOk?'ok':(d.ha.state==='LOAD...'?'warn':'err'));
    g('ovHaCnt').textContent=(d.ha.activeCount||0)+' thiết bị';
    g('ovHaSub').textContent=d.ha.detail||'--';

    if(d.power.hasMonitor){
      const pTag=d.power.chargeState==='CHARGING'?'Đang sạc':(d.power.chargeState==='FULL'?'Pin đầy':'Dùng pin');
      g('ovPwrTag').textContent=pTag;
      g('ovPwrVal').textContent=d.power.percent+'%';
      g('ovPwrSub').textContent=d.power.voltage.toFixed(2)+' V · '+(d.power.usbConnected?'USB':'Pin LiPo');
      g('devPwr').textContent=pTag+' · '+d.power.percent+'% ('+d.power.voltage.toFixed(2)+'V)';
    }else{
      g('ovPwrTag').textContent='Nguồn';g('ovPwrVal').textContent=d.power.label;g('ovPwrSub').textContent='USB-C';
      g('devPwr').textContent=d.power.label;
    }

    g('ovHeap').textContent=heapKb+' KB';
    g('ovUp').textContent='Hoạt động: '+fmtUp(d.sys.uptime);

    // Overview Quick Cards
    haActive=d.ha.entities||[];
    renderEntities(haActive,'ovHaList',false);
    g('ovTemp').textContent=d.sensors.bmpReady?d.sensors.temp.toFixed(1):'--';
    g('ovPress').textContent=d.sensors.bmpReady?d.sensors.press.toFixed(0):'--';

    // Home Assistant tab
    setPill('haPill',(haOk?'REST OK':d.ha.state)+' · Token:'+(d.ha.tokenSet?'Đã lưu':'Chưa có'),haOk?'ok':(d.ha.state==='LOAD...'?'warn':'err'));
    g('haDetail').textContent=d.ha.detail||'--';
    g('haActCnt').textContent=d.ha.activeCount||0;
    g('haCatCnt').textContent=d.ha.catalogCount||0;
    renderEntities(haActive,'haList',true);
    if(curTab==='ha' && !catLoaded && (d.ha.catalogCount||0)>0) loadCatalog(false);
    // System & Power real-time fields from read-only /api/status
    const cMhz=d.sys.cpuMhz||d.power.cpuMhz||0;
    setPill('spCpuPill',cMhz+' MHz','ac');
    g('spCpuMhz').textContent=cMhz+' MHz';
    const cAvg=d.sys.cpuLoadAvg;
    g('spCpuAvg').textContent=(cAvg>=0)?(cAvg+'%'):'Đang đo...';
    const c0=d.sys.cpuLoad0, c1=d.sys.cpuLoad1;
    g('spC0Val').textContent=(c0>=0)?(c0+'%'):'--';
    g('spC0Bar').style.width=(c0>=0?c0:0)+'%';
    g('spC1Val').textContent=(c1>=0)?(c1+'%'):'--';
    g('spC1Bar').style.width=(c1>=0?c1:0)+'%';
    const totKb=Math.round((d.sys.heapSize||0)/1024);
    const minKb=Math.round((d.sys.minFreeHeap||0)/1024);
    g('spFreeHeap').textContent=heapKb+' KB'+(totKb?' / '+totKb+' KB':'');
    g('spMinHeap').textContent=minKb+' KB';
    g('spUptime').textContent=fmtUp(d.sys.uptime);
    const isBat=(d.power.mode==='BATTERY_MODE');
    setPill('spModePill',isBat?'BATTERY':'USB',isBat?'ok':'ac');
    setPill('bChargePill',d.power.chargeState||'--',d.power.charging?'ac':(isBat?'ok':''));
    g('spMode').textContent=d.power.mode||'--';
    g('spState').textContent=d.power.state||'--';
    g('spCpuProf').textContent=d.power.cpuProfile||'AUTO';
    g('spSleep').textContent=(d.power.lightSleep?'Bật':'Tắt')+' / '+(d.power.deepSleep?'Bật':'Không bật');
    g('spWifiPs').textContent=(d.wifi.connected?'OK · ':'')+(d.power.wifiSleep||'--');
    g('spBleSt').textContent=d.ble.state||'--';
    g('spSensSt').textContent=(d.sensors.bmpActive?'Đang đo':'Ngủ')+' / '+(d.sensors.qmiActive?'Đang đo':'Ngủ');
    if(curTab==='battery') loadBattery(false);

    // Sensors tab
    setPill('bmpBadge',!d.sensors.bmpReady?'Lỗi cảm biến':(d.sensors.bmpActive?'Đang đo':'Đang ngủ'),!d.sensors.bmpReady?'err':(d.sensors.bmpActive?'ok':''));
    if(d.sensors.bmpReady){
      g('sTemp').textContent=d.sensors.temp.toFixed(2);
      g('sPress').textContent=d.sensors.press.toFixed(1);
      const alt=44330*(1-Math.pow(d.sensors.press/1013.25,0.1903));
      g('sAlt').textContent=alt.toFixed(1);
    }else{g('sTemp').textContent='--';g('sPress').textContent='--';g('sAlt').textContent='--';}

    setPill('qmiBadge',!d.sensors.qmiReady?'Lỗi cảm biến':(d.sensors.qmiActive?'Đang đo':'Đang ngủ'),!d.sensors.qmiReady?'err':(d.sensors.qmiActive?'ok':''));
    if(d.sensors.qmiReady){
      setAxis('axVal','axBar',d.sensors.ax,2,'g');
      setAxis('ayVal','ayBar',d.sensors.ay,2,'g');
      setAxis('azVal','azBar',d.sensors.az,2,'g');
      setAxis('gxVal','gxBar',d.sensors.gx,250,'°/s');
      setAxis('gyVal','gyBar',d.sensors.gy,250,'°/s');
      setAxis('gzVal','gzBar',d.sensors.gz,250,'°/s');
    }

    // Device tab
    g('devClk').textContent=d.clock.text+(d.clock.ntp?' (NTP)':'');
    g('devHeap').textContent=heapKb+' KB';
    g('devUp').textContent=fmtUp(d.sys.uptime);
    if(document.activeElement!==g('bl')) g('bl').value=d.display.brightness;
    g('blVal').textContent=d.display.brightness;
    if(document.activeElement!==g('rot')) g('rot').value=String(d.display.rotation);
    if(document.activeElement!==g('scrTo')) g('scrTo').value=String(d.display.timeout);
    if(document.activeElement!==g('wall')) g('wall').value=String(d.display.wallpaper);
    const ct=d.display.customType||'none';
    const ckb=Math.round((d.display.customSize||0)/1024);
    setPill('wallBadge',ct==='gif'?('GIF động · '+ckb+'KB'):(ct==='img'?('Ảnh tĩnh · '+ckb+'KB'):'Chưa có'),ct==='none'?'':'ok');
    g('wallFs').textContent='LittleFS: '+Math.round((d.display.fsUsed||0)/1024)+' / '+Math.round((d.display.fsTotal||0)/1024)+' KB';
    if(document.activeElement!==g('clk24')) g('clk24').value=d.clock.mode24h?'1':'0';
    if(document.activeElement!==g('hapEn')) g('hapEn').value=d.haptic.enabled?'1':'0';
    if(document.activeElement!==g('hapInt')) g('hapInt').value=d.haptic.intensity;
    g('hapIntVal').textContent=d.haptic.intensity;
    if(document.activeElement!==g('hapDur')) g('hapDur').value=d.haptic.duration;
    g('hapDurVal').textContent=d.haptic.duration;

    setPill('blePill',d.ble.state==='OFF'?'Đang tắt':(d.ble.state==='OK'?'Đã kết nối':(d.ble.state==='IDLE'?'Chờ (Standby)':'Đang phát')),d.ble.state==='OK'?'ok':(d.ble.state==='ADV'?'ac':''));
    g('bleSt').textContent=d.ble.state+' · ACK:'+d.ble.ack+' ('+d.ble.acks+')';
    g('bleMsg').textContent='TX:'+(d.ble.lastTx||'-')+' | RX:'+(d.ble.lastRx||'-');

    // Settings tab
    setPill('wBadge',d.wifi.connected?'Đã kết nối':'Mất kết nối',d.wifi.connected?'ok':'err');
    g('wCurSsid').textContent=d.wifi.connected?(d.wifi.ssid+' (Kênh '+d.wifi.channel+')'):'Chưa kết nối';
    g('wCurIp').textContent='IP: '+d.wifi.ip;
    g('wCurSig').textContent=ws.bars+' '+ws.txt;g('wCurSig').className='sig '+ws.cls;
    setPill('setHaTok',d.ha.tokenSet?'Token đã lưu':'Chưa có Token',d.ha.tokenSet?'ok':'warn');
    g('setHaDetail').textContent='Trạng thái: '+(haOk?'REST OK':d.ha.state)+' · '+(d.ha.detail||'--');
    if(document.activeElement!==g('haUrl')&&!g('haUrl').value&&d.ha.url) g('haUrl').value=d.ha.url;
    if(document.activeElement!==g('wSsid')&&!g('wSsid').value&&d.wifi.savedSsid) g('wSsid').value=d.wifi.savedSsid;
  }catch(e){
    setPill('topBadge','Mất kết nối','err');
  }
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
                       WallpaperManager& wallpaper,
                       BatteryLogger& batLog,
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
      wallpaper_(wallpaper),
      batLog_(batLog),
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
    server_.on("/api/battery", HTTP_GET, [this]() { handleBattery(); });
    server_.on("/api/battery/clear", HTTP_POST, [this]() { handleBatteryClear(); });
    server_.on("/api/wifi/scan", HTTP_GET, [this]() { handleWifiScan(); });
    server_.on("/api/ha/catalog", HTTP_GET, [this]() { handleHaCatalog(); });
    server_.on("/api/display", HTTP_POST, [this]() { handleDisplay(); });
    server_.on("/api/haptic", HTTP_POST, [this]() { handleHaptic(); });
    server_.on("/api/ble", HTTP_POST, [this]() { handleBle(); });
    server_.on("/api/wifi", HTTP_POST, [this]() { handleWifi(); });
    server_.on("/api/ha", HTTP_POST, [this]() { handleHa(); });
    server_.on("/api/sensors", HTTP_POST, [this]() { handleSensors(); });
    server_.on("/api/system", HTTP_POST, [this]() { handleSystem(); });
    server_.on("/api/ota", HTTP_POST,
               [this]() { handleOtaDone(); },
               [this]() { handleOtaUpload(); });
    server_.on("/api/wallpaper", HTTP_POST,
               [this]() { handleWallpaperDone(); },
               [this]() { handleWallpaperUpload(); });
    server_.on("/api/wallpaper/delete", HTTP_POST, [this]() { handleWallpaperDelete(); });
}

void WebManager::update() {
    bool shouldRun = wifi_.isConnected() && power_.allowRemoteServices();
    if (shouldRun) {
        if (!running_) {
            server_.begin();
            running_ = true;
            Serial.printf("[WEB] Dashboard + OTA running at http://%s/ (%s)\n",
                          wifi_.ipString().c_str(), power_.modeLabel());
        }
        server_.handleClient();
    } else if (running_) {
        stop();
        Serial.printf("[WEB] Stopped (%s)\n",
                      wifi_.isConnected() ? "Battery Mode" : "Wi-Fi disconnected");
    }
}

void WebManager::stop() {
    if (running_) {
        server_.stop();
        running_ = false;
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
    if (!ps.hasBatteryMonitor || ps.batteryPercent < 0) {
        snprintf(pwrShort, sizeof(pwrShort), "%s / --%%", ps.sourceLabel);
    } else {
        snprintf(pwrShort, sizeof(pwrShort), "%s %d%%", ps.sourceLabel, ps.batteryPercent);
    }

    char clkBuf[28];
    snprintf(clkBuf, sizeof(clkBuf), "%02u:%02u:%02u %02u/%02u/%04u",
             dt.hour, dt.minute, dt.second, dt.day, dt.month, dt.year);

    doc["sys"]["freeHeap"]    = ESP.getFreeHeap();
    doc["sys"]["minFreeHeap"] = ESP.getMinFreeHeap();
    doc["sys"]["heapSize"]    = ESP.getHeapSize();
    doc["sys"]["uptime"]      = millis() / 1000;
    doc["sys"]["cpuMhz"]      = power_.currentCpuMhz();
    doc["sys"]["cpuLoad0"]    = power_.cpuLoadCore0();
    doc["sys"]["cpuLoad1"]    = power_.cpuLoadCore1();
    doc["sys"]["cpuLoadAvg"]  = power_.cpuLoadAvg();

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
    doc["power"]["mode"]             = power_.modeLabel();
    doc["power"]["state"]            = power_.stateLabel();
    doc["power"]["cpuMhz"]           = power_.currentCpuMhz();
    doc["power"]["cpuProfile"]       = power_.cpuProfileLabel();
    doc["power"]["lightSleep"]       = false;
    doc["power"]["deepSleep"]        = false;
    doc["power"]["wifiSleep"]          = wifi_.powerSaveLabel();
    doc["power"]["wifiNapSec"]         = cfg.wifiNapTimeoutSec;
    doc["power"]["autoDeepSleepHours"] = cfg.autoDeepSleepHours;
    doc["power"]["hasCurrentSensor"] = false;
    doc["power"]["webTempSec"]       = power_.remoteTempRemainingSec();

    String curSsid = wifi_.connectedSsid();
    doc["wifi"]["connected"] = wifi_.isConnected();
    doc["wifi"]["napping"]   = wifi_.isNapping();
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
    doc["display"]["customType"] = wallpaper_.typeShort();
    doc["display"]["customSize"] = wallpaper_.fileSize();
    doc["display"]["fsUsed"]     = wallpaper_.fsUsed();
    doc["display"]["fsTotal"]    = wallpaper_.fsTotal();

    doc["haptic"]["enabled"]   = cfg.hapticEnabled;
    doc["haptic"]["intensity"] = cfg.hapticIntensity;
    doc["haptic"]["duration"]  = cfg.hapticDurationMs;

    doc["sensors"]["bmpReady"]  = sd.bmpReady;
    doc["sensors"]["bmpActive"] = sensors_.isBmpActive();
    doc["sensors"]["temp"]      = isnan(sd.temperatureC) ? 0.0f : sd.temperatureC;
    doc["sensors"]["press"]     = isnan(sd.pressureHpa)  ? 0.0f : sd.pressureHpa;
    doc["sensors"]["qmiReady"]  = sd.qmiReady;
    doc["sensors"]["qmiActive"] = sensors_.isQmiActive();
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

void WebManager::handleBattery() {
    JsonDocument doc;
    PowerStatus ps = power_.readStatus();
    ActiveBatterySession act = batLog_.activeSession();

    doc["now"]["percent"]     = ps.batteryPercent;
    doc["now"]["voltage"]     = isnan(ps.batteryVoltage) ? 0.0f : ps.batteryVoltage;
    doc["now"]["chargeState"] = ps.chargeState;
    doc["now"]["mode"]        = power_.modeLabel();
    doc["now"]["cpuMhz"]      = power_.currentCpuMhz();

    char tBuf[16];
    snprintf(tBuf, sizeof(tBuf), "%02u:%02u", act.startHour, act.startMin);
    doc["active"]["active"]       = act.active;
    doc["active"]["startTime"]    = tBuf;
    doc["active"]["durationSec"]  = act.durationSec;
    doc["active"]["startPct"]     = act.startPct;
    doc["active"]["curPct"]       = act.curPct;
    doc["active"]["startMv"]      = act.startMv;
    doc["active"]["curMv"]        = act.curMv;
    doc["active"]["avgMaEst"]     = act.avgMaEst;
    doc["active"]["remainSecEst"] = act.remainSecEst;

    JsonArray smpArr = doc["samples"].to<JsonArray>();
    int smpCnt = batLog_.sampleCount();
    for (int i = 0; i < smpCnt; ++i) {
        BatterySample sm;
        if (batLog_.getSample(i, sm)) {
            JsonObject o = smpArr.add<JsonObject>();
            snprintf(tBuf, sizeof(tBuf), "%02u:%02u", sm.hour, sm.minute);
            o["t"]   = tBuf;
            o["pct"] = sm.percent;
            o["mv"]  = sm.mv;
            o["bat"] = (sm.onBattery != 0);
        }
    }

    JsonArray dayArr = doc["days"].to<JsonArray>();
    int dayCnt = batLog_.dayCount();
    for (int i = 0; i < dayCnt; ++i) {
        DailyBatteryStat ds;
        if (batLog_.getDay(i, ds)) {
            JsonObject o = dayArr.add<JsonObject>();
            snprintf(tBuf, sizeof(tBuf), "%02u/%02u/%04u", ds.day, ds.month, ds.year);
            o["date"]     = tBuf;
            o["totalSec"] = ds.totalBatterySec;
            o["dropPct"]  = ds.totalDropPct;
            o["sessions"] = ds.sessionCount;
        }
    }

    JsonArray sesArr = doc["sessions"].to<JsonArray>();
    int sesCnt = batLog_.sessionCount();
    for (int i = 0; i < sesCnt; ++i) {
        BatterySession bs;
        if (batLog_.getSession(i, bs)) {
            JsonObject o = sesArr.add<JsonObject>();
            snprintf(tBuf, sizeof(tBuf), "%02u/%02u", bs.day, bs.month);
            o["date"]        = tBuf;
            char st[8], en[8];
            snprintf(st, sizeof(st), "%02u:%02u", bs.startHour, bs.startMin);
            snprintf(en, sizeof(en), "%02u:%02u", bs.endHour, bs.endMin);
            o["start"]       = st;
            o["end"]         = en;
            o["durationSec"] = bs.durationSec;
            o["startPct"]    = bs.startPct;
            o["endPct"]      = bs.endPct;
            o["startMv"]     = bs.startMv;
            o["endMv"]       = bs.endMv;
            o["avgMaEst"]    = bs.avgMaEst;
        }
    }

    String out;
    serializeJson(doc, out);
    server_.send(200, "application/json", out);
}

void WebManager::handleBatteryClear() {
    batLog_.clearHistory();
    server_.send(200, "application/json", "{\"ok\":true}");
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

void WebManager::handleSensors() {
    JsonDocument doc;
    if (deserializeJson(doc, server_.arg("plain")) != DeserializationError::Ok) {
        server_.send(400, "application/json", "{\"ok\":false}");
        return;
    }
    uint32_t ms = doc["ms"] | 10000;
    if (ms < 1000) ms = 1000;
    if (ms > 60000) ms = 60000;

    uint8_t mask = SensorManager::SENSOR_NONE;
    if (doc["all"] | false) mask |= SensorManager::SENSOR_ALL;
    if (doc["bmp"] | false) mask |= SensorManager::SENSOR_BMP280;
    if (doc["qmi"] | false) mask |= SensorManager::SENSOR_QMI8658;

    if (mask != SensorManager::SENSOR_NONE) {
        sensors_.requestTemporary(mask, ms);
    }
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

void WebManager::handleWallpaperUpload() {
    HTTPUpload& upload = server_.upload();
    if (upload.status == UPLOAD_FILE_START) {
        wallError_ = false;
        wallErrMsg_ = "";
        ui_.notifyActivity();
        String fname = upload.filename;
        fname.toLowerCase();
        bool isGif = fname.endsWith(".gif");
        Serial.printf("[WALL] Start upload: %s (isGif=%d)\n", upload.filename.c_str(), isGif);
        if (!wallpaper_.beginUpload(isGif)) {
            wallError_ = true;
            wallErrMsg_ = "Cannot open LittleFS for wallpaper";
        }
    } else if (upload.status == UPLOAD_FILE_WRITE) {
        if (!wallError_) {
            if (!wallpaper_.writeUpload(upload.buf, upload.currentSize)) {
                wallError_ = true;
                wallErrMsg_ = "File too large (max 115KB GIF / 64.8KB RGB565)";
            }
        }
    } else if (upload.status == UPLOAD_FILE_END) {
        if (!wallpaper_.endUpload(!wallError_)) {
            wallError_ = true;
            if (!wallErrMsg_.length()) wallErrMsg_ = "Failed to load wallpaper/GIF";
        }
    } else if (upload.status == UPLOAD_FILE_ABORTED) {
        wallpaper_.endUpload(false);
        wallError_ = true;
        wallErrMsg_ = "Upload aborted";
    }
}

void WebManager::handleWallpaperDone() {
    if (wallError_ || !wallpaper_.hasCustom()) {
        server_.send(400, "text/plain", wallErrMsg_.length() ? wallErrMsg_ : String("Wallpaper upload failed"));
        return;
    }
    settings_.get().wallpaperId = 4; // Switch automatically to Custom wallpaper
    settings_.save();
    ui_.notifyActivity();
    ui_.forceRedraw();
    String resp = String("{\"ok\":true,\"type\":\"") + wallpaper_.typeShort() +
                  "\",\"size\":" + String(wallpaper_.fileSize()) + "}";
    server_.send(200, "application/json", resp);
}

void WebManager::handleWallpaperDelete() {
    wallpaper_.clearCustom();
    if (settings_.get().wallpaperId == 4) {
        settings_.get().wallpaperId = 0;
        settings_.save();
    }
    ui_.forceRedraw();
    server_.send(200, "application/json", "{\"ok\":true}");
}
