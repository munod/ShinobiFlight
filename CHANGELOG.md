# Changelog

Todas as mudanças notáveis do ShinobiFlight são registradas aqui. O formato segue aproximadamente [Keep a Changelog](https://keepachangelog.com/pt-BR/1.1.0/).

## [Não lançado]

### Adicionado
- **Blog/GitHub Pages:** site Jekyll bilíngue (pt-BR em `/`, inglês em `/en/`) com tema dark de engenharia, página inicial, suporte a tags e troca de idioma por artigo; workflow `.github/workflows/pages.yml` e artigo inaugural "Experimento 01 — Ponte MSP a 250 Hz" em PT/EN. Banner/logo do projeto adicionado ao README e ao hero do blog.
- **Fase 2 (base):** logger de telemetria em PSRAM (4 MB, ~174k amostras, 24 B/amostra: timestamp, giro, acelerômetro e sticks a 250 Hz) e Web UI em softAP `ShinobiFlight` (`/`, `/api/status`, `/download.csv`, `/api/clear`), ativa somente quando desarmado; Wi‑Fi desligado ao armar.
- **Fase 2 (validação):** download CSV testado em bancada — 7,2 MB, 173.088 amostras, 723,6 s, taxa exata de 250,0 Hz fora 3 lacunas de pausa.
- **Fase 3 (esqueleto):** fila de amostras 250 Hz, `MlEngine` com janela deslizante de 100 ms (25 amostras), features e inferência na `Task_TinyML_Inference`; evoluído para runtime INT8 MLP nativo abaixo.
- **Fase 3 (runtime INT8):** 17 features normalizadas (gyro/acc mean+std, RMS, sticks), MLP quantizado nativo `17→16 (ReLU)→4` (`MlModel`), modelo placeholder neutro, `SHINOBI_AI_ACTUATION_ENABLED=0` em shadow mode (~46–64 µs/ciclo em bancada), novo teste unitário de MLP quantizado (10 testes no total) e `models/README.md`.
- **Blog:** novo artigo bilíngue "Experimento 02 — Tap SBUS no GPIO4, latência e o primeiro MLP INT8" (PT/EN) publicado via GitHub Pages.
- **Tap SBUS raw (GPIO4):** `SbusReceiver` + `sbus_protocol` (100000 8E2 invertido, 16 canais, failsafe/timeout, normalização 172..1811 → 1000..2000 µs), usado como sticks do piloto durante MSP OVERRIDE; validado em bancada (~112 frames/s, canais batendo com o FC, sticks ao vivo durante override); novo teste unitário de decodificação SBUS.
- **Segurança/latência:** correção de IA zerada quando o SBUS está inválido; instrumentação de RTT MSP e jitter do tick no heartbeat (`rtt=avg/max tick=avg/max`); bancada: RTT ~2,7 ms médio / ~3,7 ms máx, tick 4,0 ms médio / ~4,6 ms máx.
- **Bancada:** SD card do FC (`SB16G` 16 GB) passou a ser detectado (`SD-CARD: Ready`).
- Documentação completa do projeto: `README.md`, `docs/architecture.md`, `docs/hardware.md`, `docs/development.md`, `docs/troubleshooting.md`, `docs/status.md` (snapshot validado + pendências priorizadas) e este `CHANGELOG.md`.
- Repositório Git remoto (`git@github.com:munod/ShinobiFlight.git`) com `.gitignore`.

## [0.1.0] - 2027-01-01

### Adicionado
- **Especificação:** PRD técnico (`docs/ShinobiFlight-PRD-v2.md`) com visão de produto, arquitetura de hardware/software, requisitos de segurança, features e roadmap.
- **Build:** projeto PlatformIO com env `esp32-s3-devkitc-1` (ESP32-S3 N16R8: 16 MB flash QIO, 8 MB PSRAM octal, `-O3`) e env `native` para testes hospedeiros com Unity.
- **MSPv1:** codec (`include/msp_protocol.h`), parser incremental, CRC XOR, `MspDriver` com UART não-bloqueante e fila FIFO de 16 frames.
- **MSPv2:** encoder nativo `$X` com CRC8 DVB-S2 e comando `MSP2_SET_TEXT` para mensagens customizadas no OSD.
- **Arbitragem:** `StickArbitrator` com prioridade absoluta ao piloto, deadband configurável, clamp 1000–2000 µs e limite de slew-rate.
- **Firmware:** tasks FreeRTOS pinned-to-core — `Task_MSP_Bridge` (250 Hz, prio 20, Core 1), `Task_Stick_Arbitrator` (1 kHz, prio 24, Core 1), `Task_Debug` (Core 0) e placeholders `Task_TinyML_Inference` / `Task_Blackbox_Logger` (Core 0).
- **OSD:** envio periódico de `SHINOBI OK` / `SHINOBI OVR` via `MSP2_SET_TEXT` Custom Message 0.
- **Segurança:** TWDT reconfigurado para 30 ms com panic; tasks de tempo real resetam o watchdog.
- **Testes:** 7 testes unitários (arbitragem, prioridade do piloto, clamp/slew, MSPv1 round-trip/rejeição de CRC e MSPv2 `SET_TEXT`).
- **Bancada:** link MSP validado com Betaflight 2026.12.2 / API 1.49 em FC `OMNIBUSF4SD` a 230400 baud, UART6 (`msp_2_uart`), `serial_update_rate_hz = 500` (~250 respostas/s de IMU + ~250/s de RC, sem perdas).
- **MSP OVERRIDE:** máscara `15`, modo ID 50 no AUX5/CH9 (faixa 1300–1600 µs), injeção de teste +20 µs no roll confirmada pelo feedback do FC e depois revertida para echo.

### Documentado
- `AGENTS.md` com estado do hardware, comandos, pegadinhas (ordem de canais TAER1234, prioridade máxima 24 do FreeRTOS, fila do driver na stack, TWDT, limitação do `MSP_RC` durante override).
- Configuração de udev para os caminhos estáveis `/dev/shinobi-fc` e `/dev/shinobi-esp32`.

## [0.0.0] - 2027-01-01

### Adicionado
- Commit inicial (`3fb3afc`): PRD, `AGENTS.md`, esqueleto PlatformIO, codec MSPv1, `StickArbitrator`, testes iniciais e firmware de boot/heartbeat.
