# Hardware e Configuração do Betaflight

## Bancada atual

| Item | Detalhes |
|---|---|
| FC | `OMNIBUSF4SD` (AIRB), STM32F405 |
| Firmware FC | Betaflight **2026.12.2**, MSP API **1.49** |
| Sensores | Giro/acelerômetro MPU6000; OSD MAX7456 30×16 |
| Armazenamento | SD card `SB16G` 16 GB detectado (`SD-CARD: Ready`); `blackbox_device = NONE` |
| Receiver | SBUS na UART1 do FC, bind OK (~111 Hz) |
| Bateria de bancada | 3S (~11,9 V) |
| Companion | ESP32-S3 N16R8 (rev v0.2, 8 MB PSRAM octal, 16 MB flash) |
| USB do ESP32 | CH343 (`1a86:55d3`) → `/dev/shinobi-esp32` |
| USB do FC | VCP Betaflight (`0483:5740`) → `/dev/shinobi-fc` |

Os symlinks `/dev/shinobi-fc` e `/dev/shinobi-esp32` vêm da regra
`/etc/udev/rules.d/99-shinobiflight.rules`:

```udev
SUBSYSTEM=="tty", ATTRS{idVendor}=="0483", ATTRS{idProduct}=="5740", MODE="0666", SYMLINK+="shinobi-fc"
SUBSYSTEM=="tty", ATTRS{idVendor}=="1a86", ATTRS{idProduct}=="55d3", MODE="0666", SYMLINK+="shinobi-esp32"
```

O número `ttyACM*` muda quando o FC reinicia; use sempre os symlinks (ou `/dev/serial/by-id/...`).

## Pinout FC ↔ ESP32

| ESP32-S3 N16R8 | FC (UART6) | Função |
|---|---|---|
| `5V` / `VIN` | `5V` (BEC) | Alimentação |
| `GND` | `GND` | Referência comum |
| `GPIO 17` (UART1 TX) | RX `C07` | MSP para o FC (`MSP_SET_RAW_RC`, `MSP2_SET_TEXT`, requests) |
| `GPIO 18` (UART1 RX) | TX `C06` | Respostas MSP (`MSP_RAW_IMU`, `MSP_RC`) |
| `GPIO 4` (UART2 RX) | SBUS (tap) | Leitura raw do SBUS do receiver (100000 8E2 invertido) para prioridade ao piloto |

Recursos da UART6 no target `OMNIBUSF4SD`: `SERIAL_TX 6 = C06`, `SERIAL_RX 6 = C07`, inverter `C08`. A UART6 não está compartilhada com os motores 1–4 (PB0/PB1/PA3/PA2).

## Configuração do FC (CLI Betaflight 2026.12+)

O formato antigo `serial <id> <mask> ...` está depreciado; use as configurações por função:

```text
# VCP para configurator USB
set msp_1_uart = VCP
set msp_1_baud = 115200

# ESP32 na UART6
set msp_2_uart = UART6
set msp_2_baud = 230400

# Task SERIAL mais rápida para sustentar 250 Hz de MSP (padrão 100)
set serial_update_rate_hz = 500

# Receiver SBUS
set rx_uart = UART1
set serialrx_provider = SBUS

# MSP OVERRIDE nos 4 canais de stick
set msp_override_channels_mask = 15
# AUX5/CH9 (índice 4) — switch 2 estados medido em ~987 us (off) / ~1500 us (on)
aux 6 50 4 1300 1600 0 0
# Opcional somente em bancada sem receiver:
# set msp_override_failsafe = ON

save
```

### Observações importantes

- **Modo MSP OVERRIDE = ID 50** no Betaflight 2026.12 (o exemplo antigo `46` do PRD estava incorreto).
- O switch do CH9 usado na bancada tem duas posições medidas em **~987 µs (baixo)** e **~1500 µs (alto)**. Por isso a faixa do modo é `1300–1600` e o firmware considera override quando o canal 9 está ≥ `1400 µs`.
- **Nunca** inclua o canal AUX usado pela chave de override dentro de `msp_override_channels_mask` (aqui a máscara é `15`, só os 4 canais de stick).
- `map` do FC está em **`TAER1234`**. O firmware envia `MSP_SET_RAW_RC` em ordem raw **T,A,E,R**; se o mapa do FC mudar, o mapeamento no firmware precisa acompanhar.
- O canal 9 (AUX5) é lido pelo firmware em `rcChannels[8]` (os canais 0–3 são sticks; 4–7 são AUX1–AUX4 em ordem interna R,P,Y,T).

## Verificação rápida

1. Build e flash do ESP32 (com o FC ligado e o receiver bound). Veja `docs/development.md`.
2. Abra o monitor serial do ESP32 a 115200 e confira o heartbeat:
   ```text
   [hb] bridge=250Hz ai=0 rx=~500/s imu=... rc=... drop=0 total=... fc=BTFL api=1.49 aux=... ovr=0/1 roll=base/sent/fb c0=inference/blackbox
   ```
3. Com o CH9 em ~1500 µs, `ovr` deve ir para `1`. Com o CH9 em ~987 µs, `ovr` volta para `0`.
4. Com override ativo, `roll=base/sent/fb` deve mostrar o feedback do FC. Em modo echo atual, os três valores coincidem (ex.: `1500/1500/1500`).
5. Para exibir o texto de status no OSD, habilite o elemento **Custom Message 0** no layout do OSD no Betaflight Configurator. O firmware envia `SHINOBI OK` / `SHINOBI OVR` via `MSP2_SET_TEXT` a cada 5 s ou na troca de estado.
6. Verifique o tap SBUS no heartbeat: `sbus=1/<frames> inv=1 bytes=<n> sb=roll,pitch,yaw,throttle`. Com o receiver alimentado (bateria conectada) e `map TAER1234`, os valores de `sb` devem bater com os canais do `MSP_RC` do FC (ex.: `roll=1501` e `sb=1501,1497,1500,1000`). Sem bateria o receiver fica sem alimentação (`RX rate: 0`, `RXLOSS`) e o GPIO4 não recebe SBUS.

## Segurança de bancada

- Faça os testes de override e injeção **com as hélices removidas**.
- O firmware atual emite somente *echo* dos canais do piloto quando o override está ativo; não há correção de IA aplicada.
- A chave de ARM no AUX1 deve ficar em nível baixo durante a validação de bancada.
- Backups do `diff` do FC são salvos em `/tmp/opencode/fc_omnibusf4sd_backup_*.txt` antes de mudanças de configuração.
