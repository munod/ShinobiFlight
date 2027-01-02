---
title: "Experimento 01 — Ponte MSP a 250 Hz entre ESP32-S3 e Betaflight"
date: 2027-01-02 10:00:00 -0300
lang: pt
ref: experiment-01-msp-bridge
permalink: /pt/experimento-01-ponte-msp-250hz/
tags: [msp, betaflight, esp32, freertos, experimento]
summary: "Como ligamos um ESP32-S3 N16R8 a um OMNIBUSF4SD rodando Betaflight 2026.12, atingimos 500 respostas MSP/s e descobrimos três pegadinhas que ninguém conta na documentação."
---

No primeiro experimento do ShinobiFlight, o objetivo era simples: colocar um
ESP32-S3 N16R8 conversando com uma controladora `OMNIBUSF4SD` (STM32F405) por
MSP a **250 Hz**, sem tocar no loop de PID do Betaflight. O que parecia só
"abrir uma UART" virou um pequeno tratado de protocolo.

## Bancada

- FC: `OMNIBUSF4SD`, Betaflight **2026.12.2** (MSP API **1.49**), giroscópio MPU6000.
- Companion: ESP32-S3 N16R8 (8 MB PSRAM octal, 16 MB flash), UART1 nos GPIOs 17/18.
- Ligação: GPIO17 (TX) → UART6 RX (`C07`); GPIO18 (RX) → UART6 TX (`C06`), a **230400 baud**.
- Receiver SBUS na UART1 do FC (bind OK, ~111 Hz) e bateria 3S de bancada.

## Configuração do FC em 2026.12

O CLI do Betaflight moderno trocou o antigo `serial <id> ...` por portas
configuradas por função:

```text
set msp_1_uart = VCP
set msp_2_uart = UART6
set msp_2_baud = 230400
set serial_update_rate_hz = 500
set msp_override_channels_mask = 15
aux 6 50 4 1300 1600 0 0
save
```

Três detalhes valiosos apareceram aqui:

1. **A task SERIAL padrão roda a 100 Hz.** O valor `serial_update_rate_hz`
   limita quantas vezes o MSP é servido; com o padrão 100, o melhor que o
   heartbeat via era ~97 respostas/s. Subindo para 500, o link passou a entregar
   **~250 respostas de `MSP_RAW_IMU` + ~250 de `MSP_RC` por segundo**, com
   `drop=0`.
2. **MSP OVERRIDE é o modo 50**, não 46. E a chave de bancada no AUX5/CH9 tem
   dois níveis medidos em ~987 µs (off) e ~1500 µs (on); por isso a faixa do
   modo ficou `1300–1600` e o threshold do firmware em 1400 µs.
3. **O `map` do FC é `TAER1234`.** O `MSP_RC` responde na ordem interna
   R,P,Y,T, mas o `MSP_SET_RAW_RC` usa a ordem raw do receiver: **T,A,E,R**.
   Enviar R,P,Y,T troca os canais silenciosamente — e o feedback de roll
   continua parecendo "quase certo".

## Um teste que provou o caminho de controle

Com as hélices fora, injetamos +20 µs no roll apenas com o override ativo e
comparamos três valores no heartbeat: base do piloto, valor enviado e valor
lido de volta do FC via `MSP_RC`:

```text
roll=1500/1520/1520
```

O FC estava mesmo aplicando o `MSP_SET_RAW_RC`. Depois revertemos para echo puro
(`1500/1500/1500`).

## A pegadinha que ainda vai render um artigo

Durante o override, o `MSP_RC` devolve os canais sobrescritos, não os sticks
brutos do receiver. Ou seja: no estado atual o firmware segura os últimos
valores do piloto, o que serve para bancada mas **não** garante prioridade
absoluta em voo. A solução planejada é captar o SBUS do receiver em paralelo
com uma UART livre do ESP32 (tap de um fio), quando houver solda disponível.

## Plataforma de tempo real

O firmware foi dividido em tasks FreeRTOS:

- Core 1: `Task_MSP_Bridge` (250 Hz, prioridade 20) e `Task_Stick_Arbitrator` (1 kHz, prioridade 24).
- Core 0: debug, Web UI, e o esqueleto de inferência TinyML.

Duas cicatrizes de aprendizado:

- Prioridade máxima utilizável no Arduino ESP32 é **24** (`configMAX_PRIORITIES = 25`); 25 ou mais aborta na criação da task.
- O `MspDriver` tem uma fila de 16 frames (~4 KB). Mantê-lo global é obrigatório; como variável local de uma task de 4 KB, ele derruba o stack no boot.
- O TWDT foi reconfigurado para **30 ms**, com `trigger_panic=true`; apenas bridge e árbitro resetam o watchdog. O debug/Web UI não são inscritos.

## Resultado

```text
[hb] bridge=250Hz ai=0 rx=~500/s imu=... rc=... drop=0 total=...
     fc=BTFL api=1.49 aux=... ovr=0/1 arm=0/1 roll=1500/1500/1500 ...
```

Próximo passo do diário: o logger de telemetria em PSRAM e a Web UI que
desligou o Wi‑Fi ao armar — e a validação de um CSV de 173 mil amostras a 250 Hz.
