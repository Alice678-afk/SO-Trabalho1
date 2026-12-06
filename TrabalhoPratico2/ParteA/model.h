#ifndef MODEL_H
#define MODEL_H

#include <pthread.h>

/* CONSTANTES DE CONFIGURAÇÃO                                                */

#define N_CONTAS     8  /**< Número total de contas no sistema */
#define N_ACOES      4  /**< Número de tipos de ações disponíveis */
#define N_CORRETORAS 2  /**< Número de corretoras ativas */
#define N_ORDENS_MAX  64 /**< Número máximo de ordens guardadas por livro */
#define N_ORDENS_TOTAL_MAX (N_ACOES * N_ORDENS_MAX) /**< Número máximo de ordens no mercado */
#define TIMEOUT_ORDEM_SEG 5 /**< Tempo máximo de espera por uma ordem (em segundos) */
#define TIMEOUT_FUNDOS_SEG 5 /**< Tempo máximo de espera por fundos reservados (em segundos) */

/* ESTRUTURAS DE DADOS                                                       */

/**
 * @brief Representa o estado de uma ordem de compra ou venda no mercado.
 */
typedef enum {
    ORDEM_LIVRE,
    ORDEM_PENDENTE,
    ORDEM_EXECUTADA,
    ORDEM_ABORTADA,
} EstadoOrdem;

typedef enum {
    ORDEM_COMPRA,
    ORDEM_VENDA
} TipoOrdem;

/** @brief Uma ordem de compra ou venda. */
typedef struct {
    int id;
    int conta_id;
    TipoOrdem tipo;
    int acao;
    int qtd;
    long long preco;
    EstadoOrdem estado;
} Ordem;

typedef struct {
    Ordem ordens[N_ORDENS_MAX];
    int proximo_id;
    pthread_mutex_t lock;
    pthread_cond_t cond;
} LivroOrdens;

typedef struct {
    int conta_id;

    long long saldo_disponivel;
    long long saldo_reservado;
    long long fundos_pedidos;

    int acoes_disponiveis[N_ACOES];
    int acoes_reservadas[N_ACOES];
} EstadoRecursos;

/**
 * @brief Representa a conta de um investidor e os seus ativos.
 */
struct Conta {
    int id;
    int corretora;
    
    long long saldo;            /**< Saldo disponível para compras */
    long long saldo_reservado;  /**< Saldo preso em ordens pendentes */
    
    int acoes[N_ACOES];            /**< Ações disponíveis para venda */
    int acoes_reservadas[N_ACOES]; /**< Ações presas em ordens pendentes */
    
    pthread_mutex_t lock; /**< Mutex para garantir acesso thread-safe à conta */

    pthread_cond_t cond_fundos;
    long long fundos_pedidos;
};

/* GESTÃO DO MERCADO                                                         */

/**
 * @brief Inicializa o estado global do mercado e as respetivas contas.
 * @return 0 em caso de sucesso, ou -1 em caso de erro.
 */
int mercado_init(long long saldo_inicial, int acoes_iniciais);

/**
 * @brief Imprime no ecrã o estado atual de todas as contas e ativos.
 */
void mercado_imprimir(void);

/**
 *  * @brief Destrói os mutexes e as variáveis de condição do mercado.
 */
void mercado_destroy(void);

/* OPERAÇÕES SOBRE CONTAS                                                    */

/**
 * @brief Obtém um ponteiro para a conta correspondente ao ID fornecido.
 * @return Ponteiro para a struct Conta, ou NULL se o ID for inválido.
 */
struct Conta *conta_obter(int id);

/**
 * @brief Passa um valor do saldo disponível para o saldo reservado.
 * Nota: A função bloqueia e desbloqueia internamente o mutex da conta.
 * @return 0 se correr bem, -1 se não houver saldo ou os dados forem inválidos.
 */
int conta_reservar_fundos(struct Conta *c, long long valor);

/**
 * @brief Devolve um valor do saldo reservado para o saldo disponível.
 * Nota: A função bloqueia e desbloqueia internamente o mutex da conta.
 * @return 0 se correr bem, -1 em caso de erro.
 */
int conta_libertar_fundos(struct Conta *c, long long valor);

/**
 * @brief Passa ações disponíveis para reservadas (para ordens de venda).
 * Nota: A função bloqueia e desbloqueia internamente o mutex da conta.
 * @return 0 se correr bem, -1 se não houver ações suficientes ou dados inválidos.
 */
int conta_reservar_acoes(struct Conta *c, int acao, int qtd);

/**
 * @brief Devolve ações reservadas para disponíveis (ex: ordem cancelada).
 * Nota: A função bloqueia e desbloqueia internamente o mutex da conta.
 * @return 0 se correr bem, -1 em caso de erro.
 */
int conta_libertar_acoes(struct Conta *c, int acao, int qtd);

/* GESTÃO DE ORDENS */

int ordem_submeter(int conta_id, TipoOrdem tipo, int acao,
                   int qtd, long long preco, int *id_ordem);

int ordens_pendentes_obter(Ordem *destino, int capacidade);

int ordem_abortar(int acao, int id_ordem);

int ordem_esperar(int acao, int id_ordem);

int ordens_executar(int acao, int id_compra, int id_venda,
                    long long preco_execucao);

int recursos_obter(EstadoRecursos *destino, int capacidade);

#endif /* MODEL_H */