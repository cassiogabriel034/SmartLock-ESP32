/*
 * ============================================================================
 * Projeto: SmartLock ESP32 - Trava Eletrônica Inteligente
 * Arquivo: include/modulo_wifi.h
 * Descrição: Interface para gestão da conexão sem fio Wi-Fi 2.4 GHz via DHCP,
 *            suporte a Hostname personalizado e rotina não-bloqueante de
 *            garantia/reconexão automática de rede para manter o vínculo com a API.
 * ============================================================================
 */

#ifndef MODULO_WIFI_H
#define MODULO_WIFI_H

#include <Arduino.h>
#include "config_structs.h"

/**
 * @brief Conecta à rede Wi-Fi via DHCP definindo o Hostname personalizado do dispositivo.
 * @param config Ponteiro para a estrutura WifiConfig contendo SSID, Senha e Hostname.
 * @return 1 em caso de sucesso na associação, 0 em caso de erro ou estouro de tempo (timeout).
 */
int wifi_conectar(const WifiConfig *config);

/**
 * @brief Verifica de forma instantânea se a interface Wi-Fi está conectada (WL_CONNECTED).
 * @return true se conectado à rede local com IP válido, false caso contrário.
 */
bool wifi_esta_conectado(void);

/**
 * @brief Monitora a conexão no loop principal e tenta reconectar de forma não-bloqueante.
 *        Utiliza temporizador assíncrono via millis() para evitar congelar a FSM.
 * @param config Ponteiro para a estrutura WifiConfig com as credenciais salvas.
 * @return true se a rede está conectada ou reconectada com sucesso, false se desconectada.
 */
bool wifi_garantir_conexao(const WifiConfig *config);

#endif // MODULO_WIFI_H