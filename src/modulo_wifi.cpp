// ============================================================================
// MÓDULO WI-FI - IMPLEMENTAÇÃO (DHCP + HOSTNAME DINÂMICO)
// ============================================================================
// Conecta a redes Wi-Fi 2.4 GHz utilizando DHCP automático e registra o
// Hostname personalizado informado pelo usuário na tabela do roteador.

#include "modulo_wifi.h"
#include <WiFi.h>

// ============================================================================
// FUNÇÃO AUXILIAR: obterTextoStatusWifi
// Traduz o código numérico de status do Wi-Fi para texto legível de debug.
// ============================================================================
static const char* obterTextoStatusWifi(wl_status_t status) {
    switch (status) {
        case WL_IDLE_STATUS:     return "WL_IDLE_STATUS (Em espera)";
        case WL_NO_SSID_AVAIL:   return "WL_NO_SSID_AVAIL (SSID nao encontrado / Fora de alcance)";
        case WL_SCAN_COMPLETED:  return "WL_SCAN_COMPLETED (Varredura concluida)";
        case WL_CONNECTED:       return "WL_CONNECTED (Conectado)";
        case WL_CONNECT_FAILED:  return "WL_CONNECT_FAILED (Falha na conexao - Senha incorreta?)";
        case WL_CONNECTION_LOST: return "WL_CONNECTION_LOST (Conexao perdida)";
        case WL_DISCONNECTED:    return "WL_DISCONNECTED (Desconectado / Aguardando IP)";
        default:                 return "DESCONHECIDO";
    }
}

// ============================================================================
// FUNÇÃO: wifi_conectar
// Gerencia a conexão Wi-Fi via DHCP definindo o Hostname antes de associar.
// ============================================================================
int wifi_conectar(const WifiConfig *config) {
    // 1. Validação de ponteiro e campos obrigatórios
    if (config == NULL) {
        Serial.println(F("[Wi-Fi] ERRO: Estrutura de configuracao nula (NULL)!"));
        return 0;
    }

    if (strlen(config->ssid) == 0) {
        Serial.println(F("[Wi-Fi] ERRO: O SSID informado esta vazio!"));
        return 0;
    }

    // Definir nome padrão se o hostname veio vazio na estrutura
    const char* hostnameAtivo = (strlen(config->hostname) > 0) ? config->hostname : "armario-esp32";

    Serial.println(F("\n=================================================="));
    Serial.println(F("[Wi-Fi] INICIANDO CONEXAO WI-FI (DHCP)"));
    Serial.println(F("=================================================="));
    Serial.print(F("[Wi-Fi] SSID Alvo:        ")); Serial.println(config->ssid);
    Serial.print(F("[Wi-Fi] Tamanho da Senha: ")); Serial.print(strlen(config->password)); Serial.println(F(" caracteres"));
    Serial.print(F("[Wi-Fi] Hostname:         ")); Serial.println(hostnameAtivo);

    // 2. Reset da interface sem fio
    WiFi.disconnect(true, true);
    delay(200);
    
    WiFi.mode(WIFI_STA);
    WiFi.setHostname(hostnameAtivo); // O hostname precisa ser definido ANTES do begin() para o DHCP negociar
    WiFi.setAutoReconnect(true);

    // 3. Início do processo de associação
    Serial.print(F("[Wi-Fi] Conectando a '"));
    Serial.print(config->ssid);
    Serial.println(F("'..."));

    WiFi.begin(config->ssid, config->password);

    uint8_t tentativas = 0;
    wl_status_t statusAtual = WiFi.status();

    // Aguarda até 15 segundos (30 tentativas x 500ms)
    while (statusAtual != WL_CONNECTED && tentativas < 30) {
        delay(500);
        statusAtual = WiFi.status();
        Serial.print(F("."));
        tentativas++;

        if (tentativas % 10 == 0) {
            Serial.println();
            Serial.print(F("[Wi-Fi] Status atual ("));
            Serial.print(tentativas / 2);
            Serial.print(F("s): "));
            Serial.println(obterTextoStatusWifi(statusAtual));
        }
    }
    Serial.println();

    // 4. Verificação do resultado
    if (statusAtual != WL_CONNECTED) {
        Serial.println(F("[Wi-Fi] --------------------------------------------------"));
        Serial.println(F("[Wi-Fi] ERRO CRITICO: Falha ao conectar via DHCP!"));
        Serial.print(F("[Wi-Fi] Motivo: "));
        Serial.println(obterTextoStatusWifi(statusAtual));
        Serial.println(F("[Wi-Fi] CHECKLIST:"));
        Serial.println(F("  1. Frequência: O ESP32 funciona APENAS em redes 2.4 GHz."));
        Serial.println(F("  2. Credenciais: Verifique maiúsculas e minúsculas no SSID/Senha."));
        Serial.println(F("==================================================\n"));
        return 0;
    }

    // Conexão estabelecida com sucesso
    Serial.println(F("=================================================="));
    Serial.println(F("[Wi-Fi] CONEXAO CONCLUIDA COM SUCESSO!"));
    Serial.print(F("[Wi-Fi] Hostname Registrado: ")); Serial.println(hostnameAtivo);
    Serial.print(F("[Wi-Fi] IP Recebido (DHCP):  ")); Serial.println(WiFi.localIP());
    Serial.print(F("[Wi-Fi] Gateway Principal:   ")); Serial.println(WiFi.gatewayIP());
    Serial.print(F("[Wi-Fi] Máscara Sub-rede:    ")); Serial.println(WiFi.subnetMask());
    Serial.print(F("[Wi-Fi] Servidor DNS:        ")); Serial.println(WiFi.dnsIP());
    Serial.print(F("[Wi-Fi] Força do Sinal:      ")); Serial.print(WiFi.RSSI()); Serial.println(F(" dBm"));
    Serial.println(F("==================================================\n"));

    return 1;
}

// ============================================================================
// FUNÇÃO: wifi_esta_conectado
// Retorna o estado atual da conexão sem fio.
// ============================================================================
bool wifi_esta_conectado(void) {
    return (WiFi.status() == WL_CONNECTED);
}