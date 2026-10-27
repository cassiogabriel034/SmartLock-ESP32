/*
 * ============================================================================
 * Projeto: SmartLock ESP32 - Trava Eletrônica Inteligente
 * Arquivo: src/modulo_terminal.cpp
 * Descrição: Implementação do módulo de teste via Terminal Serial (Wokwi VS Code).
 *            Exibe o eco dos dados digitados e executa o parser dos comandos de setup:
 *            - SET_WIFI:<SSID>,<SENHA>,<HOSTNAME>
 *            - SET_API:<LINK_DA_API>
 *            - SET_DASH:<USUARIO>,<SENHA>
 *            - SALVAR_FIM
 * ============================================================================
 */

#include "modulo_terminal.h"

// Flag interna para controle de estado da interface de terminal
static bool terminalInicializado = false;

// ============================================================================
// FUNÇÃO: bt_inicializar
// Ativa o modo de escuta do Terminal Serial e exibe instruções no console.
// ============================================================================
int bt_inicializar(const char* nomeDispositivo) {
    terminalInicializado = true;

    Serial.println(F("\n=================================================="));
    Serial.println(F("[TERMINAL] MODO DE CONFIGURACAO VIA TERMINAL ATIVO"));
    Serial.println(F("[TERMINAL] Digite os comandos de setup no Terminal Serial:"));
    Serial.println(F("  1. SET_WIFI:<SSID>,<SENHA>,<HOSTNAME>"));
    Serial.println(F("  2. SET_API:<LINK_DA_API>"));
    Serial.println(F("  3. SET_DASH:<USUARIO>,<SENHA>"));
    Serial.println(F("  4. SALVAR_FIM"));
    Serial.println(F("==================================================\n"));

    return 1;
}

// ============================================================================
// FUNÇÃO: bt_verificar_conexao
// Retorna se o terminal está ativo para escuta.
// ============================================================================
int bt_verificar_conexao(void) {
    return terminalInicializado ? 1 : 0;
}

// ============================================================================
// FUNÇÃO: bt_ler_entradas
// Monitora a porta Serial, exibe o eco do texto digitado e atualiza a struct ConfigSistema.
// ============================================================================
int bt_ler_entradas(ConfigSistema *configs) {
    // Validação defensiva: verifica inicialização, presença de dados no buffer e ponteiro
    if (!terminalInicializado || !Serial.available() || configs == NULL) {
        return 0; // Nenhum dado pendente
    }

    // Lê o texto enviado pelo terminal até a quebra de linha '\n'
    String comando = Serial.readStringUntil('\n');
    comando.trim(); // Remove caracteres invisíveis ('\r' ou espaços nas extremidades)

    if (comando.length() == 0) {
        return 0;
    }

    // Exibe o eco da mensagem recebida para facilitar o acompanhamento visual no Wokwi
    Serial.print(F("[TERMINAL RECV] > "));
    Serial.println(comando);

    // ------------------------------------------------------------------------
    // COMANDO 1: Configuração do Wi-Fi Local (SSID, Senha, Hostname)
    // Formato: SET_WIFI:MinhaRede,Senha123,armario-esp32
    // ------------------------------------------------------------------------
    if (comando.startsWith("SET_WIFI:")) {
        String payload = comando.substring(9);
        int pos1 = payload.indexOf(',');
        int pos2 = payload.lastIndexOf(',');

        // Valida se existem exatamente duas vírgulas delimitadoras
        if (pos1 != -1 && pos2 != -1 && pos1 != pos2) {
            String ssid     = payload.substring(0, pos1);
            String pass     = payload.substring(pos1 + 1, pos2);
            String hostname = payload.substring(pos2 + 1);

            // Copia de forma segura para os buffers de char da struct (sem estouro)
            strncpy(configs->wifi.ssid, ssid.c_str(), sizeof(configs->wifi.ssid) - 1);
            configs->wifi.ssid[sizeof(configs->wifi.ssid) - 1] = '\0';

            strncpy(configs->wifi.password, pass.c_str(), sizeof(configs->wifi.password) - 1);
            configs->wifi.password[sizeof(configs->wifi.password) - 1] = '\0';

            strncpy(configs->wifi.hostname, hostname.c_str(), sizeof(configs->wifi.hostname) - 1);
            configs->wifi.hostname[sizeof(configs->wifi.hostname) - 1] = '\0';

            Serial.println(F("[TERMINAL] OK: Parametros de Wi-Fi atualizados com sucesso!"));
            return 1;
        } else {
            Serial.println(F("[TERMINAL] ERRO: Formato invalido para SET_WIFI. Use: SET_WIFI:SSID,SENHA,HOSTNAME"));
            return -1;
        }
    }

    // ------------------------------------------------------------------------
    // COMANDO 2: Configuração da URL da API Central
    // Formato: SET_API:http://192.168.1.100:8000
    // ------------------------------------------------------------------------
    if (comando.startsWith("SET_API:")) {
        String api = comando.substring(8);

        strncpy(configs->apiLink, api.c_str(), sizeof(configs->apiLink) - 1);
        configs->apiLink[sizeof(configs->apiLink) - 1] = '\0';

        Serial.println(F("[TERMINAL] OK: URL da API centralizada atualizada com sucesso!"));
        return 1;
    }

    // ------------------------------------------------------------------------
    // COMANDO 3: Credenciais do Dashboard (Usuário e Senha)
    // Formato: SET_DASH:admin,senha123
    // ------------------------------------------------------------------------
    if (comando.startsWith("SET_DASH:")) {
        String payload = comando.substring(9);
        int pos = payload.indexOf(',');

        if (pos != -1) {
            String usr = payload.substring(0, pos);
            String pwd = payload.substring(pos + 1);

            strncpy(configs->dashboard.usuario, usr.c_str(), sizeof(configs->dashboard.usuario) - 1);
            configs->dashboard.usuario[sizeof(configs->dashboard.usuario) - 1] = '\0';

            strncpy(configs->dashboard.senha, pwd.c_str(), sizeof(configs->dashboard.senha) - 1);
            configs->dashboard.senha[sizeof(configs->dashboard.senha) - 1] = '\0';

            Serial.println(F("[TERMINAL] OK: Credenciais do Dashboard atualizadas com sucesso!"));
            return 1;
        } else {
            Serial.println(F("[TERMINAL] ERRO: Formato invalido para SET_DASH. Use: SET_DASH:USUARIO,SENHA"));
            return -1;
        }
    }

    // ------------------------------------------------------------------------
    // COMANDO 4: Encerramento do Setup Inicial
    // Formato: SALVAR_FIM
    // ------------------------------------------------------------------------
    if (comando == "SALVAR_FIM") {
        configs->configurado = true;
        Serial.println(F("[TERMINAL] OK: Configuracao finalizada via Terminal Serial!"));
        return 2; // Retorna código '2' para sinalizar a conclusão da etapa de setup na FSM
    }

    // Resposta para comandos não reconhecidos
    Serial.println(F("[TERMINAL] ERRO: Comando nao reconhecido pelo parser."));
    return -1;
}

// ============================================================================
// FUNÇÃO: bt_desligar
// Encerra a escuta de comandos via Terminal Serial.
// ============================================================================
int bt_desligar(void) {
    terminalInicializado = false;
    Serial.println(F("[TERMINAL] Modo de configuracao via Terminal encerrado."));
    return 1;
}