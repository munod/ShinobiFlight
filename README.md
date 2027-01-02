# ShinobiFlight

<p align="center">
  <img src="site/assets/images/shinobiflight-banner.png" alt="ShinobiFlight — FPV AI Firmware" width="760">
</p>

Copiloto de borda (*edge AI*) para drones **FPV Freestyle 5"**, composto por uma controladora de voo **Betaflight** e um companion computer **ESP32-S3 N16R8**. O objetivo é preservar 100% do *stick feel* do modo Acro e atuar apenas em janelas curtas para melhorar manobras, reduzir *propwash/bounce-back* e servir de base para recuperação de emergência e coaching.

> **Estado atual:** Fase 1 (ponte MSP de alta velocidade + arbitragem de sticks + base FreeRTOS) implementada e validada em bancada. TinyML, blackbox, câmera, crash sentinel e Web UI ainda não foram implementados. A especificação completa está em [`docs/ShinobiFlight-PRD-v2.md`](docs/ShinobiFlight-PRD-v2.md).

## O que já funciona

- Ponte MSP v1 a **250 Hz** (4 ms) entre ESP32-S3 e Betaflight em `230400` baud.
  - Leitura contínua de `MSP_RAW_IMU` e `MSP_RC` (~500 frames/s no total, sem perda).
  - Envio de `MSP_SET_RAW_RC` quando o modo **MSP OVERRIDE** está ativo.
- `StickArbitrator` com prioridade absoluta ao piloto, *deadband* de 75 µs, *clamping* 1000–2000 µs e *slew-rate* limitado.
- MSP OVERRIDE configurado e validado em bancada (injeção artificial de +20 µs no roll confirmada de volta pelo FC; atualmente o firmware opera em modo echo, sem correção).
- Tasks FreeRTOS:
  - Core 1: `Task_Stick_Arbitrator` (1 kHz, prio 24) e `Task_MSP_Bridge` (250 Hz, prio 20).
  - Core 0: `Task_Debug` (1 Hz), `Task_WebUi`, `Task_TinyML_Inference` (MLP INT8 em shadow mode) e placeholder `Task_Blackbox_Logger`.
- `MSP2_SET_TEXT`: envia mensagem customizada para o OSD (`SHINOBI OK` / `SHINOBI OVR`).
- Watchdog TWDT configurado para **30 ms** nas tasks de tempo real.
- **Fase 2 validada:** logger de telemetria em PSRAM (4 MB, 250 Hz, 24 B/amostra) gravando giro/aceleração + sticks quando armado (ou em bancada com override ativo) e Web UI em softAP somente quando desarmado; CSV baixado e validado (173.088 amostras, ~12 min, taxa 250 Hz fora 3 lacunas de pausa).
- **Fase 3 (runtime INT8):** fila de 250 Hz, janela deslizante de 100 ms (25 amostras), 17 features normalizadas e MLP INT8 nativo 17→16(ReLU)→4 (`MlModel`) no `MlEngine`, rodando na `Task_TinyML_Inference` em **shadow mode** (`SHINOBI_AI_ACTUATION_ENABLED=0`, `shared.ai` zero) com modelo placeholder neutro (~46–64 µs/ciclo). TFLite Micro/ESP-DL e modelo treinado ainda pendentes (`models/README.md`).
- **SBUS raw (GPIO4):** tap SBUS invertido 100000 8E2 validado em bancada (~112 frames/s); durante MSP OVERRIDE os sticks do piloto vêm do SBUS bruto e batem com os canais do FC.
- 10 testes unitários hospedeiros (arbitragem + MSP v1/v2 + ML + MLP quantizado + decodificação SBUS).

## Hardware de bancada

| Componente | Detalhes |
|---|---|
| Flight controller | `OMNIBUSF4SD` (STM32F405, MPU6000, OSD MAX7456, SD card 16 GB `SB16G` detectado) |
| Firmware FC | Betaflight **2026.12.2**, MSP API **1.49** |
| Companion | ESP32-S3 N16R8 (8 MB PSRAM octal, 16 MB flash, USB-UART CH343) |
| Receiver | SBUS na UART1 do FC (~111 Hz, bind OK); tap em GPIO4 do ESP32 |
| Bateria de bancada | 3S (~11,9 V) |
| Caminhos estáveis | `/dev/shinobi-fc` e `/dev/shinobi-esp32` (regra udev) |

### Ligação FC ↔ ESP32

| ESP32-S3 | FC (UART6) | Função |
|---|---|---|
| GPIO17 (TX) | RX / `C07` | MSP para o FC (`MSP_SET_RAW_RC`, `MSP2_SET_TEXT`, requests) |
| GPIO18 (RX) | TX / `C06` | Telemetria MSP (`MSP_RAW_IMU`, `MSP_RC`, respostas) |
| GPIO4 (UART2 RX) | SBUS do receiver/FC | Tap SBUS raw (100000 8E2 invertido) para prioridade ao piloto |
| 5V / GND | 5V / GND | Alimentação e referência comum |

## Configuração do Betaflight (2026.12+)

O CLI usa configuração serial por função (o comando legado `serial <id> ...` está depreciado):

```text
set msp_1_uart = VCP
set msp_1_baud = 115200
set msp_2_uart = UART6
set msp_2_baud = 230400

# A task SERIAL padrão (100 Hz) limita o MSP a ~100 respostas/s.
set serial_update_rate_hz = 500

# Canais 1..4 (Roll/Pitch/Yaw/Throttle) podem ser sobrescritos pelo companion.
# NUNCA incluir o canal AUX da chave de MSP OVERRIDE na máscara.
set msp_override_channels_mask = 15

# MSP OVERRIDE = ID 50. Configurado no AUX5/CH9 (switch 2 estados ~987/1500 us).
aux 6 50 4 1300 1600 0 0

# Opcional apenas para bancada sem receiver (nunca em voo):
# set msp_override_failsafe = ON

save
```

Para o OSD exibir a mensagem customizada, habilite o elemento **Custom Message 0** no layout do OSD (Betaflight Configurator).

Detalhes de configuração, verificação e solução de problemas: [`docs/hardware.md`](docs/hardware.md), [`docs/troubleshooting.md`](docs/troubleshooting.md).

## Desenvolvimento

Pré-requisito: PlatformIO instalado (`~/.local/bin/pio` neste ambiente).

```bash
# Build do firmware
~/.local/bin/pio run -e esp32-s3-devkitc-1

# Testes unitários no host (sem hardware) — 10 testes
~/.local/bin/pio test -e native

# Gravar no ESP32-S3
~/.local/bin/pio run -e esp32-s3-devkitc-1 -t upload --upload-port /dev/shinobi-esp32

# Monitor serial (115200 baud)
stty -F /dev/shinobi-esp32 115200 raw -echo && cat /dev/shinobi-esp32
```

Heartbeat esperado:

```text
[hb] bridge=250Hz ai=0 rx=~500/s imu=... rc=... drop=0 total=... fc=BTFL api=1.49 aux=... ovr=0/1 arm=0/1 roll=base/sent/fb log=<samples> c0=inference/blackbox ml=<us> sbus=... sb=... rtt=avg/max tick=avg/max
```

### Web UI de telemetria (somente desarmado)

Com o drone desarmado, conecte-se ao Wi‑Fi **`ShinobiFlight`** (senha **`shinobiflight`**) e acesse `http://192.168.4.1`:

- `GET /download.csv` — baixa o log em CSV (`timestamp_ms`, `gyro_x/y/z`, `acc_x/y/z`, `roll`, `pitch`, `yaw`, `throttle`).
- `GET /api/status` — JSON com amostras/capacidade/estado.
- `POST /api/clear` — limpa o log.

O buffer de 4 MB em PSRAM comporta ~174 mil amostras (~11,6 min a 250 Hz). O log grava com `arm=1` (chave ARM no AUX1 ≥ 1700 µs) ou, para testes de bancada sem hélices, com `ovr=1`. Ao armar, o AP/Wi‑Fi é desligado.

Outros comandos, acesso ao CLI do FC e regras udev: [`docs/development.md`](docs/development.md).

## Estrutura do repositório

```text
.
├── AGENTS.md                      # Instruções compactas para sessões OpenCode
├── CHANGELOG.md                   # Histórico de versões/mudanças
├── README.md                      # Este arquivo
├── platformio.ini                 # Envs ESP32-S3 N16R8 e native (testes)
├── .github/workflows/pages.yml     # Deploy do blog Jekyll no GitHub Pages
├── site/                           # Blog Jekyll bilíngue (artigos em Markdown)
│   ├── _config.yml
│   ├── _layouts/
│   ├── _posts/
│   ├── assets/style.css
│   ├── index.md / en/index.md
│   └── README.md
├── docs/
│   ├── ShinobiFlight-PRD-v2.md    # PRD/especificação técnica
│   ├── architecture.md            # Arquitetura de software e limitações
│   ├── development.md             # Ambiente, build, testes, flash, CLI FC
│   ├── hardware.md                # Bancada, pinout, configuração do Betaflight
│   ├── status.md                  # Snapshot validado + pendências
│   └── troubleshooting.md         # Diagnóstico de falhas comuns
├── include/
│   ├── config.h                   # Pinos, baudrate, deadbands, limites, OSD/TWDT, ML, Web UI
│   ├── ml_engine.h                # Janela deslizante, 17 features e MLP INT8
│   ├── ml_model.h                 # Estrutura do modelo quantizado INT8
│   ├── msp_driver.h               # Transporte MSP não-bloqueante (fila FIFO)
│   ├── msp_protocol.h             # Codecs MSPv1 e MSPv2 + CRC8 DVB-S2
│   ├── stick_arbitrator.h         # Mistura piloto/IA com prioridade ao piloto
│   ├── telemetry_log.h            # Buffer de telemetria (PSRAM)
│   └── web_ui.h                   # Task da Web UI/softAP
├── src/
│   ├── main.cpp                   # Tasks FreeRTOS, logger, ML pipeline, OSD, TWDT
│   ├── ml_engine.cpp              # Features + runtime MLP INT8
│   ├── ml_model.cpp               # Modelo placeholder neutro (pesos zero)
│   ├── msp_driver.cpp             # UART do FC e envio de frames
│   ├── stick_arbitrator.cpp       # Implementação do árbitro de sticks
│   ├── telemetry_log.cpp          # Buffer de telemetria em PSRAM
│   └── web_ui.cpp                 # SoftAP + Web UI/CSV (somente desarmado)
├── models/
│   └── README.md                  # Formato do modelo e pipeline de treino (pendente)
└── test/
    └── test_arbitrator.cpp        # Testes Unity (arbitragem, MSP, SBUS, ML/MLP)
```

## Limitações conhecidas

- **Prioridade ao piloto durante override:** o tap SBUS no GPIO4 fornece os sticks brutos durante o override (`SbusReceiver`, ~112 Hz) e a leitura ao vivo foi validada com sticks em movimento. Ainda falta validar a supressão automática com uma correção de IA real (hoje `ai=0`) e a latência fim-a-fim; se o SBUS ficar inválido, a IA é zerada e o firmware faz fallback para os últimos valores do `MSP_RC` (apenas bancada). O intervalo de ~9 ms do SBUS limita a detecção de sticks; CRSF/ELRS fica para quando houver hardware.
- **Mapa RC do FC:** o FC está com `map TAER1234`; por isso o payload de `MSP_SET_RAW_RC` deve ir em ordem raw **T,A,E,R** (enquanto `MSP_RC` responde em ordem interna R,P,Y,T). Se o mapa do FC mudar, ajuste o firmware.
- **OSD:** `MSP2_SET_TEXT` já é enviado, mas a mensagem só aparece se o elemento **Custom Message 0** estiver habilitado no OSD do Betaflight. `osd_custom_text_uart` é um recurso separado (UART dedicada) e não é usado.
- **Watchdog/retorno ao receiver:** o TWDT reinicia o ESP32 em ~30 ms se as tasks travar; após o reset, os frames MSP param e o Betaflight volta aos canais do receiver quando a janela de frescura de 300 ms do override expira.
- Ainda não implementados: runtime TFLite Micro/ESP-DL e modelo treinado (inferência atual retorna zero), exportação blackbox compatível com analisadores, coaching/reconhecimento de truques, câmera e crash sentinel.
- **Cartão SD do FC** agora é detectado (`SB16G`, 16 GB, FS Ready); o log do ShinobiFlight continua usando a PSRAM do ESP32.

## Roadmap resumido

- **Fase 1:** ponte MSP 250 Hz, arbitragem e base FreeRTOS — concluída/validada em bancada.
- **Fase 2:** logger de telemetria em PSRAM + Web UI/download CSV — base implementada; faltam análise/coach e exportação compatível com analisadores.
- **Fase 3:** esqueleto de janela/features/inferência pronto; próximo é integrar runtime/modelo e validação em bancada.
- **Pré-voo assistido:** validar prioridade automática com IA real e medir latência fim-a-fim (instrumentação soft já mede RTT MSP ~2,7 ms e tick 4,0 ms).
- **Fases 2–5:** ver [`docs/ShinobiFlight-PRD-v2.md`](docs/ShinobiFlight-PRD-v2.md#8-roteiro-de-desenvolvimento-milestones-para-o-opencode).

## Blog / Artigos

O diário de experimentos e evolução do projeto é publicado em GitHub Pages (Jekyll), em português e inglês:

- PT-BR: https://munod.github.io/ShinobiFlight/
- EN: https://munod.github.io/ShinobiFlight/en/

Os artigos ficam em [`site/_posts/`](site/_posts/) e o deploy é automático via GitHub Actions (`.github/workflows/pages.yml`). Instruções para escrever um artigo bilíngue e pré-visualizar localmente estão em [`site/README.md`](site/README.md).

## Documentação

- [`docs/ShinobiFlight-PRD-v2.md`](docs/ShinobiFlight-PRD-v2.md) — especificação completa do produto
- [`docs/architecture.md`](docs/architecture.md) — arquitetura de software, tasks e fluxo MSP
- [`docs/hardware.md`](docs/hardware.md) — hardware, pinout, configuração do Betaflight
- [`docs/development.md`](docs/development.md) — comandos, testes, flash e acesso ao FC
- [`docs/troubleshooting.md`](docs/troubleshooting.md) — problemas comuns e verificações
- [`docs/status.md`](docs/status.md) — snapshot atual: validado, limitações e pendências priorizadas
- [`CHANGELOG.md`](CHANGELOG.md) — histórico de mudanças
- [`AGENTS.md`](AGENTS.md) — guia rápido para agentes OpenCode
