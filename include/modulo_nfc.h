/*
 * ============================================================================
 * Projeto: SmartLock ESP32 - Trava Eletrônica Inteligente
 * Arquivo: include/modulo_nfc.h
 * Descrição: Interface de controle do leitor RFID/NFC MFRC522 via barramento SPI.
 *            Fornece rotinas de leitura assíncrona, comparação de tags e conversão
 *            bidirecional entre bytes brutos e formato Hexadecimal da API.
 * ============================================================================
 */

#ifndef MODULO_NFC_H
#define MODULO_NFC_H

#include <Arduino.h>
#include "config.h"

// Tamanho máximo em bytes do UID suportado pelo leitor MFRC522 (4, 7 ou 10 bytes)
#define TAMANHO_MAXIMO_UID 10

/**
 * @brief Estrutura representativa dos dados brutos de uma TAG NFC/RFID.
 */
typedef struct {
    uint8_t bytes[TAMANHO_MAXIMO_UID]; // Vetor com os bytes do UID lido
    uint8_t tamanho;                   // Quantidade de bytes válidos no UID (ex: 4 ou 7)
} TagNfc;

/**
 * @brief Inicializa o barramento SPI e o leitor MFRC522 com base nas GPIOs do config.h.
 * @return 1 em caso de sucesso, -1 em caso de erro de comunicação SPI por hardware.
 */
int8_t inicializarNFC(void);

/**
 * @brief Lê de forma assíncrona uma TAG NFC/RFID presente no campo de radiofrequência.
 * @param tagSaida Ponteiro para a estrutura onde o UID lido será armazenado.
 * @return 1 (nova TAG lida), 0 (nenhuma TAG presente), -1 (erro de comunicação).
 */
int8_t lerTagNFC(TagNfc *tagSaida);

/**
 * @brief Compara duas estruturas TagNfc para verificar se possuem o mesmo UID.
 * @param tagA Ponteiro para a primeira TAG.
 * @param tagB Ponteiro para a segunda TAG.
 * @return true se forem idênticas, false caso contrário.
 */
bool compararTags(const TagNfc *tagA, const TagNfc *tagB);

/**
 * @brief Copia os bytes e o tamanho de uma TAG origem para uma TAG destino.
 * @param destino Ponteiro da estrutura que receberá os dados.
 * @param origem Ponteiro da estrutura com os dados fonte.
 */
void copiarTag(TagNfc *destino, const TagNfc *origem);

/**
 * @brief Formata os bytes do UID em C-string Hexadecimal maiúscula sem separadores (ex: "1A2B3C4D").
 * Otimizada para RAM, não utiliza a classe String.
 * @param tag Ponteiro da estrutura com os dados da TAG.
 * @param bufferTexto Ponteiro do buffer char onde o texto será gravado (mínimo 21 bytes).
 */
void formatarUidTexto(const TagNfc *tag, char *bufferTexto);

/**
 * @brief Converte uma representação C-string Hexadecimal (recebida da API) para a estrutura TagNfc.
 * @param hexTexto String em formato hexadecimal (ex: "1A2B3C4D" ou "A1B2C3D4E5F6").
 * @param tagSaida Ponteiro da estrutura TagNfc onde os bytes convertidos serão armazenados.
 * @return true se a conversão for concluída com sucesso, false se o formato for inválido.
 */
bool converterHexParaTag(const char *hexTexto, TagNfc *tagSaida);

#endif // MODULO_NFC_H