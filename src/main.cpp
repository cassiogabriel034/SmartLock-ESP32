/*
 * ============================================================================
 * Projeto: SmartLock ESP32 - Trava Eletrônica Inteligente
 * Arquivo: src/main.cpp
 * Descrição: Arquivo principal do firmware. Controla a FSM assíncrona com o
 *            ESTADO_PADRAO operando como Roteador Não-Bloqueante. Valida o estado
 *            de configuração antes de permitir conexões de rede, logs e acessos.
 * ============================================================================
 */

#include <Arduino.h>
#include "config.h"
#include "config_structs.h"
#include "modulo_botoes.h"
#include "modulo_display.h"
#include "modulo_porta.h"
#include "modulo_nfc.h"
#include "modulo_memoria.h"
#include "modulo_terminal.h"  // Módulo de testes via Terminal Serial no Wokwi VS Code
#include "modulo_wifi.h"
#include "modulo_http.h"

// Define o tamanho da fonte padrão utilizada nas atualizações do display OLED
#define FONTE_PADRAO 2

// ============================================================================
// DEFINIÇÃO DA MÁQUINA DE ESTADOS FINITOS (FSM)
// ============================================================================
typedef enum {
    ESTADO_PADRAO,                    // Roteador/Decisor: faz varredura não-bloqueante (NFC, Botões, Polling 2s, Heartbeat 15s)
    ESTADO_PROCESSAR_ACESSO_LOCAL,    // Valida TAG presencial: emite log ACESSO_AUTORIZADO ou ACESSO_NEGADO_TAG_INVALIDA
    ESTADO_TRAVA_ABERTA,              // Aciona o relé da trava, monitora o fim de curso da porta e conclui comandos/logs
    ESTADO_PROCESSAR_COMANDO_REMOTO,  // Executa comandos instantâneos da API (ADICIONAR_TAG, REMOVER_TAG, ABRIR_PORTA)
    ESTADO_LER_NOVA_TAG_REMOTO,       // Executa o comando LER_NOVA_TAG da API com timeout
    ESTADO_EXIBIR_MENSAGEM_TEMPORARIA,// Exibe mensagens no OLED (ex: "TAG Negada") sem travar o ESP32 (via millis())
    ESTADO_GERENCIAR_TAG,             // Solicita a TAG Admin presencial (se falhar, emite GERENCIAR_TAG_NEGADO_TAG_ADMIN_INVALIDA)
    ESTADO_AGUARDAR_NOVA_TAG,         // Aguarda nova TAG presencial e sincroniza via INCLUSAO_LOCAL_TAG ou EXCLUSAO_LOCAL_TAG
    ESTADO_BLUETOOTH,                 // Modo de configuração via Terminal Serial / Bluetooth (SET_WIFI, SET_API, etc)
    ESTADO_SOLICITAR_TAG_ADMIN_BT,    // Registra a Tag Master pós-setup e executa http_registrar_provisionamento() (REGISTRO_MAQUINA)
    ESTADO_RESET_CONFIRMAR,           // Solicita TAG Admin para Reset (se falhar, emite RESET_NEGADO_TAG_ADMIN_INVALIDA)
    ESTADO_RESET                      // Confirmação pelos botões e execução de http_enviar_reset_fabrica() (RESET_FABRICA)
} EstadoSmartLock;

// ============================================================================
// INSTANCIAÇÃO DE OBJETOS E VARIÁVEIS GLOBAIS
// ============================================================================

// Instâncias para os três botões físicos de controle do painel
Botao btnBranco;   // Botão Verde/Branco (GPIO15): Gerenciamento de TAGs
Botao btnVermelho; // Botão Vermelho (GPIO4): Cancelar / Reset de Fábrica
Botao btnAzul;     // Botão Azul (GPIO18): Iniciar Setup / Confirmações

// Variável de controle do estado atual do sistema
EstadoSmartLock estadoAtual = ESTADO_PADRAO;

// Variável para armazenar o estado anterior durante mensagens temporárias
EstadoSmartLock estadoAnteriorMensagem = ESTADO_PADRAO;

// Estruturas globais de memória para TAGs e Configuração
TagNfc tagLida;      // Armazena o UID da última TAG lida no leitor MFRC522
ConfigSistema cfgS;  // Estrutura temporária utilizada durante o setup

// Variáveis para gerenciamento dos comandos remotos recebidos via Polling
int comandoIdRemoto = 0;              // ID único do comando retornado pela API
char tipoComandoRemoto[32] = {0};     // Nome do comando (ex: "ABRIR_PORTA", "ADICIONAR_TAG")
char tagHexRemoto[32] = {0};          // UID da TAG em Hexadecimal enviada pela API

// Estampas de tempo (millis) para temporizadores assíncronos não-bloqueantes
unsigned long tempoUltimoHeartbeatMs = 0;   // Controle do intervalo de 15s do Heartbeat
unsigned long tempoUltimoPollingMs = 0;     // Controle do intervalo de 2s do Polling
unsigned long tempoInicioMensagemMs = 0;    // Controle da duração de telas temporárias
unsigned long duracaoMensagemMs = 1500;      // Duração padrão das exibições no OLED
unsigned long tempoInicioLerNovaTagMs = 0;  // Controle de timeout do comando LER_NOVA_TAG
unsigned long tempoAberturaTravaMs = 0;     // Momento em que o relé da trava foi acionado

/**
 * @brief Envia imediatamente o estado atual para a API (fora do ciclo de 15s) e
 *        reinicia o temporizador do heartbeat. Usado nas transições da trava para
 *        que a Dashboard veja porta/trava atualizadas sem esperar o próximo ciclo.
 */
void enviarEstadoAgora(const char *estadoFsm, bool receberComando) {
    tempoUltimoHeartbeatMs = millis();
    http_enviar_estado_heartbeat(estadoFsm, receberComando);
}

/**
 * @brief Aciona o relé da trava e registra o instante do acionamento.
 */
void liberarTrava(void) {
    abrirPorta();
    tempoAberturaTravaMs = millis();
    enviarEstadoAgora("ESTADO_TRAVA_ABERTA", false);
}

// ============================================================================
// MODOS DE FUNCIONAMENTO (OFFLINE / SEMI-ONLINE / ONLINE)
// ----------------------------------------------------------------------------
//  OFFLINE     (0): sem Wi-Fi. Setup, gerenciamento de TAGs e acesso por TAG
//                   funcionam localmente. Sem reset e sem requisições HTTP.
//  SEMI-ONLINE (1): Wi-Fi conectado, API fora do ar. Igual ao Offline, mas consulta
//                   GET /health a cada INTERVALO_VERIFICACAO_API_MS.
//  ONLINE      (2): Wi-Fi e API OK. Tudo habilitado. Ao entrar neste modo envia
//                   as inclusões/exclusões de TAGs feitas enquanto estava sem API.
// ============================================================================
int modoOperacao = MODO_OFFLINE;              // Modo atual do armário
unsigned long tempoUltimaVerificacaoApiMs = 0; // Última consulta ao GET /health
bool verificarApiAgora = true;                 // Força consultar /health na próxima verificação

/**
 * @brief Mostra a tela de repouso no OLED indicando o modo de funcionamento.
 */
void exibirTelaPadrao(void) {
    const ConfigSistema *cfg = memoria_obter_config();
    if (cfg == NULL || !cfg->configurado) {
        atualizarStatusTela("Nao Config\nBtn. Azul", FONTE_PADRAO);
        return;
    }
    switch (modoOperacao) {
        case MODO_ONLINE:      atualizarStatusTela("Online\nAprox. TAG", FONTE_PADRAO);   break;
        case MODO_SEMI_ONLINE: atualizarStatusTela("Sem API\nAprox. TAG", FONTE_PADRAO);  break;
        default:               atualizarStatusTela("Sem WiFi\nAprox. TAG", FONTE_PADRAO); break;
    }
}

/**
 * @brief Verifica as condições de conexão do armário.
 * @return 0 (MODO_OFFLINE), 1 (MODO_SEMI_ONLINE) ou 2 (MODO_ONLINE).
 *
 * No modo Online não consulta o /health: o heartbeat e o polling já mostram se a API
 * responde (se falharem, http_api_esta_acessivel() fica false e o armário cai para
 * Semi-online). No Semi-online consulta o /health em intervalos, para não travar o armário.
 */
int verificarModoOperacao(void) {
    if (!wifi_esta_conectado()) {
        verificarApiAgora = true; // Ao reconectar o Wi-Fi, consulta a API imediatamente
        return MODO_OFFLINE;
    }

    if (modoOperacao == MODO_ONLINE && http_api_esta_acessivel()) {
        return MODO_ONLINE;
    }

    unsigned long agoraMs = millis();
    if (verificarApiAgora || agoraMs - tempoUltimaVerificacaoApiMs >= INTERVALO_VERIFICACAO_API_MS) {
        verificarApiAgora = false;
        tempoUltimaVerificacaoApiMs = agoraMs;
        if (http_verificar_saude()) {
            return MODO_ONLINE;
        }
    }
    return MODO_SEMI_ONLINE;
}

/**
 * @brief Envia à API as inclusões/exclusões de TAGs feitas sem conexão (só no modo Online).
 */
void sincronizarTagsPendentes(void) {
    if (modoOperacao != MODO_ONLINE) return;

    TagNfc tag;
    uint8_t operacao;
    while (memoria_pendencia_primeira(&tag, &operacao)) {
        char tagHex[21];
        formatarUidTexto(&tag, tagHex);

        bool enviado = (operacao == PENDENCIA_INCLUSAO)
            ? http_sincronizar_inclusao_local_tag(tagHex)
            : http_sincronizar_exclusao_local_tag(tagHex);

        if (enviado) {
            memoria_pendencia_remover_primeira();
        } else if (http_api_esta_acessivel()) {
            // A API respondeu com erro: repetir não resolveria, então descarta para não travar a fila
            Serial.print(F("[SYNC] API recusou a sincronização da TAG "));
            Serial.print(tagHex);
            Serial.println(F(". Pendência descartada."));
            memoria_pendencia_remover_primeira();
        } else {
            // A conexão caiu: mantém o restante da fila para a próxima vez que ficar Online
            Serial.println(F("[SYNC] Conexão perdida durante a sincronização. Tentando depois."));
            return;
        }
    }
}

/**
 * @brief Rotina executada ao entrar no modo Online.
 */
void sincronizarAoFicarOnline(void) {
    const ConfigSistema *cfg = memoria_obter_config();
    if (cfg == NULL || !cfg->configurado) return;

    // Setup feito sem conexão: o armário ainda não foi registrado na API
    if (cfg->macAddress[0] == '\0' || cfg->tokenEsp32[0] == '\0') {
        Serial.println(F("[SYNC] Armário ainda não registrado na API. Registrando..."));
        if (!http_registrar_provisionamento()) return;
    }

    if (memoria_pendencia_quantidade() > 0) {
        Serial.print(F("[SYNC] Sincronizando TAGs pendentes: "));
        Serial.println(memoria_pendencia_quantidade());
        sincronizarTagsPendentes();
    }

    enviarEstadoAgora("ESTADO_PADRAO", true);
}

/**
 * @brief Atualiza o modo de funcionamento e executa as ações de transição.
 */
void atualizarModoOperacao(void) {
    int novoModo = verificarModoOperacao();
    if (novoModo == modoOperacao) return;

    modoOperacao = novoModo;
    http_definir_requisicoes_habilitadas(novoModo == MODO_ONLINE);

    Serial.print(F("[MODO] Novo modo de funcionamento: "));
    Serial.println(novoModo == MODO_ONLINE ? F("ONLINE") :
                   novoModo == MODO_SEMI_ONLINE ? F("SEMI-ONLINE") : F("OFFLINE"));

    if (novoModo == MODO_ONLINE) {
        sincronizarAoFicarOnline();
    }
    if (estadoAtual == ESTADO_PADRAO) {
        exibirTelaPadrao();
    }
}

/**
 * @brief Recomeça a detecção do modo do zero (boot, fim do setup e reset de fábrica).
 */
void reavaliarModoOperacao(void) {
    modoOperacao = MODO_OFFLINE;
    http_definir_requisicoes_habilitadas(false);
    verificarApiAgora = true;
    atualizarModoOperacao();
}

// ============================================================================
// INICIALIZAÇÃO DO SISTEMA (SETUP)
// ============================================================================
void setup() {
    // 1. Inicializa o canal serial para logs de depuração a 115200 bps
    Serial.begin(115200);
    
    // 2. Inicializa os módulos de periféricos e hardware do ESP32
    inicializarDisplay();  // Tela OLED SSD1306 via barramento I2C
    inicializarPorta();    // Relé da Trava Solenoide e Sensor Fim de Curso
    inicializarNFC();      // Leitor RFID/NFC MFRC522 via barramento SPI
    memoria_inicializar(); // Estrutura de armazenamento na memória RAM volátil

    // 3. Inicializa e associa as GPIOs aos botões físicos com filtro de debounce
    botao_inicializar(&btnAzul, PINO_BOTAO_AZUL);
    botao_inicializar(&btnBranco, PINO_BOTAO_VERDE);
    botao_inicializar(&btnVermelho, PINO_BOTAO_VERMELHO);

    // 4. Mensagem inicial no display OLED e no Monitor Serial
    Serial.println(F("[MAIN] Sistema inicializado. Estado: ESTADO_PADRAO"));

    // Verifica se o dispositivo já possui configurações carregadas na RAM
    const ConfigSistema *cfg = memoria_obter_config();
    if (cfg != NULL && cfg->configurado) {
        // Se configurado, tenta conectar ao Wi-Fi
        atualizarStatusTela("Conectando\nWi-Fi...", FONTE_PADRAO);
        wifi_conectar(&cfg->wifi);

        // Descobre o modo inicial (Offline / Semi-online / Online). Se ficar Online,
        // registra o armário caso o setup tenha sido feito sem API e envia TAGs pendentes.
        reavaliarModoOperacao();
        exibirTelaPadrao();
    } else {
        // Se não configurado, exibe aviso solicitando o uso do Botão Azul para Setup
        atualizarStatusTela("Nao Config\nBtn. Azul", FONTE_PADRAO);
    }

    // O sistema SEMPRE inicia no ESTADO_PADRAO
    estadoAtual = ESTADO_PADRAO;
}

// ============================================================================
// LAÇO PRINCIPAL DE EXECUÇÃO (LOOP)
// ============================================================================
void loop() {
    // Varredura contínua e não-bloqueante das entradas dos botões físicos
    int cliqueAzul = botao_verificar_clique(&btnAzul);
    int cliqueBranco = botao_verificar_clique(&btnBranco);
    int cliqueVermelho = botao_verificar_clique(&btnVermelho);

    // Captura da estampa de tempo atual em milissegundos
    unsigned long agoraMs = millis();

    // Execução da Máquina de Estados Finitos (FSM)
    switch (estadoAtual) {
        
        // --------------------------------------------------------------------
        // ESTADO: ESTADO_PADRAO (Roteador / Decisor Não-Bloqueante)
        // --------------------------------------------------------------------
        case ESTADO_PADRAO: {
            // Obtém acesso às configurações do dispositivo salvas em memória RAM
            const ConfigSistema *cfg = memoria_obter_config();
            bool estaConfigurado = (cfg != NULL && cfg->configurado);

            // 1. Recursos de Rede e API (SOMENTE executados se o sistema estiver CONFIGURADO)
            if (estaConfigurado) {
                // Manutenção contínua da conexão Wi-Fi
                wifi_garantir_conexao(&cfg->wifi);

                // Verifica o modo de funcionamento (Offline / Semi-online / Online)
                atualizarModoOperacao();

                // Disparo periódico do Heartbeat (a cada 15 segundos)
                if (modoOperacao == MODO_ONLINE && agoraMs - tempoUltimoHeartbeatMs >= INTERVALO_HEARTBEAT_MS) {
                    tempoUltimoHeartbeatMs = agoraMs;
                    if (cfg->tokenEsp32[0] == '\0') {
                        sincronizarAoFicarOnline();
                    } else {
                        http_enviar_estado_heartbeat("ESTADO_PADRAO", true);
                    }
                }

                // Disparo periódico do Polling de Comandos (a cada 2 segundos)
                if (modoOperacao == MODO_ONLINE && cfg->tokenEsp32[0] != '\0' && agoraMs - tempoUltimoPollingMs >= INTERVALO_POLLING_MS) {
                    tempoUltimoPollingMs = agoraMs;

                    if (http_buscar_comando_pendente(&comandoIdRemoto, tipoComandoRemoto, tagHexRemoto)) {
                        Serial.print(F("[FSM] Roteador: Comando remoto detectado: "));
                        Serial.println(tipoComandoRemoto);

                        if (strcmp(tipoComandoRemoto, "ABRIR_PORTA") == 0) {
                            if (!estaPortaFechada()) {
                                http_concluir_comando(comandoIdRemoto, tipoComandoRemoto, false, NULL, "FALHA_PORTA_JA_ABERTA");
                                comandoIdRemoto = 0;
                            } else {
                                http_confirmar_comando_em_execucao(comandoIdRemoto, tipoComandoRemoto);
                                // Conclui o comando assim que o relé é acionado: a Dashboard recebe a
                                // confirmação na hora, sem depender de a porta ser aberta e fechada.
                                http_concluir_comando(comandoIdRemoto, tipoComandoRemoto, true, NULL, "COMANDO_ABRIR_PORTA_SUCESSO");
                                comandoIdRemoto = 0;
                                liberarTrava();
                                atualizarStatusTela("Acesso OK\nRemote", FONTE_PADRAO);
                                estadoAtual = ESTADO_TRAVA_ABERTA;
                                break;
                            }
                        }
                        else if (strcmp(tipoComandoRemoto, "LER_NOVA_TAG") == 0) {
                            http_confirmar_comando_em_execucao(comandoIdRemoto, tipoComandoRemoto);
                            tempoInicioLerNovaTagMs = agoraMs;
                            atualizarStatusTela("Aprox. Nova\nTAG", FONTE_PADRAO);
                            estadoAtual = ESTADO_LER_NOVA_TAG_REMOTO;
                            break;
                        }
                        else if (strcmp(tipoComandoRemoto, "ADICIONAR_TAG") == 0 || strcmp(tipoComandoRemoto, "REMOVER_TAG") == 0) {
                            http_confirmar_comando_em_execucao(comandoIdRemoto, tipoComandoRemoto);
                            estadoAtual = ESTADO_PROCESSAR_COMANDO_REMOTO;
                            break;
                        }
                    }
                }
            }

            // 2. Varredura do leitor RFID/NFC MFRC522 por aproximação presencial
            int8_t statusNFC = lerTagNFC(&tagLida);
            if (statusNFC == 1) {
                if (estaConfigurado) {
                    // TAG aproximada presencialmente e sistema configurado -> Transita para validação de acesso
                    estadoAtual = ESTADO_PROCESSAR_ACESSO_LOCAL;
                    break;
                } else {
                    // Sistema não configurado -> Não tenta logar na API e avisa na tela
                    atualizarStatusTela("Nao Config\nBtn. Azul", FONTE_PADRAO);
                    tempoInicioMensagemMs = agoraMs;
                    duracaoMensagemMs = 1500;
                    estadoAnteriorMensagem = ESTADO_PADRAO;
                    estadoAtual = ESTADO_EXIBIR_MENSAGEM_TEMPORARIA;
                    break;
                }
            }

            // 3. Decisão de transição por acionamento dos Botões Físicos
            if (cliqueAzul == 1) {
                if (estaConfigurado) {
                    // Rejeita novo setup enquanto o armário já estiver configurado
                    atualizarStatusTela("Ja Config.\nUse Reset", FONTE_PADRAO);
                    tempoInicioMensagemMs = agoraMs;
                    duracaoMensagemMs = 1500;
                    estadoAnteriorMensagem = ESTADO_PADRAO;
                    estadoAtual = ESTADO_EXIBIR_MENSAGEM_TEMPORARIA;
                } else {
                    // Botão Azul -> ÚNICO botão funcional quando não configurado! Inicia Setup (Terminal/BT)
                    estadoAtual = ESTADO_BLUETOOTH;
                    bt_inicializar("SmartLock_Setup");
                    atualizarStatusTela("Modo BT\nAguardando", FONTE_PADRAO);
                }
            }
            else if (cliqueBranco == 1) {
                if (estaConfigurado) {
                    // Botão Verde/Branco -> Gerenciamento de TAGs
                    estadoAtual = ESTADO_GERENCIAR_TAG;
                    atualizarStatusTela("Aprox.\nAdmin", FONTE_PADRAO);
                } else {
                    // Avisa que precisa configurar primeiro
                    atualizarStatusTela("Configurar\nPrimeiro", FONTE_PADRAO);
                    tempoInicioMensagemMs = agoraMs;
                    duracaoMensagemMs = 1500;
                    estadoAnteriorMensagem = ESTADO_PADRAO;
                    estadoAtual = ESTADO_EXIBIR_MENSAGEM_TEMPORARIA;
                }
            }
            else if (cliqueVermelho == 1) {
                if (estaConfigurado && modoOperacao != MODO_ONLINE) {
                    // Reset só no modo Online: a API precisa ser avisada de que o armário foi desvinculado
                    atualizarStatusTela("Reset so\nOnline", FONTE_PADRAO);
                    tempoInicioMensagemMs = agoraMs;
                    duracaoMensagemMs = 1500;
                    estadoAnteriorMensagem = ESTADO_PADRAO;
                    estadoAtual = ESTADO_EXIBIR_MENSAGEM_TEMPORARIA;
                }
                else if (estaConfigurado) {
                    // Botão Vermelho -> Solicitação de reset de fábrica
                    estadoAtual = ESTADO_RESET_CONFIRMAR;
                    atualizarStatusTela("Admin p/\nReset", FONTE_PADRAO);
                } else {
                    // Avisa que precisa configurar primeiro
                    atualizarStatusTela("Configurar\nPrimeiro", FONTE_PADRAO);
                    tempoInicioMensagemMs = agoraMs;
                    duracaoMensagemMs = 1500;
                    estadoAnteriorMensagem = ESTADO_PADRAO;
                    estadoAtual = ESTADO_EXIBIR_MENSAGEM_TEMPORARIA;
                }
            }
            break;
        }

        // --------------------------------------------------------------------
        // ESTADO: ESTADO_PROCESSAR_ACESSO_LOCAL
        // --------------------------------------------------------------------
        case ESTADO_PROCESSAR_ACESSO_LOCAL: {
            char tagHexBuffer[21];
            formatarUidTexto(&tagLida, tagHexBuffer);

            if (memoria_consulta_tag(&tagLida) == 1) {
                Serial.println(F("[FSM] Acesso Presencial Autorizado."));
                http_enviar_log_presencial("ACESSO_AUTORIZADO", "sucesso", tagHexBuffer);

                atualizarStatusTela("Acesso OK", FONTE_PADRAO);
                liberarTrava();
                estadoAtual = ESTADO_TRAVA_ABERTA;
            } else {
                Serial.println(F("[FSM] Acesso Presencial Negado. TAG Invalida."));
                http_enviar_log_presencial("ACESSO_NEGADO_TAG_INVALIDA", "falha", tagHexBuffer);

                atualizarStatusTela("TAG Negada", FONTE_PADRAO);
                tempoInicioMensagemMs = agoraMs;
                duracaoMensagemMs = 1500;
                estadoAnteriorMensagem = ESTADO_PADRAO;
                estadoAtual = ESTADO_EXIBIR_MENSAGEM_TEMPORARIA;
            }
            break;
        }

        // --------------------------------------------------------------------
        // ESTADO: ESTADO_TRAVA_ABERTA
        // --------------------------------------------------------------------
        case ESTADO_TRAVA_ABERTA: {
            // Sai deste estado em dois casos, sempre desligando o relé:
            //  1) A porta foi aberta (fim de curso liberado): o solenoide já cumpriu seu papel.
            //  2) Ninguém abriu a porta dentro de TEMPO_MAXIMO_TRAVA_ABERTA_MS: evita deixar o
            //     solenoide energizado indefinidamente (aquecimento) e o ESP32 preso aqui.
            // De volta ao ESTADO_PADRAO, polling e heartbeat continuam mesmo com a porta aberta;
            // o heartbeat informa porta_fechada=false enquanto ela não for fechada.
            bool portaAberta = !estaPortaFechada();
            bool tempoEsgotado = (agoraMs - tempoAberturaTravaMs >= TEMPO_MAXIMO_TRAVA_ABERTA_MS);

            if (portaAberta || tempoEsgotado) {
                fecharPorta();
                if (portaAberta) {
                    Serial.println(F("[FSM] Porta aberta. Relé da trava desligado."));
                } else {
                    Serial.println(F("[FSM] Porta não foi aberta a tempo. Trava fechada novamente."));
                }
                enviarEstadoAgora("ESTADO_PADRAO", true);
                exibirTelaPadrao();
                estadoAtual = ESTADO_PADRAO;
            }
            break;
        }

        // --------------------------------------------------------------------
        // ESTADO: ESTADO_PROCESSAR_COMANDO_REMOTO (ADICIONAR_TAG / REMOVER_TAG)
        // --------------------------------------------------------------------
        case ESTADO_PROCESSAR_COMANDO_REMOTO: {
            if (strcmp(tipoComandoRemoto, "ADICIONAR_TAG") == 0) {
                TagNfc novaTagRemota;
                if (!converterHexParaTag(tagHexRemoto, &novaTagRemota)) {
                    http_concluir_comando(comandoIdRemoto, tipoComandoRemoto, false, tagHexRemoto, "FALHA_FORMATO_TAG_INVALIDO");
                    atualizarStatusTela("Erro Hex\nTag API", FONTE_PADRAO);
                } else {
                    int resultado = memoria_adicionar_tag_direto(&novaTagRemota);
                    if (resultado == 1) {
                        http_concluir_comando(comandoIdRemoto, tipoComandoRemoto, true, tagHexRemoto, "COMANDO_ADCIONAR_TAG_SUCESSO");
                        atualizarStatusTela("TAG Add\nRemote", FONTE_PADRAO);
                    } else if (resultado == 0) {
                        // A TAG já estava na memória: o objetivo do comando (TAG autorizada) já foi
                        // atingido, então responde sucesso para API e Dashboard ficarem em sincronia.
                        http_concluir_comando(comandoIdRemoto, tipoComandoRemoto, true, tagHexRemoto, "TAG já estava cadastrada no armário.");
                        atualizarStatusTela("TAG Ja\nExiste", FONTE_PADRAO);
                    } else {
                        http_concluir_comando(comandoIdRemoto, tipoComandoRemoto, false, tagHexRemoto, "FALHA_INCLUSAO_MEMORIA_CHEIA");
                        atualizarStatusTela("Memoria\nCheia", FONTE_PADRAO);
                    }
                }
            }
            else if (strcmp(tipoComandoRemoto, "REMOVER_TAG") == 0) {
                TagNfc tagRemoverRemota;
                if (!converterHexParaTag(tagHexRemoto, &tagRemoverRemota)) {
                    http_concluir_comando(comandoIdRemoto, tipoComandoRemoto, false, tagHexRemoto, "FALHA_FORMATO_TAG_INVALIDO");
                    atualizarStatusTela("Erro Hex\nTag API", FONTE_PADRAO);
                } else {
                    int resultado = memoria_remover_tag_direto(&tagRemoverRemota);
                    if (resultado == 1) {
                        http_concluir_comando(comandoIdRemoto, tipoComandoRemoto, true, tagHexRemoto, "COMANDO_REMOVER_TAG_SUCESSO");
                        atualizarStatusTela("TAG Rmv\nRemote", FONTE_PADRAO);
                    } else {
                        // A TAG não estava na memória: o resultado desejado (TAG sem acesso) já vale,
                        // então responde sucesso para a API remover a permissão do banco também.
                        http_concluir_comando(comandoIdRemoto, tipoComandoRemoto, true, tagHexRemoto, "TAG não constava no armário.");
                        atualizarStatusTela("TAG Nao\nAchada", FONTE_PADRAO);
                    }
                }
            }

            comandoIdRemoto = 0;
            tempoInicioMensagemMs = agoraMs;
            duracaoMensagemMs = 1500;
            estadoAnteriorMensagem = ESTADO_PADRAO;
            estadoAtual = ESTADO_EXIBIR_MENSAGEM_TEMPORARIA;
            break;
        }

        // --------------------------------------------------------------------
        // ESTADO: ESTADO_LER_NOVA_TAG_REMOTO (Comando LER_NOVA_TAG da API)
        // --------------------------------------------------------------------
        case ESTADO_LER_NOVA_TAG_REMOTO: {
            if (agoraMs - tempoInicioLerNovaTagMs >= 30000) {
                Serial.println(F("[FSM] Timeout na leitura remota de TAG."));
                http_concluir_comando(comandoIdRemoto, tipoComandoRemoto, false, NULL, "FALHA_LEITOR_RFID_TIMEOUT");
                comandoIdRemoto = 0;
                
                atualizarStatusTela("Timeout\nLeitura", FONTE_PADRAO);
                tempoInicioMensagemMs = agoraMs;
                duracaoMensagemMs = 1500;
                estadoAnteriorMensagem = ESTADO_PADRAO;
                estadoAtual = ESTADO_EXIBIR_MENSAGEM_TEMPORARIA;
                break;
            }

            int8_t statusNFC = lerTagNFC(&tagLida);
            if (statusNFC == 1) {
                char tagHexCapturada[21];
                formatarUidTexto(&tagLida, tagHexCapturada);

                Serial.print(F("[FSM] TAG capturada para a API: "));
                Serial.println(tagHexCapturada);

                // A TAG lida precisa ser gravada na memória local, senão ela aparece como
                // autorizada na Dashboard mas a porta não abre ao aproximá-la.
                const ConfigSistema *cfg = memoria_obter_config();
                if (cfg != NULL && compararTags(&tagLida, &cfg->tagMaster)) {
                    http_concluir_comando(comandoIdRemoto, tipoComandoRemoto, false, tagHexCapturada, "FALHA_TAG_ADMIN_NAO_PERMITIDA");
                    atualizarStatusTela("TAG Admin\nNao Permit.", FONTE_PADRAO);
                } else {
                    int resultado = memoria_adicionar_tag_direto(&tagLida);
                    if (resultado >= 0) {
                        // 1 = adicionada agora, 0 = já estava cadastrada: nos dois casos a TAG fica autorizada
                        http_concluir_comando(comandoIdRemoto, tipoComandoRemoto, true, tagHexCapturada, "COMANDO_LER_NOVA_TAG_SUCESSO");
                        atualizarStatusTela("TAG Lida\nSucesso!", FONTE_PADRAO);
                    } else {
                        http_concluir_comando(comandoIdRemoto, tipoComandoRemoto, false, tagHexCapturada, "FALHA_INCLUSAO_MEMORIA_CHEIA");
                        atualizarStatusTela("Memoria\nCheia", FONTE_PADRAO);
                    }
                }
                comandoIdRemoto = 0;

                tempoInicioMensagemMs = agoraMs;
                duracaoMensagemMs = 1500;
                estadoAnteriorMensagem = ESTADO_PADRAO;
                estadoAtual = ESTADO_EXIBIR_MENSAGEM_TEMPORARIA;
            }
            else if (statusNFC == -1) {
                http_concluir_comando(comandoIdRemoto, tipoComandoRemoto, false, NULL, "FALHA_LEITOR_RFID_HARDWARE");
                comandoIdRemoto = 0;

                atualizarStatusTela("Erro RFID\nHardware", FONTE_PADRAO);
                tempoInicioMensagemMs = agoraMs;
                duracaoMensagemMs = 1500;
                estadoAnteriorMensagem = ESTADO_PADRAO;
                estadoAtual = ESTADO_EXIBIR_MENSAGEM_TEMPORARIA;
            }

            if (cliqueVermelho == 1) {
                http_concluir_comando(comandoIdRemoto, tipoComandoRemoto, false, NULL, "FALHA_LEITOR_RFID_TIMEOUT");
                comandoIdRemoto = 0;
                atualizarStatusTela("Cancelado", FONTE_PADRAO);
                tempoInicioMensagemMs = agoraMs;
                duracaoMensagemMs = 1000;
                estadoAnteriorMensagem = ESTADO_PADRAO;
                estadoAtual = ESTADO_EXIBIR_MENSAGEM_TEMPORARIA;
            }
            break;
        }

        // --------------------------------------------------------------------
        // ESTADO: ESTADO_EXIBIR_MENSAGEM_TEMPORARIA
        // --------------------------------------------------------------------
        case ESTADO_EXIBIR_MENSAGEM_TEMPORARIA: {
            if (agoraMs - tempoInicioMensagemMs >= duracaoMensagemMs) {
                exibirTelaPadrao();
                estadoAtual = estadoAnteriorMensagem;
            }
            break;
        }

        // --------------------------------------------------------------------
        // ESTADO: ESTADO_GERENCIAR_TAG (Apresentação da TAG Admin Presencial)
        // --------------------------------------------------------------------
        case ESTADO_GERENCIAR_TAG: {
            int8_t statusNFC = lerTagNFC(&tagLida);
            if (statusNFC == 1) {
                const ConfigSistema *cfg = memoria_obter_config();
                if (cfg != NULL && compararTags(&tagLida, &cfg->tagMaster)) {
                    atualizarStatusTela("Admin OK!\nAprox. TAG", FONTE_PADRAO);
                    estadoAtual = ESTADO_AGUARDAR_NOVA_TAG;
                } else {
                    char tagHexBuffer[21];
                    formatarUidTexto(&tagLida, tagHexBuffer);

                    http_enviar_log_presencial("GERENCIAR_TAG_NEGADO_TAG_ADMIN_INVALIDA", "falha", tagHexBuffer);

                    atualizarStatusTela("TAG Admin\nInvalida", FONTE_PADRAO);
                    tempoInicioMensagemMs = agoraMs;
                    duracaoMensagemMs = 1500;
                    estadoAnteriorMensagem = ESTADO_PADRAO;
                    estadoAtual = ESTADO_EXIBIR_MENSAGEM_TEMPORARIA;
                }
            }

            if (cliqueVermelho == 1) {
                exibirTelaPadrao();
                estadoAtual = ESTADO_PADRAO;
            }
            break;
        }

        // --------------------------------------------------------------------
        // ESTADO: ESTADO_AGUARDAR_NOVA_TAG (Toggle Presencial com Botão Verde)
        // --------------------------------------------------------------------
        case ESTADO_AGUARDAR_NOVA_TAG: {
            int8_t statusNFC = lerTagNFC(&tagLida);
            if (statusNFC == 1) {
                const ConfigSistema *cfg = memoria_obter_config();
                if (cfg != NULL) {
                    int resultado = memoria_add_rmv_tag(&cfg->tagMaster, &tagLida);

                    // A alteração entra na fila de sincronização (salva na flash). No modo Online
                    // ela é enviada na hora; nos modos Offline/Semi-online, quando voltar ao Online.
                    if (resultado == 1) {
                        memoria_pendencia_registrar(&tagLida, PENDENCIA_INCLUSAO);
                        sincronizarTagsPendentes();
                        atualizarStatusTela("TAG Add\nLocal", FONTE_PADRAO);
                    } else if (resultado == 0) {
                        memoria_pendencia_registrar(&tagLida, PENDENCIA_EXCLUSAO);
                        sincronizarTagsPendentes();
                        atualizarStatusTela("TAG Rmv\nLocal", FONTE_PADRAO);
                    } else {
                        atualizarStatusTela("Erro\nCadastro", FONTE_PADRAO);
                    }
                }

                tempoInicioMensagemMs = agoraMs;
                duracaoMensagemMs = 1500;
                estadoAnteriorMensagem = ESTADO_PADRAO;
                estadoAtual = ESTADO_EXIBIR_MENSAGEM_TEMPORARIA;
            }

            if (cliqueVermelho == 1) {
                exibirTelaPadrao();
                estadoAtual = ESTADO_PADRAO;
            }
            break;
        }

        // --------------------------------------------------------------------
        // ESTADO: ESTADO_BLUETOOTH (Recepção de Comandos de Setup)
        // --------------------------------------------------------------------
        case ESTADO_BLUETOOTH: {
            int statusBt = bt_ler_entradas(&cfgS);
            
            if (statusBt == 2) {
                bt_desligar();
                estadoAtual = ESTADO_SOLICITAR_TAG_ADMIN_BT;
                atualizarStatusTela("Cad. TAG\nAdmin", FONTE_PADRAO);
            }

            if (cliqueVermelho == 1) {
                bt_desligar();
                exibirTelaPadrao();
                estadoAtual = ESTADO_PADRAO;
            }
            break;
        }

        // --------------------------------------------------------------------
        // ESTADO: ESTADO_SOLICITAR_TAG_ADMIN_BT (Vinculação de Tag Master)
        // --------------------------------------------------------------------
        case ESTADO_SOLICITAR_TAG_ADMIN_BT: {
            int8_t statusNFC = lerTagNFC(&tagLida);
            if (statusNFC == 1) {
                copiarTag(&cfgS.tagMaster, &tagLida);
                memoria_configurar(&cfgS);

                atualizarStatusTela("Conectando\nWi-Fi...", FONTE_PADRAO);
                wifi_conectar(&cfgS.wifi);

                // Se a API estiver online, o armário é registrado agora; senão o registro
                // acontece automaticamente quando ele entrar no modo Online.
                atualizarStatusTela("Checando\nAPI...", FONTE_PADRAO);
                reavaliarModoOperacao();

                if (modoOperacao == MODO_ONLINE) {
                    atualizarStatusTela("Admin & Reg.\nSalvos!", FONTE_PADRAO);
                } else {
                    atualizarStatusTela("Salvo\nSem API", FONTE_PADRAO);
                }
                tempoInicioMensagemMs = agoraMs;
                duracaoMensagemMs = 1500;
                estadoAnteriorMensagem = ESTADO_PADRAO;
                estadoAtual = ESTADO_EXIBIR_MENSAGEM_TEMPORARIA;
            }

            if (cliqueVermelho == 1) {
                atualizarStatusTela("Nao Config\nBtn. Azul", FONTE_PADRAO);
                estadoAtual = ESTADO_PADRAO;
            }
            break;
        }

        // --------------------------------------------------------------------
        // ESTADO: ESTADO_RESET_CONFIRMAR (Solicitação de Admin para Reset)
        // --------------------------------------------------------------------
        case ESTADO_RESET_CONFIRMAR: {
            int8_t statusNFC = lerTagNFC(&tagLida);
            if (statusNFC == 1) {
                const ConfigSistema *cfg = memoria_obter_config();
                if (cfg != NULL && compararTags(&tagLida, &cfg->tagMaster)) {
                    atualizarStatusTela("Reset?\nA:SIM V:NAO", FONTE_PADRAO);
                    estadoAtual = ESTADO_RESET;
                } else {
                    char tagHexBuffer[21];
                    formatarUidTexto(&tagLida, tagHexBuffer);

                    http_enviar_log_presencial("RESET_NEGADO_TAG_ADMIN_INVALIDA", "falha", tagHexBuffer);

                    atualizarStatusTela("Admin\nNegado", FONTE_PADRAO);
                    tempoInicioMensagemMs = agoraMs;
                    duracaoMensagemMs = 1500;
                    estadoAnteriorMensagem = ESTADO_PADRAO;
                    estadoAtual = ESTADO_EXIBIR_MENSAGEM_TEMPORARIA;
                }
            }

            if (cliqueVermelho == 1) {
                exibirTelaPadrao();
                estadoAtual = ESTADO_PADRAO;
            }
            break;
        }

        // --------------------------------------------------------------------
        // ESTADO: ESTADO_RESET (Execução de Reset de Fábrica)
        // --------------------------------------------------------------------
        case ESTADO_RESET: {
            if (cliqueAzul == 1) {
                Serial.println(F("[FSM] Executando Reset de Fábrica..."));
                atualizarStatusTela("Resetando\nAPI & RAM...", FONTE_PADRAO);

                // Só apaga a memória local se a API confirmou o desvinculo; caso contrário
                // a API continuaria considerando este armário ativo.
                if (http_enviar_reset_fabrica()) {
                    memoria_reset_sistema();
                    reavaliarModoOperacao();
                    atualizarStatusTela("Reset Concl.\nIniciando", FONTE_PADRAO);
                } else {
                    atualizarStatusTela("Reset\nFalhou", FONTE_PADRAO);
                }
                tempoInicioMensagemMs = agoraMs;
                duracaoMensagemMs = 1500;
                estadoAnteriorMensagem = ESTADO_PADRAO;
                estadoAtual = ESTADO_EXIBIR_MENSAGEM_TEMPORARIA;
            } 
            else if (cliqueVermelho == 1) {
                exibirTelaPadrao();
                estadoAtual = ESTADO_PADRAO;
            }
            break;
        }
    }
}