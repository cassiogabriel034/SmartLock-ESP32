# 🔒 SmartLock ESP32 - Firmware do Armário Inteligente

Firmware em C++ (Arduino/ESP32) para o controle e automação de um armário inteligente (**Smart Locker**). O sistema opera com uma Máquina de Estados Finitos (FSM) não-bloqueante, realizando comunicação via HTTP REST com a API central, leitura de cartões RFID/NFC, controle de trava solenoide, leitura de sensores de porta e suporte a configuração presencial via Terminal/Bluetooth.

---

## 📌 Repositório Relacionado

Este firmware faz parte de um ecossistema completo e depende do backend em FastAPI para sincronização remota, filas de comandos e gerenciamento via Web Dashboard:

👉 **[SmartLocker-API Backend & Dashboard](https://github.com/lucasmmalheiros/SmartLocker-API)**
👉 **[SmartLocker Dashboard](https://github.com/RodiNeves12/SmartLocker-Dashboard)**

---

## ⚙️ Funcionalidades

* **Controle de Acesso Presencial:** Leitura de cartões RFID/NFC (MFRC522) para validação de acesso física e cadastro local (*Toggle Mode* com TAG Administradora).
* **Comunicação Assíncrona com API:**
* **Heartbeat (15s):** Transmissão periódica de status dos sensores (porta e trava) e estado da FSM.
* **Polling de Comandos (2s):** Consumo da fila assíncrona da API para ações remotas (`ABRIR_PORTA`, `ADICIONAR_TAG`, `REMOVER_TAG`, `LER_NOVA_TAG`).


* **Provisionamento Dinâmico (Setup):** Modo de configuração presencial via Terminal Serial/Bluetooth para definição de Wi-Fi, URL da API e credenciais sem necessidade de recompilar o código.
* **Feedback Visual e Operacional:** Exibição de menus, erros e QR Codes na tela OLED SSD1306 e controle da trava elétrica via relé com monitoramento do sensor fim de curso da porta.
* **Reset de Fábrica Seguro:** Fluxo presencial de restauração com exigência de validação da TAG Master antes da desvinculação da API e limpeza da memória RAM.

---

## 🛠️ Arquitetura de Hardware e Pinagem

| Componente | Periférico / Sinal | GPIO ESP32 |
| --- | --- | --- |
| **Display OLED SSD1306** | I2C SDA | GPIO 21 |
|  | I2C SCL | GPIO 22 |
| **Leitor RFID MFRC522** | SPI SS / SDA | Configurado em `config.h` |
|  | SPI RST | Configurado em `config.h` |
|  | SPI SCK / MISO / MOSI | Padrão SPI HW |
| **Atuador e Sensores** | Relé Trava Solenoide | Pino Relé (`PINO_RELE_TRAVA`) |
|  | Sensor Fim de Curso Porta | Pino Switch (`PINO_FIM_DE_CURSO`) |
| **Botões de Controle** | Botão Azul (Setup / Confirmar) | GPIO 18 |
|  | Botão Verde/Branco (Gerenciar TAGs) | GPIO 15 |
|  | Botão Vermelho (Cancelar / Reset) | GPIO 4 |

---

## 🚀 Fluxo de Configuração e Setup Inicial

Quando o dispositivo não possui dados gravados em memória, ele inicia no modo não-configurado.

1. Pressione o **Botão Azul (GPIO 18)** para entrar no modo de setup presencial.
2. No Terminal Serial (115200 bps) ou aplicativo Bluetooth, envie os comandos em ordem:
```text
SET_WIFI:<SSID>,<SENHA>,<HOSTNAME>
SET_API:<LINK_DA_API>
SET_DASH:<USUARIO_DO_ARMARIO>,<SENHA>
SALVAR_FIM

```


3. Aproxime o cartão que será definido como **TAG Master (Administrador)** no leitor MFRC522.
4. O ESP32 conectará ao Wi-Fi via DHCP e executará o provisionamento automático disparando a rota `POST /esp32/lockers` na API.

---

## 🧪 Simulação no Wokwi

O firmware possui integração com o simulador Wokwi (VS Code / Web):

1. Inicie a simulação do circuito.
2. Pressione o **Botão Azul** no simulador para abrir o parser do terminal.
3. Envie os comandos `SET_WIFI`, `SET_API`, `SET_DASH` e `SALVAR_FIM` pelo monitor serial.
4. Clique no módulo MFRC522 para simular a aproximação de cartões e testar o envio de logs e o consumo de comandos remotos vindos do Swagger UI (`http://<IP_API>:8000/docs`).

---

## 📄 Licença

Projeto desenvolvido para fins educacionais e de demonstração de automação IoT.
