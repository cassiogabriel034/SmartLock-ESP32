// ============================================================================
// MÓDULO WI-FI - CABEÇALHO (HEADER)
// ============================================================================
// Interface pública responsável pela gestão da conexão sem fio via DHCP
// com suporte a Hostname personalizado.

#ifndef MODULO_WIFI_H
#define MODULO_WIFI_H

#include "config_structs.h"

/**
 * @brief Conecta à rede Wi-Fi via DHCP definindo o Hostname personalizado.
 * @param config Ponteiro para a estrutura WifiConfig com SSID, Senha e Hostname.
 * @return 1 em caso de sucesso na conexão, 0 em caso de erro ou timeout.
 */
int wifi_conectar(const WifiConfig *config);

/**
 * @brief Verifica de forma não-bloqueante se a conexão Wi-Fi está ativa.
 * @return true se o ESP32 estiver conectado à rede (WL_CONNECTED), false caso contrário.
 */
bool wifi_esta_conectado(void);

#endif // MODULO_WIFI_H