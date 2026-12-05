#include "maintenance_portal.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <Update.h>
#include <WiFi.h>
#include <cstdio>
#include <cstring>
#include <esp_ota_ops.h>
#include <esp_system.h>

#include "config.h"
#include "config_store.h"
#include "runtime_utils.h"
#include "text_utils.h"

namespace {

constexpr uint16_t HTTP_PORT = 80;
constexpr uint16_t DNS_PORT = 53;
constexpr uint32_t REBOOT_GRACE_MS = 900;

// Self-contained mobile-friendly HTML/CSS/JS portal stored in Flash (PROGMEM).
// Zero external CDN dependencies so it works identically in offline SoftAP mode.
const char PORTAL_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="pt">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>STCP Bus Display — Manutenção</title>
<style>
:root{--bg:#f5f5f4;--card:#fff;--ink:#111;--muted:#57534e;--border:#d6d3d1;--accent:#111;--danger:#b91c1c;--ok:#15803d}
*{box-sizing:border-box}
body{margin:0;padding:16px;font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;background:var(--bg);color:var(--ink);line-height:1.45}
.wrap{max-width:640px;margin:0 auto}
header{margin-bottom:16px}
h1{margin:0 0 4px;font-size:1.35rem}
.meta{font-size:.82rem;color:var(--muted)}
.card{background:var(--card);border:1px solid var(--border);border-radius:10px;padding:16px;margin-bottom:14px}
h2{margin:0 0 12px;font-size:1.05rem;border-bottom:1px solid var(--border);padding-bottom:6px}
.pair-row{display:flex;gap:8px;align-items:center;margin-bottom:8px}
.pair-row input{flex:1;min-width:0;text-transform:uppercase;font-family:ui-monospace,SFMono-Regular,Menlo,monospace}
.grid{display:grid;grid-template-columns:1fr 1fr;gap:10px}
@media(max-width:480px){.grid{grid-template-columns:1fr}}
label{display:block;font-size:.82rem;color:var(--muted);margin-bottom:4px}
input[type=text],input[type=number],input[type=password],input[type=time],input[type=file]{width:100%;padding:9px 10px;border:1px solid var(--border);border-radius:7px;font-size:.95rem;background:#fff;color:var(--ink)}
.hint{font-size:.78rem;color:var(--muted);margin-top:4px}
.btn{display:inline-flex;align-items:center;justify-content:center;gap:6px;padding:9px 14px;border-radius:7px;border:1px solid var(--accent);background:var(--accent);color:#fff;font-size:.9rem;font-weight:600;cursor:pointer}
.btn.sec{background:#fff;color:var(--ink);border-color:var(--border)}
.btn.danger{background:#fff;color:var(--danger);border-color:#fca5a5}
.btn.sm{padding:6px 10px;font-size:.82rem}
.btn:disabled{opacity:.5;cursor:not-allowed}
.actions{display:flex;flex-wrap:wrap;gap:8px;margin-top:12px}
.msg{margin-top:10px;padding:10px 12px;border-radius:7px;font-size:.88rem;display:none}
.msg.ok{display:block;background:#dcfce7;color:var(--ok);border:1px solid #86efac}
.msg.err{display:block;background:#fee2e2;color:var(--danger);border:1px solid #fca5a5}
.prog{width:100%;height:10px;background:#e7e5e4;border-radius:999px;overflow:hidden;margin-top:10px;display:none}
.prog>div{height:100%;width:0%;background:var(--accent);transition:width .15s}
.chk{display:flex;align-items:center;gap:8px;margin-top:8px;font-size:.85rem;color:var(--muted)}
</style>
</head>
<body>
<div class="wrap">
  <header>
    <h1>STCP Bus Display</h1>
    <div id="meta" class="meta">A carregar estado do dispositivo...</div>
  </header>

  <form id="cfgForm">
    <div class="card">
      <h2>Paragens (pares por página)</h2>
      <div id="pairs"></div>
      <button type="button" id="addPair" class="btn sec sm">+ Adicionar página</button>
      <div class="hint">Máximo 8 páginas. Códigos STCP (ex: PPR2, PPR1, STLZ1, CM1).</div>
    </div>

    <div class="card">
      <h2>Intervalos &amp; Modo Noturno</h2>
      <div class="grid">
        <div>
          <label for="updateS">Atualização STCP (segundos)</label>
          <input id="updateS" type="number" min="15" max="3600" required>
        </div>
        <div>
          <label for="cycleS">Troca de página (segundos)</label>
          <input id="cycleS" type="number" min="5" max="3600" required>
        </div>
        <div>
          <label for="quietStart">Início modo noturno</label>
          <input id="quietStart" type="time" required>
        </div>
        <div>
          <label for="quietEnd">Fim modo noturno</label>
          <input id="quietEnd" type="time" required>
        </div>
      </div>
      <div class="hint">Modo noturno aplica-se apenas a bateria. Horas iguais (ex: 00:00 / 00:00) desativam.</div>
    </div>

    <div class="card">
      <h2>Rede Wi-Fi</h2>
      <div class="grid">
        <div>
          <label for="wifiSsid">SSID</label>
          <input id="wifiSsid" type="text" maxlength="32" required>
        </div>
        <div>
          <label for="wifiPass">Palavra-passe</label>
          <input id="wifiPass" type="password" maxlength="63" autocomplete="new-password" placeholder="Manter atual">
        </div>
      </div>
      <label class="chk"><input id="clearPass" type="checkbox"> Rede aberta (limpar palavra-passe)</label>
      <div class="actions">
        <button type="submit" id="saveBtn" class="btn">Guardar configuração</button>
        <button type="button" id="resetBtn" class="btn danger">Repor predefinições</button>
        <button type="button" id="exitBtn" class="btn sec">Sair da manutenção</button>
      </div>
      <div id="cfgMsg" class="msg"></div>
    </div>
  </form>

  <div class="card">
    <h2>Atualização de Firmware (OTA)</h2>
    <label for="otaFile">Ficheiro compilado (.bin)</label>
    <input id="otaFile" type="file" accept=".bin,application/octet-stream">
    <div class="hint">Gere com <code>arduino-cli compile --fqbn m5stack:esp32:m5stack_papers3 --export-binaries BusDisplay</code> e carregue <code>BusDisplay.ino.bin</code>.</div>
    <div class="actions">
      <button type="button" id="otaBtn" class="btn">Enviar &amp; Atualizar Firmware</button>
    </div>
    <div id="otaProg" class="prog"><div id="otaBar"></div></div>
    <div id="otaMsg" class="msg"></div>
  </div>
</div>

<script>
const $=id=>document.getElementById(id);
const pairsEl=$('pairs');

function showMsg(el,ok,text){
  el.className='msg '+(ok?'ok':'err');
  el.textContent=text;
}

function addPairRow(left='',right=''){
  if(pairsEl.children.length>=8)return;
  const row=document.createElement('div');
  row.className='pair-row';
  row.innerHTML=
    '<input type="text" maxlength="15" placeholder="Esquerda (ex: PPR2)" required>'+
    '<input type="text" maxlength="15" placeholder="Direita (ex: PPR1)" required>'+
    '<button type="button" class="btn sec sm" title="Remover">&times;</button>';
  const inputs=row.querySelectorAll('input');
  inputs[0].value=left;
  inputs[1].value=right;
  row.querySelector('button').onclick=()=>{
    if(pairsEl.children.length>1)row.remove();
    updatePairButtons();
  };
  pairsEl.appendChild(row);
  updatePairButtons();
}

function updatePairButtons(){
  $('addPair').disabled=pairsEl.children.length>=8;
  const btns=pairsEl.querySelectorAll('button');
  btns.forEach(b=>b.disabled=pairsEl.children.length<=1);
}

$('addPair').onclick=()=>addPairRow('','');

async function loadConfig(){
  try{
    const r=await fetch('/api/config');
    const d=await r.json();
    pairsEl.innerHTML='';
    (d.stop_pairs||[]).forEach(p=>addPairRow(p[0]||'',p[1]||''));
    if(!pairsEl.children.length)addPairRow('PPR2','PPR1');
    $('updateS').value=d.update_interval_s??60;
    $('cycleS').value=d.cycle_interval_s??30;
    $('quietStart').value=d.quiet_hours_start||'01:00';
    $('quietEnd').value=d.quiet_hours_end||'06:00';
    $('wifiSsid').value=d.wifi_ssid||'';
    $('wifiPass').placeholder=d.wifi_password_set?'Manter palavra-passe atual':'Sem palavra-passe';
    const t=d.device||{};
    const pwr=t.usb_power?'USB':'Bateria';
    const batt=t.battery_pct>=0?`${t.battery_pct}% (${(t.battery_mv/1000).toFixed(2)}V)`:'n/d';
    $('meta').textContent=`Partição: ${t.partition||'?'} · ${pwr} · Bateria: ${batt} · IP: ${t.ip||'?'} · Build: ${t.build||'?'}`;
  }catch(e){
    $('meta').textContent='Erro ao carregar estado.';
  }
}

$('cfgForm').onsubmit=async e=>{
  e.preventDefault();
  const stop_pairs=[];
  for(const row of pairsEl.children){
    const ins=row.querySelectorAll('input');
    stop_pairs.push([ins[0].value.trim().toUpperCase(),ins[1].value.trim().toUpperCase()]);
  }
  const payload={
    stop_pairs,
    update_interval_s:parseInt($('updateS').value,10),
    cycle_interval_s:parseInt($('cycleS').value,10),
    quiet_hours_start:$('quietStart').value,
    quiet_hours_end:$('quietEnd').value,
    wifi_ssid:$('wifiSsid').value,
    wifi_password:$('wifiPass').value,
    clear_wifi_password:$('clearPass').checked
  };
  $('saveBtn').disabled=true;
  try{
    const r=await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(payload)});
    const d=await r.json();
    showMsg($('cfgMsg'),!!d.ok,d.ok?(d.message||'Guardado!'):(d.error||'Erro ao guardar'));
    if(d.ok){
      $('wifiPass').value='';
      $('clearPass').checked=false;
      if(!d.reboot)loadConfig();
    }
  }catch(err){
    showMsg($('cfgMsg'),false,'Falha de comunicação com o dispositivo.');
  }finally{
    $('saveBtn').disabled=false;
  }
};

$('resetBtn').onclick=async()=>{
  if(!confirm('Repor todas as definições para os valores predefinidos?'))return;
  try{
    const r=await fetch('/api/reset',{method:'POST'});
    const d=await r.json();
    showMsg($('cfgMsg'),!!d.ok,d.ok?'Predefinições repostas. A reiniciar...':(d.error||'Erro'));
  }catch(e){
    showMsg($('cfgMsg'),false,'Falha ao repor predefinições.');
  }
};

$('exitBtn').onclick=async()=>{
  try{
    await fetch('/api/exit',{method:'POST'});
    showMsg($('cfgMsg'),true,'A regressar ao ecrã de horários...');
  }catch(e){
    showMsg($('cfgMsg'),true,'Modo de manutenção encerrado.');
  }
};

$('otaBtn').onclick=()=>{
  const file=$('otaFile').files[0];
  if(!file){showMsg($('otaMsg'),false,'Selecione um ficheiro .bin primeiro.');return;}
  if(!file.name.toLowerCase().endsWith('.bin')&&!confirm('O ficheiro não termina em .bin. Continuar?'))return;
  const fd=new FormData();
  fd.append('firmware',file,file.name);
  const xhr=new XMLHttpRequest();
  $('otaBtn').disabled=true;
  $('otaProg').style.display='block';
  $('otaBar').style.width='0%';
  showMsg($('otaMsg'),true,'A enviar firmware... não desligue o dispositivo.');
  xhr.upload.onprogress=ev=>{
    if(ev.lengthComputable){
      const pct=Math.round((ev.loaded/ev.total)*100);
      $('otaBar').style.width=pct+'%';
      showMsg($('otaMsg'),true,`A carregar firmware: ${pct}% (${Math.round(ev.loaded/1024)} KB)`);
    }
  };
  xhr.onload=()=>{
    $('otaBtn').disabled=false;
    try{
      const d=JSON.parse(xhr.responseText);
      if(xhr.status===200&&d.ok){
        $('otaBar').style.width='100%';
        showMsg($('otaMsg'),true,d.message||'Atualização concluída! A reiniciar...');
      }else{
        showMsg($('otaMsg'),false,d.error||'Falha na atualização OTA.');
      }
    }catch(e){
      showMsg($('otaMsg'),false,'Resposta inesperada do dispositivo.');
    }
  };
  xhr.onerror=()=>{
    $('otaBtn').disabled=false;
    showMsg($('otaMsg'),false,'Ligação interrompida durante o envio.');
  };
  xhr.open('POST','/api/ota',true);
  xhr.send(fd);
};

loadConfig();
</script>
</body>
</html>
)HTML";

void generateApPasscode(char* out, size_t outSize) {
  uint32_t pin = 10000000u + (esp_random() % 90000000u);
  std::snprintf(out, outSize, "%08lu", static_cast<unsigned long>(pin));
}

void readRunningPartitionLabel(char* out, size_t outSize) {
  const esp_partition_t* running = esp_ota_get_running_partition();
  if (running != nullptr && running->label[0] != '\0') {
    copyUtf8Safe(out, outSize, running->label);
  } else {
    copyUtf8Safe(out, outSize, "unknown");
  }
}

}  // namespace

MaintenancePortal::MaintenancePortal() : server_(HTTP_PORT) {}

bool MaintenancePortal::begin(
    cfg::RuntimeConfig* activeConfig,
    const char* defaultSsid,
    const char* defaultPassword,
    bool forceSoftAp,
    MaintenanceOtaScreenFn otaScreenFn,
    uint32_t nowMs) {
  if (activeConfig == nullptr) {
    return false;
  }

  config_ = activeConfig;
  defaultSsid_ = defaultSsid != nullptr ? defaultSsid : "";
  defaultPassword_ = defaultPassword != nullptr ? defaultPassword : "";
  otaScreenFn_ = otaScreenFn;
  status_ = MaintenanceStatus{};
  lastActivityMs_ = nowMs;
  exitRequested_ = false;
  rebootScheduled_ = false;
  rebootAtMs_ = 0;
  pendingConfigChanged_ = false;
  pendingStopsChanged_ = false;
  pendingWifiChanged_ = false;
  otaActive_ = false;
  otaHeaderChecked_ = false;
  otaBegun_ = false;
  otaSucceeded_ = false;
  otaBytesWritten_ = 0;
  otaError_[0] = '\0';
  mdnsStarted_ = false;

  readRunningPartitionLabel(status_.runningPartition, sizeof(status_.runningPartition));
  std::snprintf(status_.firmwareBuild, sizeof(status_.firmwareBuild), "%s %s", __DATE__, __TIME__);

  bool useSta = !forceSoftAp && (WiFi.status() == WL_CONNECTED);
  if (useSta) {
    status_.isSoftAp = false;
    copyUtf8Safe(status_.ssid, sizeof(status_.ssid), WiFi.SSID().c_str());
    copyUtf8Safe(status_.ip, sizeof(status_.ip), WiFi.localIP().toString().c_str());
    std::snprintf(status_.url, sizeof(status_.url), "http://%s/", status_.ip);
    copyUtf8Safe(status_.qrPayload, sizeof(status_.qrPayload), status_.url);

    if (MDNS.begin(MAINTENANCE_MDNS_HOST)) {
      MDNS.addService("http", "tcp", HTTP_PORT);
      mdnsStarted_ = true;
      std::snprintf(
          status_.mdnsUrl, sizeof(status_.mdnsUrl), "http://%s.local/", MAINTENANCE_MDNS_HOST);
    }
    Serial.printf("Maintenance[STA]: %s (%s)\n", status_.url,
                  mdnsStarted_ ? status_.mdnsUrl : "no mDNS");
  } else {
    status_.isSoftAp = true;
    copyUtf8Safe(status_.ssid, sizeof(status_.ssid), MAINTENANCE_AP_SSID);
    generateApPasscode(status_.apPassword, sizeof(status_.apPassword));

    WiFi.disconnect(false);
    WiFi.mode(WIFI_AP);
    if (!WiFi.softAP(status_.ssid, status_.apPassword)) {
      Serial.println("ERROR: Failed to start Maintenance SoftAP");
      return false;
    }
    delay(100);
    IPAddress apIp = WiFi.softAPIP();
    copyUtf8Safe(status_.ip, sizeof(status_.ip), apIp.toString().c_str());
    std::snprintf(status_.url, sizeof(status_.url), "http://%s/", status_.ip);
    cfg::formatWifiQrPayload(
        status_.ssid, status_.apPassword, status_.qrPayload, sizeof(status_.qrPayload));

    dnsServer_.setErrorReplyCode(DNSReplyCode::NoError);
    dnsServer_.start(DNS_PORT, "*", apIp);
    Serial.printf("Maintenance[SoftAP]: SSID=%s IP=%s\n", status_.ssid, status_.ip);
  }

  if (!routesRegistered_) {
    registerRoutes();
    routesRegistered_ = true;
  }
  server_.begin();
  active_ = true;
  return true;
}

void MaintenancePortal::registerRoutes() {
  server_.on("/", HTTP_GET, [this]() { handleRoot(); });
  server_.on("/api/config", HTTP_GET, [this]() { handleGetConfig(); });
  server_.on("/api/config", HTTP_POST, [this]() { handlePostConfig(); });
  server_.on("/api/reset", HTTP_POST, [this]() { handlePostReset(); });
  server_.on("/api/exit", HTTP_POST, [this]() { handlePostExit(); });
  server_.on(
      "/api/ota",
      HTTP_POST,
      [this]() { handleOtaFinish(); },
      [this]() { handleOtaUpload(); });
  server_.onNotFound([this]() { handleNotFound(); });
}

void MaintenancePortal::touchActivity() {
  lastActivityMs_ = millis();
}

void MaintenancePortal::notifyOtaScreen(const char* title, const char* detail, bool isError) {
  if (otaScreenFn_ != nullptr) {
    otaScreenFn_(title, detail, isError);
  }
}

void MaintenancePortal::handleRoot() {
  touchActivity();
  server_.sendHeader("Cache-Control", "no-store");
  server_.send_P(200, "text/html; charset=utf-8", PORTAL_HTML);
}

void MaintenancePortal::handleGetConfig() {
  touchActivity();

  static char cfgJson[1536];
  size_t len = cfg::serializeConfigJson(*config_, cfgJson, sizeof(cfgJson), false);
  if (len == 0) {
    server_.send(500, "application/json", "{\"ok\":false,\"error\":\"Serialization error\"}");
    return;
  }

  JsonDocument doc;
  deserializeJson(doc, cfgJson, len);
  JsonObject dev = doc["device"].to<JsonObject>();
  dev["mode"] = status_.isSoftAp ? "softap" : "sta";
  dev["ip"] = status_.ip;
  dev["partition"] = status_.runningPartition;
  dev["build"] = status_.firmwareBuild;
  dev["battery_pct"] = telemetry_.batteryPercent;
  dev["battery_mv"] = telemetry_.batteryMilliVolts;
  dev["usb_power"] = telemetry_.externalPower;
  dev["free_heap"] = static_cast<uint32_t>(ESP.getFreeHeap());

  String out;
  serializeJson(doc, out);
  server_.sendHeader("Cache-Control", "no-store");
  server_.send(200, "application/json", out);
}

void MaintenancePortal::handlePostConfig() {
  touchActivity();

  String body = server_.arg("plain");
  cfg::ConfigApplyResult res = cfg::applyConfigJson(*config_, body.c_str(), body.length());
  if (!res.ok) {
    JsonDocument errDoc;
    errDoc["ok"] = false;
    errDoc["error"] = res.error;
    String out;
    serializeJson(errDoc, out);
    server_.send(400, "application/json", out);
    return;
  }

  if (!saveRuntimeConfigToNvs(*config_)) {
    server_.send(500, "application/json", "{\"ok\":false,\"error\":\"Erro ao gravar na NVS\"}");
    return;
  }

  pendingConfigChanged_ = true;
  pendingStopsChanged_ = pendingStopsChanged_ || res.stopsChanged;
  pendingWifiChanged_ = pendingWifiChanged_ || res.wifiChanged;

  // Reboot automatically only when Wi-Fi credentials changed so the device
  // reconnects cleanly; otherwise keep the portal open for further edits or OTA.
  bool willReboot = res.wifiChanged;

  JsonDocument okDoc;
  okDoc["ok"] = true;
  okDoc["reboot"] = willReboot;
  okDoc["stops_changed"] = res.stopsChanged;
  okDoc["wifi_changed"] = res.wifiChanged;
  okDoc["message"] = willReboot
                         ? "Configuracao guardada na NVS! A reiniciar para ligar ao Wi-Fi..."
                         : "Configuracao guardada na NVS! Clique em Sair para aplicar ja.";
  String out;
  serializeJson(okDoc, out);
  if (willReboot) {
    server_.sendHeader("Connection", "close");
  }
  server_.send(200, "application/json", out);

  if (willReboot) {
    rebootScheduled_ = true;
    rebootAtMs_ = millis() + REBOOT_GRACE_MS;
    notifyOtaScreen("Configuração guardada", "A reiniciar para ligar ao Wi-Fi...", false);
  }
}

void MaintenancePortal::handlePostReset() {
  touchActivity();
  clearRuntimeConfigInNvs();
  *config_ = cfg::makeDefaultConfig(defaultSsid_, defaultPassword_);
  pendingConfigChanged_ = true;
  pendingStopsChanged_ = true;
  pendingWifiChanged_ = true;

  server_.sendHeader("Connection", "close");
  server_.send(
      200,
      "application/json",
      "{\"ok\":true,\"reboot\":true,\"message\":\"Predefinicoes repostas. A reiniciar...\"}");
  rebootScheduled_ = true;
  rebootAtMs_ = millis() + REBOOT_GRACE_MS;
  notifyOtaScreen("Predefinições repostas", "A reiniciar dispositivo...", false);
}

void MaintenancePortal::handlePostExit() {
  touchActivity();
  server_.sendHeader("Connection", "close");
  server_.send(200, "application/json", "{\"ok\":true}");
  exitRequested_ = true;
}

void MaintenancePortal::handleOtaUpload() {
  HTTPUpload& upload = server_.upload();
  touchActivity();

  if (upload.status == UPLOAD_FILE_START) {
    otaActive_ = true;
    otaHeaderChecked_ = false;
    otaBegun_ = false;
    otaSucceeded_ = false;
    otaBytesWritten_ = 0;
    otaError_[0] = '\0';
    Serial.printf("OTA: receiving '%s'\n", upload.filename.c_str());
    notifyOtaScreen("Atualização de firmware", "A receber ficheiro .bin... não desligue.", false);
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (otaError_[0] != '\0') {
      return;
    }
    if (!otaHeaderChecked_) {
      otaHeaderChecked_ = true;
      if (!cfg::isValidEsp32FirmwareHeader(upload.buf, upload.currentSize)) {
        copyUtf8Safe(
            otaError_, sizeof(otaError_),
            "Ficheiro invalido: esperado binario ESP32 (.bin)");
        Serial.println("OTA: rejected non-ESP32 firmware header");
        return;
      }
      if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) {
        std::snprintf(otaError_, sizeof(otaError_), "Update.begin falhou: %s", Update.errorString());
        Serial.printf("OTA: %s\n", otaError_);
        return;
      }
      otaBegun_ = true;
    }

    if (otaBegun_ && upload.currentSize > 0) {
      size_t written = Update.write(upload.buf, upload.currentSize);
      if (written != upload.currentSize) {
        std::snprintf(otaError_, sizeof(otaError_), "Erro de escrita OTA: %s", Update.errorString());
        Serial.printf("OTA: %s\n", otaError_);
        Update.abort();
        otaBegun_ = false;
        return;
      }
      otaBytesWritten_ += written;
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (otaError_[0] == '\0') {
      if (!otaBegun_ || otaBytesWritten_ == 0) {
        copyUtf8Safe(otaError_, sizeof(otaError_), "Ficheiro de firmware vazio");
      } else if (!Update.end(true)) {
        std::snprintf(otaError_, sizeof(otaError_), "Update.end falhou: %s", Update.errorString());
        Serial.printf("OTA: %s\n", otaError_);
      } else {
        otaSucceeded_ = true;
        Serial.printf("OTA: success (%u bytes written)\n",
                      static_cast<unsigned>(otaBytesWritten_));
      }
    }
    otaBegun_ = false;
    otaActive_ = false;
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    if (otaBegun_) {
      Update.abort();
      otaBegun_ = false;
    }
    otaActive_ = false;
    copyUtf8Safe(otaError_, sizeof(otaError_), "Envio interrompido");
    Serial.println("OTA: upload aborted");
    notifyOtaScreen("Erro na atualização OTA", otaError_, true);
  }
}

void MaintenancePortal::handleOtaFinish() {
  touchActivity();
  server_.sendHeader("Connection", "close");

  if (otaSucceeded_) {
    JsonDocument doc;
    doc["ok"] = true;
    doc["bytes"] = static_cast<uint32_t>(otaBytesWritten_);
    doc["reboot"] = true;
    doc["message"] = "Atualizacao concluida! O PaperS3 esta a reiniciar...";
    String out;
    serializeJson(doc, out);
    server_.send(200, "application/json", out);

    rebootScheduled_ = true;
    rebootAtMs_ = millis() + REBOOT_GRACE_MS;
    notifyOtaScreen("Firmware atualizado!", "A reiniciar para a nova versão...", false);
  } else {
    JsonDocument doc;
    doc["ok"] = false;
    doc["error"] = (otaError_[0] != '\0') ? otaError_ : "Falha desconhecida na atualizacao OTA";
    String out;
    serializeJson(doc, out);
    server_.send(400, "application/json", out);
    notifyOtaScreen("Erro na atualização OTA", doc["error"].as<const char*>(), true);
  }
}

void MaintenancePortal::handleNotFound() {
  touchActivity();
  if (status_.isSoftAp) {
    server_.sendHeader("Location", status_.url, true);
    server_.send(302, "text/plain", "");
    return;
  }
  server_.send(404, "text/plain", "Not found");
}

MaintenanceTickResult MaintenancePortal::tick(
    const MaintenanceTelemetry& telemetry, uint32_t nowMs) {
  MaintenanceTickResult result = {};
  if (!active_) {
    return result;
  }

  telemetry_ = telemetry;
  if (status_.isSoftAp) {
    dnsServer_.processNextRequest();
  }
  server_.handleClient();

  if (pendingConfigChanged_) {
    result.configUpdated = true;
    result.stopsChanged = pendingStopsChanged_;
    result.wifiChanged = pendingWifiChanged_;
    pendingConfigChanged_ = false;
    pendingStopsChanged_ = false;
    pendingWifiChanged_ = false;
  }

  // Refresh timestamp AFTER handleClient() because HTTP handlers call
  // touchActivity() with a newer millis() value; using a pre-handler `nowMs`
  // would underflow unsigned subtraction and falsely trigger timeout.
  (void)nowMs;
  uint32_t afterMs = millis();

  if (rebootScheduled_ && static_cast<int32_t>(afterMs - rebootAtMs_) >= 0) {
    result.shouldReboot = true;
    return result;
  }

  if (exitRequested_) {
    result.shouldExit = true;
    return result;
  }

  if (!otaActive_ && !rebootScheduled_ &&
      isIntervalElapsed(afterMs, lastActivityMs_, MAINTENANCE_TIMEOUT_MS)) {
    Serial.println("Maintenance: inactivity timeout reached — exiting");
    result.shouldExit = true;
  }

  return result;
}

void MaintenancePortal::end() {
  if (!active_) {
    return;
  }
  server_.stop();
  if (status_.isSoftAp) {
    dnsServer_.stop();
    WiFi.softAPdisconnect(true);
  }
  if (mdnsStarted_) {
    MDNS.end();
    mdnsStarted_ = false;
  }
  active_ = false;
  otaActive_ = false;
  rebootScheduled_ = false;
  exitRequested_ = false;
}
