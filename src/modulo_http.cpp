/*
 * ============================================================================
 * Projeto: SmartLock ESP32 - Trava Eletrônica Inteligente
 * Arquivo: src/modulo_http.cpp
 * Descrição: Implementação do cliente HTTP REST para integração do ESP32 com a
 *            Smart Locker API (FastAPI). Responsável pela construção dos payloads
 *            JSON, envio de requisições, tratamento de respostas e headers Bearer.
 * ============================================================================
 */

#include "modulo_http.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include "modulo_memoria.h"
#include "modulo_porta.h"

// Requisições só são feitas no modo Online (a Main controla via http_definir_requisicoes_habilitadas)
static bool requisicoesHabilitadas = false;

// true se a última requisição recebeu qualquer resposta HTTP da API (mesmo que de erro)
static bool apiAcessivel = false;

/**
 * @brief Registra se a API respondeu. Códigos negativos do HTTPClient indicam falha
 *        de conexão/timeout, ou seja, a API não está acessível.
 */
static void registrarRespostaApi(int httpCode) {
    apiAcessivel = (httpCode > 0);
}

void http_definir_requisicoes_habilitadas(bool habilitadas) {
    requisicoesHabilitadas = habilitadas;
}

bool http_api_esta_acessivel(void) {
    return apiAcessivel;
}

// ============================================================================
// FUNÇÃO AUXILIAR: http_obter_mac_address
// Extrai o MAC físico da interface Wi-Fi e formata para C-string Hex de 12 caracteres.
// ============================================================================
void http_obter_mac_address(char *macBuffer) {
    // Valida se o ponteiro de buffer fornecido é válido
    if (macBuffer == NULL) return;

    // Obtém o MAC address bruto da pilha Wi-Fi do ESP32 (ex: "AA:BB:CC:DD:EE:FF")
    String macBruto = WiFi.macAddress();
    
    // Índice de controle para preenchimento do buffer limpo
    uint8_t idx = 0;

    // Percorre cada caractere da string do MAC bruto
    for (size_t i = 0; i < macBruto.length() && idx < 12; i++) {
        char c = macBruto.charAt(i);
        // Ignora os dois-pontos e hífens delimitadores
        if (c != ':' && c != '-') {
            // Converte o caractere hexadecimal para maiúscula
            macBuffer[idx++] = toupper(c);
        }
    }
    
    // Adiciona o caractere nulo terminador no final da C-string
    macBuffer[idx] = '\0';
}

// ============================================================================
// FUNÇÃO: http_registrar_provisionamento
// Executa a requisição POST /esp32/lockers para cadastrar o armário no backend.
// ============================================================================
bool http_registrar_provisionamento(void) {
    if (!requisicoesHabilitadas) return false;
    // Garante que o Wi-Fi esteja ativamente conectado antes de iniciar a chamada HTTP
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println(F("[HTTP] Erro: Wi-Fi desconectado. Falha ao registrar armário."));
        return false;
    }

    // Obtém um ponteiro para a estrutura de configurações armazenada em memória RAM
    const ConfigSistema *cfg = memoria_obter_config();
    // Valida a integridade do ponteiro de configurações
    if (cfg == NULL) return false;

    // Buffer para armazenar o MAC Address formatado
    char macLimpo[13];
    // Formata o MAC Address da interface Wi-Fi sem separadores
    http_obter_mac_address(macLimpo);
    // Armazena o MAC obtido na estrutura global de memória RAM
    memoria_salvar_mac(macLimpo);

    // Buffer para formatar o UID da TAG Master em texto hexadecimal
    char tagMasterHex[21];
    // Converte os bytes da TAG Master para C-string Hexadecimal maiúscula
    formatarUidTexto(&cfg->tagMaster, tagMasterHex);

    // Instancia o objeto cliente HTTP da biblioteca padrão Arduino ESP32
    HTTPClient http;
    
    // Monta a URL completa do endpoint de registro
    char urlCompleta[256];
    snprintf(urlCompleta, sizeof(urlCompleta), "%s/esp32/lockers", cfg->apiLink);

    // Inicia a sessão HTTP conectando na URL montada
    http.begin(urlCompleta);
    http.setConnectTimeout(HTTP_TIMEOUT_MS);
    http.setTimeout(HTTP_TIMEOUT_MS);
    // Define o cabeçalho informando envio de payload no formato JSON
    http.addHeader("Content-Type", "application/json");

    // Instancia o documento JSON estático com capacidade de 512 bytes
    StaticJsonDocument<512> docReq;
    // Preenche o campo do MAC Address
    docReq["mac_address"] = macLimpo;
    
    // Preenche o campo com o nome da máquina/armário configurado no setup
    docReq["nome"] = cfg->dashboard.usuario[0] != '\0' ? cfg->dashboard.usuario : "Armario_01";

    // Preenche a senha de máquina definida pelo usuário
    docReq["senha_maquina"] = cfg->dashboard.senha;

    // Preenche a TAG Master administradora lida durante o setup
    docReq["tag_master"] = tagMasterHex;
    // Sinaliza à API que o armário concluiu o setup inicial via Bluetooth
    docReq["configurado"] = true;

    // Buffer para serializar o documento JSON em string
    char jsonBuffer[512];
    // Serializa o objeto JSON no buffer texto
    serializeJson(docReq, jsonBuffer);

    // Logs de depuração via monitor serial
    Serial.println(F("[HTTP] Enviando POST /esp32/lockers..."));
    Serial.print(F("[HTTP] Payload: "));
    Serial.println(jsonBuffer);

    // Dispara a requisição POST enviando o payload JSON serializado
    int httpCode = http.POST(jsonBuffer);
    registrarRespostaApi(httpCode);

    // Variável indicativa de sucesso da operação
    bool sucesso = false;

    // Analisa o código de resposta HTTP retornado pelo servidor FastAPI
    if (httpCode == HTTP_CODE_CREATED || httpCode == HTTP_CODE_OK) {
        // Captura o corpo textual (payload JSON) retornado pela resposta da API
        String payloadResp = http.getString();
        Serial.print(F("[HTTP] Resposta da API: "));
        Serial.println(payloadResp);

        // Instancia o documento JSON para parsing da resposta
        StaticJsonDocument<512> docResp;
        // Deserializa a string JSON recebida da API
        DeserializationError error = deserializeJson(docResp, payloadResp);

        // Checa se o parsing do JSON correu sem erros
        if (!error) {
            // Extrai a chave "token_esp32" emitida pelo backend
            const char *token = docResp["token_esp32"];
            // Se o token foi fornecido na resposta, salva na memória RAM
            if (token != NULL) {
                memoria_salvar_token_esp32(token);
                Serial.println(F("[HTTP] Provisionamento concluído e token de sessão salvo!"));
                sucesso = true;
            }
        } else {
            Serial.println(F("[HTTP] Erro ao deserializar JSON de resposta do provisionamento."));
        }
    } else {
        // Registra erro em caso de código de status diferente de 200/201
        Serial.print(F("[HTTP] ERRO no provisionamento. Código HTTP: "));
        Serial.println(httpCode);
    }

    // Encerra a conexão e libera os recursos da instância HTTP
    http.end();
    // Retorna o resultado final da operação de registro
    return sucesso;
}

// ============================================================================
// FUNÇÃO: http_enviar_estado_heartbeat
// Executa a requisição POST /esp32/lockers/{mac}/estado para sinal de vida e FSM.
// ============================================================================
bool http_enviar_estado_heartbeat(const char *estadoFsm, bool receberComando) {
    if (!requisicoesHabilitadas) return false;
    // Checa conexão Wi-Fi
    if (WiFi.status() != WL_CONNECTED) return false;

    // Obtém acesso às configurações salvas em memória RAM
    const ConfigSistema *cfg = memoria_obter_config();
    // Valida se a estrutura de configurações está presente
    if (cfg == NULL) return false;

    // Instancia o driver cliente HTTP
    HTTPClient http;

    // Buffer para montagem da URL dinâmica do endpoint
    char urlCompleta[256];
    snprintf(urlCompleta, sizeof(urlCompleta), "%s/esp32/lockers/%s/estado", cfg->apiLink, cfg->macAddress);

    // Inicia a sessão HTTP com a URL do estado
    http.begin(urlCompleta);
    http.setConnectTimeout(HTTP_TIMEOUT_MS);
    http.setTimeout(HTTP_TIMEOUT_MS);
    // Configura o cabeçalho do tipo de conteúdo JSON
    http.addHeader("Content-Type", "application/json");

    // Se o token Bearer do ESP32 já estiver cadastrado, adiciona no cabeçalho Authorization
    if (strlen(cfg->tokenEsp32) > 0) {
        char authHeader[128];
        snprintf(authHeader, sizeof(authHeader), "Bearer %s", cfg->tokenEsp32);
        http.addHeader("Authorization", authHeader);
    }

    // Instancia o documento JSON estático para montagem do payload
    StaticJsonDocument<256> docReq;
    // Informa o endereço MAC do armário
    docReq["mac_address"] = cfg->macAddress;
    // Consulta o sensor fim de curso da porta e atribui ao campo booleano
    docReq["porta_fechada"] = estaPortaFechada();
    // Consulta o estado do relé da trava elétrica
    docReq["trava_aberta"] = obterEstadoTrava();
    // Informa a FSM atual do firmware C++
    docReq["estado_maquina"] = estadoFsm;
    // Campo obrigatório na API (sem ele a rota responde 422 e o estado não é gravado)
    docReq["receber_comando"] = receberComando;

    // Buffer para serialização do JSON
    char jsonBuffer[256];
    // Serializa o JSON no buffer
    serializeJson(docReq, jsonBuffer);

    // Executa a requisição POST com o estado dos sensores
    int httpCode = http.POST(jsonBuffer);
    registrarRespostaApi(httpCode);

    // Valida se a API respondeu com sucesso (HTTP 200 OK)
    bool sucesso = (httpCode == HTTP_CODE_OK);

    if (!sucesso) {
        Serial.print(F("[HTTP] Falha no Heartbeat. Código HTTP: "));
        Serial.println(httpCode);
    }

    // Fecha a conexão HTTP
    http.end();
    // Retorna o resultado do envio de heartbeat
    return sucesso;
}

// ============================================================================
// FUNÇÃO: http_buscar_comando_pendente
// Executa GET /esp32/lockers/{mac}/comandos para verificar tarefas enfileiradas.
// ============================================================================
bool http_buscar_comando_pendente(int *comandoIdSaida, char *tipoComandoSaida, char *tagHexSaida) {
    if (!requisicoesHabilitadas) return false;
    // Checa a conectividade de rede sem fio
    if (WiFi.status() != WL_CONNECTED) return false;

    // Obtém as configurações armazenadas em memória RAM
    const ConfigSistema *cfg = memoria_obter_config();
    // Cancela a operação se a configuração estiver nula
    if (cfg == NULL) return false;

    // Instancia a biblioteca cliente HTTP
    HTTPClient http;

    // Buffer para montagem da URL do endpoint de polling
    char urlCompleta[256];
    snprintf(urlCompleta, sizeof(urlCompleta), "%s/esp32/lockers/%s/comandos", cfg->apiLink, cfg->macAddress);

    // Inicia a comunicação HTTP com o backend
    http.begin(urlCompleta);
    http.setConnectTimeout(HTTP_TIMEOUT_MS);
    http.setTimeout(HTTP_TIMEOUT_MS);

    // Adiciona o cabeçalho Authorization Bearer se o token do ESP32 existir
    if (strlen(cfg->tokenEsp32) > 0) {
        char authHeader[128];
        snprintf(authHeader, sizeof(authHeader), "Bearer %s", cfg->tokenEsp32);
        http.addHeader("Authorization", authHeader);
    }

    // Realiza a requisição HTTP GET para consulta de pendências
    int httpCode = http.GET();
    registrarRespostaApi(httpCode);

    // Flag indicativa de encontro de comando na fila
    bool comandoEncontrado = false;

    // Verifica se a API respondeu 200 OK
    if (httpCode == HTTP_CODE_OK) {
        // Lê a string JSON devolvida pela API
        String payloadResp = http.getString();

        // Se a resposta for uma array JSON não vazia (ex: "[{...}]")
        if (payloadResp.length() > 2 && payloadResp != "[]") {
            // Documento JSON estático para parsing de arrays
            StaticJsonDocument<512> docResp;
            // Efetua a deserialização da lista de comandos
            DeserializationError error = deserializeJson(docResp, payloadResp);

            // Verifica se o parsing do JSON teve êxito
            if (!error && docResp.is<JsonArray>() && docResp.as<JsonArray>().size() > 0) {
                // Extrai o primeiro item da fila de comandos (FIFO)
                JsonObject cmdObj = docResp[0];

                // Extrai o ID numérico único do comando
                if (comandoIdSaida != NULL) {
                    *comandoIdSaida = cmdObj["id"] | 0;
                }

                // Extrai o nome do comando (ex: "ABRIR_PORTA", "ADICIONAR_TAG")
                if (tipoComandoSaida != NULL) {
                    const char *cmd = cmdObj["comando"] | "";
                    strncpy(tipoComandoSaida, cmd, 31);
                    tipoComandoSaida[31] = '\0';
                }

                // Extrai o campo tag_hex associado ao comando, se fornecido
                if (tagHexSaida != NULL) {
                    const char *tagHex = cmdObj["tag_hex"] | "";
                    strncpy(tagHexSaida, tagHex, 31);
                    tagHexSaida[31] = '\0';
                }

                // Marca que uma instrução válida foi recebida da fila
                comandoEncontrado = true;
                Serial.print(F("[HTTP] Comando capturado na fila! ID: "));
                Serial.println(*comandoIdSaida);
            }
        }
    }

    // Encerra os recursos da sessão HTTP
    http.end();
    // Retorna true se um comando foi localizado e processado do JSON
    return comandoEncontrado;
}

// ============================================================================
// FUNÇÃO: http_confirmar_comando_em_execucao
// Executa PATCH /esp32/comandos/{id}/em-execucao para atestar ingestão.
// ============================================================================
bool http_confirmar_comando_em_execucao(int comandoId, const char *tipoComando) {
    if (!requisicoesHabilitadas) return false;
    // Checa estado da rede sem fio
    if (WiFi.status() != WL_CONNECTED) return false;

    // Obtém o ponteiro de configurações da memória RAM
    const ConfigSistema *cfg = memoria_obter_config();
    if (cfg == NULL) return false;

    // Instancia o cliente HTTP
    HTTPClient http;

    // Buffer para URL do endpoint de confirmação em execução
    char urlCompleta[256];
    snprintf(urlCompleta, sizeof(urlCompleta), "%s/esp32/comandos/%d/em-execucao", cfg->apiLink, comandoId);

    // Inicia a conexão na URL
    http.begin(urlCompleta);
    http.setConnectTimeout(HTTP_TIMEOUT_MS);
    http.setTimeout(HTTP_TIMEOUT_MS);
    // Configura o cabeçalho JSON
    http.addHeader("Content-Type", "application/json");

    // Insere o token Bearer no cabeçalho se disponível
    if (strlen(cfg->tokenEsp32) > 0) {
        char authHeader[128];
        snprintf(authHeader, sizeof(authHeader), "Bearer %s", cfg->tokenEsp32);
        http.addHeader("Authorization", authHeader);
    }

    // Monta o payload JSON de confirmação de processamento
    StaticJsonDocument<256> docReq;
    docReq["mac_address"] = cfg->macAddress;
    docReq["comando"] = tipoComando;

    // Buffer para o JSON serializado
    char jsonBuffer[256];
    serializeJson(docReq, jsonBuffer);

    // Envia a requisição PATCH
    int httpCode = http.sendRequest("PATCH", (uint8_t*)jsonBuffer, strlen(jsonBuffer));
    registrarRespostaApi(httpCode);

    // Valida o sucesso do retorno HTTP 200 OK
    bool sucesso = (httpCode == HTTP_CODE_OK);

    // Encerra a chamada HTTP
    http.end();
    return sucesso;
}

// ============================================================================
// FUNÇÃO: http_concluir_comando
// Executa PATCH /esp32/comandos/{id}/concluido para reportar o desfecho.
// ============================================================================
bool http_concluir_comando(int comandoId, const char *tipoComando, bool sucesso, const char *tagHex, const char *mensagemRetorno) {
    if (!requisicoesHabilitadas) return false;
    // Verifica disponibilidade do canal Wi-Fi
    if (WiFi.status() != WL_CONNECTED) return false;

    // Obtém acesso às configurações do dispositivo em memória RAM
    const ConfigSistema *cfg = memoria_obter_config();
    if (cfg == NULL) return false;

    // Instancia o cliente HTTP
    HTTPClient http;

    // Buffer da URL do endpoint de conclusão
    char urlCompleta[256];
    snprintf(urlCompleta, sizeof(urlCompleta), "%s/esp32/comandos/%d/concluido", cfg->apiLink, comandoId);

    // Inicia a comunicação HTTP
    http.begin(urlCompleta);
    http.setConnectTimeout(HTTP_TIMEOUT_MS);
    http.setTimeout(HTTP_TIMEOUT_MS);
    // Define o tipo de conteúdo como JSON
    http.addHeader("Content-Type", "application/json");

    // Adiciona a credencial de sessão Bearer se existente
    if (strlen(cfg->tokenEsp32) > 0) {
        char authHeader[128];
        snprintf(authHeader, sizeof(authHeader), "Bearer %s", cfg->tokenEsp32);
        http.addHeader("Authorization", authHeader);
    }

    // Monta a estrutura do payload JSON com o relatório de hardware
    StaticJsonDocument<512> docReq;
    // Informa o MAC Address do dispositivo
    docReq["mac_address"] = cfg->macAddress;
    // Informa o tipo do comando finalizado
    docReq["comando"] = tipoComando;
    // Informa o status do resultado ("sucesso" ou "falha")
    docReq["status_execucao"] = sucesso ? "sucesso" : "falha";

    // Adiciona o UID da TAG capturada, se houver
    if (tagHex != NULL && strlen(tagHex) > 0) {
        docReq["tag_hex"] = tagHex;
    } else {
        docReq["tag_hex"] = nullptr;
    }

    // Adiciona mensagem descritiva textual do resultado
    if (mensagemRetorno != NULL && strlen(mensagemRetorno) > 0) {
        docReq["mensagem_retorno"] = mensagemRetorno;
    } else {
        docReq["mensagem_retorno"] = sucesso ? "Comando executado com sucesso no hardware." : "Falha na execução do comando no hardware.";
    }

    // Buffer para serializar o payload JSON
    char jsonBuffer[512];
    serializeJson(docReq, jsonBuffer);

    Serial.println(F("[HTTP] Enviando conclusão do comando para a API..."));
    Serial.print(F("[HTTP] Payload Conclusão: "));
    Serial.println(jsonBuffer);

    // Dispara a requisição HTTP no verbo PATCH
    int httpCode = http.sendRequest("PATCH", (uint8_t*)jsonBuffer, strlen(jsonBuffer));
    registrarRespostaApi(httpCode);

    // Valida se a resposta HTTP retornou 200 OK
    bool resultadoOk = (httpCode == HTTP_CODE_OK);

    if (resultadoOk) {
        Serial.println(F("[HTTP] Conclusão do comando confirmada pela API com sucesso!"));
    } else {
        Serial.print(F("[HTTP] Erro ao concluir comando na API. Código HTTP: "));
        Serial.println(httpCode);
    }

    // Desaloca a conexão HTTP
    http.end();
    return resultadoOk;
}

// ============================================================================
// FUNÇÃO: http_enviar_log_presencial
// Executa POST /esp32/logs para registrar eventos de acesso local no backend.
// ============================================================================
bool http_enviar_log_presencial(const char *evento, const char *statusResultado, const char *tagHex) {
    if (!requisicoesHabilitadas) return false;
    // Checa a conectividade de rede sem fio
    if (WiFi.status() != WL_CONNECTED) return false;

    // Obtém acesso às configurações do armário na memória RAM
    const ConfigSistema *cfg = memoria_obter_config();
    if (cfg == NULL) return false;

    // Instancia a classe do cliente HTTP
    HTTPClient http;

    // Monta a URL completa para o endpoint de logs
    char urlCompleta[256];
    snprintf(urlCompleta, sizeof(urlCompleta), "%s/esp32/logs", cfg->apiLink);

    // Inicia a sessão HTTP
    http.begin(urlCompleta);
    http.setConnectTimeout(HTTP_TIMEOUT_MS);
    http.setTimeout(HTTP_TIMEOUT_MS);
    // Configura o cabeçalho de Content-Type como JSON
    http.addHeader("Content-Type", "application/json");

    // Adiciona o token Bearer do ESP32 no cabeçalho se configurado
    if (strlen(cfg->tokenEsp32) > 0) {
        char authHeader[128];
        snprintf(authHeader, sizeof(authHeader), "Bearer %s", cfg->tokenEsp32);
        http.addHeader("Authorization", authHeader);
    }

    // Monta o payload JSON do evento presencial
    StaticJsonDocument<256> docReq;
    // Informa o MAC do equipamento
    docReq["mac_address"] = cfg->macAddress;
    // Chave de evento padronizada (ex: "ACESSO_AUTORIZADO", "ACESSO_NEGADO_TAG_INVALIDA")
    docReq["evento"] = evento;
    // Status do resultado ("sucesso" ou "falha")
    docReq["status"] = statusResultado;

    // Anexa o UID da TAG aproximada no leitor RFID, se houver
    if (tagHex != NULL && strlen(tagHex) > 0) {
        docReq["tag_hex"] = tagHex;
    } else {
        docReq["tag_hex"] = nullptr;
    }

    // Buffer para o JSON serializado
    char jsonBuffer[256];
    serializeJson(docReq, jsonBuffer);

    // Envia o log via requisição HTTP POST
    int httpCode = http.POST(jsonBuffer);
    registrarRespostaApi(httpCode);

    // Considera sucesso códigos HTTP 201 Created ou 200 OK
    bool sucesso = (httpCode == HTTP_CODE_CREATED || httpCode == HTTP_CODE_OK);

    // Encerra a conexão HTTP
    http.end();
    return sucesso;
}

// ============================================================================
// FUNÇÃO: http_sincronizar_inclusao_local_tag
// Executa POST /esp32/lockers/{mac}/tags para cadastrar TAG local no servidor.
// ============================================================================
bool http_sincronizar_inclusao_local_tag(const char *tagHex) {
    if (!requisicoesHabilitadas) return false;
    // Checa conexão Wi-Fi
    if (WiFi.status() != WL_CONNECTED || tagHex == NULL) return false;

    // Obtém configurações de RAM
    const ConfigSistema *cfg = memoria_obter_config();
    if (cfg == NULL) return false;

    // Instancia o driver HTTP
    HTTPClient http;

    // Monta a URL do endpoint de inclusão de TAG
    char urlCompleta[256];
    snprintf(urlCompleta, sizeof(urlCompleta), "%s/esp32/lockers/%s/tags", cfg->apiLink, cfg->macAddress);

    // Conecta na URL
    http.begin(urlCompleta);
    http.setConnectTimeout(HTTP_TIMEOUT_MS);
    http.setTimeout(HTTP_TIMEOUT_MS);
    http.addHeader("Content-Type", "application/json");

    // Adiciona o token Bearer
    if (strlen(cfg->tokenEsp32) > 0) {
        char authHeader[128];
        snprintf(authHeader, sizeof(authHeader), "Bearer %s", cfg->tokenEsp32);
        http.addHeader("Authorization", authHeader);
    }

    // Monta o payload JSON
    StaticJsonDocument<256> docReq;
    docReq["uid_hex"] = tagHex;
    docReq["origem"] = "esp32";

    // Serializa o JSON no buffer
    char jsonBuffer[256];
    serializeJson(docReq, jsonBuffer);

    // Executa a requisição POST
    int httpCode = http.POST(jsonBuffer);
    registrarRespostaApi(httpCode);

    // Valida retornos 201 ou 200
    bool sucesso = (httpCode == HTTP_CODE_CREATED || httpCode == HTTP_CODE_OK);

    // Fecha a conexão HTTP
    http.end();
    return sucesso;
}

// ============================================================================
// FUNÇÃO: http_sincronizar_exclusao_local_tag
// Executa DELETE /esp32/lockers/{mac}/tags/{tag_uid} para remover no servidor.
// ============================================================================
bool http_sincronizar_exclusao_local_tag(const char *tagHex) {
    if (!requisicoesHabilitadas) return false;
    // Checa a conectividade de rede
    if (WiFi.status() != WL_CONNECTED || tagHex == NULL) return false;

    // Obtém acesso à memória RAM
    const ConfigSistema *cfg = memoria_obter_config();
    if (cfg == NULL) return false;

    // Instancia o cliente HTTP
    HTTPClient http;

    // Monta a URL com a TAG no Path Parameter
    char urlCompleta[256];
    snprintf(urlCompleta, sizeof(urlCompleta), "%s/esp32/lockers/%s/tags/%s", cfg->apiLink, cfg->macAddress, tagHex);

    // Inicia a comunicação na URL
    http.begin(urlCompleta);
    http.setConnectTimeout(HTTP_TIMEOUT_MS);
    http.setTimeout(HTTP_TIMEOUT_MS);

    // Insere o token Bearer no cabeçalho
    if (strlen(cfg->tokenEsp32) > 0) {
        char authHeader[128];
        snprintf(authHeader, sizeof(authHeader), "Bearer %s", cfg->tokenEsp32);
        http.addHeader("Authorization", authHeader);
    }

    // Dispara a requisição no verbo DELETE
    int httpCode = http.sendRequest("DELETE");
    registrarRespostaApi(httpCode);

    // Considera sucesso a resposta HTTP 200 OK
    bool sucesso = (httpCode == HTTP_CODE_OK);

    // Encerra os recursos da chamada
    http.end();
    return sucesso;
}

// ============================================================================
// FUNÇÃO: http_enviar_reset_fabrica
// Executa DELETE /esp32/lockers/{mac_address} para desvincular o armário na API.
// ============================================================================
bool http_enviar_reset_fabrica(void) {
    if (!requisicoesHabilitadas) return false;
    // Checa a conexão Wi-Fi
    if (WiFi.status() != WL_CONNECTED) return false;

    // Obtém acesso às configurações salvas em memória RAM
    const ConfigSistema *cfg = memoria_obter_config();
    if (cfg == NULL) return false;

    // Instancia o cliente HTTP
    HTTPClient http;

    // Monta a URL do endpoint de reset na API
    char urlCompleta[256];
    snprintf(urlCompleta, sizeof(urlCompleta), "%s/esp32/lockers/%s", cfg->apiLink, cfg->macAddress);

    // Inicia a sessão HTTP
    http.begin(urlCompleta);
    http.setConnectTimeout(HTTP_TIMEOUT_MS);
    http.setTimeout(HTTP_TIMEOUT_MS);

    // Adiciona o token Bearer no cabeçalho se disponível
    if (strlen(cfg->tokenEsp32) > 0) {
        char authHeader[128];
        snprintf(authHeader, sizeof(authHeader), "Bearer %s", cfg->tokenEsp32);
        http.addHeader("Authorization", authHeader);
    }

    // Envia a requisição no verbo DELETE
    int httpCode = http.sendRequest("DELETE");
    registrarRespostaApi(httpCode);

    // Valida a resposta: 200 OK, ou 404 (a API já não tem este armário ativo,
    // então o reset local também pode prosseguir)
    bool sucesso = (httpCode == HTTP_CODE_OK || httpCode == HTTP_CODE_NOT_FOUND);

    if (sucesso) {
        Serial.println(F("[HTTP] Reset de fábrica confirmado no backend central!"));
    }

    // Fecha a conexão HTTP
    http.end();
    return sucesso;
}

// ============================================================================
// FUNÇÃO: http_verificar_saude
// Executa GET /health (Diagnóstico & Saúde) para descobrir se a API está online.
// ============================================================================
bool http_verificar_saude(void) {
    if (WiFi.status() != WL_CONNECTED) {
        apiAcessivel = false;
        return false;
    }

    const ConfigSistema *cfg = memoria_obter_config();
    if (cfg == NULL || cfg->apiLink[0] == '\0') return false;

    HTTPClient http;
    char urlCompleta[256];
    snprintf(urlCompleta, sizeof(urlCompleta), "%s/health", cfg->apiLink);

    http.begin(urlCompleta);
    http.setConnectTimeout(HTTP_TIMEOUT_MS);
    http.setTimeout(HTTP_TIMEOUT_MS);
    int httpCode = http.GET();
    http.end();

    // Só considera a API online com 200 (outro servidor no mesmo endereço não conta)
    bool online = (httpCode == HTTP_CODE_OK);
    apiAcessivel = online;

    Serial.print(F("[HTTP] GET /health -> "));
    Serial.println(httpCode);
    return online;
}
