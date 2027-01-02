# Troubleshooting

## Link MSP não aparece no heartbeat (`fc=?`, `api=0.0`)

- Confirme no FC: `serial` deve mostrar `set msp_2_uart = UART6` e `set msp_2_baud = 230400`.
- Confirme `set serial_update_rate_hz = 500`; o padrão 100 Hz limita a ~100 respostas/s e ainda funciona, mas o heartbeat esperado é ~500/s.
- Verifique a direção dos fios: ESP GPIO17 (TX) → FC UART6 RX (`C07`); ESP GPIO18 (RX) ← FC UART6 TX (`C06`).
- Confirme que a UART6 não está atribuída a outra função no FC.
- Verifique se `/dev/shinobi-fc` é mesmo o FC (o `ttyACM` pode mudar após reboot):
  `ls -l /dev/serial/by-id/`.

## `ovr=1` não ativa com o switch

- Confira o valor do CH9 no heartbeat (5º valor de `aux`). O switch de bancada mede ~987 µs (baixo) e ~1500 µs (alto).
- No FC, a faixa do modo precisa incluir o valor alto: `aux 6 50 4 1300 1600 0 0`.
- O modo é **MSP OVERRIDE ID 50** (não 46).
- Verifique `msp_override_channels_mask = 15` e que o canal da chave (CH9) não está na máscara.
- O firmware ativa override com `CH9 >= 1400 µs` (`SHINOBI_OVERRIDE_ON_THRESHOLD_US`).

## Canais trocados/estranhos durante o override

- O FC está com `map TAER1234`. `MSP_SET_RAW_RC` usa ordem raw **T,A,E,R**, enquanto `MSP_RC` responde em **R,P,Y,T**. Veja `src/main.cpp` no envio de `MSP_SET_RAW_RC`.
- Se alterar o `map` do FC, atualize o firmware de acordo.

## Correção de IA/prioridade ao piloto durante override

- Limitação conhecida: durante MSP OVERRIDE o `MSP_RC` retorna os valores sobrescritos, não os sticks brutos do receiver. O firmware atual segura os últimos valores do piloto.
- Não voe com correções de IA sem antes implementar o tap SBUS (ou outra fonte raw de RC).

## Texto não aparece no OSD

- O firmware envia `MSP2_SET_TEXT` para `Custom Message 0` (`SHINOBI OK` / `SHINOBI OVR`).
- Habilite o elemento **Custom Message 0** no layout do OSD no Betaflight Configurator.
- `osd_custom_text_uart` é outro recurso (texto cru em UART dedicada) e não é usado por este firmware.
- Requer Betaflight com suporte a `MSP2_SET_TEXT`/Custom Messages (API 1.47+; validado em 2026.12.2 / API 1.49).

## ESP32 reinicia / watchdog

- `Guru Meditation` com `uxPriority < 25`: a prioridade máxima neste Arduino é 24.
- Stack overflow/crash ao iniciar task: não copie `MspDriver` para variável local (fila de 16 frames ~4 KB); mantenha-o global/static e stacks de 8192 bytes.
- TWDT de 30 ms: apenas `Task_MSP_Bridge` e `Task_Stick_Arbitrator` devem se inscrever e resetar por ciclo; tasks que dormem mais de 30 ms (debug/placeholders) não devem ser inscritas.
- Após reset do ESP32, o FC volta ao receiver quando a janela de frescura MSP de 300 ms expira.

## Web UI/AP não aparece ou log não cresce

- O softAP `ShinobiFlight` só existe com o drone **desarmado**; ao armar (`arm=1`), o Wi-Fi é desligado de propósito.
- `log=` no heartbeat só aumenta com `arm=1` ou, em bancada, com `ovr=1` (`SHINOBI_LOG_WHILE_OVERRIDE`).
- Confirme no boot `[log] buffer=...` (4 MB em PSRAM) e `[web] AP 'ShinobiFlight' started, ip=192.168.4.1`.
- Se a PSRAM falhar, o firmware faz fallback de 256 KB e imprime aviso; verifique o `platformio.ini` (`qio_opi`, `BOARD_HAS_PSRAM`).
- Download CSV usa streaming em chunks; clientes simples devem aguardar o término da conexão.

## SBUS raw no GPIO4 (`sbus=0/...`)

- O receiver precisa estar alimentado: sem bateria no drone o FC fica em USB e o receiver sem energia (`RX rate: 0`, `RXLOSS`), então não há sinal SBUS no GPIO4.
- Confirme `get serialrx_provider = SBUS`, `sbus_baud_fast = OFF` e `serialrx_inverted` conforme o ponto de solda (neste setup o tap em GPIO4 funciona com SBUS **invertido**: `SHINOBI_SBUS_INVERTED 1`).
- O firmware faz auto-probe de polaridade enquanto `frames=0`; observe `inv=` e `bytes=` no heartbeat. Se `bytes` não crescer ao mexer o rádio, revise a solda/pad/terra comum.
- Com `map TAER1234`, o SBUS raw vem em T,A,E,R; o heartbeat `sb=` mostra em R,P,Y,T normalizados. Compare com `MSP_RC` do FC (ex.: roll 1501 ≈ sb roll 1501).

## Cartão SD do FC

- O cartão `SB16G` 16 GB foi detectado (`SD-CARD: Ready`). Se voltar a falhar, teste FAT32/contato; o log do ShinobiFlight não depende do SD do FC (usa PSRAM do ESP32).

## Permissão em `/dev/ttyACM*`

- Use os symlinks `/dev/shinobi-fc` e `/dev/shinobi-esp32` criados pela regra udev (`docs/hardware.md`).
- Sem a regra, adicione o usuário ao grupo `dialout` (requer novo login) ou use os caminhos `by-id`.
