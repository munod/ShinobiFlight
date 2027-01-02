# Modelos TinyML

Esta pasta guardará os modelos treinados/quantizados do ShinobiFlight.

## Estado atual

- O modelo em uso é o **placeholder neutro** `kDefaultMlModel` em `src/ml_model.cpp`: MLP INT8 `17 → 16 (ReLU) → 4`, com todos os pesos/biases zerados (correção zero).
- O runtime de inferência é nativo (`MlEngine` em `include/ml_engine.h` / `src/ml_engine.cpp`) e roda na `Task_TinyML_Inference` no Core 0 (~46–64 µs em bancada para o modelo zero, bem abaixo do alvo de 3 ms).
- A atuação da IA está travada em **shadow mode** por `SHINOBI_AI_ACTUATION_ENABLED = 0` em `include/config.h`: a inferência roda e é cronometrada, mas `shared.ai` permanece zero. Só habilitar depois de treinar/validar um modelo e repetir os testes de prioridade ao piloto/latência.

## Formato do modelo nativo

`MlModel` (`include/ml_model.h`):

- `w1[16][17]` e `b1[16]` — camada de entrada → oculta (ReLU);
- `w2[4][16]` e `b2[4]` — oculta → saída (roll, pitch, yaw, throttle em µs);
- `weightScale`, `inputScale/inputZeroPoint`, `hiddenScale/hiddenZeroPoint`, `outputScale` — parâmetros de quantização.

Features de entrada (`MlEngine::extractFeatures`, 17 valores normalizados):

1. média do gyro X/Y/Z /256
2. desvio-padrão do gyro X/Y/Z /256
3. média do acc X/Y/Z /2048
4. desvio-padrão do acc X/Y/Z /512
5. RMS do gyro /256
6. sticks normalizados R, P, Y, T

## Pendências

- Coletar sessões reais (CSV do logger PSRAM) rotuladas/adequadas e treinar um modelo INT8 (ex.: anti-propwash / Snap-Lock).
- Adicionar pipeline de treino/quantização gerando os pesos para `kDefaultMlModel` (ou carregamento de `.tflite` com TFLite Micro/ESP-DL).
- Validar em bancada e só então avaliar atuação real (com o tap SBUS e limites de segurança ativos).
- Arquivos grandes de dados de treino não devem ser commitados no repositório.
