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

# Testes unitários no host (7 testes; sem hardware)
~/.local/bin/pio test -e native

# Flash via UART CH343 do ESP32
~/.local/bin/pio run -e esp32-s3-devkitc-1 -t upload --upload-port /dev/shinobi-esp32

# Monitor serial 115200
stty -F /dev/shinobi-esp32 115200 raw -echo
cat /dev/shinobi-esp32
```

O env `native` compila somente `src/stick_arbitrator.cpp` (via `build_src_filter` no `platformio.ini`) e os headers em `include/`. Mantenha lógica testável no host livre de headers do Arduino; se adicionar outro `.cpp` testável, inclua-o em `build_src_filter`.

## Estrutura do firmware

- `src/main.cpp`: tasks FreeRTOS, estado compartilhado, TWDT, envio de OSD.
- `src/msp_driver.cpp` / `include/msp_driver.h`: UART do FC (250 Hz), fila FIFO de frames, envio MSPv1/MSPv2.
- `include/msp_protocol.h`: codecs MSPv1 (`$M<`...) e MSPv2 (`$X<` + CRC8 DVB-S2), testáveis no host.
- `include/stick_arbitrator.h` / `src/stick_arbitrator.cpp`: arbitragem piloto/IA, deadband, clamp e slew.
- `include/config.h`: pinos, baud, prazos, limites, índice do AUX de override, TWDT e OSD.

## Heartbeat serial

```text
[hb] bridge=250Hz ai=0 rx=~500/s imu=<n> rc=<n> drop=0 total=<n> fc=BTFL api=1.49 aux=<ch5>,<ch6>,<ch7>,<ch8>,<ch9> ovr=0/1 roll=base/sent/fb c0=<inference>/<blackbox>
```

- `rx` ~500/s: ~250 respostas de IMU + ~250 de RC.
- `drop`: frames descartados pela fila FIFO do driver.
- `aux`: canais AUX em ordem interna; o CH9 é o 5º valor (índice 8 do array de RC).
- `ovr`: estado calculado do MSP OVERRIDE (CH9 ≥ 1400 µs).
- `roll`: `base` (piloto segurado), `sent` (enviado via `MSP_SET_RAW_RC`) e `fb` (lido de volta via `MSP_RC`).
- `c0`: contadores das tasks placeholder do Core 0 (`inferenceLoops`/`blackboxLoops`).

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
