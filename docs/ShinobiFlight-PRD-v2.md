# PRD: ShinobiFlight — Copiloto TinyML & Assistente Acrobático para FPV Freestyle

**Versão:** 1.2.0  
**Status:** Especificação Técnica para Desenvolvimento  
**Arquitetura:** Híbrida (Controladora de Voo Betaflight + Companion Computer ESP32-S3 N16R8)  
**Público-Alvo:** Pilotos de Drones FPV Freestyle (Classe 5 Polegadas)  

---

## 1. Visão Geral do Produto
O **ShinobiFlight** é um sistema embarcado de inteligência artificial de borda (*Edge AI*) projetado especificamente para **FPV Freestyle**. Em vez de transformar o drone em uma plataforma autônoma rígida (estilo drone de filmagem), o sistema atua como um **"copiloto ninja" invisível**: ele preserva 100% do *feel* analógico/direto do modo Acro do Betaflight, mas intervém em frações de segundo para aprimorar manobras, eliminar imperfeições aerodinâmicas e prevenir colisões críticas em *bandos* e *spots* apertados.

Toda a inferência de Machine Learning roda no coprocessador **ESP32-S3 N16R8**, comunicando-se em alta velocidade com o **Betaflight** via protocolo serial **MSP (MultiWii Serial Protocol)**, deixando o loop crítico de PID da controladora intacto.

---

## 2. Objetivos e Métricas de Sucesso
* **Zero Alteração no "Stick Feel" em Voo Normal:** Quando não estiver atuando ativamente, o sistema não introduz atraso nem altera a curva de resposta (*Rates*) configurada pelo piloto no Betaflight.
* **Latência Ultra-Baixa:** Ciclo completo de leitura da IMU/Sticks + inferência TinyML + injeção MSP inferior a **10 ms** (> 100 Hz).
* **Prioridade Absoluta ao Piloto (Seamless Override):** Qualquer movimento brusco nos sticks do rádio ou desativação da chave AUX devolve o controle puro ao piloto instantaneamente (< 5 ms).
* **Foco em Freestyle Real:** Resolver dores reais de quem voa freestyle — *propwash* em mergulhos (*dives*), *bounce-back* após *snaps* rápidos, recuperação de emergência (*Panic/Save Mode*) e execução limpa de manobras técnicas.
* **Segurança e Recuperação:** Reduzir perda de equipamento com detecção de impacto, localização pós-queda e diagnóstico pré-voo.
* **Valor de Conteúdo:** Facilitar captura e edição de clipes de freestyle com marcação de manobras e controle de câmera.

---

## 3. Funcionalidades "Ninja" para FPV Freestyle (Casos de Uso)

### 3.1. Anti-Propwash Preditivo (Active Turbulence Damping)
* **O Problema:** Em mergulhos verticais (*power loops*, *dives* de prédios) ou curvas fechadas em alta velocidade, o drone atravessa o próprio rastro de ar turbulento, gerando vibração e perda de tração (*propwash*).
* **A Solução Shinobi:** Um modelo TinyML analisa a assinatura de vibração do giroscópio (`MSP_RAW_IMU`) combinada com a queda de *Throttle* e aplica micro-correções preditivas nos canais de controle ou ajusta perfis dinamicamente antes que a oscilação se torne visível na câmera FPV.

### 3.2. Snap-Lock & Zero Bounce-Back
* **O Problema:** Ao encerrar um *flip* ou *roll* muito rápido (ex: 1000°/s), a inércia dos motores causa um pequeno rebote (*bounce-back*) no final da rotação.
* **A Solução Shinobi:** A rede neural aprende a inércia específica do frame/bateria do piloto e injeta um contra-impulso milimétrico no exato milissegundo em que o stick retorna ao centro, travando o horizonte com precisão cirúrgica.
* **Requisito de Intenção:** O sistema deve distinguir *bounce-back* acidental de **rewind/bounce-back intencional** (truque *rewind*). Se o piloto estiver executando um movimento deliberado, a IA não deve cancelar o rebote; detecção por timing/amplitude dos sticks e modelo por perfil de estilo.

### 3.3. "Shinobi Save" (Recuperação Acrobática de Emergência)
* **O Problema:** Perda de orientação após manobras complexas (como *matty flips* ou *inverted yaw spins*) perto do chão.
* **A Solução Shinobi:** Ao acionar um botão momentâneo no rádio (ou detectar queda livre crítica sem comando de stick), o sistema assume o controle por ~300–500 ms, nivela o drone usando a menor rotação possível e aplica um pulso controlado de *Throttle* para salvar o equipamento do impacto, devolvendo o comando imediatamente.

### 3.4. Assistente de Gap & Proximity Shield (Opcional com Sensores ToF/Visão)
* **O Problema:** Voar de costas (*reverse flight*) ou fazer *proximity* em estruturas metálicas/árvores com pontos cegos na lente FPV.
* **A Solução Shinobi:** Sensores laser ToF leves (VL53L1X) ou câmera DVP alimentam um modelo de evasão que cria uma "barreira elástica" suave caso o drone se aproxime rápido demais de um obstáculo traseiro/lateral durante manobras cegas.
* **Floor Guard Opcional (Treino):** Com ToF apontado para baixo, um piso virtual suave pode evitar pancadas no chão durante treino de manobras baixas. Deve ser explicitamente opt-in e aplicado apenas com a chave de override ativa.

### 3.5. Blackbox AI Coach (Análise Pós-Voo e em Tempo Real)
* Gravação sincronizada dos inputs dos sticks do piloto (`MSP_RC`) e resposta do giroscópio (`MSP_RAW_IMU`) na Flash/PSRAM para treinar modelos personalizados adaptados ao estilo de voo e ao peso de cada piloto (ex: com ou sem GoPro montada).
* **Detecção de Eventos:** marcar automaticamente episódios de *propwash*, *overshoot*, *bounce-back*, correções bruscas de stick, má gestão de *throttle*, *crashes* e manobras (flip, roll, power loop, dive, matty flip, rewind).
* **Reconhecimento de Truques & Score:** reconhecer manobras por RC+gyro, comparar tentativas do mesmo truque e gerar resumo da sessão (smoothness, consistência, uso de throttle).
* **Web UI Offline:** ativa apenas com o drone desarmado; replay sincronizado da sessão, resumo do coach, upload de modelos, calibração de deadbands/orientação e exportação de dados.
* **Exportação Compatível:** exportar CSV/blackbox em formato aberto compatível com analisadores existentes (ex: PIDLab/PIDToolBox) e "stick cam" para edição de vídeo.

### 3.6. Câmera, OSD e Conteúdo (Freestyle Creator)
* **Auto-Record por Estado:** iniciar/parar gravação da action cam ao armar/desarmar ou após queda; status de câmera (REC, tempo, bateria) exibido no OSD via `MSP2_SET_TEXT`/Custom Messages (requer Betaflight 2025.12.1+ / MSP API 1.47).
* **Controle Remoto de Câmera:** chaves RC mapeadas para gravar, foto e troca de modo em câmeras suportadas (GoPro/DJI/Insta360), seguindo o padrão de projetos como ShutterBridge/RECon32.
* **Crash Clip & Marcadores:** detectar impacto e salvar marcador de timestamp na blackbox para localizar o trecho no editor; manter telemetria dos últimos segundos ("caixa-preta de impacto").
* **Trick Tagging para Edição:** gerar marcadores/CSV de manobras e melhores momentos da sessão.
* **Conflito de RF (obrigatório tratar):** controle de câmera via BLE/Wi-Fi conflita com o requisito de desligar RF quando armado. O padrão continua sendo RF desligado ao armar; controle remoto de câmera só é permitido com exceção explícita do piloto em configuração (documentando o risco de interferência em ELRS/vídeo), ou via link cabeado/trigger elétrico. Alternativa segura: comando enviado apenas desarmado (ex: preparar gravação antes de armar) e uso de gravação em loop/auto-record da própria câmera.

### 3.7. Crash Sentinel & Localizador Pós-Queda
* **Detecção de Impacto:** detectar assinatura de colisão via IMU (complementando, não substituindo, Collision Detection/auto-disarm do Betaflight 2025.12+).
* **Ações Pós-Queda:** parar gravação, salvar snapshot da blackbox, marcar evento e acionar padrão de LED/buzzer/ESC beacon para localização.
* **Lost-Quad Finder:** quando desarmado, oferecer AP Wi-Fi com indicador RSSI "quente/frio" e exibir última posição GPS se disponível. Consumo de bateria e tempo de ativação configuráveis.

### 3.8. Pre-Arm Audit & Diagnóstico de Hardware
* **Análise de Vibração/FFT:** antes do armamento, analisar ruído do giroscópio para alertar sobre hélice torta, motor/rolamento ruim ou montagem solta.
* **Checklist de Segurança no OSD:** status da IA, modelo ativo, temperatura, latência MSP, tensão e avisos; nunca bloquear o armamento do piloto sem opt-in explícito (quando possível via MSP/override).
* **Saúde de Bateria/ESCS:** usar telemetria MSP disponível para alertar sobre sag excessivo ou temperatura; apenas avisos, sem alterar curva de stick.

### 3.9. Perfis de Voo, Payload e Estilo
* **Perfis por Chave AUX:** alternar perfis pré-carregados (ex: "com GoPro" vs "sem GoPro", bateria 4S/6S, "Juicy/Rewind" vs "Smooth/Cinematic") com modelos, deadbands e limiares próprios.
* **Adaptive Anti-Sag (opt-in):** compensação de afundamento de throttle por bateria fraca apenas como sugestão no OSD ou limite opt-in com clamping/slew-rate; jamais alterar a curva em voo normal.
* **Rewind/Counter-Pulse Assist (P2):** assistência opcional para truques de rewind, somente com override ativo e limitadores de segurança; nunca deve vencer manobra intencional do piloto.

### 3.10. Operação de Bancada
* **Bridge Wi-Fi para Betaflight Configurator:** quando desarmado, permitir configuração do FC via softAP/estação, no estilo Betaflight Bridge.
* **Gestão de Modelos e Calibração:** OTA/upload de modelos `.tflite`, seleção de perfil, wizard de calibração de orientação/deadbands e leitura de logs pela Web UI.

---

## 4. Arquitetura de Hardware e Conexões

### 4.1. Especificação do Setup
* **Frame:** Freestyle 5 polegadas (ex: geometria *True-X* ou *Squished-X*).
* **Flight Controller (FC):** Placa compatível com **Betaflight 2026.12+** (STM32F4/F7/H7) com 1 UART livre e BEC 5V com folga de corrente (>= 1.5A contínuos). Setup validado em bancada: `OMNIBUSF4SD` (STM32F405) com Betaflight 2026.12.2 / MSP API 1.49. Recursos avançados de OSD/câmera exigem **Betaflight 2025.12.1+** (MSP API 1.47 para Custom Messages).
* **Companion Computer:** **ESP32-S3 N16R8** (Dual-core Xtensa LX7 @ 240 MHz, 16 MB Flash, 8 MB Octal PSRAM) montado com fita dupla-face de silicone/TPU para isolamento de vibrações de alta frequência.
* **Link de Rádio:** ExpressLRS (ELRS 2.4GHz ou 915MHz) operando a 250Hz–500Hz.
* **Periféricos Opcionais:** VL53L1X (ToF), câmera DVP, buzzer/LED endereçável, link de controle de action cam (UART dedicada ou RF somente desarmado/opt-in).

### 4.2. Pinout (FC <-> ESP32-S3 N16R8)
| ESP32-S3 N16R8 | Controladora de Voo (Betaflight) | Função |
| :--- | :--- | :--- |
| `5V` / `VIN` | `5V` (BEC) | Alimentação |
| `GND` | `GND` | Referência comum |
| `GPIO 17` (UART1 TX) | `RX` (UART livre) | Envio de comandos `MSP_SET_RAW_RC` e `MSP2_SET_TEXT` |
| `GPIO 18` (UART1 RX) | `TX` (UART livre) | Telemetria alta taxa (`MSP_RAW_IMU`, `MSP_RC`) |

### 4.3. Configuração Obrigatória no Betaflight (CLI 2026.12+)
```text
# Betaflight 2026.12+ usa portas seriais por função (serial legado está depreciado).
# Validado em OMNIBUSF4SD / 2026.12.2: VCP para config, UART1 para SBUS, UART6 para o ESP32.
set msp_1_uart = VCP
set msp_1_baud = 115200
set msp_2_uart = UART6
set msp_2_baud = 230400

# A task SERIAL padrão roda a 100 Hz e limita o MSP a ~100 respostas/s.
# 500 Hz valida ~250 respostas/s de MSP_RAW_IMU + ~250/s de MSP_RC sem perdas no F405.
set serial_update_rate_hz = 500

# Permitir override via MSP nos 4 canais primários (Roll, Pitch, Yaw, Throttle = 15).
# Manter canais AUX livres para ARM, Turtle Mode e chave do ShinobiFlight.
# NUNCA incluir o canal da própria chave AUX de MSP OVERRIDE na máscara.
set msp_override_channels_mask = 15

# Modo MSP OVERRIDE = ID 50 (não 46). Atribuir a um AUX fora da máscara via
# Configurator ou `aux <idx> 50 <auxChannelIndex> <start> <end> 0 0` (confirmar no rádio).
# Configuração aplicada em bancada: AUX5/CH9 (índice 4), switch 2 estados ~987/1500 us:
aux 6 50 4 1300 1600 0 0
# Exemplo de bancada sem receiver: set msp_override_failsafe = ON (nunca em voo).

# Recurso de OSD Custom Messages (Betaflight 2025.12.1+): habilitar/posicionar Custom Message 0/1
save
```

---

## 5. Arquitetura de Software (FreeRTOS Dual-Core)

### 5.1. Divisão de Núcleos no ESP32-S3
* **Core 1 (Tempo Real & Controle — Prioridade Máxima):**
  * `Task_MSP_Bridge`: Loop determinístico a **250 Hz** (ciclo de 4 ms) para leitura de `MSP_RAW_IMU` + `MSP_RC` e envio de `MSP_SET_RAW_RC`.
  * `Task_Stick_Arbitrator`: Monitora continuamente os sticks do piloto. Se o piloto mover qualquer stick além de uma zona morta configurável (ex: > 15% de deflexão) durante uma manobra assistida, o sistema cede prioridade instantaneamente ao piloto.
* **Core 0 (Inferência TinyML & Telemetria):**
  * `Task_TinyML_Inference`: Executa redes neurais leves (MLP / 1D-CNN quantizadas em `INT8`) sobre janelas deslizantes dos últimos 50–100 ms de dados do giroscópio e sticks.
  * `Task_Blackbox_Logger`: Grava logs de voo na memória flash/PSRAM apenas quando armado e disponibiliza download via Wi-Fi AP exclusivamente quando **desarmado**.
  * `Task_Event_Detector`: Detecta manobras/eventos (trick tagging, propwash, bounce-back, crash) e envia Custom Messages/OSD quando aplicável.
* **Serviços de Solo (somente desarmado ou opt-in):** Web UI, bridge Wi-Fi do Betaflight, OTA/modelos, câmera/OSD e localizador.
* **Notas de implementação validadas em bancada (2026.12):**
  * No Betaflight, `MSP_RC` responde na ordem interna R,P,Y,T, mas `MSP_SET_RAW_RC` usa a ordem raw do receiver; com `map TAER1234` o payload deve ser **T,A,E,R**.
  * Enquanto MSP OVERRIDE está ativo, `MSP_RC` devolve os valores sobrescritos dos canais mascarados, não os sticks brutos. Para prioridade absoluta ao piloto é necessário ler o SBUS do receiver em paralelo por uma UART livre do ESP32 (tap) ou fonte raw equivalente; na ausência disso, o firmware mantém os últimos valores do piloto durante o override (somente bancada).
  * A task SERIAL do Betaflight limita o MSP a `serial_update_rate_hz` (padrão 100 Hz); para o bridge de 250 Hz usar 500 Hz.
  * OSD validado no firmware: `MSP2_SET_TEXT` (custom message 0, tipo `7`) envia "SHINOBI OK"/"SHINOBI OVR"; para aparecer no vídeo é preciso habilitar o elemento OSD "Custom Message 0" no Betaflight Configurator. `osd_custom_text_uart` é um recurso separado de UART dedicada e não é usado.
  * TWDT configurado para 30 ms; apenas `Task_MSP_Bridge` e `Task_Stick_Arbitrator` resetam o watchdog. Após reset do ESP32, a frescura de 300 ms do MSP Override no Betaflight controla o retorno aos canais do receiver.
  * Fase 2 (validada): logger em PSRAM de 4 MB grava amostras de 24 B (timestamp, giro, acelerômetro, 4 sticks) a 250 Hz quando armado ou em bancada com override ativo; Web UI em softAP (`ShinobiFlight`, IP 192.168.4.1) com download CSV/sumário/limpeza, desligando Wi‑Fi ao armar. CSV de bancada validado: 173.088 linhas, ~12 min, 250 Hz fora 3 pausas.
  * Fase 3 (esqueleto/runtime): fila de 64 amostras a 250 Hz, janela deslizante de 25 amostras (100 ms), 17 features normalizadas e MLP INT8 nativo 17→16(ReLU)→4 com modelo placeholder neutro em shadow mode (`SHINOBI_AI_ACTUATION_ENABLED=0`, ~46–64 µs/ciclo). Runtime TFLite Micro/ESP-DL e modelo treinado ainda pendentes (`models/README.md`).
  * Tap SBUS validado em bancada: GPIO4 (UART2 RX) lendo SBUS invertido 100000 8E2 (~112 Hz), canais raw T,A,E,R mapeados para R,P,Y,T; durante MSP OVERRIDE os sticks do piloto vêm do SBUS bruto em vez do `MSP_RC` sobrescrito (validado com sticks em movimento).
  * Segurança/latência: IA zerada se SBUS inválido; RTT MSP medido em bancada ~2,7 ms médio/~3,7 ms máx e tick do bridge 4,0 ms médio/~4,6 ms máx; medição fim-a-fim stick→saída ainda pendente.

---

## 6. Requisitos Não-Funcionais e Segurança
* **Isolamento de RF:** O módulo Wi-Fi/Bluetooth do ESP32-S3 deve ser **desligado via software (`esp_wifi_stop()`) assim que o drone for armado (`ARMED`)**, evitando qualquer interferência com receptores ELRS 2.4GHz ou links de vídeo. Exceção única: controle de action cam via RF com opt-in explícito do piloto, nunca ativado por padrão.
* **Slew-Rate & Clamping:** Toda saída gerada pela rede neural deve passar por limitadores de amplitude (`1000`–`2000 µs`) e taxa máxima de variação para impedir comandos erráticos que possam queimar ESCs ou quebrar hélices.
* **Watchdog de Hardware (TWDT):** Reinicialização automática em < 30 ms em caso de trava, revertendo o Betaflight ao controle direto do receptor sem desarmar o quadricóptero no ar.
* **Respeito a Manobras Intencionais:** A IA não pode cancelar *rewind*, *bounce-back* deliberado, flips/rolls comandados ou correções intencionais do piloto; qualquer atuação exige override ativo e, para funções de estilo/treino, opt-in por perfil.
* **Compatibilidade Betaflight:** Não duplicar funcionalidades já nativas (Altitude/Position Hold, Collision Detection, auto-disarm, Turtle/Crash Flip, GPS Rescue). Dependências de versão (MSP API 1.47/OSD Custom Messages, comportamento de `MSP OVERRIDE`) devem ser validadas em campo e degradadas com segurança se ausentes.
* **Privacidade/Alcance de RF:** AP Wi-Fi/localizador e bridge de configuração só com drone desarmado; timeouts e desligamento automático configuráveis.

---

## 7. Estrutura de Diretórios para o Agente OpenCode

```text
shinobiflight/
├── platformio.ini              # Build ESP32-S3 N16R8 (16MB Flash, 8MB OPI PSRAM, -O3)
├── README.md                   # Guia de instalação, CLI Betaflight e calibração
├── betaflight/
│   └── freestyle_msp.cli       # Preset CLI otimizado para baixa latência (230400+ baud)
├── include/
│   ├── config.h                # Pinos, baudrate, deadbands de stick e limites de segurança
│   ├── msp_protocol.h          # Frames binários MSPv1/MSPv2 (RAW_IMU, RC, SET_RAW_RC, SET_TEXT)
│   ├── stick_arbitrator.h      # Lógica de mistura entre input humano e correção da IA
│   ├── ml_engine.h             # Interface TFLite Micro / ESP-DL para modelos 1D-CNN/MLP
│   ├── event_detector.h        # Detecção de manobras/eventos e trick tagging
│   ├── crash_sentinel.h        # Impacto, snapshot, localizador
│   ├── camera_bridge.h         # Controle de action cam e Custom Messages OSD
│   └── web_ui.h                # Web UI offline, bridge Betaflight, modelos/calibração
├── src/
│   ├── main.cpp                # Inicialização FreeRTOS pinned-to-core e desligamento de Wi-Fi
│   ├── msp_driver.cpp          # Driver UART DMA não-bloqueante de alta velocidade
│   ├── stick_arbitrator.cpp    # Fusão suave de comandos e detecção de override humano
│   ├── ml_engine.cpp           # Execução da inferência na PSRAM
│   ├── freestyle_modes.cpp     # Implementação de Snap-Lock, Anti-Propwash e Shinobi Save
│   ├── event_detector.cpp      # Reconhecimento de truques, propwash, crash e marcadores
│   ├── crash_sentinel.cpp      # Pós-queda, LED/buzzer e lost-quad finder
│   ├── camera_bridge.cpp       # Auto-record, OSD Custom Messages e controle de câmera
│   ├── prearm_diagnostics.cpp  # FFT de vibração, checklist e saúde de bateria/ESCs
│   └── web_ui.cpp              # Servidor web local e bridge Wi-Fi do Betaflight
├── models/
│   └── snap_lock_int8.tflite   # Modelo base para amortecimento de bounce-back
└── test/
    └── test_arbitrator.cpp     # Testes unitários garantindo prioridade absoluta ao piloto
```

---

## 8. Roteiro de Desenvolvimento (Milestones para o OpenCode)

### Fase 1: Ponte MSP de Alta Velocidade & Stick Arbitrator (Bancada)
* [ ] Configurar `platformio.ini` para `esp32-s3-devkitc-1` com flags de PSRAM Octal (`qio_opi`).
* [ ] Implementar comunicação UART DMA a `230400` baud lendo `MSP_RAW_IMU` e `MSP_RC` a 250 Hz.
* [ ] Implementar `stick_arbitrator.cpp` garantindo que o movimento dos sticks físicos do piloto sempre sobreponha qualquer ajuste da IA.
* [ ] Implementar canal de saída OSD via `MSP2_SET_TEXT` (Custom Messages) com fallback quando o FC/versão não suportar.
* [ ] **Critério de Aceite:** Validar no Betaflight Configurator (sem hélices) latência < 10 ms e transição instantânea entre controle manual e assistido.

### Fase 2: Coleta de Telemetria Freestyle (Modo Sombra)
* [ ] Rodar o ESP32-S3 em modo passivo durante sessões reais de voo freestyle, registrando janelas de 100 ms de `Gyro X/Y/Z` + `Stick Inputs` antes, durante e depois de *flips*, *rolls* e *dives*.
* [ ] Implementar servidor web local (ativo apenas com drone desarmado) para baixar os datasets de voo.
* [ ] Implementar `event_detector` em modo passivo: detecção de manobras, propwash, bounce-back e crash com marcadores de timestamp.
* [ ] Exportação aberta (CSV/blackbox compatível com analisadores existentes e stick cam).
* [ ] **Critério de Aceite:** log completo de uma sessão baixável pela Web UI e replay/marcadores coerentes com o vídeo.

### Fase 3: Modelos TinyML Freestyle (Snap-Lock & Anti-Propwash)
* [ ] Integrar `tflite-micro` ou `ESP-DL` alocando tensores na PSRAM.
* [ ] Implementar o modo **Shinobi Save** (nivelamento de emergência rápido com pulso de throttle) e o **Snap-Lock** (contra-impulso para zerar *bounce-back*), com detecção de intenção para não cancelar *rewind*.
* [ ] Implementar perfis de estilo/payload selecionáveis por AUX (ex: "com GoPro"/"sem GoPro", Juicy/Smooth).
* [ ] **Critério de Aceite:** Inferência rodando abaixo de 3 ms por ciclo no Core 0 sem afetar a taxa de 250 Hz do Core 1; testes provam prioridade absoluta ao piloto e respeito a manobras intencionais.

### Fase 4: Companion de Campo (Segurança, Câmera e Bancada)
* [ ] Implementar **Crash Sentinel** (snapshot, parada de gravação, LED/buzzer) e **Lost-Quad Finder** desarmado (Wi-Fi RSSI, última posição GPS).
* [ ] Implementar **Camera Bridge** (auto-record, status no OSD, mapeamento de chaves) respeitando o desligamento de RF ao armar / opt-in explícito.
* [ ] Implementar **Pre-Arm Audit** (FFT de vibração e checklist no OSD).
* [ ] Implementar **Web UI** completa (replay/resumo do coach, OTA de modelos, calibração) e **bridge Wi-Fi do Betaflight** somente desarmado.
* [ ] **Critério de Aceite:** impacto em bancada aciona ações pós-queda; status de câmera aparece no OSD em Betaflight compatível; bridge/Web UI desligam ao armar.

### Fase 5: Extensões Experimentais (Opcional)
* [ ] Floor Guard com ToF (opt-in em treino).
* [ ] Rewind/Counter-Pulse Assist opt-in com limitadores.
* [ ] Câmera traseira DVP / overlay para edição.
* [ ] Aplicar somente após Fases 1–4 estáveis em voo real.

---

## 9. Referências Técnicas
* Betaflight 4.5 Release Notes — https://betaflight.com/docs/wiki/release/Betaflight-4-5-Release-Notes
* Betaflight 2025.12 Release Notes (Altitude/Position Hold, Collision Detection, auto-disarm) — https://betaflight.com/docs/wiki/release/Betaflight-2025-12-Release-Notes
* Betaflight 2026.6 Release Notes (GPS Rescue, autopilot em simulação, suporte ESP32) — https://betaflight.com/docs/wiki/release/Betaflight-2026-6-Release-Notes
* Controlling Betaflight from a Companion Computer over MSP — https://betaflight.com/docs/wiki/guides/current/MSP-Companion-Computer-Control
* Betaflight MSP Extensions (inclui `MSP2_SET_TEXT`) — https://betaflight.com/docs/development/API/MSP-Extensions
* ShutterBridge (controle de action cam via ESP32/Betaflight) — https://github.com/YLabs-FPV/ShutterBridge
* RECon32 Setup Guide (OSD Custom Messages, MSP API 1.47, Betaflight 2025.12.1+) — https://unmannedtechshop.co.uk/blogs/knowledge-base/recon32-english-setup-guide-esp32-betaflight
* PIDLab (análise de blackbox para FPV) — https://pidlab.me/about
