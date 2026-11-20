/*
 * ============================================================================
 * Projeto: SmartLock ESP32 - Trava Eletrônica Inteligente
 * Arquivo: src/modulo_memoria.cpp
 * Descrição: Gerenciamento da memória do sistema. Mantém o vetor de permissões e os
 *            dados de autenticação em RAM e, quando habilitado, os persiste na
 *            flash (NVS, via Preferences) para sobreviver a reinicializações.
 * ============================================================================
 */

#include "modulo_memoria.h"
#include <string.h>

// ----------------------------------------------------------------------------
// CONTROLE DE PERSISTÊNCIA EM MEMÓRIA FLASH (NVS)
// ----------------------------------------------------------------------------
// 0 = Desativado (opera 100% em RAM; volta ao estado de fábrica ao reiniciar)
// 1 = Ativado    (salva e restaura configurações, TAGs e pendências na Flash)
#define USAR_PERSISTENCIA_NVS 0

#if USAR_PERSISTENCIA_NVS == 1
#include <Preferences.h>
#endif

// ----------------------------------------------------------------------------
// VARIÁVEIS ESTÁTICAS DE ESCOPO LOCAL (RAM Volátil)
// ----------------------------------------------------------------------------

// Estrutura global contendo as configurações de rede, credenciais e tokens da API
static ConfigSistema configLocal;

// Vetor dinâmico de TAGs NFC autorizadas em RAM
static TagNfc vetorTags[MAX_TAGS_CADASTRADAS];

// Contador de TAGs atualmente presentes no vetor
static uint8_t quantidadeTags = 0;

// Flag indicativa do estado de inicialização do módulo
static bool moduloInicializado = false;

// Fila de inclusões/exclusões de TAGs ainda não enviadas à API (modos Offline/Semi-online)
typedef struct {
    TagNfc tag;
    uint8_t operacao; // PENDENCIA_INCLUSAO ou PENDENCIA_EXCLUSAO
} PendenciaTag;

static PendenciaTag filaPendencias[MAX_PENDENCIAS_TAGS];
static uint8_t quantidadePendencias = 0;

// ----------------------------------------------------------------------------
// PERSISTÊNCIA NA FLASH (NVS)
// ----------------------------------------------------------------------------

#if USAR_PERSISTENCIA_NVS == 1
// Namespace e chaves usadas na partição NVS
#define NVS_NAMESPACE    "smartlock"
#define NVS_CHAVE_CFG    "cfg"      // Blob com a struct ConfigSistema
#define NVS_CHAVE_TAGS   "tags"     // Blob com o vetor de TAGs
#define NVS_CHAVE_QTD    "qtd"      // Quantidade de TAGs válidas no vetor
#define NVS_CHAVE_LAYOUT "layout"   // Assinatura do layout das structs gravadas
#define NVS_CHAVE_PEND   "pend"     // Blob com a fila de pendências de sincronização
#define NVS_CHAVE_NPEND  "npend"    // Quantidade de pendências válidas na fila

// Assinatura do layout: se as structs mudarem de tamanho (nova versão do firmware),
// os dados antigos são descartados em vez de serem lidos de forma corrompida.
static const uint32_t ASSINATURA_LAYOUT =
    ((uint32_t)sizeof(ConfigSistema) << 16) | ((uint32_t)sizeof(TagNfc) << 8) | MAX_TAGS_CADASTRADAS;

static Preferences preferencias;
#endif

/**
 * @brief Grava a configuração e o vetor de TAGs atuais na flash.
 * @return true se todos os blocos foram gravados, ou false se desativado/erro.
 */
static bool salvarNaFlash(void) {
#if USAR_PERSISTENCIA_NVS == 1
    if (!preferencias.begin(NVS_NAMESPACE, false)) {
        Serial.println(F("[MEMORIA] ERRO: Falha ao abrir a NVS para escrita."));
        return false;
    }
    bool ok = true;
    ok &= preferencias.putUInt(NVS_CHAVE_LAYOUT, ASSINATURA_LAYOUT) > 0;
    ok &= preferencias.putBytes(NVS_CHAVE_CFG, &configLocal, sizeof(ConfigSistema)) == sizeof(ConfigSistema);
    ok &= preferencias.putUChar(NVS_CHAVE_QTD, quantidadeTags) > 0;
    ok &= preferencias.putBytes(NVS_CHAVE_TAGS, vetorTags, sizeof(vetorTags)) == sizeof(vetorTags);
    ok &= preferencias.putUChar(NVS_CHAVE_NPEND, quantidadePendencias) > 0;
    ok &= preferencias.putBytes(NVS_CHAVE_PEND, filaPendencias, sizeof(filaPendencias)) == sizeof(filaPendencias);
    preferencias.end();
    if (!ok) {
        Serial.println(F("[MEMORIA] ERRO: Falha ao gravar dados na NVS."));
    }
    return ok;
#else
    // Persistência NVS desativada (USAR_PERSISTENCIA_NVS == 0): mantém dados apenas em RAM
    return false;
#endif
}

/**
 * @brief Carrega configuração e TAGs da flash para a RAM, se existirem e forem compatíveis.
 * @return true se dados válidos foram carregados, ou false se desativado/inexistente.
 */
static bool carregarDaFlash(void) {
#if USAR_PERSISTENCIA_NVS == 1
    if (!preferencias.begin(NVS_NAMESPACE, true)) {
        return false; // Namespace ainda não existe (primeiro boot)
    }
    bool ok = false;
    if (preferencias.getUInt(NVS_CHAVE_LAYOUT, 0) == ASSINATURA_LAYOUT &&
        preferencias.getBytesLength(NVS_CHAVE_CFG) == sizeof(ConfigSistema) &&
        preferencias.getBytesLength(NVS_CHAVE_TAGS) == sizeof(vetorTags)) {
        uint8_t qtd = preferencias.getUChar(NVS_CHAVE_QTD, 0);
        if (qtd <= MAX_TAGS_CADASTRADAS) {
            preferencias.getBytes(NVS_CHAVE_CFG, &configLocal, sizeof(ConfigSistema));
            preferencias.getBytes(NVS_CHAVE_TAGS, vetorTags, sizeof(vetorTags));
            quantidadeTags = qtd;
            ok = true;

            // A fila de pendências é opcional: se não existir (ou tiver outro formato), começa vazia
            uint8_t npend = preferencias.getUChar(NVS_CHAVE_NPEND, 0);
            if (npend <= MAX_PENDENCIAS_TAGS &&
                preferencias.getBytesLength(NVS_CHAVE_PEND) == sizeof(filaPendencias)) {
                preferencias.getBytes(NVS_CHAVE_PEND, filaPendencias, sizeof(filaPendencias));
                quantidadePendencias = npend;
            }
        }
    }
    preferencias.end();
    return ok;
#else
    // Persistência NVS desativada (USAR_PERSISTENCIA_NVS == 0): força início limpo em RAM
    return false;
#endif
}

/**
 * @brief Apaga todos os dados do SmartLock da flash.
 */
static void limparFlash(void) {
#if USAR_PERSISTENCIA_NVS == 1
    if (preferencias.begin(NVS_NAMESPACE, false)) {
        preferencias.clear();
        preferencias.end();
    }
#else
    // Persistência NVS desativada (USAR_PERSISTENCIA_NVS == 0): nada a limpar na Flash
#endif
}

// ----------------------------------------------------------------------------
// FUNÇÕES AUXILIARES INTERNAS (Privadas)
// ----------------------------------------------------------------------------

/**
 * @brief Busca o índice de uma TAG dentro do vetor de cadastrados em RAM.
 * @param tag Ponteiro para a TAG pesquisada.
 * @return Posição do elemento (0 a quantidadeTags-1) ou -1 se não encontrada.
 */
static int8_t buscarIndiceTag(const TagNfc *tag) {
    // Valida se o ponteiro recebido é nulo antes de iterar
    if (tag == NULL) return -1;

    // Varre o vetor do índice 0 até o total de TAGs cadastradas
    for (uint8_t i = 0; i < quantidadeTags; i++) {
        // Compara byte a byte a TAG do vetor com a TAG informada
        if (compararTags(&vetorTags[i], tag)) {
            // Retorna o índice exato onde a TAG foi localizada no vetor
            return (int8_t)i;
        }
    }

    // Retorna -1 indicando que a TAG não foi encontrada no vetor
    return -1;
}

/**
 * @brief Remove uma TAG do vetor deslocando os elementos à esquerda para fechar a lacuna.
 * @param indice Posição do elemento a ser excluído.
 */
static void removerTagPorIndice(uint8_t indice) {
    // Validação defensiva: impede acesso fora dos limites do vetor
    if (indice >= quantidadeTags) return;

    // Desloca todas as TAGs das posições posteriores uma posição para trás
    for (uint8_t i = indice; i < quantidadeTags - 1; i++) {
        copiarTag(&vetorTags[i], &vetorTags[i + 1]);
    }

    // Decrementa o contador geral de TAGs ativas
    quantidadeTags--;

    // Zera os bytes da última posição que ficou duplicada após o deslocamento
    memset(&vetorTags[quantidadeTags], 0, sizeof(TagNfc));
}

// ----------------------------------------------------------------------------
// IMPLEMENTAÇÃO DA INTERFACE PÚBLICA
// ----------------------------------------------------------------------------

int memoria_inicializar(void) {
    // Zera completamente o bloco de memória da estrutura de configuração
    memset(&configLocal, 0, sizeof(ConfigSistema));
    
    // Marca a flag de configuração inicial explicitamente como falsa
    configLocal.configurado = false;

    // Limpa os bytes do vetor de TAGs e zera o contador de cadastros
    memset(vetorTags, 0, sizeof(vetorTags));
    quantidadeTags = 0;

    // Restaura da flash a configuração e as TAGs gravadas antes do último desligamento
    if (carregarDaFlash()) {
        Serial.print(F("[MEMORIA] Dados restaurados da flash. Configurado: "));
        Serial.print(configLocal.configurado ? F("SIM") : F("NAO"));
        Serial.print(F(" | TAGs: "));
        Serial.print(quantidadeTags);
        Serial.print(F(" | Pendências de sincronização: "));
        Serial.println(quantidadePendencias);
    } else {
        // Nada gravado (ou NVS desativada/layout incompatível): começa do estado de fábrica
        memset(&configLocal, 0, sizeof(ConfigSistema));
        configLocal.configurado = false;
        memset(vetorTags, 0, sizeof(vetorTags));
        quantidadeTags = 0;
        memset(filaPendencias, 0, sizeof(filaPendencias));
        quantidadePendencias = 0;
#if USAR_PERSISTENCIA_NVS == 1
        Serial.println(F("[MEMORIA] Nenhum dado válido na flash. Iniciando como não configurado."));
#else
        Serial.println(F("[MEMORIA] Persistência NVS desativada (modo RAM). Iniciando como não configurado."));
#endif
    }

    // Define a flag global indicando que o módulo está pronto para uso
    moduloInicializado = true;
    
    return 1;
}

int memoria_configurar(const ConfigSistema *config) {
    // Checa se o módulo foi inicializado e se o ponteiro de entrada é válido
    if (!moduloInicializado || config == NULL) return -1;

    // Impede sobrescrever as configurações se o sistema já passou pelo setup
    if (configLocal.configurado) {
        Serial.println(F("[MEMORIA] ERRO: Sistema já configurado. Utilize memoria_alterar_config()."));
        return 0;
    }

    // Copia todos os campos da estrutura recebida para a variável estática em RAM
    memcpy(&configLocal, config, sizeof(ConfigSistema));

    // Seta a flag de configuração como verdadeira para liberar o uso normal do sistema
    configLocal.configurado = true;
    salvarNaFlash();

    // Imprime log de confirmação da gravação dos parâmetros iniciais
    Serial.println(F("[MEMORIA] Configuração inicial salva com sucesso."));
    
    return 1;
}

int memoria_add_rmv_tag(const TagNfc *tagAdmin, const TagNfc *novaTag) {
    // Validação de ponteiros nulos e do estado do módulo de memória
    if (!moduloInicializado || tagAdmin == NULL || novaTag == NULL) return -1;

    // Exige que o sistema já tenha concluído o setup para possuir uma TAG Master
    if (!configLocal.configurado) {
        Serial.println(F("[MEMORIA] ERRO: Sistema não configurado (sem TAG Master definida)."));
        return -1;
    }

    // Valida se o UID da TAG apresentada como admin coincide com a TAG Master cadastrada
    if (!compararTags(tagAdmin, &configLocal.tagMaster)) {
        Serial.println(F("[MEMORIA] ERRO: TAG Administradora inválida!"));
        return -1;
    }

    // Garante que a TAG Master não possa ser cadastrada acidentalmente como usuária comum
    if (compararTags(novaTag, &configLocal.tagMaster)) {
        Serial.println(F("[MEMORIA] ERRO: A TAG Master não pode ser inserida no vetor comum."));
        return -1;
    }

    // Verifica se a nova TAG já existe no vetor de autorizados da RAM
    int8_t indice = buscarIndiceTag(novaTag);

    if (indice >= 0) {
        // --- COMPORTAMENTO TOGGLE: REMOÇÃO (TAG já cadastrada) ---
        removerTagPorIndice((uint8_t)indice);
        salvarNaFlash();
        
        Serial.print(F("[MEMORIA] Local: TAG removida. Total em RAM: "));
        Serial.println(quantidadeTags);
        
        return 0; // Retorna 0 informando que a TAG foi removida
    } else {
        // --- COMPORTAMENTO TOGGLE: ADIÇÃO (TAG nova) ---
        // Verifica se ainda há espaço disponível no vetor estático
        if (quantidadeTags >= MAX_TAGS_CADASTRADAS) {
            Serial.println(F("[MEMORIA] ERRO: Limite de memória RAM para TAGs atingido!"));
            return -1;
        }

        // Copia a nova TAG para a primeira posição livre do vetor
        copiarTag(&vetorTags[quantidadeTags], novaTag);
        
        // Incrementa o contador de TAGs ativas no sistema
        quantidadeTags++;
        salvarNaFlash();
        
        Serial.print(F("[MEMORIA] Local: TAG adicionada. Total em RAM: "));
        Serial.println(quantidadeTags);
        
        return 1; // Retorna 1 informando que a TAG foi adicionada
    }
}

int memoria_adicionar_tag_direto(const TagNfc *novaTag) {
    // Valida parâmetros de entrada e estado do módulo
    if (!moduloInicializado || novaTag == NULL) return -1;

    // Se a TAG já constar no vetor em RAM, evita duplicar o registro
    if (buscarIndiceTag(novaTag) >= 0) {
        return 0; // Retorna 0 informando que a TAG já estava cadastrada
    }

    // Checa capacidade máxima do vetor antes de tentar inserir
    if (quantidadeTags >= MAX_TAGS_CADASTRADAS) {
        Serial.println(F("[MEMORIA] ERRO: Vetor de TAGs em RAM cheio para inserção remota!"));
        return -1;
    }

    // Copia os bytes e tamanho da TAG para o vetor de autorizados
    copiarTag(&vetorTags[quantidadeTags], novaTag);
    
    // Atualiza a quantidade total de TAGs cadastradas
    quantidadeTags++;
    salvarNaFlash();
    
    Serial.print(F("[MEMORIA] Remote: TAG sincronizada via API. Total em RAM: "));
    Serial.println(quantidadeTags);
    
    return 1; // Retorna 1 confirmando a adição
}

int memoria_remover_tag_direto(const TagNfc *tagRemover) {
    // Validação defensiva de parâmetros
    if (!moduloInicializado || tagRemover == NULL) return -1;

    // Busca o índice da TAG no vetor em RAM
    int8_t indice = buscarIndiceTag(tagRemover);
    
    // Se a TAG não for encontrada no vetor, não há o que remover
    if (indice < 0) {
        return 0; // Retorna 0 informando que a TAG não constava na lista
    }

    // Remove a TAG deslocando os elementos à esquerda
    removerTagPorIndice((uint8_t)indice);
    salvarNaFlash();
    
    Serial.print(F("[MEMORIA] Remote: TAG revogada via API. Total em RAM: "));
    Serial.println(quantidadeTags);
    
    return 1; // Retorna 1 confirmando a remoção
}

int memoria_reset_sistema(void) {
    // Checa inicialização do módulo
    if (!moduloInicializado) return -1;

    // Zera todas as configurações de Wi-Fi, Dashboard, API e Tokens em RAM
    memset(&configLocal, 0, sizeof(ConfigSistema));
    configLocal.configurado = false;

    // Limpa o vetor de TAGs e reseta o contador para estado inicial de fábrica
    memset(vetorTags, 0, sizeof(vetorTags));
    quantidadeTags = 0;
    memset(filaPendencias, 0, sizeof(filaPendencias));
    quantidadePendencias = 0;
    limparFlash();

    Serial.println(F("[MEMORIA] Reset de fábrica executado. Memória limpa."));
    
    return 1;
}

int memoria_consulta_tag(const TagNfc *tag) {
    // Valida parâmetros de entrada
    if (!moduloInicializado || tag == NULL) return -1;

    // Pesquisa a TAG no vetor e retorna 1 se autorizada (encontrada) ou 0 se negada
    return (buscarIndiceTag(tag) >= 0) ? 1 : 0;
}

int memoria_alterar_config(const ConfigSistema *novaConfig) {
    // Validação de entrada e estado da memória
    if (!moduloInicializado || novaConfig == NULL) return -1;

    // Exige que a configuração inicial já tenha sido executada previamente
    if (!configLocal.configurado) {
        Serial.println(F("[MEMORIA] ERRO: Execute a configuração inicial antes de alterar."));
        return 0;
    }

    // Faz backup da TAG Master em uma variável temporária para evitar perda
    TagNfc tagMasterBackup;
    copiarTag(&tagMasterBackup, &configLocal.tagMaster);

    // Sobrescreve toda a estrutura com os novos parâmetros recebidos
    memcpy(&configLocal, novaConfig, sizeof(ConfigSistema));

    // Restaura a TAG Master original do backup e reassegura a flag de configurado
    copiarTag(&configLocal.tagMaster, &tagMasterBackup);
    configLocal.configurado = true;
    salvarNaFlash();

    Serial.println(F("[MEMORIA] Configurações operacionais atualizadas."));
    
    return 1;
}

int memoria_salvar_token_esp32(const char *token) {
    // Valida o ponteiro de token recebido
    if (!moduloInicializado || token == NULL) return -1;

    // Copia a string do token garantindo o limite do buffer em RAM
    strncpy(configLocal.tokenEsp32, token, sizeof(configLocal.tokenEsp32) - 1);
    
    // Assegura o caractere nulo terminador no final do buffer
    configLocal.tokenEsp32[sizeof(configLocal.tokenEsp32) - 1] = '\0';

    salvarNaFlash();

    Serial.println(F("[MEMORIA] Token Bearer do ESP32 registrado."));
    
    return 1;
}

int memoria_salvar_mac(const char *mac) {
    // Valida o ponteiro de MAC Address recebido
    if (!moduloInicializado || mac == NULL) return -1;

    // Copia a string do MAC Address de forma segura para a estrutura local
    strncpy(configLocal.macAddress, mac, sizeof(configLocal.macAddress) - 1);
    
    // Força a terminação nula da string
    configLocal.macAddress[sizeof(configLocal.macAddress) - 1] = '\0';

    salvarNaFlash();

    Serial.println(F("[MEMORIA] Endereço MAC registrado."));
    
    return 1;
}

const ConfigSistema* memoria_obter_config(void) {
    // Retorna ponteiro somente-leitura se o módulo estiver inicializado
    if (!moduloInicializado) return NULL;
    return &configLocal;
}

uint8_t memoria_obter_quantidade_tags(void) {
    // Retorna o contador de TAGs cadastradas
    return quantidadeTags;
}

// ----------------------------------------------------------------------------
// FILA DE SINCRONIZAÇÃO DE TAGS (modos Offline e Semi-online)
// ----------------------------------------------------------------------------

int memoria_pendencia_registrar(const TagNfc *tag, uint8_t operacao) {
    if (!moduloInicializado || tag == NULL) return -1;
    if (operacao != PENDENCIA_INCLUSAO && operacao != PENDENCIA_EXCLUSAO) return -1;

    // Se a TAG já tem uma pendência, remove a entrada antiga antes de decidir
    for (uint8_t i = 0; i < quantidadePendencias; i++) {
        if (compararTags(&filaPendencias[i].tag, tag)) {
            uint8_t operacaoAnterior = filaPendencias[i].operacao;

            for (uint8_t j = i; j < quantidadePendencias - 1; j++) {
                filaPendencias[j] = filaPendencias[j + 1];
            }
            quantidadePendencias--;
            memset(&filaPendencias[quantidadePendencias], 0, sizeof(PendenciaTag));

            // Se foi incluída e depois excluída offline, as operações se anulam
            if (operacaoAnterior == PENDENCIA_INCLUSAO && operacao == PENDENCIA_EXCLUSAO) {
                salvarNaFlash();
                Serial.print(F("[MEMORIA] Pendência anulada (inclusão seguida de exclusão). Total: "));
                Serial.println(quantidadePendencias);
                return 1;
            }
            break;
        }
    }

    if (quantidadePendencias >= MAX_PENDENCIAS_TAGS) {
        Serial.println(F("[MEMORIA] ERRO: Fila de sincronização de TAGs cheia!"));
        return -1;
    }

    copiarTag(&filaPendencias[quantidadePendencias].tag, tag);
    filaPendencias[quantidadePendencias].operacao = operacao;
    quantidadePendencias++;
    salvarNaFlash();

    Serial.print(F("[MEMORIA] Pendência de sincronização registrada. Total: "));
    Serial.println(quantidadePendencias);
    return 1;
}

uint8_t memoria_pendencia_quantidade(void) {
    return quantidadePendencias;
}

bool memoria_pendencia_primeira(TagNfc *tagSaida, uint8_t *operacaoSaida) {
    if (!moduloInicializado || quantidadePendencias == 0 || tagSaida == NULL || operacaoSaida == NULL) {
        return false;
    }
    copiarTag(tagSaida, &filaPendencias[0].tag);
    *operacaoSaida = filaPendencias[0].operacao;
    return true;
}

void memoria_pendencia_remover_primeira(void) {
    if (!moduloInicializado || quantidadePendencias == 0) return;
    for (uint8_t i = 0; i < quantidadePendencias - 1; i++) {
        filaPendencias[i] = filaPendencias[i + 1];
    }
    quantidadePendencias--;
    memset(&filaPendencias[quantidadePendencias], 0, sizeof(PendenciaTag));
    salvarNaFlash();
}