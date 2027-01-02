# Arquitetura de Software

## Visão geral

O ESP32-S3 atua como companion computer conectado ao Betaflight via MSP na UART6. O loop de PID do FC permanece intacto. Em operação assistida, o companion lê telemetria (`MSP_RAW_IMU`, `MSP_RC`) e, quando o modo **MSP OVERRIDE** está ativo no FC, envia os canais dos sticks via `MSP_SET_RAW_RC`. O modo só substitui os canais mascarados (`msp_override_channels_mask = 15` = roll/pitch/yaw/throttle).

```
┌──────────────────────── ESP32-S3 ────────────────────────┐
│ Core 1 (tempo real)                                      │
│  Task_Stick_Arbitrator (1 kHz, prio 24)                  │
│    └─ StickArbitrator: prioridade ao piloto, clamp/slew  │
│  Task_MSP_Bridge (250 Hz, prio 20)                       │
│    └─ MspDriver: MSPv1 request/reply + MSPv2 OSD         │
│                    │ UART GPIO17/18 @ 230400             │
│ Core 0                                                    │
│  Task_Debug (1 Hz)                                       │
│  Task_TinyML_Inference (MLP INT8, shadow mode)           │
│  Task_Blackbox_Logger (placeholder, Fase 2)              │
└──────────────────────────┬───────────────────────────────┘
                           │ UART6 (MSP)
                 ┌─────────┴─────────┐
                 │ Betaflight F405   │
                 │ MSP OVERRIDE (50) │
                 │ SBUS RX UART1     │
                 └───────────────────┘
```

## Tasks FreeRTOS

| Task | Core | Prioridade | Período | Responsabilidade |
|---|---|---|---|---|
| `Task_Stick_Arbitrator` | 1 | 24 | 1 ms | Lê snapshot dos canais, detecta chave de override, atualiza piloto, executa `StickArbitrator`, publica saída |
| `Task_MSP_Bridge` | 1 | 20 | 4 ms (250 Hz) | Poll/parse MSP, requests `RAW_IMU`/`RC`, envia `SET_RAW_RC` se override, envia `MSP2_SET_TEXT` |
| `Task_Debug` | 0 | 1 | 1000 ms | Heartbeat serial |
| `Task_WebUi` | 0 | 1 | 20 ms (poll) | SoftAP + servidor HTTP somente desarmado |
| `Task_TinyML_Inference` | 0 | 2 | 4 ms (~250 Hz) | Drena fila, alimenta `MlEngine` (janela 100 ms), extrai 17 features e executa MLP INT8 em shadow mode |
| `Task_Blackbox_Logger` | 0 | 1 | 1000 ms | Placeholder (contador `blackboxLoops`); captura de amostras é feita no bridge |

Observações:
- No Arduino ESP32, `configMAX_PRIORITIES = 25`; a maior prioridade válida é **24**.
- Stacks configuradas em 8192 bytes.
- `MspDriver` é global (não local de task): a fila FIFO de 16 `MspFrame` tem ~4 KB e estoura stack de 4 KB se alocada localmente.
- O estado compartilhado (`rcChannels[16]`, IMU, `pilot`, `ai`, `output`, flags e contadores) fica em `SharedState`, protegido por `portMUX_TYPE` (`stateMux`) em seções críticas curtas.
- `Task_MSP_Bridge` e `Task_Stick_Arbitrator` são inscritas no TWDT e chamam `esp_task_wdt_reset()` a cada ciclo. `Task_Debug` e placeholders **não** são inscritos porque podem dormir mais que o timeout.

## Fluxo MSP e flags

- A cada 4 ms o bridge envia `MSP_RAW_IMU` e `MSP_RC`. O `MspDriver` faz parse incremental de MSPv1 e enfileira frames válidos (até 16; descarta com contador `droppedFrames` se exceder).
- O heartbeat normal mostra ~500 frames/s (≈250 `MSP_RAW_IMU` + ≈250 `MSP_RC`) com `drop=0`.
- Quando `overrideSwitch` está ativo (AUX5/CH9 ≥ 1400 µs), o bridge envia `MSP_SET_RAW_RC` com 4 canais (payload de 8 bytes).
- `Task_MSP_Bridge` também envia `MSP2_SET_TEXT` (tipo `MSP2TEXT_CUSTOM_MSG_0`, formado por `tipo + tamanho + texto`) para o OSD com `SHINOBI OK` ou `SHINOBI OVR`, reenviando a cada 5 s ou em mudança de estado.

## Convenções e pegadinhas validadas

### Ordem de canais RC

- O FC está com `map = TAER1234`.
- `MSP_RC` responde em ordem interna **R,P,Y,T** (roll, pitch, yaw, throttle), seguida dos AUX.
- `MSP_SET_RAW_RC` é interpretado pelo Betaflight na ordem **raw do receiver**; com `map TAER1234`, o payload precisa ser **T,A,E,R**:
  ```cpp
  const uint16_t channels[4] = {out.channels.throttle, out.channels.roll,
                                out.channels.pitch, out.channels.yaw};
  ```
- Enviar R,P,Y,T diretamente troca os canais no FC.

### Feedback do override e tap SBUS

Enquanto o MSP OVERRIDE está ativo e os frames MSP estão frescos, `MSP_RC` retorna os valores sobrescritos para os canais mascarados, não os sticks brutos do receiver. Para resolver isso foi soldado um **tap SBUS no GPIO4** do ESP32 (UART2 RX, 100000 8E2 **invertido**).

- `SbusReceiver` (`include/sbus_receiver.h`, `src/sbus_receiver.cpp`) faz parse de frames de 25 bytes, decodifica 16 canais de 11 bits (`sbus_protocol.h`), valida header/footer, detecta failsafe/timeout e normaliza 172..1811 → 1000..2000 µs.
- Com o FC em `map TAER1234`, o SBUS raw está em ordem T,A,E,R; o firmware mapeia para R,P,Y,T internos.
- Com override ativo e SBUS válido, `Task_Stick_Arbitrator` usa os sticks do SBUS como piloto (prioridade ao piloto e base das correções), em vez de segurar o último `MSP_RC`.
- Se o SBUS ficar inválido/expirar/não houver frames, o firmware faz fallback para os últimos valores do `MSP_RC` (apenas bancada; para voo assistido, considerar bloquear a atuação da IA sem SBUS válido).
- Validação em bancada: ~112 frames/s, `sbus=1/... inv=1`, `sb=1501,1497,1500,1000` batendo com o roll `1501` do FC.

### MSP OVERRIDE no Betaflight 2026.12

- Modo ID **50** (`BOXMSPOVERRIDE`), configurado no AUX5/CH9 (`aux 6 50 4 1300 1600 0 0`).
- Switch de bancada 2 estados: ~987 µs (off) / ~1500 µs (on).
- Máscara `15` cobre os 4 canais de stick.
- Após o ESP32 resetar ou parar de enviar, o FC mantém os valores de override até a janela de frescura de **300 ms** expirar; depois volta ao receiver (o modo continua armado, mas os frames ficam velhos).

### Watchdog (TWDT)

- Configurado em `setup()` com `timeout_ms = 30`, `idle_core_mask = 0`, `trigger_panic = true`.
- Se o bridge ou árbitro travar por mais de 30 ms, o ESP32 reinicia.
- O retorno efetivo do controle ao receiver após o reset depende da janela de frescura MSP de 300 ms do Betaflight.

### OSD

- `MSP2_SET_TEXT` (comando `0x3007`) atualiza `pilotConfig()->message[0..3]` no FC.
- O tipo para Custom Message 0 é `7` (`MSP2TEXT_CUSTOM_MSG_0`).
- Para aparecer no vídeo, o elemento OSD **Custom Message 0** precisa estar habilitado no layout do OSD.
- `osd_custom_text_uart`/`osd_custom_text_baud` são outro recurso (texto cru por UART dedicada) e não são usados.

## Fase 2: telemetria e Web UI

- `TelemetryLog` (`include/telemetry_log.h`, `src/telemetry_log.cpp`) aloca **4 MB na PSRAM** (`SHINOBI_LOG_BUFFER_BYTES`), suficiente para ~174 mil amostras (~11,6 min a 250 Hz), com fallback de 256 KB em heap interno se a PSRAM falhar.
- Formato compacto empacotado de 24 bytes:
  ```cpp
  struct TelemetrySample { uint32_t timestampMs; int16_t gyro[3]; int16_t acc[3]; uint16_t rc[4]; };
  ```
- A captura acontece no `Task_MSP_Bridge` a cada tick de 4 ms, quando há IMU e RC válidos e `armed` (AUX1/rc index 4 ≥ 1700 µs) **ou**, para validação de bancada sem hélices, quando o override está ativo (`SHINOBI_LOG_WHILE_OVERRIDE`). Os `rc[4]` são os sticks do piloto (roll, pitch, yaw, throttle).
- Acesso ao buffer protegido por seção crítica (`portMUX`); `copySamples()` copia lotes para o streaming CSV sem bloquear o bridge por muito tempo.
- `Task_WebUi` (`src/web_ui.cpp`) sobe um softAP `ShinobiFlight` / senha `shinobiflight` (IP padrão `192.168.4.1`) **somente quando desarmado**:
  - `GET /` — página de status/download;
  - `GET /api/status` — JSON com `armed`, `samples`, `capacity`, `full`, `bytes`;
  - `GET /download.csv` — streaming em chunks com cabeçalho `timestamp_ms,gyro_x,gyro_y,gyro_z,acc_x,acc_y,acc_z,roll,pitch,yaw,throttle`;
  - `POST /api/clear` — limpa o log.
- Ao detectar armação, a task para o servidor, desliga o softAP, coloca `WiFi.mode(WIFI_OFF)` e chama `esp_wifi_stop()`.

## Fase 3: pipeline de inferência (esqueleto)

- O `Task_MSP_Bridge` publica cada amostra de 250 Hz (`MlSample`: `gyro[3]`, `acc[3]`, `rc[4]`) em uma fila circular de **64 amostras** (`mlQueue`, `mlWriteSeq`) sob seção crítica. Se o consumidor atrasar, as mais antigas são descartadas.
- `Task_TinyML_Inference` (Core 0, ~4 ms) drena a fila, alimenta o `MlEngine` (`include/ml_engine.h`, `src/ml_engine.cpp`) e, quando a janela deslizante de **25 amostras (100 ms a 250 Hz)** está cheia:
  - extrai **17 features normalizadas**: média/desvio-padrão do gyro X/Y/Z (/256), média/desvio-padrão do acc X/Y/Z (/2048 e /512), RMS do gyro (/256) e sticks R/P/Y/T normalizados;
  - executa um **MLP INT8 nativo 17→16 (ReLU)→4** (`MlModel` em `include/ml_model.h`, pesos em `src/ml_model.cpp`; modelo default neutro com pesos zero);
  - mede o tempo em µs e publica `inferenceUs`, `inferenceLoops` e `shared.ai`.
- **Shadow mode:** `SHINOBI_AI_ACTUATION_ENABLED = 0` em `include/config.h` mantém `shared.ai` zerado mesmo que o modelo produza saída; a inferência roda apenas para cronometragem/validação até existir modelo treinado e validação de voo. O modelo placeholder leva ~46–64 µs/ciclo (alvo <3 ms).
- O heartbeat expõe `c0=<inferenceLoops>/<blackboxLoops>` e `ml=<inferenceUs>us`.
- Segurança: se o SBUS estiver inválido, `Task_Stick_Arbitrator` zera a correção de IA antes da arbitragem (não atua sem sticks brutos válidos).
- Instrumentação de timing: o bridge mede RTT MSP (envio do request → parsing da resposta) e intervalo real do tick de 4 ms, publicados em janelas de 1 s no heartbeat (`rtt=avg/max tick=avg/max`, µs). Em bancada: RTT ~2,7 ms médio / ~3,7 ms máx; tick 4,0 ms médio / ~4,6 ms máx.
- `src/ml_engine.cpp` e `src/ml_model.cpp` são C++ puro, compilados também no env `native`, com testes de janela/features e MLP quantizado em `test/test_arbitrator.cpp`.
- **Pendente:** integrar TFLite Micro/ESP-DL ou pipeline de treino próprio, gerar/substituir `kDefaultMlModel` por um modelo treinado com logs de voo, validar inferência real <3 ms e só então habilitar atuação após testes de prioridade/latência (ver `models/README.md`).

## Regras de segurança no código

- Entradas piloto nunca são atrasadas ou remodeladas.
- Com override desligado, a saída é o piloto puro.
- Desvio de roll/pitch/yaw acima de 75 µs (ou override desligado) desliga a correção de IA imediatamente.
- Correções de IA são limitadas a ±150 µs e slew de 25 µs por tick.
- Saídas são limitadas a 1000–2000 µs.
- Wi-Fi/BT são desligados no boot (`WiFi.mode(WIFI_OFF)` + `esp_wifi_stop()`).

## Próximos passos técnicos

1. Tap SBUS no ESP32 para leitura raw do piloto durante override (bloqueado por solda no momento).
2. Aquisição/gravação de telemetria (Fase 2) e exportação via Web UI desarmado.
3. Integrar TFLite Micro/ESP-DL (ou pipeline de treino próprio) ao runtime MLP já existente e gerar um modelo treinado (Fase 3).
4. OSD/status mais ricos, câmera, crash sentinel e Web UI (Fase 4).
