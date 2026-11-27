# 🔒 SmartLock ESP32 - Firmware do Armário Inteligente

Firmware em C++ (Arduino/ESP32) para o controle e automação de um armário inteligente (**Smart Locker**). O sistema opera com uma Máquina de Estados Finitos (FSM) não-bloqueante, alternando automaticamente entre os modos **Offline**, **Semi-online** e **Online**, com suporte a leitura de cartões RFID/NFC, controle de trava solenoide, sensores de porta, sincronização de pendências e configuração presencial via Terminal/Bluetooth.

---

## 📌 Repositórios Relacionados

Este firmware faz parte de um ecossistema completo integrado ao backend em FastAPI e ao painel Web:

👉 **[SmartLocker-API Backend](https://github.com/lucasmmalheiros/SmartLocker-API)**

👉 **[SmartLocker Dashboard](https://github.com/RodiNeves12/SmartLocker-Dashboard)**

---

## 🌐 Modos de Funcionamento

O firmware monitora continuamente o Wi-Fi e a saúde da API (`GET /health` a cada 10s, com timeout de 1,5s) para operar em três modos sem travar a operação local:

| Modo | Condição | Recursos Disponíveis | Restrições |
| :--- | :--- | :--- | :--- |
| **Offline** | Sem conexão Wi-Fi | Setup inicial (Botão Azul, se não configurado), cadastro/remoção local de TAGs (Botão Verde/Branco) e abertura presencial por TAG válida. | Sem requisições HTTP e sem Reset de Fábrica (Botão Vermelho). |
| **Semi-online** | Wi-Fi conectado, API inacessível | Mesmos recursos locais do modo Offline + verificação periódica de saúde da API (`GET /health`). | Requisições HTTP da operação normal suspensas e Reset de Fábrica bloqueado. |
| **Online** | Wi-Fi conectado e API respondendo (`200 OK`) | Operação completa: Heartbeat (15s), Polling de comandos (2s), envio de logs presenciais, Reset de Fábrica (Botão Vermelho) e sincronização automática de pendências. | Nenhuma restrição. |

---

## ⚙️ Funcionalidades

* **Controle de Acesso Presencial:** Leitura de cartões RFID/NFC (MFRC522) para validação física de acesso e gerenciamento local (*Toggle Mode* com TAG Administradora).
* **Fila de Sincronização Offline:** Inclusões e exclusões de TAGs realizadas nos modos **Offline** ou **Semi-online** são enfileiradas localmente (operações opostas na mesma TAG se anulam) e enviadas automaticamente à API (`POST` / `DELETE`) assim que o armário retorna ao modo **Online**.
* **Comunicação Assíncrona com API (Modo Online):**
  * **Heartbeat (15s e transições):** Transmissão periódica e imediata de status dos sensores (porta e trava) e estado da FSM.
  * **Polling de Comandos (2s):** Consumo da fila assíncrona da API para ações remotas (`ABRIR_PORTA`, `ADICIONAR_TAG`, `REMOVER_TAG`, `LER_NOVA_TAG`).
* **Provisionamento Dinâmico e Protegido:** Setup presencial via Terminal Serial/Bluetooth. Caso o armário já esteja configurado, novas tentativas pelo Botão Azul são bloqueadas (`Ja Config. / Use Reset`). Se o setup for concluído sem API disponível, o provisionamento (`POST /esp32/lockers`) ocorre automaticamente quando ficar **Online**.
* **Persistência Configurável:** Suporte a armazenamento em RAM ou memória Flash NVS (`Preferences`), controlável pela macro `USAR_PERSISTENCIA_NVS` em `src/modulo_memoria.cpp`.
* **Segurança da Trava Solenoide:** Acionamento via relé com desligamento automático na abertura do fim de curso ou após timeout de segurança (`10s`).
* **Reset de Fábrica Seguro:** Fluxo presencial disponível apenas no modo **Online**, exigindo validação da TAG Master e confirmação da API antes de limpar a memória local.

---

## 🛠️ Arquitetura de Hardware e Pinagem (`include/config.h`)

| Componente | Periférico / Sinal | GPIO ESP32 |
| :--- | :--- | :--- |
| **Display OLED SSD1306** | I2C SDA (`PINO_OLED_SDA`) | GPIO 16 |
|  | I2C SCL (`PINO_OLED_SCL`) | GPIO 17 |
| **Leitor RFID MFRC522** | SPI SS / SDA (`PINO_RFID_SDA`) | GPIO 26 |
|  | SPI SCK (`PINO_RFID_SCK`) | GPIO 27 |
|  | SPI MOSI (`PINO_RFID_MOSI`) | GPIO 14 |
|  | SPI MISO (`PINO_RFID_MISO`) | GPIO 12 |
|  | SPI RST (`PINO_RFID_RST`) | GPIO 13 |
| **Atuador e Sensores** | Relé Trava Solenoide (`PINO_RELE_TRAVA`) | GPIO 5 (Active-LOW) |
|  | Sensor Fim de Curso Porta (`PINO_FIM_DE_CURSO`) | GPIO 25 (`INPUT_PULLUP`) |
| **Botões de Controle** | Botão Azul — Setup / Confirmar (`PINO_BOTAO_AZUL`) | GPIO 18 |
|  | Botão Verde/Branco — Gerenciar TAGs (`PINO_BOTAO_VERDE`) | GPIO 15 |
|  | Botão Vermelho — Cancelar / Reset (`PINO_BOTAO_VERMELHO`) | GPIO 4 |

---

## 🚀 Fluxo de Configuração e Setup Inicial

Quando o dispositivo inicia sem configuração ativa, o display exibe `Nao Config / Btn. Azul`.

1. Pressione o **Botão Azul (GPIO 18)** para entrar no modo de setup presencial.
2. No Terminal Serial (`115200 bps`) ou aplicativo Bluetooth, envie os comandos na ordem:
   ```text
   SET_WIFI:<SSID>,<SENHA>,<HOSTNAME>
   SET_API:<LINK_DA_API>
   SET_DASH:<USUARIO_DO_ARMARIO>,<SENHA>
   SALVAR_FIM
    ```

3. Aproxime o cartão que será definido como **TAG Master (Administrador)** no leitor MFRC522.
4. O ESP32 conectará ao Wi-Fi via DHCP e verificará a API:
* Se a API estiver acessível (**Modo Online**), executa o provisionamento imediato (`POST /esp32/lockers`).
* Se estiver sem Wi-Fi (**Offline**) ou sem resposta da API (**Semi-online**), salva as configurações localmente e realiza o registro automaticamente assim que entrar no modo **Online**.



---

## 🧪 Simulação no Wokwi

O firmware possui integração com o simulador Wokwi (VS Code / Web):

1. Inicie a simulação do circuito.
2. Pressione o **Botão Azul** no simulador para abrir o parser do terminal.
3. Envie os comandos `SET_WIFI`, `SET_API`, `SET_DASH` e `SALVAR_FIM` pelo monitor serial.
4. Clique no módulo MFRC522 para simular a aproximação de cartões e testar o funcionamento nos modos **Offline**, **Semi-online** e **Online**, além do envio de logs e consumo de comandos remotos vindos da API (`http://<IP_API>:8000/docs`).

---

## 📄 Licença

Projeto desenvolvido para fins educacionais e de demonstração de automação IoT.