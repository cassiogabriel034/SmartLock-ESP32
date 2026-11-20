/*
 * ============================================================================
 * Projeto: SmartLock ESP32 - Trava Eletrônica Inteligente
 * Arquivo: include/config.h
 * Descrição: Arquivo de configuração centralizada de pinagem, parâmetros de 
 *            hardware, constantes de temporização e códigos de retorno do sistema.
 * ============================================================================
 */

#ifndef CONFIG_H
#define CONFIG_H

#include <stdint.h>

/*
 * ----------------------------------------------------------------------------
 * Mapeamento da Interface I2C (Display OLED SSD1306)
 * ----------------------------------------------------------------------------
 */
#define PINO_OLED_SDA   16    // Linha de Dados I2C (SDA)
#define PINO_OLED_SCL   17    // Linha de Clock I2C (SCL)
#define ENDERECO_OLED   0x3C  // Endereço I2C padrão do display SSD1306
#define LARGURA_TELA    128   // Largura da tela em pixels
#define ALTURA_TELA     64    // Altura da tela em pixels

/*
 * ----------------------------------------------------------------------------
 * Mapeamento da Interface SPI (Leitor RFID/NFC MFRC522)
 * ----------------------------------------------------------------------------
 */
#define PINO_RFID_SDA   26    // Slave Select (SS / CS) do módulo MFRC522
#define PINO_RFID_SCK   27    // Serial Clock (SCK)
#define PINO_RFID_MOSI  14    // Master Out Slave In (MOSI)
#define PINO_RFID_MISO  12    // Master In Slave Out (MISO)
#define PINO_RFID_RST   13    // Reset lógico por hardware (RST)

/*
 * ----------------------------------------------------------------------------
 * Mapeamento de Atuadores (Relé da Trava Solenoide)
 * ----------------------------------------------------------------------------
 */
#define PINO_RELE_TRAVA 5     // Comando do Módulo Relé (Atua em nível lógico LOW)

/*
 * ----------------------------------------------------------------------------
 * Mapeamento de Sensores e Botões (Entradas Digitais)
 * Configurado conforme o diagrama de conexões do simulador Wokwi
 * ----------------------------------------------------------------------------
 */
#define PINO_FIM_DE_CURSO   25  // Validador de Porta Fechada (Slide Switch)
#define PINO_BOTAO_AZUL     18  // Botão 1 (Azul) -> Iniciar Setup / Confirmações
#define PINO_BOTAO_VERDE    15  // Botão 2 (Verde/Branco) -> Gerenciar TAGs
#define PINO_BOTAO_VERMELHO 4   // Botão 3 (Vermelho) -> Cancelar / Reset de Fábrica

/*
 * ----------------------------------------------------------------------------
 * Constantes de Temporização para Comunicação REST com a API Smart Locker
 * ----------------------------------------------------------------------------
 */
#define INTERVALO_HEARTBEAT_MS 15000  // Intervalo para envio do estado/heartbeat (15s)
#define INTERVALO_POLLING_MS   2000   // Intervalo de busca de comandos na fila (2s)

/*
 * ----------------------------------------------------------------------------
 * Segurança da Trava Solenoide
 * ----------------------------------------------------------------------------
 */
#define TEMPO_MAXIMO_TRAVA_ABERTA_MS 10000  // Tempo máximo com o relé acionado esperando a porta abrir (10s)

/*
 * ----------------------------------------------------------------------------
 * Modos de Funcionamento (Offline / Semi-online / Online)
 * ----------------------------------------------------------------------------
 */
#define MODO_OFFLINE      0  // Sem conexão Wi-Fi
#define MODO_SEMI_ONLINE  1  // Wi-Fi conectado, mas a API não responde
#define MODO_ONLINE       2  // Wi-Fi conectado e API respondendo

#define INTERVALO_VERIFICACAO_API_MS 10000  // No Semi-online, intervalo entre consultas ao GET /health (10s)
#define HTTP_TIMEOUT_MS              1500   // Tempo máximo de cada requisição HTTP (evita travar o armário)

/*
 * ----------------------------------------------------------------------------
 * Códigos de Retorno Padronizados (Programação Defensiva)
 * ----------------------------------------------------------------------------
 */
#define STATUS_SUCESSO          1  // Operação executada com sucesso
#define STATUS_FALHA          0  // Falha genérica na execução da operação
#define STATUS_ERRO_PARAMETRO -1  // Parâmetro ou ponteiro inválido

#endif // CONFIG_H