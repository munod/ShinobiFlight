# Desenvolvimento

## Requisitos

- PlatformIO Core instalado em `~/.local/bin/pio` (não está no `PATH` neste ambiente).
- Toolchain/plataforma `espressif32` em cache (`~/.platformio`), framework Arduino ESP32.
- Python com `pyserial` para acessar o CLI do FC: `~/.local/share/uv/tools/platformio/bin/python`.
- Regra udev para portas estáveis (opcional, recomendada): veja `docs/hardware.md`.

## Comandos

```bash
# Build firmware ESP32-S3 N16R8
~/.local/bin/pio run -e esp32-s3-devkitc-1

# Testes unitários no host (10 testes; sem hardware)
~/.local/bin/pio test -e native

# Flash via UART CH343 do ESP32
~/.local/bin/pio run -e esp32-s3-devkitc-1 -t upload --upload-port /dev/shinobi-esp32

# Monitor serial 115200
stty -F /dev/shinobi-esp32 115200 raw -echo
cat /dev/shinobi-esp32
```

O env `native` compila somente `src/stick_arbitrator.cpp`, `src/ml_engine.cpp` e `src/ml_model.cpp` (via `build_src_filter` no `platformio.ini`) e os headers em `include/`. Mantenha lógica testável no host livre de headers do Arduino; se adicionar outro `.cpp` testável, inclua-o em `build_src_filter`.

## Estrutura do firmware

- `src/main.cpp`: tasks FreeRTOS, estado compartilhado, TWDT, envio de OSD.
- `src/msp_driver.cpp` / `include/msp_driver.h`: UART do FC (250 Hz), fila FIFO de frames, envio MSPv1/MSPv2.
- `include/msp_protocol.h`: codecs MSPv1 (`$M<`...) e MSPv2 (`$X<` + CRC8 DVB-S2), testáveis no host.
- `include/stick_arbitrator.h` / `src/stick_arbitrator.cpp`: arbitragem piloto/IA, deadband, clamp e slew.
- `include/config.h`: pinos, baud, prazos, limites, índice do AUX de override, TWDT e OSD.

## Heartbeat serial

```text
[hb] bridge=250Hz ai=0 rx=~500/s imu=<n> rc=<n> drop=0 total=<n> fc=BTFL api=1.49 aux=<ch5>,<ch6>,<ch7>,<ch8>,<ch9> ovr=0/1 arm=0/1 roll=base/sent/fb log=<samples> c0=<inference>/<blackbox> ml=<us> sbus=<valid>/<frames> inv=<0/1> bytes=<n> sb=R,P,Y,T
```

- `rx` ~500/s: ~250 respostas de IMU + ~250 de RC.
- `drop`: frames descartados pela fila FIFO do driver.
- `aux`: canais AUX em ordem interna; o CH9 é o 5º valor (índice 8 do array de RC).
- `ovr`: estado calculado do MSP OVERRIDE (CH9 ≥ 1400 µs).
- `roll`: `base` (piloto segurado), `sent` (enviado via `MSP_SET_RAW_RC`) e `fb` (lido de volta via `MSP_RC`).
- `arm`: estado detectado da chave de ARM (AUX1/rc index 4 ≥ 1700 µs).
- `log`: número de amostras gravadas no buffer PSRAM (cresce a ~250/s quando `arm=1` ou `ovr=1`).
- `c0`: contadores das tasks do Core 0 (`inferenceLoops`/`blackboxLoops`).
- `ml`: tempo da última inferência em microssegundos (`inferenceUs`; ~46–64 µs com o MLP INT8 de pesos neutros em bancada).
- `sbus`: validade/frames do tap SBUS no GPIO4 (~112 frames/s com receiver energizado); `inv` polaridade em uso; `sb` sticks normalizados (R,P,Y,T) para comparar com o FC.
- `rtt`: RTT MSP médio/máximo na janela de 1 s (µs) — em bancada ~2680/3700 µs.
- `tick`: intervalo médio/máximo do `Task_MSP_Bridge` (µs) — alvo 4000 µs; em bancada máx ~4500–4700 µs.

## Web UI (Fase 2)

Com o drone desarmado, o ESP32 sobe o AP `ShinobiFlight` (senha `shinobiflight`, IP padrão `192.168.4.1`). Ao armar, o Wi-Fi/AP é desligado. Endpoints:

```text
GET  /               página HTML de status
GET  /api/status     JSON: armed, samples, capacity, full, bytes
GET  /download.csv   CSV: timestamp_ms,gyro_x,gyro_y,gyro_z,acc_x,acc_y,acc_z,roll,pitch,yaw,throttle
POST /api/clear      limpa o buffer de log
```

O log grava ~250 amostras/s (24 bytes cada) na PSRAM (4 MB, ~11,6 min). Em bancada sem hélices, `SHINOBI_LOG_WHILE_OVERRIDE` permite gravar com o override ativo sem armar.

### Validação do CSV (bancada)

Log baixado em 2027-01-01:
- 7,2 MB, **173.088 amostras**, duração 723,6 s (~12 min), buffer próximo de encher (capacidade 174.762).
- Colunas: `timestamp_ms,gyro_x,gyro_y,gyro_z,acc_x,acc_y,acc_z,roll,pitch,yaw,throttle`.
- Fora 3 lacunas de pausa (13 ms, 20,444 s e 10,852 s — períodos sem gravação), o intervalo é exatamente **4,0 ms → 250,0 Hz**.
- Dados estáticos de bancada (sem movimento): giro baixo, `acc_z ≈ 2046` (~1 g), sticks ≈ 1500/1000.

## Acesso ao CLI do FC

Porta do FC: `/dev/shinobi-fc`, 115200 baud. Sempre faça backup do `diff` antes de mudar configurações; evite `save` sem intenção.

Exemplo de leitura/backup com pyserial:

```bash
/home/thiago/.local/share/uv/tools/platformio/bin/python - <<'PY'
import serial, time
p = serial.Serial('/dev/shinobi-fc', 115200, timeout=0.2)
time.sleep(0.4); p.reset_input_buffer(); p.write(b'#\r\n'); time.sleep(0.4)
for cmd in ['version', 'status', 'serial', 'aux', 'get msp_override_channels_mask']:
    p.reset_input_buffer(); p.write((cmd.encode() + b'\r\n')); time.sleep(0.5)
    data = b''; end = time.time() + 1.0
    while time.time() < end:
        try: chunk = p.read(4096)
        except Exception: break
        if chunk: data += chunk; end = time.time() + 0.2
    print('===', cmd, '===\n' + data.decode('utf-8', errors='replace'))
p.write(b'exit\r\n'); time.sleep(0.2); p.close()
PY
```

Backups de configuração do FC usados durante o desenvolvimento ficam em `/tmp/opencode/fc_omnibusf4sd_backup_*.txt`.

## Git

- Remoto: `git@github.com:munod/ShinobiFlight.git`, branch `main`.
- Autor local configurado apenas neste repo (`munod` / `munod@users.noreply.github.com`).
- Builds em `.pio/` são ignorados pelo `.gitignore`.

## Próximos passos possíveis

1. **Tap SBUS raw** (quando houver solda): ler SBUS do receiver em UART livre do ESP32 para ter os sticks brutos durante o override e implementar a prioridade ao piloto em voo.
2. **Fase 2 (telemetria/blackbox):** gravar janelas de `MSP_RAW_IMU` + `MSP_RC` na flash/PSRAM e Web UI de download desarmado.
3. **Fase 3 (TinyML):** integrar TFLite Micro/ESP-DL na `Task_TinyML_Inference` e perfis de estilo/payload.
4. **Fase 4:** OSD completo, câmera, crash sentinel, pre-arm audit e Web UI/bridge Betaflight.
