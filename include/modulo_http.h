/*
 * ============================================================================
 * Projeto: SmartLock ESP32 - Trava Eletrônica Inteligente
 * Arquivo: include/modulo_http.h
 * Descrição: Interface do cliente HTTP REST para integração do ESP32 com a
 *            Smart Locker API (FastAPI). Gerencia provisionamento, heartbeat,
 *            polling de comandos, confirmações, registros de acessos e reset.
 * ============================================================================
 */

#ifndef MODULO_HTTP_H
#define MODULO_HTTP_H

#include <Arduino.h>
#include "config.h"
#include "config_structs.h"
#include "modulo_nfc.h"

/**
 * @brief Obtém e formata o MAC Address da interface Wi-Fi do ESP32 sem separadores (12 chars Hex).
 * @param macBuffer Buffer char onde o MAC Address limpo será gravado (mínimo 13 bytes).
 */
void http_obter_mac_address(char *macBuffer);

/**
 * @brief Executa o provisionamento inicial do armário na API (POST /esp32/lockers).
 *        Envia MAC, nome, senha da máquina e Tag Master, armazenando o token_esp32 retornado.
 * @return true se o registro/autenticação no backend for bem-sucedido, false caso contrário.
 */
bool http_registrar_provisionamento(void);

/**
 * @brief Atualiza o estado físico dos sensores (porta e trava) e da FSM na API (POST /esp32/lockers/{mac}/estado).
 *        Atua também como sinal de vida (Heartbeat) da máquina.
 * @param estadoFsm C-string identificando o estado atual da FSM C++ (ex: "ESTADO_PADRAO").
 * @return true em caso de resposta HTTP 200 OK da API, false caso contrário.
 */
bool http_enviar_estado_heartbeat(const char *estadoFsm, bool receberComando);

/**
 * @brief Consulta a fila de comandos pendentes na API (GET /esp32/lockers/{mac}/comandos).
 *        Caso haja comando enfileirado, ele vem marcado como "Em Execução".
 * @param comandoIdSaida Ponteiro para armazenar o ID numérico do comando recebido.
 * @param tipoComandoSaida Buffer para armazenar o nome do comando ("ADICIONAR_TAG", "REMOVER_TAG", "LER_NOVA_TAG", "ABRIR_PORTA").
 * @param tagHexSaida Buffer para armazenar o UID da TAG associada, se houver.
 * @return true se um comando válido foi capturado na fila, false se a fila estiver vazia ou houver erro.
 */
bool http_buscar_comando_pendente(int *comandoIdSaida, char *tipoComandoSaida, char *tagHexSaida);

/**
 * @brief Confirma a recepção do comando no estado "Em Execução" (PATCH /esp32/comandos/{id}/em-execucao).
 * @param comandoId ID do comando retornado no polling.
 * @param tipoComando Tipo do comando ("ABRIR_PORTA", "LER_NOVA_TAG", etc).
 * @return true em caso de sucesso da confirmação HTTP.
 */
bool http_confirmar_comando_em_execucao(int comandoId, const char *tipoComando);

/**
 * @brief Reporta o encerramento e o resultado de hardware de um comando (PATCH /esp32/comandos/{id}/concluido).
 * @param comandoId ID do comando finalizado.
 * @param tipoComando Tipo do comando concluído.
 * @param sucesso true se executado com êxito pelo hardware, false se falhou.
 * @param tagHex C-string com o UID capturado (obrigatório para LER_NOVA_TAG com sucesso, ou NULL).
 * @param mensagemRetorno Mensagem textual descritiva da execução.
 * @return true em caso de aceite da API.
 */
bool http_concluir_comando(int comandoId, const char *tipoComando, bool sucesso, const char *tagHex, const char *mensagemRetorno);

/**
 * @brief Envia um log de acesso/evento presencial gerado pelo ESP32 (POST /esp32/logs).
 * @param evento Chave identificadora do evento (ex: "ACESSO_AUTORIZADO", "ACESSO_NEGADO_TAG_INVALIDA").
 * @param statusResultado "sucesso" ou "falha".
 * @param tagHex C-string com a TAG aproximada no leitor MFRC522 (ou NULL).
 * @return true em caso de registro do log no backend.
 */
bool http_enviar_log_presencial(const char *evento, const char *statusResultado, const char *tagHex);

/**
 * @brief Sincroniza a adição local de uma TAG via botão físico com o banco central (POST /esp32/lockers/{mac}/tags).
 * @param tagHex C-string com o UID em Hexadecimal maiúsculo.
 * @return true se cadastrado no banco global.
 */
bool http_sincronizar_inclusao_local_tag(const char *tagHex);

/**
 * @brief Sincroniza a remoção local de uma TAG via botão físico com a API (DELETE /esp32/lockers/{mac}/tags/{tag_uid}).
 * @param tagHex C-string com o UID da TAG a ser removida.
 * @return true se o vínculo de permissão for removido no banco.
 */
bool http_sincronizar_exclusao_local_tag(const char *tagHex);

/**
 * @brief Executa o desvinculamento e reset de fábrica do armário na API (DELETE /esp32/lockers/{mac_address}).
 * @return true se o desvinculamento for efetuado no servidor central.
 */
bool http_enviar_reset_fabrica(void);

/**
 * @brief Consulta a rota de Diagnóstico & Saúde GET /health da API.
 *        É a única requisição permitida no modo Semi-online.
 * @return true se a API respondeu 200 OK.
 */
bool http_verificar_saude(void);

/**
 * @brief Habilita/desabilita as requisições HTTP (todas, exceto GET /health).
 *        A Main habilita somente no modo Online.
 */
void http_definir_requisicoes_habilitadas(bool habilitadas);

/**
 * @brief Indica se a última requisição feita recebeu alguma resposta da API.
 *        false = a API não respondeu (fora do ar, IP errado, timeout).
 */
bool http_api_esta_acessivel(void);

#endif // MODULO_HTTP_H