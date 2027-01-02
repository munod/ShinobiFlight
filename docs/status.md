# Status do Projeto — Snapshot 2027-01-02

Documento de registro do estado atual, validações de bancada e pendências.

## Hardware de bancada

| Item | Estado |
|---|---|
| FC | `OMNIBUSF4SD` (STM32F405), Betaflight **2026.12.2**, MSP API **1.49** |
| Sensores FC | Giro/acelerômetro MPU6000; OSD MAX7456 30×16 |
| SD card FC | `SB16G` 16 GB detectado (`SD-CARD: Ready`); `blackbox_device = NONE` |
| Receiver | SBUS na UART1, bind OK (~111 Hz) |
| Bateria | 3S (~11,9 V) em bancada |
| Companion | ESP32-S3 N16R8 (8 MB PSRAM, 16 MB flash), rev v0.2 |
| Caminhos | `/dev/shinobi-fc` e `/dev/shinobi-esp32` (udev `/etc/udev/rules.d/99-shinobiflight.rules`) |
| Ligação | ESP GPIO17 (TX) → FC UART6 RX `C07`; ESP GPIO18 (RX) ← FC UART6 TX `C06`; **GPIO4 (UART2 RX) ← tap SBUS**; 115200 debug CH343 |

Configuração relevante do FC:
- `msp_2_uart = UART6`, `msp_2_baud = 230400`, `serial_update_rate_hz = 500`
- `rx_uart = UART1`, `serialrx_provider = SBUS`
- `msp_override_channels_mask = 15`
- MSP OVERRIDE (ID 50) no AUX5/CH9 via `aux 6 50 4 1300 1600 0 0`
- Switch de bancada CH9: ~987 µs (off) / ~1500 µs (on); threshold firmware 1400 µs
- `msp_override_failsafe = OFF`
- `map = TAER1234` (payload de `MSP_SET_RAW_RC` deve ser T,A,E,R)
- Backups de `diff` do FC salvos em `/tmp/opencode/fc_omnibusf4sd_backup_*.txt`

## Firmware — o que está pronto e validado

### Fase 1 — Ponte MSP + arbitragem + FreeRTOS
- Link MSP a 230400 baud, bridge a 250 Hz, ~500 frames/s no total (~250 `MSP_RAW_IMU` + ~250 `MSP_RC`), `drop=0`.
- Tasks: `Task_Stick_Arbitrator` (Core 1, 1 kHz, prio 24), `Task_MSP_Bridge` (Core 1, 250 Hz, prio 20), `Task_Debug` (Core 0), placeholders `Task_Blackbox_Logger` (Core 0); `Task_WebUi` e `Task_TinyML_Inference` no Core 0.
- `StickArbitrator`: prioridade ao piloto, deadband 75 µs, clamp 1000–2000 µs, slew 25 µs/tick, correção IA limitada a ±150 µs.
- MSP OVERRIDE em modo echo validado; injeção artificial de +20 µs no roll confirmada via feedback do FC (`roll=1500/1520/1520`) e depois revertida.
- OSD: `MSP2_SET_TEXT` custom message 0 envia `SHINOBI OK` / `SHINOBI OVR` a cada 5 s ou na mudança de estado. Exibição depende de habilitar o elemento **Custom Message 0** no layout OSD do Betaflight.
- TWDT reconfigurado para 30 ms (`trigger_panic=true`, `idle_core_mask=0`); apenas bridge e árbitro resetam o watchdog.
- **Tap SBUS raw (GPIO4):** `SbusReceiver` invertido 100000 8E2, ~112 frames/s, canais batendo com FC (`sb=1501,1497,1500,1000`); usado como piloto durante MSP OVERRIDE.
- 10 testes unitários hospedeiros passando (`pio test -e native`), incluindo decodificação SBUS e MLP quantizado.

### Fase 2 — Telemetria e Web UI
- Buffer de 4 MB em PSRAM (~174.762 amostras, ~11,6 min a 250 Hz), amostra compacta de 24 B (`timestampMs, gyro[3], acc[3], rc[4]`).
- Captura a 250 Hz quando armado (`arm=1`, AUX1 ≥ 1700 µs) ou em bancada com override ativo (`ovr=1`, `SHINOBI_LOG_WHILE_OVERRIDE`).
- Web UI em softAP `ShinobiFlight` / senha `shinobiflight` (192.168.4.1), ativa somente desarmado; ao armar desliga servidor/AP e chama `WiFi.mode(WIFI_OFF)` + `esp_wifi_stop()`.
- Endpoints: `GET /`, `GET /api/status`, `GET /download.csv`, `POST /api/clear`.
- **CSV validado em bancada** (download real): 7,2 MB, 173.088 amostras, 723,6 s; 11 colunas corretas; taxa exatamente 4,0 ms/250 Hz fora 3 lacunas (13 ms, 20,444 s, 10,852 s, provavelmente períodos com gravação desligada).

### Fase 3 — TinyML (runtime + esqueleto)
- Fila circular de 64 amostras (`mlQueue`) alimentada pelo bridge a 250 Hz.
- `MlEngine` com janela deslizante de 25 amostras (100 ms), 17 features normalizadas (gyro/acc mean+std, RMS do gyro, 4 sticks).
- Runtime de MLP INT8 nativo 17→16 (ReLU)→4 (`MlModel` em `ml_model.h/.cpp`); modelo default neutro (pesos zero).
- Shadow mode: `SHINOBI_AI_ACTUATION_ENABLED=0` mantém `shared.ai` zero; tempo de inferência ~46–64 µs/ciclo em bancada.
- Testes de janela/features e MLP quantizado incluídos; `ml_engine.cpp`/`ml_model.cpp` compilam no env `native` (10 testes).
- Ainda faltam: runtime TFLite Micro/ESP-DL (ou pipeline de treino próprio), modelo treinado com logs reais e validação de atuação/latência.

## Limitações conhecidas / riscos

1. **Tap SBUS implementado e validado ao vivo durante override** com sticks em movimento; falta validar a supressão automática com correção de IA real ativa (`shared.ai` ainda é zero) e o comportamento de fallback em voo — não voar com correção de IA antes disso.
2. **Latência:** instrumentação soft em bancada mede RTT MSP ~2,7 ms médio / ~3,7 ms máx e tick do bridge 4,0 ms / máx ~4,6 ms; falta medir a latência fim-a-fim stick → saída do FC (<10 ms do PRD). Com override ativo a ocupação do UART a 230400 chega perto do limite (~95%).
3. **TinyML em andamento:** runtime INT8 MLP nativo 17→16→4 pronto em shadow mode com modelo neutro; faltam runtime TFLite Micro/ESP-DL (ou pipeline de treino), modelo treinado com logs reais e correções reais (anti-propwash/snap-lock/shinobi save).
4. **SD card do FC** agora funciona (`SB16G`, FS Ready), mas blackbox do FC não está configurado/em uso.
5. **Detecção de arm** aproximada pela chave AUX1 (não pelos arming flags do FC via MSP).
6. **`Task_Blackbox_Logger` é placeholder**; a captura de amostras ocorre no bridge.
7. **OSD Custom Message 0** não foi verificado visualmente em goggles (depende do elemento habilitado no layout).
8. **Dados de voo:** logs coletados até agora são estáticos de bancada.

## Pendências priorizadas

### P0 — pré-voo assistido
- [x] Tap SBUS do receiver para UART livre do ESP32 (GPIO4) e leitura raw dos sticks.
- [x] Leitura SBUS ao vivo durante override validada com sticks em movimento (roll base/sent acompanharam `sb` e o feedback do FC; ex.: `roll=1004/1004/1003 sb=1004,...`).
- [ ] Com correção de IA ativa: confirmar supressão imediata ao mover sticks e bloquear atuação se SBUS inválido (hoje `shared.ai` é zero).
- [x] Instrumentação soft de latência: RTT MSP (~2,7 ms médio) e jitter do bridge (4,0 ms médio, máx ~4,6 ms).
- [ ] Medição fim-a-fim de latência (stick → FC → saída); validar <10 ms.
- [ ] Avaliar subir baud para 460800/500000 e/ou otimizar tráfego MSP.

### P1 — Fase 3 TinyML
- [x] Runtime de inferência INT8 nativo (MLP 17→16 ReLU→4) na `Task_TinyML_Inference`, em shadow mode (`SHINOBI_AI_ACTUATION_ENABLED=0`), ~46–64 µs/ciclo.
- [ ] Integrar TFLite Micro ou ESP-DL (opcional/substituto) com tensores na PSRAM.
- [x] Pasta `models/` e contrato de saída (`models/README.md`, `MlModel`).
- [ ] Carregamento de modelo `.tflite`/pesos (flash/LittleFS/PSRAM) e pipeline de treino.
- [ ] Treinar/quantizar modelo INT8 com logs coletados (janelas 50–100 ms).
- [ ] Implementar Anti-Propwash, Snap-Lock, Shinobi Save, detecção de intenção (rewind) e perfis.
- [ ] Validar <3 ms/ciclo real sem afetar 250 Hz do Core 1.

### P1 — Fase 2 restante
- [ ] Flags/marcadores de sessão (arm/override) e eventual correção das lacunas do CSV.
- [ ] Exportação compatível com analisadores (blackbox/PIDLab) e resumo/replay na Web UI.
- [ ] `Task_Event_Detector` passivo: truques, propwash, bounce-back, crash, trick tagging.
- [ ] Coleta de dados reais de voo.

### P2 — Fase 4/5
- [ ] OSD mais rico + validação visual do Custom Message 0.
- [ ] Camera Bridge (auto-record/controle/status OSD) respeitando RF desligado ao armar.
- [ ] Crash Sentinel + Lost-Quad Finder.
- [ ] Pre-Arm Audit (FFT/checklist).
- [ ] Perfis por AUX, anti-sag opt-in, floor guard ToF.
- [ ] Web UI completa (bridge Betaflight, OTA/modelos, calibração).
- [ ] Experimentais: rewind/counter-pulse assist, câmera traseira.

### Infra / projeto
- [x] Blog Jekyll bilíngue em `site/` + workflow GitHub Pages (artigos 01 e 02 em PT/EN).
- [ ] Publicar próximos artigos de experimentos (logger/CSV, treino do modelo, latência fim-a-fim).
- [x] SD card do FC funcionando (`SB16G`, FS Ready); opcional configurar blackbox do FC.
- [ ] Melhorar detecção de arm via MSP_STATUS/arming flags.
- [ ] CI (GitHub Actions) para build + testes nativos.
- [ ] Definir licença e versionamento de releases.

## Comandos rápidos

```bash
~/.local/bin/pio run -e esp32-s3-devkitc-1
~/.local/bin/pio test -e native
~/.local/bin/pio run -e esp32-s3-devkitc-1 -t upload --upload-port /dev/shinobi-esp32
stty -F /dev/shinobi-esp32 115200 raw -echo && cat /dev/shinobi-esp32
```

## Histórico recente de commits

- `de39fc1` — Fase 3 TinyML skeleton, CSV validation e docs
- `344a008` — Fase 2 PSRAM logger + Web UI desarmada + docs
- `68e5453` — documentação completa (README, CHANGELOG, docs/)
- `e474cb6` — FreeRTOS tasks, MSPv2/OSD, TWDT, placeholders Core 0
- `3fb3afc` — esqueleto inicial + PRD + AGENTS
