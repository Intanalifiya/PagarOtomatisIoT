#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h>
#include <WiFi.h>
#include <WebServer.h>
#include <SPI.h>
#include <MFRC522.h>
#include <ESP32Servo.h>

// ========== PIN ==========
#define SS_PIN  5
#define RST_PIN 22
const int greenLED = 2;
const int redLED   = 4;
const int buzzer   = 27;
const int servoPin = 13;

// ========== OBJEK ==========
MFRC522 rfid(SS_PIN, RST_PIN);
Servo gateServo;

// PORT DIUBAH KE 80: Menyesuaikan dengan 'to = "target:80"' di wokwi.toml
WebServer server(80);

// ========== WIFI ==========
const char* ssid     = "Wokwi-GUEST"; // Ganti dengan nama WiFi Anda jika tidak di simulasi
const char* password = "";             // Ganti dengan password WiFi Anda

WiFiClientSecure client;

String BOT_TOKEN = "8948370136:AAGsaQV2w8wA86I4NooU1vfSuJiKrnP3FQQ";
String CHAT_ID   = "5706028339";

UniversalTelegramBot *bot = nullptr;

// ========== TIMER AUTO-CLOSE (10 MENIT) ==========
unsigned long waktuBukaPagar = 0;
const unsigned long JEDA_TUTUP_OTOMATIS = 10 * 60 * 1000; // 10 menit

String deviceIP() { return WiFi.localIP().toString(); }

void delayWithServer(unsigned long ms) {
  unsigned long start = millis();
  while (millis() - start < ms) {
    server.handleClient();
    delay(10);
  }
}

void buzzerBeep(int freq, int durationMs) {
  pinMode(buzzer, OUTPUT);
  tone(buzzer, freq, durationMs);
  delayWithServer(durationMs);
  noTone(buzzer);
}

// ========== FIX TOTAL PERGERAKAN SERVO ==========
// Menggunakan metode Attach & Detach agar timer PWM ESP32 tidak bentrok dengan WiFi/RFID
void moveServo(int angle) {
  gateServo.setPeriodHertz(50);
  gateServo.attach(servoPin, 500, 2400); // Hubungkan pin servo tepat sebelum bergerak
  delay(50);
  
  gateServo.write(angle);                // Gerakkan servo
  delay(600);                            // Beri jeda fisik agar motor sampai ke tujuan
  
  gateServo.detach();                    // Lepaskan pin servo agar bebas dari konflik timer
}

// ========== DATA ==========
String allowedUID  = "11 22 33 44";
String lastUID     = "-";
String statusAkses = "Menunggu Kartu";
String statusWarna = "idle";
String statusPagar = "TERTUTUP";

// ========== HTML ==========
String htmlPage() {
  String html = R"rawliteral(
<!DOCTYPE html>
<html lang="id">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1.0">
<title>Pagar Otomatis RFID</title>
<link href="https://fonts.googleapis.com/css2?family=Plus+Jakarta+Sans:wght=400;500;600;700&family=JetBrains+Mono:wght=400;500&display=swap" rel="stylesheet">
<style>
*{box-sizing:border-box;margin:0;padding:0}
:root{
  --c1:#6C3FF5;--c2:#A855F7;--c3:#EC4899;
  /* TEMA SIANG (LIGHT MODE) */
  --bg:#F4F6FA;--surface:#FFFFFF;--card:#FFFFFF;
  --border:rgba(108,63,245,.15);--border2:rgba(168,85,247,.2);
  --text:#1E1B24;--muted:#625F6E;
  --green:#16A34A;--green-bg:rgba(22,163,74,.1);--green-border:rgba(22,163,74,.25);
  --red:#DC2626;--red-bg:rgba(220,38,38,.1);--red-border:rgba(220,38,38,.25);
  --amber:#D97706;--amber-bg:rgba(217,119,6,.1);
}
body{font-family:'Plus Jakarta Sans',sans-serif;background:var(--bg);color:var(--text);min-height:100vh;padding:20px 16px 32px}
.page{max-width:900px;margin:0 auto}

/* PAGE TITLE */
.page-header{text-align:center;margin-bottom:28px}
.badge-chip{display:inline-flex;align-items:center;gap:6px;background:rgba(108,63,245,.1);border:1px solid rgba(108,63,245,.3);border-radius:20px;padding:5px 14px;font-size:11px;font-weight:600;color:#5B31D6;letter-spacing:.5px;text-transform:uppercase;margin-bottom:14px}
.badge-chip::before{content:'';width:7px;height:7px;border-radius:50%;background:#6C3FF5;animation:pulse 2s infinite}
.page-title{font-size:30px;font-weight:700;letter-spacing:-.5px;background:linear-gradient(135deg,#4F27D1 0%,#8B2FC9 50%,#D92E7D 100%);-webkit-background-clip:text;-webkit-text-fill-color:transparent;background-clip:text;margin-bottom:6px}
.page-sub{font-size:13px;color:var(--muted)}

/* HERO ROW */
.hero-row{display:grid;grid-template-columns:1fr 380px;gap:14px;margin-bottom:14px}

/* HOUSE CARD */
.house-card{background:var(--card);border:1px solid var(--border);border-radius:20px;overflow:hidden;position:relative;display:flex;flex-direction:column;box-shadow:0 4px 20px rgba(0,0,0,0.05)}
.house-vis{flex:1;padding:16px 16px 0;display:flex;align-items:center;justify-content:center;background:#E0F2FE} /* Background Langit Siang Cerah */
.house-bottom{padding:12px 16px;border-top:1px solid var(--border);display:flex;align-items:center;justify-content:space-between;background:#FAF9FC}
.hb-label{font-size:11px;color:var(--muted);font-weight:500;text-transform:uppercase;letter-spacing:.4px}
.hb-val{font-size:13px;font-weight:600;color:var(--text)}

/* STATUS CARD */
.status-card{background:var(--card);border:1px solid var(--border);border-radius:20px;padding:18px;display:flex;flex-direction:column;gap:14px;box-shadow:0 4px 20px rgba(0,0,0,0.05)}

.acc-box{border-radius:14px;padding:14px;border:1px solid;display:flex;align-items:center;gap:12px;transition:all .3s}
.acc-box.idle{background:rgba(139,122,173,.08);border-color:rgba(139,122,173,.2)}
.acc-box.green{background:var(--green-bg);border-color:var(--green-border)}
.acc-box.red{background:var(--red-bg);border-color:var(--red-border)}
.acc-icon{width:42px;height:42px;border-radius:12px;display:flex;align-items:center;justify-content:center;flex-shrink:0;font-size:20px}
.acc-icon.idle{background:rgba(139,122,173,.15)}
.acc-icon.green{background:rgba(34,197,94,.2)}
.acc-icon.red{background:rgba(244,63,94,.2)}
.acc-text .lbl{font-size:10px;color:var(--muted);font-weight:600;text-transform:uppercase;letter-spacing:.4px;margin-bottom:3px}
.acc-text .val{font-size:15px;font-weight:700;letter-spacing:-.2px}
.acc-text .val.idle{color:var(--muted)}
.acc-text .val.green{color:var(--green)}
.acc-text .val.red{color:var(--red)}

.info-row{display:grid;grid-template-columns:1fr 1fr;gap:8px}
.info-item{background:rgba(108,63,245,.05);border:1px solid var(--border);border-radius:10px;padding:10px}
.info-item .lbl{font-size:9px;color:var(--muted);text-transform:uppercase;letter-spacing:.5px;font-weight:600;margin-bottom:4px}
.info-item .val{font-family:'JetBrains Mono',monospace;font-size:11px;color:var(--text);word-break:break-all}

.pagar-state{display:flex;align-items:center;justify-content:center;gap:10px;padding:10px 0}
.pstate-dot{width:10px;height:10px;border-radius:50%;flex-shrink:0}
.pstate-dot.idle{background:var(--muted)}
.pstate-dot.green{background:var(--green);box-shadow:0 0 8px rgba(34,197,94,.4)}
.pstate-dot.red{background:var(--red);box-shadow:0 0 8px rgba(244,63,94,.4)}
.pstate-text{font-family:'JetBrains Mono',monospace;font-size:13px;font-weight:500;color:var(--text)}

.btn-group { display: flex; flex-direction: column; gap: 8px; }
.btn-open{width:100%;padding:13px;background:linear-gradient(135deg,var(--c1),var(--c2));color:#fff;border:none;border-radius:12px;font-family:'Plus Jakarta Sans',sans-serif;font-size:14px;font-weight:700;letter-spacing:.3px;cursor:pointer;transition:all .2s;display:flex;align-items:center;justify-content:center;gap:8px}
.btn-open:hover{filter:brightness(1.1);transform:translateY(-1px)}
.btn-open:active{transform:scale(.98)}

.btn-close{width:100%;padding:13px;background:linear-gradient(135deg, #F43F5E, #E11D48);color:#fff;border:none;border-radius:12px;font-family:'Plus Jakarta Sans',sans-serif;font-size:14px;font-weight:700;letter-spacing:.3px;cursor:pointer;transition:all .2s;display:flex;align-items:center;justify-content:center;gap:8px}
.btn-close:hover{filter:brightness(1.1);transform:translateY(-1px)}
.btn-close:active{transform:scale(.98)}

/* STAT ROW (DIUBAH KE 3 KOLOM KARENA SERVO DIHAPUS) */
.stat-row{display:grid;grid-template-columns:repeat(3,1fr);gap:10px;margin-bottom:14px}
.stat-card{background:var(--card);border:1px solid var(--border);border-radius:16px;padding:14px;position:relative;overflow:hidden;box-shadow:0 4px 20px rgba(0,0,0,0.03)}
.stat-card::before{content:'';position:absolute;top:0;left:0;right:0;height:3px;border-radius:16px 16px 0 0}
.stat-card.s-purple::before{background:linear-gradient(90deg,var(--c1),var(--c2))}
.stat-card.s-pink::before{background:linear-gradient(90deg,var(--c2),var(--c3))}
.stat-card.s-green::before{background:linear-gradient(90deg,#22C55E,#86EFAC)}
.stat-card.s-amber::before{background:linear-gradient(90deg,#F59E0B,#FDE68A)}
.stat-card .lbl{font-size:10px;color:var(--muted);font-weight:600;text-transform:uppercase;letter-spacing:.4px;margin-bottom:10px}
.stat-card .num{font-size:28px;font-weight:700;letter-spacing:-1px;line-height:1}
.stat-card .sub{font-size:11px;color:var(--muted);margin-top:3px}
.mini-bars{display:flex;align-items:flex-end;gap:3px;height:32px;margin-top:10px}
.mbar{flex:1;border-radius:3px;background:rgba(108,63,245,.1);transition:height .4s}
.mbar.hi{background:linear-gradient(180deg,var(--c2),var(--c1))}
.gauge-wrap{display:flex;flex-direction:column;align-items:center;margin-top:4px}
.gauge-svg{width:80px;height:46px}
.gauge-num{font-size:20px;font-weight:700;margin-top:-2px;letter-spacing:-.5px}
.access-nums{display:flex;gap:14px;margin-top:4px}
.anum{display:flex;align-items:center;gap:6px}
.adot{width:7px;height:7px;border-radius:50%}

/* BOTTOM ROW */
.bottom-row{display:grid;grid-template-columns:1fr 1fr 1fr;gap:10px}
.bcard{background:var(--card);border:1px solid var(--border);border-radius:16px;padding:14px;box-shadow:0 4px 20px rgba(0,0,0,0.03)}
.bcard-title{font-size:10px;font-weight:700;color:var(--muted);text-transform:uppercase;letter-spacing:.5px;margin-bottom:12px;display:flex;justify-content:space-between;align-items:center}
.bcard-title a{font-size:10px;color:var(--c2);text-decoration:none;cursor:pointer;font-weight:600}
.log-item{display:flex;align-items:center;gap:8px;padding:6px 0;border-bottom:1px solid rgba(108,63,245,.08);font-size:11px;color:var(--text)}
.log-item:last-child{border-bottom:none}
.log-dot{width:18px;height:18px;border-radius:50%;display:flex;align-items:center;justify-content:center;flex-shrink:0;font-size:9px}
.log-dot.ok{background:var(--green-bg);color:var(--green)}
.log-dot.deny{background:var(--red-bg);color:var(--red)}
.log-dot.auto{background:var(--amber-bg);color:var(--amber)}
.log-time{margin-left:auto;font-size:9px;color:var(--muted);font-family:'JetBrains Mono',monospace}
.dev-row{display:flex;justify-content:space-between;align-items:center;padding:6px 0;border-bottom:1px solid rgba(108,63,245,.08);font-size:11px}
.dev-row:last-child{border-bottom:none}
.online-pill{display:flex;align-items:center;gap:4px;font-size:10px;color:var(--green);font-weight:600}
.online-pill::before{content:'';width:5px;height:5px;border-radius:50%;background:var(--green)}
.sec-row{display:flex;justify-content:space-between;align-items:center;padding:6px 0;border-bottom:1px solid rgba(108,63,245,.08);font-size:11px}
.sec-row:last-child{border-bottom:none}
.sec-val{font-size:10px;color:var(--muted)}
.sec-val.on{color:var(--green)}

/* ANIMASI GESER PAGAR HITAM PANJANG KE SAMPING */
#sliding-gate {
  transition: transform 1.2s cubic-bezier(0.4, 0, 0.2, 1);
}
.gate-open #sliding-gate {
  transform: translateX(-110px); /* Pagar bergeser ke kiri (terbuka) */
}
.gate-denied #sliding-gate {
  animation: gshake 0.45s ease;
}

@keyframes gshake{0%,100%{transform:translateX(0)}20%{transform:translateX(-5px)}60%{transform:translateX(5px)}80%{transform:translateX(-3px)}}
@keyframes pulse{0%,100%{opacity:1}50%{opacity:.4}}
@keyframes floatY{0%,100%{transform:translateY(0)}50%{transform:translateY(-4px)}}

@media(max-width:700px){
  .hero-row{grid-template-columns:1fr}
  .stat-row{grid-template-columns:1fr}
  .bottom-row{grid-template-columns:1fr}
  .page-title{font-size:22px}
}
</style>
</head>
<body>
<div class="page">

<div class="page-header">
  <div class="badge-chip">&#9679; Sistem IoT Aktif</div>
  <div class="page-title">Pagar Otomatis RFID</div>
  <div class="page-sub">Kelompok 7 &mdash; Akses via http://localhost:8080</div>
</div>

<div class="hero-row">

  <div class="house-card">
    <div class="house-vis">
      <div id="hw" style="width:100%;max-width:320px">
        <svg viewBox="0 0 270 200" xmlns="http://www.w3.org/2000/svg" style="width:100%;height:auto;display:block">
          <defs>
            <path id="cloud" d="M10 20 a 5 5 0 0 1 10 0 a 7 7 0 0 1 14 0 a 5 5 0 0 1 8 0 a 4 4 0 0 1 -32 0 z" fill="#FFFFFF" opacity="0.85"/>
          </defs>
          
          <rect width="270" height="200" fill="#BAE6FD" rx="10"/>
          
          <circle cx="230" cy="35" r="16" fill="#FBBF24"/>
          <circle cx="230" cy="35" r="22" fill="#FBBF24" opacity="0.3"/>
          
          <use href="#cloud" x="20" y="15" transform="scale(0.8)"/>
          <use href="#cloud" x="120" y="5" transform="scale(0.6)"/>

          <rect x="0" y="158" width="270" height="42" fill="#94A3B8" rx="0"/>
          <polygon points="100,200 118,158 152,158 170,200" fill="#64748B" opacity="0.4"/>
          <line x1="135" y1="158" x2="135" y2="200" stroke="#FFFFFF" stroke-width="1.5" stroke-dasharray="4,4"/>
          <rect x="0" y="155" width="270" height="4" fill="#475569" opacity="0.3"/>
          
          <rect x="72" y="92" width="126" height="68" fill="#F8FAFC" stroke="#CBD5E1" stroke-width="1.2"/>
          <polygon points="62,94 135,40 208,94" fill="#E2E8F0" stroke="#94A3B8" stroke-width="1.5"/>
          
          <rect x="163" y="52" width="13" height="24" fill="#CBD5E1"/>
          
          <rect x="82" y="104" width="28" height="22" fill="#38BDF8" stroke="#94A3B8" stroke-width="1" rx="2"/>
          <line x1="96" y1="104" x2="96" y2="126" stroke="#FFFFFF" stroke-width="1"/>
          <line x1="82" y1="115" x2="110" y2="115" stroke="#FFFFFF" stroke-width="1"/>
          
          <rect x="160" y="104" width="28" height="22" fill="#38BDF8" stroke="#94A3B8" stroke-width="1" rx="2"/>
          <line x1="174" y1="104" x2="174" y2="126" stroke="#FFFFFF" stroke-width="1"/>
          <line x1="160" y1="115" x2="188" y2="115" stroke="#FFFFFF" stroke-width="1"/>
          
          <rect x="120" y="116" width="30" height="44" fill="#94A3B8" stroke="#64748B" stroke-width="1" rx="2"/>
          <circle cx="144" cy="138" r="2" fill="#F59E0B"/>
          
          <rect x="0" y="132" width="55" height="26" fill="#CBD5E1" stroke="#94A3B8" stroke-width="1"/>
          <rect x="195" y="132" width="75" height="26" fill="#CBD5E1" stroke="#94A3B8" stroke-width="1"/>
          
          <rect x="42" y="125" width="10" height="15" fill="#334155" rx="1"/>
          <circle cx="47" cy="130" r="1.5" fill="#22C55E" id="rfid-led"/>
          <circle cx="47" cy="130" r="3" fill="#22C55E" opacity="0.4" id="rfid-glow"/>

          <g id="sliding-gate">
            <rect x="55" y="124" width="140" height="34" fill="none" stroke="#1E293B" stroke-width="2"/>
            <line x1="60" y1="124" x2="60" y2="158" stroke="#1E293B" stroke-width="1.5"/>
            <line x1="70" y1="124" x2="70" y2="158" stroke="#1E293B" stroke-width="1.5"/>
            <line x1="80" y1="124" x2="80" y2="158" stroke="#1E293B" stroke-width="1.5"/>
            <line x1="90" y1="124" x2="90" y2="158" stroke="#1E293B" stroke-width="1.5"/>
            <line x1="100" y1="124" x2="100" y2="158" stroke="#1E293B" stroke-width="1.5"/>
            <line x1="110" y1="124" x2="110" y2="158" stroke="#1E293B" stroke-width="1.5"/>
            <line x1="120" y1="124" x2="120" y2="158" stroke="#1E293B" stroke-width="1.5"/>
            <line x1="130" y1="124" x2="130" y2="158" stroke="#1E293B" stroke-width="1.5"/>
            <line x1="140" y1="124" x2="140" y2="158" stroke="#1E293B" stroke-width="1.5"/>
            <line x1="150" y1="124" x2="150" y2="158" stroke="#1E293B" stroke-width="1.5"/>
            <line x1="160" y1="124" x2="160" y2="158" stroke="#1E293B" stroke-width="1.5"/>
            <line x1="170" y1="124" x2="170" y2="158" stroke="#1E293B" stroke-width="1.5"/>
            <line x1="180" y1="124" x2="180" y2="158" stroke="#1E293B" stroke-width="1.5"/>
            <line x1="190" y1="124" x2="190" y2="158" stroke="#1E293B" stroke-width="1.5"/>
            <line x1="55" y1="141" x2="195" y2="141" stroke="#1E293B" stroke-width="1"/>
            <circle cx="75" cy="159" r="1.5" fill="#475569"/>
            <circle cx="175" cy="159" r="1.5" fill="#475569"/>
          </g>
          <rect x="82" y="62" width="106" height="20" fill="#FFFFFF" rx="10" stroke="#6C3FF5" stroke-width="1" opacity="0.95"/>
          <text id="sf-svg" x="135" y="75" text-anchor="middle" font-size="9" font-family="Plus Jakarta Sans,sans-serif" font-weight="700" fill="#5B31D6">&#x1F512; Gerbang Tertutup</text>
        </svg>
      </div>
    </div>
    <div class="house-bottom">
      <div><div class="hb-label">Sistem</div><div class="hb-val" id="hb-sys">ESP32 IoT</div></div>
      <div style="text-align:center"><div class="hb-label">Koneksi</div><div class="hb-val" style="color:#16A34A">&#11044; Online</div></div>
      <div style="text-align:right"><div class="hb-label">Kelompok</div><div class="hb-val">Kelompok 7</div></div>
    </div>
  </div>

  <div class="status-card">
    <div class="acc-box idle" id="acc-box">
      <div class="acc-icon idle" id="acc-icon">&#x23F3;</div>
      <div class="acc-text">
        <div class="lbl">Status Akses</div>
        <div class="val idle" id="acc-val">Menunggu Kartu</div>
      </div>
    </div>

    <div class="info-row">
      <div class="info-item">
        <div class="lbl">&#x1F4E1; Alamat Web Host</div>
        <div class="val" id="ip-val">localhost:8080</div>
      </div>
      <div class="info-item">
        <div class="lbl">&#x1FAA9; UID Kartu</div>
        <div class="val" id="uid-val">—</div>
      </div>
    </div>

    <div class="pagar-state">
      <div class="pstate-dot idle" id="pstate-dot"></div>
      <div class="pstate-text" id="pstate-txt">PAGAR TERTUTUP</div>
    </div>

    <div class="btn-group">
      <button class="btn-open" onclick="openManual()">
        &#x1F513;&nbsp; Buka Pagar Manual
      </button>
      <button class="btn-close" onclick="closeManual()">
        &#x1F512;&nbsp; Tutup Pagar Manual
      </button>
    </div>
  </div>

</div><div class="stat-row">
  <div class="stat-card s-purple">
    <div class="lbl">Aktivitas Hari Ini</div>
    <div class="num" id="cnt-today">0</div>
    <div class="sub">aksi tercatat</div>
    <div class="mini-bars">
      <div class="mbar" style="height:40%"></div>
      <div class="mbar" style="height:55%"></div>
      <div class="mbar" style="height:30%"></div>
      <div class="mbar" style="height:70%"></div>
      <div class="mbar" style="height:45%"></div>
      <div class="mbar" style="height:82%"></div>
      <div class="mbar hi" style="height:8%" id="today-bar"></div>
    </div>
  </div>
  <div class="stat-card s-green">
    <div class="lbl">Akses Hari Ini</div>
    <div class="access-nums">
      <div class="anum"><div class="adot" style="background:#16A34A"></div><div><div class="num" style="font-size:20px" id="cnt-ok">0</div><div class="sub">Dibuka</div></div></div>
      <div class="anum"><div class="adot" style="background:#DC2626"></div><div><div class="num" style="font-size:20px" id="cnt-deny">0</div><div class="sub">Ditolak</div></div></div>
    </div>
    <div style="font-size:10px;color:var(--muted);margin-top:10px">Terakhir: <span id="last-user" style="color:var(--text)">—</span> <span id="last-time" style="font-family:'JetBrains Mono',monospace;font-size:9px">—</span></div>
  </div>
  <div class="stat-card s-amber">
    <div class="lbl">Daya Perangkat</div>
    <div class="gauge-wrap">
      <svg class="gauge-svg" viewBox="0 0 80 46">
        <path d="M4 44 A36 36 0 0 1 76 44" fill="none" stroke="rgba(245,158,11,.1)" stroke-width="8" stroke-linecap="round"/>
        <path d="M4 44 A36 36 0 0 1 76 44" fill="none" stroke="url(#ag)" stroke-width="8" stroke-linecap="round" stroke-dasharray="113" stroke-dashoffset="17"/>
        <defs><linearGradient id="ag" x1="0" y1="0" x2="1" y2="0"><stop offset="0%" stop-color="#16A34A"/><stop offset="100%" stop-color="#4ADE80"/></linearGradient></defs>
      </svg>
      <div class="gauge-num">85%</div>
    </div>
    <div class="sub" style="text-align:center">220V &middot; 48W</div>
  </div>
</div>

<div class="bottom-row">
  <div class="bcard">
    <div class="bcard-title">Riwayat Terbaru <a onclick="viewAllLogs()">Lihat semua &rsaquo;</a></div>
    <div id="log-list"><div class="log-item" style="color:var(--muted)">Belum ada aktivitas...</div></div>
  </div>
  <div class="bcard">
    <div class="bcard-title">Status Perangkat</div>
    <div class="dev-row"><span>Motor Servo</span><div class="online-pill">Online</div></div>
    <div class="dev-row"><span>Sensor RFID</span><div class="online-pill">Online</div></div>
    <div class="dev-row"><span>LED Indikator</span><div class="online-pill">Online</div></div>
    <div class="dev-row"><span>Buzzer</span><div class="online-pill">Online</div></div>
    <div class="dev-row"><span>Telegram Bot</span><div class="online-pill">Aktif</div></div>
  </div>
  <div class="bcard">
    <div class="bcard-title">Keamanan</div>
    <div class="sec-row"><span>Mode</span><div class="sec-val">Rumah &rsaquo;</div></div>
    <div class="sec-row"><span>Notifikasi Telegram</span><div class="sec-val on">Aktif</div></div>
    <div class="sec-row"><span>Tutup Otomatis</span><div class="sec-val" style="color:var(--amber)">ON (10 Mnt)</div></div>
    <div class="sec-row"><span>UID Terdaftar</span><div class="sec-val" style="font-family:'JetBrains Mono',monospace;font-size:9px">11 22 33 44</div></div>
    <div class="sec-row"><span>Integrasi Alarm</span><div class="sec-val on">Aktif</div></div>
  </div>
</div>

</div><script>
const logs=[];let cntT=0,cntOk=0,cntDeny=0,prevStatus='';

function fmt(){const d=new Date();return d.getHours().toString().padStart(2,'0')+':'+d.getMinutes().toString().padStart(2,'0');}

function addLog(type,msg){
  logs.unshift({type,msg,t:fmt()});
  if(logs.length>6)logs.pop();
  renderLogs();
  cntT++;
  document.getElementById('cnt-today').textContent=cntT;
  document.getElementById('today-bar').style.height=Math.min(cntT*14+8,95)+'%';
  document.getElementById('last-time').textContent=fmt();
}

function renderLogs(){
  const el=document.getElementById('log-list');
  if(!logs.length){el.innerHTML='<div class="log-item" style="color:var(--muted)">Belum ada aktivitas...</div>';return;}
  const ic={ok:'&#x2714;',deny:'&#x2718;',auto:'&#x23F0;'};
  el.innerHTML=logs.map(l=>`<div class="log-item"><div class="log-dot ${l.type}">${ic[l.type]||'&bull;'}</div><span style="flex:1;overflow:hidden;text-overflow:ellipsis;white-space:nowrap">${l.msg}</span><span class="log-time">${l.t}</span></div>`).join('');
}

function viewAllLogs(){
  if(logs.length === 0){
    alert("Belum ada riwayat aktivitas tercatat.");
    return;
  }
  let txt = "=== DAFTAR SEMUA RIWAYAT ===\n";
  logs.forEach((l, i) => {
    txt += `[${l.t}] ${l.msg}\n`;
  });
  alert(txt);
}

function setGate(state){
  const hw=document.getElementById('hw');
  const ab=document.getElementById('acc-box');
  const ai=document.getElementById('acc-icon');
  const av=document.getElementById('acc-val');
  const pd=document.getElementById('pstate-dot');
  const pt=document.getElementById('pstate-txt');
  const sf=document.getElementById('sf-svg');
  const led=document.getElementById('rfid-led');
  const glo=document.getElementById('rfid-glow');
  
  if(state==='open'){
    hw.className='gate-open';
    ab.className='acc-box green';ai.className='acc-icon green';ai.textContent='🔓';
    av.className='val green';
    pd.className='pstate-dot green';pt.textContent='PAGAR TERBUKA';
    sf.textContent='🔓 Gerbang Terbuka';sf.setAttribute('fill','#16A34A');
    led.setAttribute('fill','#22C55E');glo.setAttribute('fill','#22C55E');
  } else if(state==='denied'){
    hw.className='gate-denied';
    ab.className='acc-box red';ai.className='acc-icon red';ai.textContent='❌';
    av.className='val red';
    pd.className='pstate-dot red';pt.textContent='AKSES DITOLAK';
    sf.textContent='❌ Akses Ditolak';sf.setAttribute('fill','#DC2626');
    led.setAttribute('fill','#F43F5E');glo.setAttribute('fill','#F43F5E');
    setTimeout(()=>setGate('closed'),2200);
  } else {
    hw.className='';
    ab.className='acc-box idle';ai.className='acc-icon idle';ai.textContent='⏳';
    av.className='val idle';
    pd.className='pstate-dot idle';pt.textContent='PAGAR TERTUTUP';
    sf.textContent='🔒 Gerbang Tertutup';sf.setAttribute('fill','#5B31D6');
    led.setAttribute('fill','#22C55E');glo.setAttribute('fill','#22C55E');
  }
}

function openManual(){
  document.getElementById('acc-val').textContent='Dibuka Manual';
  document.getElementById('last-user').textContent='Manual';
  fetch('/open').then(r=>r.json()).then(data=>{
    if(data.status==='ok') {
      setGate('open');
      addLog('ok','Pagar dibuka manual');
      document.getElementById('cnt-ok').textContent=++cntOk;
    }
  }).catch(()=>{});
}

function closeManual(){
  fetch('/close').then(r=>r.json()).then(data=>{
    if(data.status==='ok') {
      setGate('closed');
      document.getElementById('acc-val').textContent='Menunggu Kartu';
      addLog('auto','Pagar ditutup manual');
    }
  }).catch(()=>{});
}

function updateStatus(){
  fetch('/status').then(r=>r.json()).then(data=>{
    if(data.status!==prevStatus){
      document.getElementById('acc-val').textContent=data.status;
      document.getElementById('uid-val').textContent=data.uid||'—';
      if(data.warna==='green' || data.pagar==='TERBUKA'){
        setGate('open');
        if(data.status != "Pagar Terbuka" && prevStatus != "Akses Diterima"){
          addLog('ok',data.status+(data.uid!='-'?' · '+data.uid:''));
          document.getElementById('last-user').textContent=data.uid!='-'?'Kartu RFID':'Manual';
          document.getElementById('cnt-ok').textContent=++cntOk;
        }
      } else if(data.status==='Akses Ditolak'){
        setGate('denied');
        addLog('deny','Ditolak · '+data.uid);
        document.getElementById('cnt-deny').textContent=++cntDeny;
      } else if(data.status==='Menunggu Kartu' && data.pagar==='TERTUTUP'){
        setGate('closed');
      }
      prevStatus=data.status;
    }
  }).catch(()=>{});
}

setInterval(updateStatus,1500);
window.onload=updateStatus;
</script>
</body>
</html>
)rawliteral";
  return html;
}

// ========== ENDPOINTS ==========
void handleRoot() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Cache-Control", "no-cache");
  server.send(200, "text/html", htmlPage());
}

void handleStatus() {
  String json = "{";
  json += "\"ip\":\""     + deviceIP()  + "\",";
  json += "\"uid\":\""    + lastUID     + "\",";
  json += "\"status\":\"" + statusAkses + "\",";
  json += "\"warna\":\""  + statusWarna + "\",";
  json += "\"pagar\":\""  + statusPagar + "\"";
  json += "}";
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "application/json", json);
}

void sendTelegram(String pesan);

void handleOpen() {
  statusAkses = "Pagar Terbuka";
  statusWarna = "green";
  statusPagar = "TERBUKA";
  waktuBukaPagar = millis();

  sendTelegram("🔓 PAGAR DIBUKA MANUAL\nMelalui Dashboard Web");
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "application/json", "{\"status\":\"ok\"}");

  digitalWrite(greenLED, HIGH);
  buzzerBeep(1000, 150);

  Serial.println("Servo -> 90 (buka)");
  moveServo(90);
}

void handleClose() {
  statusAkses = "Menunggu Kartu";
  statusWarna = "idle";
  statusPagar = "TERTUTUP";
  waktuBukaPagar = 0;
  
  sendTelegram("🔒 PAGAR DITUTUP MANUAL\nMelalui Dashboard Web");
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "application/json", "{\"status\":\"ok\"}");

  digitalWrite(greenLED, LOW);
  buzzerBeep(800, 150);

  Serial.println("Servo -> 0 (tutup)");
  moveServo(0);
}

void handleSetTelegram() {
  if (server.hasArg("token") && server.hasArg("chat")) {
    String t = server.arg("token");
    String c = server.arg("chat");
    if (t.length() > 10 && c.length() > 0) {
      BOT_TOKEN = t; CHAT_ID = c;
      if (bot) { delete bot; bot = nullptr; }
      bot = new UniversalTelegramBot(BOT_TOKEN.c_str(), client);
      server.sendHeader("Access-Control-Allow-Origin", "*");
      server.send(200, "application/json", "{\"status\":\"ok\"}");
      return;
    }
  }
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(400, "application/json", "{\"status\":\"error\"}");
}

void sendTelegram(String pesan) {
  if (WiFi.status() != WL_CONNECTED) return;
  if (!bot) { Serial.println("Bot belum dikonfigurasi."); return; }
  Serial.println("Telegram: " + pesan);
  bool res = bot->sendMessage(CHAT_ID, pesan, "");
  Serial.println(res ? "Telegram OK" : "Telegram GAGAL");
}

// ========== SETUP ==========
void setup() {
  Serial.begin(115200);
  Serial.println("=== START WOKWI SIMULATION ===");

  pinMode(greenLED, OUTPUT);
  pinMode(redLED,   OUTPUT);
  pinMode(buzzer,   OUTPUT);

  // Inisialisasi awal servo ke posisi 0
  moveServo(0);

  SPI.begin(18, 19, 23, 5);
  rfid.PCD_Init();

  WiFi.begin(ssid, password);
  int retry = 0;
  while (WiFi.status() != WL_CONNECTED && retry < 20) {
    delay(500); Serial.print("."); retry++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    client.setInsecure();
    if (BOT_TOKEN.length() > 10 && CHAT_ID.length() > 0) {
      if (bot) delete bot;
      bot = new UniversalTelegramBot(BOT_TOKEN.c_str(), client);
      sendTelegram(String("🚧 Sistem Pagar RFID Aktif"));
    }
    Serial.println("\nWiFi OK!");
    Serial.println("Buka di Browser -> http://localhost:8080");
  } else {
    Serial.println("\nWiFi GAGAL!");
  }

  server.on("/",            handleRoot);
  server.on("/status",      handleStatus);
  server.on("/open",        handleOpen);
  server.on("/close",       handleClose);
  server.on("/setTelegram", handleSetTelegram);
  server.onNotFound([]() {
    server.sendHeader("Access-Control-Allow-Origin", "*");
    server.send(404, "text/plain", "Not found");
  });
  server.begin();
  Serial.println("[WOKWI READY] Server HTTP Internal Port 80 OK");
}

// ========== LOOP ==========
void loop() {
  server.handleClient();

  // --- TIMEOUT AUTO-CLOSE (10 MENIT) ---
  if (statusPagar == "TERBUKA" && waktuBukaPagar > 0) {
    if (millis() - waktuBukaPagar >= JEDA_TUTUP_OTOMATIS) {
      Serial.println("Timeout 10 Menit! Menutup Pagar Otomatis.");
      statusAkses = "Menunggu Kartu";
      statusWarna = "idle";
      statusPagar = "TERTUTUP";
      waktuBukaPagar = 0;

      sendTelegram("⏳ AUTO-CLOSE TIMEOUT\nPagar ditutup otomatis setelah 10 menit.");
      
      digitalWrite(greenLED, LOW);
      buzzerBeep(800, 150);
      moveServo(0);
    }
  }

  if (!rfid.PICC_IsNewCardPresent()) return;
  if (!rfid.PICC_ReadCardSerial())   return;

  String uid = "";
  for (byte i = 0; i < rfid.uid.size; i++) {
    if (rfid.uid.uidByte[i] < 0x10) uid += "0";
    uid += String(rfid.uid.uidByte[i], HEX);
    if (i < rfid.uid.size - 1) uid += " ";
  }
  uid.toUpperCase();
  lastUID = uid;

  if (uid == allowedUID) {
    statusAkses = "Akses Diterima";
    statusWarna = "green";
    statusPagar = "TERBUKA";
    waktuBukaPagar = millis();

    sendTelegram("✅ AKSES DITERIMA\nUID: " + uid + "\nStatus: Pagar Terbuka");

    digitalWrite(greenLED, HIGH);
    buzzerBeep(1000, 150);

    Serial.println("Servo -> 90 (buka)");
    moveServo(90);
    
  } else {
    statusAkses = "Akses Ditolak";
    statusWarna = "red";
    statusPagar = "DITOLAK";
    sendTelegram("❌ AKSES DITOLAK\nUID: " + uid + "\nStatus: Kartu Tidak Terdaftar");

    for (int i = 0; i < 3; i++) {
      digitalWrite(redLED, HIGH);
      buzzerBeep(500, 200);
      digitalWrite(redLED, LOW);
      delayWithServer(150);
    }
    
    delayWithServer(1000);
    statusAkses = "Menunggu Kartu";
    statusWarna = "idle";
    statusPagar = "TERTUTUP";
  }

  rfid.PICC_HaltA();
}