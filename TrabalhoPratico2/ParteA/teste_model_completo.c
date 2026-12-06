
#define _XOPEN_SOURCE 700

#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <time.h>
#include "model.h"
#include "logger.h"

#define CHECK(condicao) do {                                      \
    if (!(condicao)) {                                            \
        fprintf(stderr, "FALHOU na linha %d: %s\n",               \
                __LINE__, #condicao);                            \
        exit(EXIT_FAILURE);                                      \
    }                                                             \
} while (0)

/* ARGUMENTOS DAS THREADS */

typedef struct {
    int conta;
    int id;
    int resultado;
} SubmissaoArgs;

typedef struct {
    int acao;
    int id;
    int estado;
} EsperaArgs;

typedef struct {
    int acao;
    int id_compra;
    int id_venda;
    long long preco;
    pthread_barrier_t *barreira;
    int resultado;
} ExecucaoArgs;


/* FUNÇÕES AUXILIARES */

static void pausa_curta(void) {
    struct timespec tempo = {0, 200000000};
    nanosleep(&tempo, NULL);
}

static void verificar_saldo(int id, long long saldo,
                            long long reservado) {
    struct Conta *c = conta_obter(id);
    CHECK(c != NULL);

    CHECK(pthread_mutex_lock(&c->lock) == 0);

    int correto =
        c->saldo == saldo &&
        c->saldo_reservado == reservado;

    pthread_mutex_unlock(&c->lock);

    CHECK(correto);
}

static void verificar_acao(int id, int acao,
                           int disponivel, int reservado) {
    struct Conta *c = conta_obter(id);
    CHECK(c != NULL);

    CHECK(pthread_mutex_lock(&c->lock) == 0);

    int correto =
        c->acoes[acao] == disponivel &&
        c->acoes_reservadas[acao] == reservado;

    pthread_mutex_unlock(&c->lock);

    CHECK(correto);
}

static void *submeter_thread(void *arg) {
    SubmissaoArgs *a = arg;

    a->resultado = ordem_submeter(
        a->conta, ORDEM_COMPRA, 3, 1, 10, &a->id
    );

    return NULL;
}

static void *esperar_thread(void *arg) {
    EsperaArgs *a = arg;

    a->estado = ordem_esperar(a->acao, a->id);

    return NULL;
}

static void *executar_thread(void *arg) {
    ExecucaoArgs *a = arg;

    int ret = pthread_barrier_wait(a->barreira);

    if (ret != 0 && ret != PTHREAD_BARRIER_SERIAL_THREAD) {
        a->resultado = -1;
        return NULL;
    }

    a->resultado = ordens_executar(
        a->acao,
        a->id_compra,
        a->id_venda,
        a->preco
    );

    return NULL;
}

/* TESTE 1: COMPRAS, VENDAS, VALIDAÇÕES E ABORTO */

static void testar_operacoes_basicas(void) {
    CHECK(mercado_init(1000, 10) == 0);

    int id_compra;
    int id_venda;
    int id_aborto;

    /* Verificar operações inválidas */
    CHECK(ordem_submeter(
        0, ORDEM_COMPRA, 0, 2, 600, &id_compra
    ) == -1);

    CHECK(ordem_submeter(
        0, ORDEM_VENDA, 0, 11, 10, &id_venda
    ) == -1);

    CHECK(ordem_submeter(
        0, ORDEM_COMPRA, N_ACOES, 1, 10, &id_compra
    ) == -1);

    /* Submeter uma compra e uma venda */
    CHECK(ordem_submeter(
        0, ORDEM_COMPRA, 0, 2, 100, &id_compra
    ) == 0);

    CHECK(ordem_submeter(
        1, ORDEM_VENDA, 0, 2, 80, &id_venda
    ) == 0);

    /* Consultar as ordens pendentes */
    Ordem pendentes[N_ORDENS_TOTAL_MAX];

    CHECK(ordens_pendentes_obter(pendentes, 1) == -1);

    CHECK(ordens_pendentes_obter(
        pendentes, N_ORDENS_TOTAL_MAX
    ) == 2);

    /* Um preço inválido não deve executar a transação */
    CHECK(ordens_executar(
        0, id_compra, id_venda, 101
    ) == -1);

    CHECK(ordens_pendentes_obter(
        pendentes, N_ORDENS_TOTAL_MAX
    ) == 2);

    /* Executar a transação */
    CHECK(ordens_executar(
        0, id_compra, id_venda, 90
    ) == 0);

    CHECK(ordem_esperar(0, id_compra) == ORDEM_EXECUTADA);
    CHECK(ordem_esperar(0, id_venda) == ORDEM_EXECUTADA);

    /* Confirmar os saldos */
    verificar_saldo(0, 820, 0);
    verificar_saldo(1, 1180, 0);

    /* Confirmar as ações */
    verificar_acao(0, 0, 12, 0);
    verificar_acao(1, 0, 8, 0);

    /* Testar o aborto de uma ordem */
    CHECK(ordem_submeter(
        0, ORDEM_COMPRA, 1, 1, 50, &id_aborto
    ) == 0);

    CHECK(ordem_abortar(1, id_aborto) == 0);

    /* Não deve ser possível abortar novamente */
    CHECK(ordem_abortar(1, id_aborto) == -1);

    CHECK(ordem_esperar(1, id_aborto) == ORDEM_ABORTADA);

    /* O dinheiro deve ter sido devolvido */
    verificar_saldo(0, 820, 0);

    mercado_destroy();

    printf("1. Operacoes basicas e aborto: OK\n");
}


/* TESTE 2: LIVRO CHEIO E REUTILIZACAO DE POSICOES */

static void testar_livro_cheio(void) {
    CHECK(mercado_init(1000, 10) == 0);

    int ids[N_ORDENS_MAX];

    /* Ocupar as 64 posições */
    for (int i = 0; i < N_ORDENS_MAX; i++) {
        CHECK(ordem_submeter(
            0, ORDEM_COMPRA, 2, 1, 1, &ids[i]
        ) == 0);
    }

    verificar_saldo(0, 936, 64);

    /* A 65.ª ordem deve ser rejeitada */
    int id_extra;

    CHECK(ordem_submeter(
        0, ORDEM_COMPRA, 2, 1, 1, &id_extra
    ) == -1);

    /* A tentativa falhada não deve deixar dinheiro reservado */
    verificar_saldo(0, 936, 64);

    /* Abortar todas as ordens */
    for (int i = 0; i < N_ORDENS_MAX; i++) {
        CHECK(ordem_abortar(2, ids[i]) == 0);
    }

    /* Receber os resultados e libertar as posições */
    for (int i = 0; i < N_ORDENS_MAX; i++) {
        CHECK(ordem_esperar(2, ids[i]) == ORDEM_ABORTADA);
    }

    verificar_saldo(0, 1000, 0);

    /* Confirmar que já podemos reutilizar uma posição */
    int novo_id;

    CHECK(ordem_submeter(
        0, ORDEM_COMPRA, 2, 1, 1, &novo_id
    ) == 0);

    CHECK(ordem_abortar(2, novo_id) == 0);

    CHECK(ordem_esperar(2, novo_id) == ORDEM_ABORTADA);

    verificar_saldo(0, 1000, 0);

    mercado_destroy();

    printf("2. Livro cheio e reutilizacao: OK\n");
}


/* TESTE 3: SUBMISSOES SIMULTANEAS E DESPERTAR DE THREADS */

static void testar_threads_submissao(void) {
    CHECK(mercado_init(1000, 10) == 0);

    pthread_t threads[N_CONTAS];
    SubmissaoArgs args[N_CONTAS];

    /* Oito contas submetem ordens simultaneamente */
    for (int i = 0; i < N_CONTAS; i++) {
        args[i].conta = i;
        args[i].id = -1;
        args[i].resultado = -1;

        CHECK(pthread_create(
            &threads[i], NULL, submeter_thread, &args[i]
        ) == 0);
    }

    for (int i = 0; i < N_CONTAS; i++) {
        CHECK(pthread_join(threads[i], NULL) == 0);
        CHECK(args[i].resultado == 0);
        CHECK(args[i].id > 0);
    }

    /* Os IDs atribuídos têm de ser únicos dentro do livro */
    for (int i = 0; i < N_CONTAS; i++) {
        for (int j = i + 1; j < N_CONTAS; j++) {
            CHECK(args[i].id != args[j].id);
        }
    }

    Ordem pendentes[N_ORDENS_TOTAL_MAX];

    CHECK(ordens_pendentes_obter(
        pendentes, N_ORDENS_TOTAL_MAX
    ) == N_CONTAS);

    /* Criar threads à espera dos resultados */
    pthread_t esperas[N_CONTAS];
    EsperaArgs espera_args[N_CONTAS];

    for (int i = 0; i < N_CONTAS; i++) {
        espera_args[i].acao = 3;
        espera_args[i].id = args[i].id;
        espera_args[i].estado = -1;

        CHECK(pthread_create(
            &esperas[i], NULL, esperar_thread, &espera_args[i]
        ) == 0);
    }

    pausa_curta();

    /* Abortar as ordens e acordar as threads */
    for (int i = 0; i < N_CONTAS; i++) {
        CHECK(ordem_abortar(3, args[i].id) == 0);
    }

    for (int i = 0; i < N_CONTAS; i++) {
        CHECK(pthread_join(esperas[i], NULL) == 0);
        CHECK(espera_args[i].estado == ORDEM_ABORTADA);
        verificar_saldo(i, 1000, 0);
    }

    mercado_destroy();

    printf("3. Submissoes simultaneas e esperas: OK\n");
}


/* TESTE 4: TRANSACOES CONCORRENTES EM SENTIDOS OPOSTOS */

static void testar_transacoes_concorrentes(void) {
    CHECK(mercado_init(1000, 10) == 0);

    int compra0, venda0;
    int compra1, venda1;

    /*
     * Transacao 1:
     * Conta 0 compra ação 0 à conta 1.
     */
    CHECK(ordem_submeter(
        0, ORDEM_COMPRA, 0, 2, 100, &compra0
    ) == 0);

    CHECK(ordem_submeter(
        1, ORDEM_VENDA, 0, 2, 80, &venda0
    ) == 0);

    /*
     * Transacao 2:
     * Conta 1 compra ação 1 à conta 0.
     */
    CHECK(ordem_submeter(
        1, ORDEM_COMPRA, 1, 3, 100, &compra1
    ) == 0);

    CHECK(ordem_submeter(
        0, ORDEM_VENDA, 1, 3, 80, &venda1
    ) == 0);

    /* Criar quatro threads à espera das ordens */
    pthread_t esperas[4];

    EsperaArgs espera_args[4] = {
        {0, compra0, -1},
        {0, venda0, -1},
        {1, compra1, -1},
        {1, venda1, -1}
    };

    for (int i = 0; i < 4; i++) {
        CHECK(pthread_create(
            &esperas[i], NULL, esperar_thread, &espera_args[i]
        ) == 0);
    }

    pausa_curta();

    /*
     * As duas transações começam simultaneamente.
     * Uma utiliza o livro 0 e outra utiliza o livro 1.
     * Ambas precisam das contas 0 e 1.
     */
    pthread_barrier_t barreira;

    CHECK(pthread_barrier_init(&barreira, NULL, 3) == 0);

    pthread_t execucoes[2];

    ExecucaoArgs exec_args[2] = {
        {0, compra0, venda0, 90, &barreira, -1},
        {1, compra1, venda1, 90, &barreira, -1}
    };

    for (int i = 0; i < 2; i++) {
        CHECK(pthread_create(
            &execucoes[i], NULL, executar_thread, &exec_args[i]
        ) == 0);
    }

    int ret = pthread_barrier_wait(&barreira);

    CHECK(ret == 0 || ret == PTHREAD_BARRIER_SERIAL_THREAD);

    for (int i = 0; i < 2; i++) {
        CHECK(pthread_join(execucoes[i], NULL) == 0);
        CHECK(exec_args[i].resultado == 0);
    }

    CHECK(pthread_barrier_destroy(&barreira) == 0);

    /* As quatro threads devem ter sido acordadas */
    for (int i = 0; i < 4; i++) {
        CHECK(pthread_join(esperas[i], NULL) == 0);
        CHECK(espera_args[i].estado == ORDEM_EXECUTADA);
    }

    /*
     * Conta 0:
     * Compra 2 ações da ação 0.
     * Vende 3 ações da ação 1.
     * Saldo final: 1090.
     */
    verificar_saldo(0, 1090, 0);
    verificar_acao(0, 0, 12, 0);
    verificar_acao(0, 1, 7, 0);

    /*
     * Conta 1:
     * Vende 2 ações da ação 0.
     * Compra 3 ações da ação 1.
     * Saldo final: 910.
     */
    verificar_saldo(1, 910, 0);
    verificar_acao(1, 0, 8, 0);
    verificar_acao(1, 1, 13, 0);

    mercado_destroy();

    printf("4. Transacoes concorrentes e mutexes: OK\n");
}


/* PROGRAMA PRINCIPAL */

int main(void) {
    if (logger_init("teste_model.log") != 0) {
        fprintf(stderr, "Erro ao inicializar logger\n");
        return EXIT_FAILURE;
    }

    testar_operacoes_basicas();
    testar_livro_cheio();
    testar_threads_submissao();
    testar_transacoes_concorrentes();

    logger_close();

    printf("\nTODOS OS TESTES PASSARAM!\n");

    return 0;
}
