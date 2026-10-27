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
        atualizarStatusTela("Padrao\nAprox. TAG", FONTE_PADRAO);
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

                // Disparo periódico do Heartbeat (a cada 15 segundos)
                if (agoraMs - tempoUltimoHeartbeatMs >= INTERVALO_HEARTBEAT_MS) {
                    tempoUltimoHeartbeatMs = agoraMs;
                    http_enviar_estado_heartbeat("ESTADO_PADRAO");
                }

                // Disparo periódico do Polling de Comandos (a cada 2 segundos)
                if (agoraMs - tempoUltimoPollingMs >= INTERVALO_POLLING_MS) {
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
                                abrirPorta();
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
                // Botão Azul -> ÚNICO botão funcional quando não configurado! Inicia Setup (Terminal/BT)
                estadoAtual = ESTADO_BLUETOOTH;
                bt_inicializar("SmartLock_Setup");
                atualizarStatusTela("Modo BT\nAguardando", FONTE_PADRAO);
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
                if (estaConfigurado) {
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
                abrirPorta();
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
            if (!estaPortaFechada()) {
                fecharPorta();
            }

            if (estaPortaFechada() && !obterEstadoTrava()) {
                Serial.println(F("[FSM] Porta reencostada. Finalizando ciclo do solenoide."));

                if (comandoIdRemoto > 0) {
                    http_concluir_comando(comandoIdRemoto, tipoComandoRemoto, true, NULL, "COMANDO_ABRIR_PORTA_SUCESSO");
                    comandoIdRemoto = 0;
                }

                atualizarStatusTela("Padrao\nAprox. TAG", FONTE_PADRAO);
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
                        http_concluir_comando(comandoIdRemoto, tipoComandoRemoto, false, tagHexRemoto, "FALHA_INCLUSAO_TAG_JA_EXISTE");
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
                        http_concluir_comando(comandoIdRemoto, tipoComandoRemoto, false, tagHexRemoto, "FALHA_REMOVER_TAG");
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

                http_concluir_comando(comandoIdRemoto, tipoComandoRemoto, true, tagHexCapturada, "COMANDO_LER_NOVA_TAG_SUCESSO");
                comandoIdRemoto = 0;

                atualizarStatusTela("TAG Lida\nSucesso!", FONTE_PADRAO);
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
                const ConfigSistema *cfg = memoria_obter_config();
                if (cfg != NULL && cfg->configurado) {
                    atualizarStatusTela("Padrao\nAprox. TAG", FONTE_PADRAO);
                } else {
                    atualizarStatusTela("Nao Config\nBtn. Azul", FONTE_PADRAO);
                }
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
                atualizarStatusTela("Padrao\nAprox. TAG", FONTE_PADRAO);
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
                    char tagHexBuffer[21];
                    formatarUidTexto(&tagLida, tagHexBuffer);

                    int resultado = memoria_add_rmv_tag(&cfg->tagMaster, &tagLida);

                    if (resultado == 1) {
                        http_sincronizar_inclusao_local_tag(tagHexBuffer);
                        atualizarStatusTela("TAG Add\nLocal", FONTE_PADRAO);
                    } else if (resultado == 0) {
                        http_sincronizar_exclusao_local_tag(tagHexBuffer);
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
                atualizarStatusTela("Padrao\nAprox. TAG", FONTE_PADRAO);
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
                const ConfigSistema *cfg = memoria_obter_config();
                if (cfg != NULL && cfg->configurado) {
                    atualizarStatusTela("Padrao\nAprox. TAG", FONTE_PADRAO);
                } else {
                    atualizarStatusTela("Nao Config\nBtn. Azul", FONTE_PADRAO);
                }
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

                atualizarStatusTela("Registrando\nna API...", FONTE_PADRAO);
                http_registrar_provisionamento();

                atualizarStatusTela("Admin & Reg.\nSalvos!", FONTE_PADRAO);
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
                atualizarStatusTela("Padrao\nAprox. TAG", FONTE_PADRAO);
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

                http_enviar_reset_fabrica();
                memoria_reset_sistema();

                atualizarStatusTela("Reset Concl.\nIniciando", FONTE_PADRAO);
                tempoInicioMensagemMs = agoraMs;
                duracaoMensagemMs = 1500;
                estadoAnteriorMensagem = ESTADO_PADRAO;
                estadoAtual = ESTADO_EXIBIR_MENSAGEM_TEMPORARIA;
            } 
            else if (cliqueVermelho == 1) {
                atualizarStatusTela("Padrao\nAprox. TAG", FONTE_PADRAO);
                estadoAtual = ESTADO_PADRAO;
            }
            break;
        }
    }
}