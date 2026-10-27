/*
 * ============================================================================
 * Projeto: SmartLock ESP32 - Trava Eletrônica Inteligente
 * Arquivo: include/config_structs.h
 * Descrição: Definição das estruturas de dados C para armazenamento de parâmetros
 *            de rede, credenciais e identificadores da API Smart Locker.
 *            Otimizado para RAM (utiliza vetores de char em vez da classe String).
 * ============================================================================
 */

#ifndef CONFIG_STRUCTS_H
#define CONFIG_STRUCTS_H

#include <Arduino.h>
#include "modulo_nfc.h"

/**
 * @brief Estrutura para os dados de conexão da rede Wi-Fi Local (DHCP).
 */
typedef struct {
    char ssid[32];        // Nome da rede Wi-Fi (SSID)
    char password[64];    // Senha de acesso da rede
    char hostname[32];    // Nome do dispositivo na rede (ex: "armario-esp32")
} WifiConfig;

/**
 * @brief Estrutura para as credenciais do Dashboard Web.
 */
typedef struct {
    char usuario[32];     // Nome de usuário para acesso ao painel
    char senha[32];       // Senha da máquina/armário configurada no setup
} DashboardConfig;

/**
 * @brief Estrutura consolidada de configurações globais do sistema Smart Locker.
 * Armazena parâmetros de rede, links de API, tokens de sessão e chave Master.
 */
typedef struct {
    WifiConfig wifi;          // Dados de conexão sem fio
    DashboardConfig dashboard; // Credenciais do painel web
    char apiLink[128];        // URL base da API (ex: "http://192.168.1.100:8000")
    char macAddress[13];      // Endereço MAC em Hexadecimal limpo (12 chars + '\0')
    char tokenEsp32[65];      // Token Bearer obtido na rota POST /esp32/lockers
    TagNfc tagMaster;         // Estrutura da TAG NFC Administrador (Master)
    bool configurado;         // Flag indicativa de conclusão do setup inicial
} ConfigSistema;

#endif // CONFIG_STRUCTS_H