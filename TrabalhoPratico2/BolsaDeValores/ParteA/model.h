
#ifndef MODEL_H
#define MODEL_H

#include <errno.h>
#include <pthread.h>

/* Modelo do mercado: contas, recursos e ordens. */

/* Constantes de configuração */

#define N_CONTAS 8
#define N_ACOES 4
#define N_CORRETORAS 2
#define N_ORDENS_MAX 64
#define N_ORDENS_TOTAL_MAX (N_ACOES * N_ORDENS_MAX)

#define TIMEOUT_ORDEM_SEG 5
#define TIMEOUT_FUNDOS_SEG 5

/* Tipos de dados */

typedef enum {
    ORDEM_LIVRE,
    ORDEM_PENDENTE,
    ORDEM_EXECUTADA,
    ORDEM_ABORTADA
} EstadoOrdem;

typedef enum {
    ORDEM_COMPRA,
    ORDEM_VENDA
} TipoOrdem;

/* Cada ordem é identificada pela ação e pelo seu ID. */
typedef struct {
    int id;
    int conta_id;
    TipoOrdem tipo;
    int acao;
    int qtd;
    long long preco;
    EstadoOrdem estado;
} Ordem;

/* Livro de ordens de uma ação. */
typedef struct {
    Ordem ordens[N_ORDENS_MAX];
    int proximo_id;
    pthread_mutex_t lock;
    pthread_cond_t cond;
} LivroOrdens;

/* Informação dos recursos de uma conta. */
typedef struct {
    int conta_id;
    long long saldo_disponivel;
    long long saldo_reservado;
    long long fundos_pedidos;
    int acoes_disponiveis[N_ACOES];
    int acoes_reservadas[N_ACOES];
} EstadoRecursos;

/*
 * Conta de um investidor.
 * Os campos devem ser acedidos através das funções do modelo,
 * para evitar alterações ao mesmo tempo por várias threads.
 */
struct Conta {
    int id;
    int corretora;

    long long saldo;
    long long saldo_reservado;

    int acoes[N_ACOES];
    int acoes_reservadas[N_ACOES];

    pthread_mutex_t lock;
    pthread_cond_t cond_fundos;

    long long fundos_pedidos;
};

/* Inicialização e consulta do mercado */

int mercado_init(long long saldo_inicial, int acoes_iniciais);
void mercado_imprimir(void);
void mercado_destroy(void);

/* Operações sobre contas */

struct Conta *conta_obter(int id);

int conta_reservar_fundos(struct Conta *c, long long valor);
int conta_libertar_fundos(struct Conta *c, long long valor);

int conta_reservar_acoes(struct Conta *c, int acao, int qtd);
int conta_libertar_acoes(struct Conta *c, int acao, int qtd);

/* Gestão de ordens */

int ordem_submeter(int conta_id, TipoOrdem tipo, int acao,
                   int qtd, long long preco, int *id_ordem);

int ordens_pendentes_obter(Ordem *destino, int capacidade);
int ordem_abortar(int acao, int id_ordem);
int ordem_esperar(int acao, int id_ordem);

int ordens_executar(int acao, int id_compra, int id_venda,
                    long long preco_execucao);

/* Consulta de recursos */

int recursos_obter(EstadoRecursos *destino, int capacidade);

#endif

