---
title: "Experimento 02 — Tap SBUS no GPIO4, latência e o primeiro MLP INT8"
date: 2027-01-02 11:00:00 -0300
lang: pt
ref: experiment-02-sbus-mlp
permalink: /pt/experimento-02-sbus-mlp/
tags: [sbus, freertos, tinyml, latencia, experimento]
summary: "Soldamos um fio no SBUS, descobrimos que o MSP_RC mente durante o override, medimos latência de bancada e colocamos um MLP INT8 para rodar em shadow mode."
---

O Experimento 01 terminou com uma pergunta incômoda: durante o MSP OVERRIDE, o
`MSP_RC` devolve os canais que o próprio ESP32 injetou, não os sticks brutos do
piloto. Como manter prioridade absoluta ao piloto sem enxergar os sticks?
A resposta veio com um fio soldado no GPIO4.

## O tap SBUS

Soldamos o GPIO4 do ESP32-S3 no sinal SBUS do receiver/FC. O SBUS é serial
**100000 baud, 8E2, invertido**, com frames de 25 bytes (header `0x0F`, 22 bytes
de dados para 16 canais de 11 bits, flags e footer `0x00`).

O primeiro teste deu... zero frames. Diagnóstico: o FC estava alimentado só pelo
USB, com a bateria desconectada — `RX rate: 0`, `RXLOSS`, receiver sem energia.
Conectada a bateria (hélices fora!), os frames apareceram na hora:

```text
sbus=1/6059 inv=1 bytes=151848 sb=1501,1497,1500,1000
```

- ~**112 frames/s** (o receiver fala a ~111–112 Hz).
- Polaridade do tap: **invertida** (`inv=1`), com auto-probe de polaridade
  enquanto não chega nenhum frame.
- O FC usa `map TAER1234`; o SBUS bruto vem em **T,A,E,R** e o firmware converte
  para **R,P,Y,T** internos. Os valores bateram com o `MSP_RC` do FC:
  `roll=1501` ↔ `sb roll=1501`.

## Validação ao vivo durante override

Com o CH9 (AUX5) ligando o MSP OVERRIDE e os sticks em movimento, o heartbeat
mostrou o piloto vindo do SBUS real, e não do eco do `MSP_RC`:

```text
ovr=1 arm=0 roll=1004/1004/1003 ... sb=1004,1488,1909,1968
ovr=1 arm=0 roll=1302/1302/1258 ... sb=1302,1996,1500,1003
```

Também entrou uma trava de segurança: se o SBUS ficar inválido (receiver
desligado, timeout ou failsafe), a correção de IA é zerada antes da arbitragem.
Nada atua sem sticks brutos confiáveis.

**Limitação honesta:** o SBUS entrega um frame a cada ~9 ms. É o suficiente para
o que temos hoje, mas o alvo de <5 ms do PRD só será perseguido de verdade
quando houver um link CRSF/ELRS mais rápido.

## Latência de bancada (medida!)

Colocamos instrumentação de timing no bridge (janela de 1 s no heartbeat):

| Métrica | Média | Máximo |
|---|---|---|
| RTT MSP (request → resposta) | ~2,7 ms | ~3,7 ms |
| Tick do `Task_MSP_Bridge` (alvo 4 ms) | 4,0 ms | ~4,6 ms |

Isso ainda não é a latência fim-a-fim stick → saída do FC, mas já mostra que o
laço de 250 Hz está saudável e que o UART de 230400 baud dá conta — com pouca
margem quando o override está ativo.

## O primeiro MLP INT8 (em shadow mode)

O esqueleto de ML rodava com um stub de saída zero. Agora existe um runtime
**INT8 nativo** (sem TensorFlow ainda):

- janela deslizante de 25 amostras = **100 ms** a 250 Hz;
- **17 features normalizadas**: média/desvio-padrão do gyro XYZ, média/desvio
  do acc XYZ, RMS do gyro e os 4 sticks;
- MLP quantizado **17 → 16 (ReLU) → 4** (`MlModel`), com escalas de quantização
  e clamp de saída;
- modelo default **neutro** (pesos zero) até treinarmos com dados de voo;
- `SHINOBI_AI_ACTUATION_ENABLED = 0`: a inferência roda e é cronometrada, mas
  `shared.ai` continua zero (**shadow mode**);
- tempo de inferência em bancada: **~46–64 µs/ciclo** (alvo <3 ms).

Além disso, o SD card de 16 GB do FC finalmente foi detectado
(`SD-CARD: Ready`), e o conjunto de testes hospedeiros chegou a **10 testes**
(arbitragem, MSP v1/v2, decodificação SBUS, features e MLP quantizado).

## Próximos passos

1. Coletar logs de voo reais (o logger em PSRAM já grava 250 Hz).
2. Treinar/quantizar um modelo com essas 17 features e substituir o modelo
   neutro.
3. Validar a supressão automática ao mover sticks com correção de IA real e
   medir a latência fim-a-fim antes de qualquer voo assistido.
