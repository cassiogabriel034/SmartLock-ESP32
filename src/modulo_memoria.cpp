/*
 * ============================================================================
 * Projeto: SmartLock ESP32 - Trava Eletrônica Inteligente
 * Arquivo: src/modulo_memoria.cpp
 * Descrição: Implementação do gerenciamento de memória RAM volátil. Controla o vetor
 *            de permissões físicas de acesso e os dados de autenticação com a API.
 * ============================================================================
 */

#include "modulo_memoria.h"
#include <string.h>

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

    // Define a flag global indicando que o módulo está pronto para uso
    moduloInicializado = true;

    // Notifica no monitor serial o sucesso da inicialização em RAM
    Serial.println(F("[MEMORIA] Módulo inicializado em RAM volátil com sucesso."));
    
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

    // Imprime log de confirmação da gravação dos parâmetros iniciais
    Serial.println(F("[MEMORIA] Configuração inicial salva em RAM com sucesso."));
    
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

    Serial.println(F("[MEMORIA] Reset de fábrica executado. RAM totalmente limpa."));
    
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

    Serial.println(F("[MEMORIA] Configurações operacionais atualizadas em RAM."));
    
    return 1;
}

int memoria_salvar_token_esp32(const char *token) {
    // Valida o ponteiro de token recebido
    if (!moduloInicializado || token == NULL) return -1;

    // Copia a string do token garantindo o limite do buffer em RAM
    strncpy(configLocal.tokenEsp32, token, sizeof(configLocal.tokenEsp32) - 1);
    
    // Assegura o caractere nulo terminador no final do buffer
    configLocal.tokenEsp32[sizeof(configLocal.tokenEsp32) - 1] = '\0';

    Serial.println(F("[MEMORIA] Token Bearer do ESP32 registrado em RAM."));
    
    return 1;
}

int memoria_salvar_mac(const char *mac) {
    // Valida o ponteiro de MAC Address recebido
    if (!moduloInicializado || mac == NULL) return -1;

    // Copia a string do MAC Address de forma segura para a estrutura local
    strncpy(configLocal.macAddress, mac, sizeof(configLocal.macAddress) - 1);
    
    // Força a terminação nula da string
    configLocal.macAddress[sizeof(configLocal.macAddress) - 1] = '\0';

    Serial.println(F("[MEMORIA] Endereço MAC registrado em RAM."));
    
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