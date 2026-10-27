/*
 * ============================================================================
 * Projeto: SmartLock ESP32 - Trava Eletrônica Inteligente
 * Arquivo: include/modulo_memoria.h
 * Descrição: Interface para gerenciamento em memória RAM volátil das configurações
 *            globais do sistema, identificadores da API (MAC e Token Bearer) e
 *            do vetor de TAGs NFC autorizadas.
 * ============================================================================
 */

#ifndef MODULO_MEMORIA_H
#define MODULO_MEMORIA_H

#include <Arduino.h>
#include "config_structs.h"
#include "modulo_nfc.h"

// Capacidade máxima do vetor de TAGs cadastradas em memória RAM
#define MAX_TAGS_CADASTRADAS 20

/**
 * @brief Inicializa o módulo de memória, zerando a estrutura de configuração e o vetor de TAGs.
 * @return 1 para sucesso na inicialização.
 */
int memoria_inicializar(void);

/**
 * @brief Grava a configuração inicial do sistema (primeira execução pós-setup).
 * @param config Ponteiro para a estrutura ConfigSistema preenchida.
 * @return 1 para sucesso, 0 se o sistema já estiver configurado, -1 para erro de parâmetro.
 */
int memoria_configurar(const ConfigSistema *config);

/**
 * @brief Adiciona ou remove uma TAG do vetor (comportamento Toggle local presencial).
 *        Exige validação prévia da TAG Master (administradora).
 * @param tagAdmin Ponteiro para a TAG apresentada como administradora.
 * @param novaTag  Ponteiro para a TAG a ser adicionada ou removida.
 * @return 1 (TAG adicionada), 0 (TAG removida), -1 (erro de admin, vetor cheio ou parâmetro nulo).
 */
int memoria_add_rmv_tag(const TagNfc *tagAdmin, const TagNfc *novaTag);

/**
 * @brief Adiciona diretamente uma TAG ao vetor de RAM (utilizado por comandos vindos da API).
 * @param novaTag Ponteiro para a TAG a ser inserida.
 * @return 1 (sucesso), 0 (TAG já cadastrada), -1 (vetor cheio ou erro de parâmetro).
 */
int memoria_adicionar_tag_direto(const TagNfc *novaTag);

/**
 * @brief Remove diretamente uma TAG do vetor de RAM (utilizado por comandos vindos da API).
 * @param tagRemover Ponteiro para a TAG a ser excluída.
 * @return 1 (sucesso/removida), 0 (TAG não encontrada no vetor), -1 (erro de parâmetro).
 */
int memoria_remover_tag_direto(const TagNfc *tagRemover);

/**
 * @brief Restaura o módulo ao estado de fábrica, limpando todas as configs e o vetor de TAGs.
 * @return 1 para sucesso, -1 se o módulo não foi inicializado.
 */
int memoria_reset_sistema(void);

/**
 * @brief Consulta se uma TAG está cadastrada no vetor de autorizados da RAM.
 * @param tag Ponteiro para a TAG a ser pesquisada.
 * @return 1 (TAG autorizada), 0 (TAG não autorizada), -1 (erro de parâmetro).
 */
int memoria_consulta_tag(const TagNfc *tag);

/**
 * @brief Atualiza os parâmetros de rede/API mantendo a TAG Master e o vetor de TAGs intactos.
 * @param novaConfig Ponteiro para a estrutura com os novos valores.
 * @return 1 para sucesso, 0 se não configurado, -1 para erro de parâmetro.
 */
int memoria_alterar_config(const ConfigSistema *novaConfig);

/**
 * @brief Salva o Token Bearer exclusivo do ESP32 retornado pela API no provisionamento.
 * @param token C-string contendo o token retornado pelo backend.
 * @return 1 para sucesso, -1 para erro de parâmetro.
 */
int memoria_salvar_token_esp32(const char *token);

/**
 * @brief Salva o Endereço MAC limpo formatado para a API na estrutura de memória.
 * @param mac C-string contendo o MAC Address (12 caracteres hexadecimais).
 * @return 1 para sucesso, -1 para erro de parâmetro.
 */
int memoria_salvar_mac(const char *mac);

/**
 * @brief Retorna um ponteiro somente-leitura para a configuração atual do sistema.
 * @return Ponteiro para ConfigSistema, ou NULL se o módulo não foi inicializado.
 */
const ConfigSistema* memoria_obter_config(void);

/**
 * @brief Retorna a quantidade atual de TAGs cadastradas no vetor em RAM.
 * @return Número de TAGs registradas (0 a MAX_TAGS_CADASTRADAS).
 */
uint8_t memoria_obter_quantidade_tags(void);

#endif // MODULO_MEMORIA_H