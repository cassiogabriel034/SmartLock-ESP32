/*
 * ============================================================================
 * Projeto: SmartLock ESP32 - Trava Eletrônica Inteligente
 * Arquivo: src/modulo_nfc.cpp
 * Descrição: Implementação das funções do leitor MFRC522. Gerencia o barramento
 *            SPI com frequência reduzida para imunidade a ruídos, recupera falhas
 *            de antena e faz conversão bidirecional de caracteres hexadecimais.
 * ============================================================================
 */

#include "modulo_nfc.h"
#include <SPI.h>
#include <MFRC522.h>
#include <stdlib.h>
#include <ctype.h>

// Frequência reduzida do barramento SPI (1 MHz) para estabilidade em cabos e protoboard
#define FREQUENCIA_SPI_NFC 1000000 

// Instância estática do driver MFRC522 utilizando as definições de pinos do config.h
static MFRC522 mfrc522(PINO_RFID_SDA, PINO_RFID_RST);

// ============================================================================
// FUNÇÃO: inicializarNFC
// Configura o barramento SPI e verifica se o MFRC522 responde nos registradores.
// ============================================================================
int8_t inicializarNFC(void) {
    // Configura os pinos do barramento SPI (SCK, MISO, MOSI, SS)
    SPI.begin(PINO_RFID_SCK, PINO_RFID_MISO, PINO_RFID_MOSI, PINO_RFID_SDA);
    
    // Ajusta a velocidade do SPI para imunidade a ruídos eletromagnéticos
    SPI.setFrequency(FREQUENCIA_SPI_NFC);
    
    // Inicialização lógica do controlador PCD (Proximity Coupling Device)
    mfrc522.PCD_Init();

    // Valida a comunicação lendo o registrador de versão do chip MFRC522
    byte versao = mfrc522.PCD_ReadRegister(MFRC522::VersionReg);
    if (versao == 0x00 || versao == 0xFF) {
        Serial.println(F("[NFC] ERRO: Falha de comunicacao SPI com o leitor MFRC522!"));
        return -1; // Retorna erro de comunicação com o hardware
    }

    Serial.println(F("[NFC] Leitor MFRC522 detectado e operacional."));
    return 1;
}

// ============================================================================
// FUNÇÃO: lerTagNFC
// Busca cartões no campo RF e trata eventuais travamentos do barramento SPI.
// ============================================================================
int8_t lerTagNFC(TagNfc *tagSaida) {
    if (tagSaida == NULL) return -1;

    // 1. Verificação defensiva do estado do barramento SPI
    byte versao = mfrc522.PCD_ReadRegister(MFRC522::VersionReg);
    if (versao == 0x00 || versao == 0xFF) {
        Serial.println(F("[NFC] Aviso: Barramento SPI travado. Reiniciando leitor..."));
        SPI.end();
        delay(15);
        SPI.begin(PINO_RFID_SCK, PINO_RFID_MISO, PINO_RFID_MOSI, PINO_RFID_SDA);
        SPI.setFrequency(FREQUENCIA_SPI_NFC);
        mfrc522.PCD_Init();
        delay(40);
        versao = mfrc522.PCD_ReadRegister(MFRC522::VersionReg);
        if (versao == 0x00 || versao == 0xFF) return -1;
    }

    // 2. Proteção contra desativação acidental da antena por picos de ruído
    byte txControl = mfrc522.PCD_ReadRegister(MFRC522::TxControlReg);
    if ((txControl & 0x03) != 0x03) {
        Serial.println(F("[NFC] Antena desligada por ruido. Reativando leitor..."));
        mfrc522.PCD_Init();
        mfrc522.PCD_AntennaOn();
    }

    // Verifica presença de cartão no campo RF
    if (!mfrc522.PICC_IsNewCardPresent()) {
        return 0;
    }

    // Efetua a leitura do número de série (UID)
    if (!mfrc522.PICC_ReadCardSerial()) {
        return 0;
    }

    // Trunca o tamanho lido ao limite do buffer estruturado
    uint8_t tamanhoLido = mfrc522.uid.size;
    if (tamanhoLido > TAMANHO_MAXIMO_UID) {
        tamanhoLido = TAMANHO_MAXIMO_UID;
    }

    tagSaida->tamanho = tamanhoLido;
    memcpy(tagSaida->bytes, mfrc522.uid.uidByte, tamanhoLido);

    // Encerra a sessão de leitura do cartão
    mfrc522.PICC_HaltA();
    mfrc522.PCD_StopCrypto1();

    return 1;
}

// ============================================================================
// FUNÇÃO: compararTags
// Realiza comparação byte a byte entre dois UIDs.
// ============================================================================
bool compararTags(const TagNfc *tagA, const TagNfc *tagB) {
    if (tagA == NULL || tagB == NULL) return false;
    if (tagA->tamanho != tagB->tamanho) return false;
    return (memcmp(tagA->bytes, tagB->bytes, tagA->tamanho) == 0);
}

// ============================================================================
// FUNÇÃO: copiarTag
// Copia o tamanho e os bytes da estrutura de origem para o destino.
// ============================================================================
void copiarTag(TagNfc *destino, const TagNfc *origem) {
    if (destino == NULL || origem == NULL) return;
    destino->tamanho = origem->tamanho;
    memcpy(destino->bytes, origem->bytes, origem->tamanho);
}

// ============================================================================
// FUNÇÃO: formatarUidTexto
// Converte o vetor de bytes para C-string Hexadecimal limpa (ex: "1A2B3C4D").
// Sem alocação dinâmica da classe String para economia de RAM.
// ============================================================================
void formatarUidTexto(const TagNfc *tag, char *bufferTexto) {
    if (tag == NULL || bufferTexto == NULL) return;

    bufferTexto[0] = '\0';
    for (uint8_t i = 0; i < tag->tamanho && i < TAMANHO_MAXIMO_UID; i++) {
        // Escreve cada byte formatado como 2 caracteres hexadecimais em maiúsculas
        snprintf(bufferTexto + (i * 2), 3, "%02X", tag->bytes[i]);
    }
}

// ============================================================================
// FUNÇÃO: converterHexParaTag
// Converte uma C-string Hexadecimal (ex: "1A2B3C4D") para a estrutura TagNfc.
// ============================================================================
bool converterHexParaTag(const char *hexTexto, TagNfc *tagSaida) {
    if (hexTexto == NULL || tagSaida == NULL) return false;

    size_t tamanhoTexto = strlen(hexTexto);

    // O comprimento da string deve ser par e não exceder 2 * TAMANHO_MAXIMO_UID
    if (tamanhoTexto == 0 || tamanhoTexto % 2 != 0 || tamanhoTexto > (TAMANHO_MAXIMO_UID * 2)) {
        return false;
    }

    tagSaida->tamanho = (uint8_t)(tamanhoTexto / 2);

    for (uint8_t i = 0; i < tagSaida->tamanho; i++) {
        char byteHex[3] = { hexTexto[i * 2], hexTexto[i * 2 + 1], '\0' };

        // Valida se ambos os caracteres pertencem ao conjunto hexadecimal (0-9, A-F, a-f)
        if (!isxdigit((unsigned char)byteHex[0]) || !isxdigit((unsigned char)byteHex[1])) {
            return false;
        }

        // Converte o par hexadecimal em valor numérico inteiro (0-255)
        tagSaida->bytes[i] = (uint8_t)strtol(byteHex, NULL, 16);
    }

    return true;
}