/*
 * ============================================================================
 * Projeto: SmartLock ESP32 - Trava Eletrônica Inteligente
 * Arquivo: src/modulo_wifi.cpp
 * Descrição: Implementação do módulo Wi-Fi (DHCP + Hostname dinâmico). Gerencia a
 *            conexão inicial, diagnóstico textual de status e reconexão automática
 *            assíncrona sem travar a máquina de estados (FSM).
 * ============================================================================
 */

#include "modulo_wifi.h"
#include <WiFi.h>

// ----------------------------------------------------------------------------
// VARIÁVEIS ESTÁTICAS LOCALIZADAS (Escopo do Módulo)
// ----------------------------------------------------------------------------

// Guarda o instante da última tentativa de reconexão em milissegundos
static unsigned long ultimaTentativaReconexaoMs = 0;

// Intervalo mínimo entre tentativas não-bloqueantes de reconexão (5 segundos)
#define INTERVALO_RECONEXAO_WIFI_MS 5000

// ============================================================================
// FUNÇÃO AUXILIAR: obterTextoStatusWifi
// Traduz o código enum do estado do Wi-Fi para texto legível para diagnóstico.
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
// Realiza a associação inicial à rede sem fio via DHCP e define o Hostname.
// ============================================================================
int wifi_conectar(const WifiConfig *config) {
    // 1. Validação defensiva do ponteiro e do SSID
    if (config == NULL) {
        Serial.println(F("[Wi-Fi] ERRO: Estrutura de configuracao nula (NULL)!"));
        return 0;
    }

    if (strlen(config->ssid) == 0) {
        Serial.println(F("[Wi-Fi] ERRO: O SSID informado esta vazio!"));
        return 0;
    }

    // Atribui nome de host padrão se o campo não tiver sido preenchido
    const char* hostnameAtivo = (strlen(config->hostname) > 0) ? config->hostname : "armario-esp32";

    Serial.println(F("\n=================================================="));
    Serial.println(F("[Wi-Fi] INICIANDO CONEXAO WI-FI (DHCP)"));
    Serial.println(F("=================================================="));
    Serial.print(F("[Wi-Fi] SSID Alvo:        ")); Serial.println(config->ssid);
    Serial.print(F("[Wi-Fi] Tamanho da Senha: ")); Serial.print(strlen(config->password)); Serial.println(F(" caracteres"));
    Serial.print(F("[Wi-Fi] Hostname:         ")); Serial.println(hostnameAtivo);

    // 2. Reset e reconfiguração completa da interface sem fio Station
    WiFi.disconnect(true, true);
    delay(200);
    
    // Define modo Station (cliente Wi-Fi)
    WiFi.mode(WIFI_STA);
    
    // Configura o Hostname do dispositivo na rede antes de associar (exigido pelo servidor DHCP)
    WiFi.setHostname(hostnameAtivo);
    
    // Ativa recurso nativo de reconexão automática do driver da Espressif
    WiFi.setAutoReconnect(true);

    // 3. Solicitação de associação ao Ponto de Acesso
    Serial.print(F("[Wi-Fi] Conectando a '"));
    Serial.print(config->ssid);
    Serial.println(F("'..."));

    // Inicia o processo de negociação com SSID e senha fornecidos
    WiFi.begin(config->ssid, config->password);

    uint8_t tentativas = 0;
    wl_status_t statusAtual = WiFi.status();

    // Aguarda até 15 segundos (30 ciclos x 500ms)
    while (statusAtual != WL_CONNECTED && tentativas < 30) {
        delay(500);
        statusAtual = WiFi.status();
        Serial.print(F("."));
        tentativas++;

        // Exibe diagnóstico do status a cada 5 segundos
        if (tentativas % 10 == 0) {
            Serial.println();
            Serial.print(F("[Wi-Fi] Status atual ("));
            Serial.print(tentativas / 2);
            Serial.print(F("s): "));
            Serial.println(obterTextoStatusWifi(statusAtual));
        }
    }
    Serial.println();

    // 4. Verificação final do estado de conexão
    if (statusAtual != WL_CONNECTED) {
        Serial.println(F("[Wi-Fi] --------------------------------------------------"));
        Serial.println(F("[Wi-Fi] ERRO CRITICO: Falha ao conectar via DHCP!"));
        Serial.print(F("[Wi-Fi] Motivo: "));
        Serial.println(obterTextoStatusWifi(statusAtual));
        Serial.println(F("[Wi-Fi] CHECKLIST DE RESOLUCAO:"));
        Serial.println(F("  1. Frequencia: O ESP32 opera exclusivamente em redes 2.4 GHz."));
        Serial.println(F("  2. Credenciais: Verifique maiusculas e minusculas no SSID e Senha."));
        Serial.println(F("==================================================\n"));
        return 0;
    }

    // Exibe relatório de rede obtido pelo servidor DHCP
    Serial.println(F("=================================================="));
    Serial.println(F("[Wi-Fi] CONEXAO CONCLUIDA COM SUCESSO!"));
    Serial.print(F("[Wi-Fi] Hostname Registrado: ")); Serial.println(hostnameAtivo);
    Serial.print(F("[Wi-Fi] IP Recebido (DHCP):  ")); Serial.println(WiFi.localIP());
    Serial.print(F("[Wi-Fi] Gateway Principal:   ")); Serial.println(WiFi.gatewayIP());
    Serial.print(F("[Wi-Fi] Mascara Sub-rede:    ")); Serial.println(WiFi.subnetMask());
    Serial.print(F("[Wi-Fi] Servidor DNS:        ")); Serial.println(WiFi.dnsIP());
    Serial.print(F("[Wi-Fi] Forca do Sinal:      ")); Serial.print(WiFi.RSSI()); Serial.println(F(" dBm"));
    Serial.println(F("==================================================\n"));

    return 1;
}

// ============================================================================
// FUNÇÃO: wifi_esta_conectado
// Consulta síncrona do estado do adaptador Wi-Fi.
// ============================================================================
bool wifi_esta_conectado(void) {
    // Retorna verdadeiro se a pilha IP do ESP32 estiver associada e com IP
    return (WiFi.status() == WL_CONNECTED);
}

// ============================================================================
// FUNÇÃO: wifi_garantir_conexao
// Monitora a conexão no loop principal de forma não-bloqueante via millis().
// ============================================================================
bool wifi_garantir_conexao(const WifiConfig *config) {
    // Se a conexão já estiver ativa, retorna verdadeiro imediatamente
    if (WiFi.status() == WL_CONNECTED) {
        return true;
    }

    // Captura o tempo atual em milissegundos
    unsigned long agoraMs = millis();

    // Aguarda transcorrer o intervalo mínimo configurado (5s) para não saturar o processador
    if (agoraMs - ultimaTentativaReconexaoMs >= INTERVALO_RECONEXAO_WIFI_MS) {
        // Atualiza a estampa de tempo da tentativa
        ultimaTentativaReconexaoMs = agoraMs;

        Serial.println(F("[Wi-Fi] Queda de rede detectada! Tentando reassociar sem bloquear FSM..."));

        // Se o ponteiro de configuração for válido e contiver SSID, força re-associação
        if (config != NULL && strlen(config->ssid) > 0) {
            WiFi.reconnect();
        }
    }

    // Retorna o estado atual após a verificação não-bloqueante
    return (WiFi.status() == WL_CONNECTED);
}