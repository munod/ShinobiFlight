#include "web_ui.h"

#include <Arduino.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "config.h"
#include "telemetry_log.h"

extern volatile bool g_armed;

namespace {
WebServer server(80);
bool apActive = false;

const char *kIndexHtml = R"HTML(<!doctype html>
<html lang="pt-BR"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ShinobiFlight</title>
<style>body{font-family:system-ui,sans-serif;background:#111;color:#eee;margin:0;padding:24px}
.card{max-width:520px;margin:auto;background:#1c1c1c;border:1px solid #333;border-radius:12px;padding:20px}
h1{margin-top:0;font-size:1.4rem}a.btn,button{display:inline-block;margin:8px 8px 0 0;padding:10px 14px;
border-radius:8px;border:1px solid #444;background:#2a2a2a;color:#fff;text-decoration:none;cursor:pointer}
pre{white-space:pre-wrap;background:#0a0a0a;padding:12px;border-radius:8px}</style></head>
<body><div class="card"><h1>ShinobiFlight</h1>
<p>Web UI ativa somente com o drone desarmado.</p>
<pre id="s">carregando...</pre>
<a class="btn" href="/download.csv">Baixar CSV</a>
<button onclick="fetch('/api/clear',{method:'POST'}).then(()=>location.reload())">Limpar log</button>
<script>
async function up(){try{const r=await fetch('/api/status');const j=await r.json();
document.getElementById('s').textContent=JSON.stringify(j,null,2);}catch(e){}}
up();setInterval(up,2000);
</script></div></body></html>)HTML";

void handleRoot() { server.send(200, "text/html", kIndexHtml); }

void handleStatus() {
    char json[256];
    const size_t count = telemetryLog.sampleCount();
    const size_t capacity = telemetryLog.capacitySamples();
    snprintf(json, sizeof(json),
             "{\"armed\":%s,\"samples\":%lu,\"capacity\":%lu,\"full\":%s,\"bytes\":%lu}",
             g_armed ? "true" : "false", static_cast<unsigned long>(count),
             static_cast<unsigned long>(capacity), telemetryLog.full() ? "true" : "false",
             static_cast<unsigned long>(count * sizeof(TelemetrySample)));
    server.send(200, "application/json", json);
}

void handleClear() {
    telemetryLog.clear();
    server.send(200, "application/json", "{\"cleared\":true}");
}

void handleDownload() {
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.send(200, "text/csv", "");
    server.sendContent(
        "timestamp_ms,gyro_x,gyro_y,gyro_z,acc_x,acc_y,acc_z,roll,pitch,yaw,throttle\n");

    const size_t total = telemetryLog.sampleCount();
    const size_t chunkSamples = 32;
    TelemetrySample chunk[chunkSamples];
    char line[128];
    char outBuf[1024];
    size_t outLen = 0;

    for (size_t start = 0; start < total; start += chunkSamples) {
        const size_t n = telemetryLog.copySamples(start, chunk, chunkSamples);
        if (n == 0) break;
        for (size_t i = 0; i < n; i++) {
            const TelemetrySample &s = chunk[i];
            const int written = snprintf(
                line, sizeof(line),
                "%lu,%d,%d,%d,%d,%d,%d,%u,%u,%u,%u\n",
                static_cast<unsigned long>(s.timestampMs), static_cast<int>(s.gyro[0]),
                static_cast<int>(s.gyro[1]), static_cast<int>(s.gyro[2]),
                static_cast<int>(s.acc[0]), static_cast<int>(s.acc[1]),
                static_cast<int>(s.acc[2]), static_cast<unsigned>(s.rc[0]),
                static_cast<unsigned>(s.rc[1]), static_cast<unsigned>(s.rc[2]),
                static_cast<unsigned>(s.rc[3]));
            if (written <= 0) continue;
            if (outLen + static_cast<size_t>(written) >= sizeof(outBuf)) {
                outBuf[outLen] = 0;
                server.sendContent(outBuf);
                outLen = 0;
            }
            memcpy(&outBuf[outLen], line, static_cast<size_t>(written));
            outLen += static_cast<size_t>(written);
        }
    }
    if (outLen > 0) {
        outBuf[outLen] = 0;
        server.sendContent(outBuf);
    }
    server.sendContent("");
}

void startAp() {
    WiFi.mode(WIFI_AP);
    WiFi.softAP(SHINOBI_AP_SSID, SHINOBI_AP_PASSWORD);
    server.begin();
    apActive = true;
    Serial.printf("[web] AP '%s' started, ip=%s\n", SHINOBI_AP_SSID,
                  WiFi.softAPIP().toString().c_str());
}

void stopAp() {
    if (!apActive) return;
    server.stop();
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_OFF);
    esp_wifi_stop();
    apActive = false;
    Serial.println("[web] RF off (armed)");
}
}  // namespace

void taskWebUi(void *) {
    server.on("/", HTTP_GET, handleRoot);
    server.on("/api/status", HTTP_GET, handleStatus);
    server.on("/api/clear", HTTP_POST, handleClear);
    server.on("/download.csv", HTTP_GET, handleDownload);
    server.onNotFound([]() { server.send(404, "text/plain", "not found"); });

    for (;;) {
        if (g_armed) {
            stopAp();
        } else if (!apActive) {
            startAp();
        }
        if (apActive && !g_armed) {
            server.handleClient();
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
