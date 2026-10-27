/*
 * ============================================================================
 * Projeto: SmartLock ESP32 - Trava Eletrônica Inteligente
 * Arquivo: include/modulo_terminal.h
 * Descrição: Interface de configuração via Terminal Serial para testes e simulação
 *            no Wokwi / VS Code. Mantém exatamente as mesmas assinaturas de funções
 *            do modulo_bluetooth.h, permitindo a troca direta apenas alterando o
 *            cabeçalho incluído.
 * ============================================================================
 */

#ifndef MODULO_TERMINAL_H
#define MODULO_TERMINAL_H

#include <Arduino.h>
#include "config.h"
#include "config_structs.h"

/**
 * @brief Inicializa o módulo Terminal Serial para escuta dos comandos de setup.
 * @param nomeDispositivo Nome do dispositivo (mantido para compatibilidade de interface com o BT).
 * @return 1 em caso de sucesso.
 */
int bt_inicializar(const char* nomeDispositivo);

/**
 * @brief Verifica se a interface Terminal está ativa e pronta para receber comandos.
 * @return 1 se ativa, 0 caso contrário.
 */
int bt_verificar_conexao(void);

/**
 * @brief Lê e processa os comandos de texto digitados pelo usuário no Terminal Serial.
 * @param configs Ponteiro para a estrutura de configurações globais do sistema.
 * @return 0 se nenhum dado pendente, 1 se parâmetro atualizado com sucesso, 2 se SALVAR_FIM executado, -1 em caso de erro de sintaxe.
 */
int bt_ler_entradas(ConfigSistema *configs);

/**
 * @brief Finaliza/desativa a escuta de comandos via Terminal Serial.
 * @return 1 em caso de sucesso.
 */
int bt_desligar(void);

#endif // MODULO_TERMINAL_H