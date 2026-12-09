
#define _XOPEN_SOURCE 700

#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <time.h>
#include <errno.h>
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

typedef struct {
    struct Conta *conta;
    long long valor;
    int resultado;
} ReservaArgs;

/* FUNÇÕES AUXILIARES */

static void pausa_curta(void) {
    struct timespec tempo = {0, 10000000};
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

    CHECK(pthread_mutex_unlock(&c->lock) == 0);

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

    CHECK(pthread_mutex_unlock(&c->lock) == 0);

    CHECK(correto);
}

static void verificar_invariantes(void) {
    EstadoRecursos recursos[N_CONTAS];

    CHECK(recursos_obter(recursos, N_CONTAS) == N_CONTAS);

    long long total_dinheiro = 0;
    int total_acoes[N_ACOES] = {0};

    for (int i = 0; i < N_CONTAS; i++) {
        total_dinheiro += recursos[i].saldo_disponivel;
        total_dinheiro += recursos[i].saldo_reservado;

        for (int a = 0; a < N_ACOES; a++) {
            total_acoes[a] += recursos[i].acoes_disponiveis[a];
            total_acoes[a] += recursos[i].acoes_reservadas[a];
        }
    }

    CHECK(total_dinheiro == N_CONTAS * 1000);

    for (int a = 0; a < N_ACOES; a++) {
        CHECK(total_acoes[a] == N_CONTAS * 10);
    }
}

static void esperar_pedido_fundos(struct Conta *c) {
    int encontrado = 0;

    for (int i = 0; i < 200; i++) {
        CHECK(pthread_mutex_lock(&c->lock) == 0);

        encontrado = c->fundos_pedidos > 0;

        CHECK(pthread_mutex_unlock(&c->lock) == 0);

        if (encontrado) {
            break;
        }

        pausa_curta();
    }

    CHECK(encontrado);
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

static void *reservar_thread(void *arg) {
    ReservaArgs *a = arg;

    a->resultado = conta_reservar_fundos(
        a->conta, a->valor
    );

    return NULL;
}

/* TESTE 1: OPERAÇÕES BÁSICAS, VALIDAÇÕES E ABORTO */

static void testar_operacoes_basicas(void) {
    CHECK(mercado_init(1000, 10) == 0);

    int id_compra;
    int id_venda;
    int id_aborto;

    /* Verificar operações inválidas. */
    CHECK(ordem_submeter(
        0, ORDEM_COMPRA, 0, 0, 100, &id_compra
    ) == -1);

    CHECK(ordem_submeter(
        0, ORDEM_VENDA, 0, 11, 10, &id_venda
    ) == -1);

    CHECK(ordem_submeter(
        0, ORDEM_COMPRA, N_ACOES, 1, 10, &id_compra
    ) == -1);

    /* Submeter uma compra e uma venda. */
    CHECK(ordem_submeter(
        0, ORDEM_COMPRA, 0, 2, 100, &id_compra
    ) == 0);

    CHECK(ordem_submeter(
        1, ORDEM_VENDA, 0, 2, 80, &id_venda
    ) == 0);

    Ordem pendentes[N_ORDENS_TOTAL_MAX];

    CHECK(ordens_pendentes_obter(pendentes, 1) == -1);

    CHECK(ordens_pendentes_obter(
        pendentes, N_ORDENS_TOTAL_MAX
    ) == 2);

    /* Um preço inválido não deve executar a transação. */
    CHECK(ordens_executar(
        0, id_compra, id_venda, 101
    ) == -1);

    CHECK(ordens_pendentes_obter(
        pendentes, N_ORDENS_TOTAL_MAX
    ) == 2);

    /* Executar a transação. */
    CHECK(ordens_executar(
        0, id_compra, id_venda, 90
    ) == 0);

    CHECK(ordem_esperar(0, id_compra) == ORDEM_EXECUTADA);
    CHECK(ordem_esperar(0, id_venda) == ORDEM_EXECUTADA);

    verificar_saldo(0, 820, 0);
    verificar_saldo(1, 1180, 0);

    verificar_acao(0, 0, 12, 0);
    verificar_acao(1, 0, 8, 0);

    /* Abortar uma ordem e confirmar a devolução dos recursos. */
    CHECK(ordem_submeter(
        0, ORDEM_COMPRA, 1, 1, 50, &id_aborto
    ) == 0);

    CHECK(ordem_abortar(1, id_aborto) == 0);
    CHECK(ordem_abortar(1, id_aborto) == -1);

    CHECK(ordem_esperar(1, id_aborto) == ORDEM_ABORTADA);

    verificar_saldo(0, 820, 0);

    verificar_invariantes();

    mercado_destroy();

    printf("1. Operacoes basicas e aborto: OK\n");
}

/* TESTE 2: LIVRO CHEIO E REUTILIZAÇÃO DE POSIÇÕES */

static void testar_livro_cheio(void) {
    CHECK(mercado_init(1000, 10) == 0);

    int ids[N_ORDENS_MAX];

    /* Ocupar as 64 posições. */
    for (int i = 0; i < N_ORDENS_MAX; i++) {
        CHECK(ordem_submeter(
            0, ORDEM_COMPRA, 2, 1, 1, &ids[i]
        ) == 0);
    }

    verificar_saldo(0, 936, 64);

    /* A ordem seguinte deve ser rejeitada. */
    int id_extra;

    CHECK(ordem_submeter(
        0, ORDEM_COMPRA, 2, 1, 1, &id_extra
    ) == -1);

    verificar_saldo(0, 936, 64);

    /* Abortar as ordens e libertar as posições. */
    for (int i = 0; i < N_ORDENS_MAX; i++) {
        CHECK(ordem_abortar(2, ids[i]) == 0);
    }

    for (int i = 0; i < N_ORDENS_MAX; i++) {
        CHECK(ordem_esperar(2, ids[i]) == ORDEM_ABORTADA);
    }

    verificar_saldo(0, 1000, 0);

    /* Confirmar que uma posição pode ser reutilizada. */
    int novo_id;

    CHECK(ordem_submeter(
        0, ORDEM_COMPRA, 2, 1, 1, &novo_id
    ) == 0);

    CHECK(ordem_abortar(2, novo_id) == 0);
    CHECK(ordem_esperar(2, novo_id) == ORDEM_ABORTADA);

    verificar_saldo(0, 1000, 0);
    verificar_invariantes();

    mercado_destroy();

    printf("2. Livro cheio e reutilizacao: OK\n");
}

/* TESTE 3: SUBMISSÕES SIMULTÂNEAS E DESPERTAR DE THREADS */

static void testar_threads_submissao(void) {
    CHECK(mercado_init(1000, 10) == 0);

    pthread_t threads[N_CONTAS];
    SubmissaoArgs args[N_CONTAS];

    /* As oito contas submetem ordens em paralelo. */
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

    /* Os IDs têm de ser únicos dentro do mesmo livro. */
    for (int i = 0; i < N_CONTAS; i++) {
        for (int j = i + 1; j < N_CONTAS; j++) {
            CHECK(args[i].id != args[j].id);
        }
    }

    Ordem pendentes[N_ORDENS_TOTAL_MAX];

    CHECK(ordens_pendentes_obter(
        pendentes, N_ORDENS_TOTAL_MAX
    ) == N_CONTAS);

    /* Criar threads à espera das ordens. */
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

    /* Abortar as ordens para acordar as threads. */
    for (int i = 0; i < N_CONTAS; i++) {
        CHECK(ordem_abortar(3, args[i].id) == 0);
    }

    for (int i = 0; i < N_CONTAS; i++) {
        CHECK(pthread_join(esperas[i], NULL) == 0);
        CHECK(espera_args[i].estado == ORDEM_ABORTADA);
        verificar_saldo(i, 1000, 0);
    }

    verificar_invariantes();

    mercado_destroy();

    printf("3. Submissoes simultaneas e esperas: OK\n");
}

/* TESTE 4: TRANSAÇÕES CONCORRENTES EM SENTIDOS OPOSTOS */

static void testar_transacoes_concorrentes(void) {
    CHECK(mercado_init(1000, 10) == 0);

    int compra0, venda0;
    int compra1, venda1;

    /* Conta 0 compra à conta 1. */
    CHECK(ordem_submeter(
        0, ORDEM_COMPRA, 0, 2, 100, &compra0
    ) == 0);

    CHECK(ordem_submeter(
        1, ORDEM_VENDA, 0, 2, 80, &venda0
    ) == 0);

    /* Conta 1 compra à conta 0. */
    CHECK(ordem_submeter(
        1, ORDEM_COMPRA, 1, 3, 100, &compra1
    ) == 0);

    CHECK(ordem_submeter(
        0, ORDEM_VENDA, 1, 3, 80, &venda1
    ) == 0);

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

    /* Iniciar as duas transações ao mesmo tempo. */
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

    for (int i = 0; i < 4; i++) {
        CHECK(pthread_join(esperas[i], NULL) == 0);
        CHECK(espera_args[i].estado == ORDEM_EXECUTADA);
    }

    verificar_saldo(0, 1090, 0);
    verificar_acao(0, 0, 12, 0);
    verificar_acao(0, 1, 7, 0);

    verificar_saldo(1, 910, 0);
    verificar_acao(1, 0, 8, 0);
    verificar_acao(1, 1, 13, 0);

    verificar_invariantes();

    mercado_destroy();

    printf("4. Transacoes concorrentes e mutexes: OK\n");
}

/* TESTE 5: ESPERA POR FUNDOS E DESPERTAR */

static void testar_espera_fundos(void) {
    CHECK(mercado_init(1000, 10) == 0);

    struct Conta *c = conta_obter(0);
    CHECK(c != NULL);

    /* Reservar todo o saldo para obrigar a outra thread a esperar. */
    CHECK(conta_reservar_fundos(c, 1000) == 0);

    ReservaArgs args = {c, 50, -1};
    pthread_t thread;

    CHECK(pthread_create(
        &thread, NULL, reservar_thread, &args
    ) == 0);

    /* Esperar até a thread registar o pedido. */
    esperar_pedido_fundos(c);

    /* Libertar fundos deve acordar a thread bloqueada. */
    CHECK(conta_libertar_fundos(c, 50) == 0);

    CHECK(pthread_join(thread, NULL) == 0);
    CHECK(args.resultado == 0);

    verificar_saldo(0, 0, 1000);

    /* Libertar as reservas para deixar a conta no estado inicial. */
    CHECK(conta_libertar_fundos(c, 1000) == 0);

    verificar_saldo(0, 1000, 0);
    verificar_invariantes();

    mercado_destroy();

    printf("5. Espera por fundos e despertar: OK\n");
}

/* TESTE 6: TIMEOUT NA RESERVA DE FUNDOS */

static void testar_timeout_fundos(void) {
    CHECK(mercado_init(1000, 10) == 0);

    struct Conta *c = conta_obter(0);
    CHECK(c != NULL);

    CHECK(conta_reservar_fundos(c, 1000) == 0);

    ReservaArgs args = {c, 50, -1};
    pthread_t thread;

    CHECK(pthread_create(
        &thread, NULL, reservar_thread, &args
    ) == 0);

    esperar_pedido_fundos(c);

    CHECK(pthread_join(thread, NULL) == 0);
    CHECK(args.resultado == ETIMEDOUT);

    /* O timeout não deve deixar fundos reservados pela thread. */
    verificar_saldo(0, 0, 1000);

    CHECK(conta_libertar_fundos(c, 1000) == 0);

    verificar_saldo(0, 1000, 0);
    verificar_invariantes();

    mercado_destroy();

    printf("6. Timeout na reserva de fundos: OK\n");
}

/* TESTE 7: TIMEOUT DE UMA ORDEM PENDENTE */

static void testar_timeout_ordem(void) {
    CHECK(mercado_init(1000, 10) == 0);

    int id;

    CHECK(ordem_submeter(
        0, ORDEM_VENDA, 0, 2, 50, &id
    ) == 0);

    /* A ordem não será executada nem abortada por outra thread. */
    CHECK(ordem_esperar(0, id) == ETIMEDOUT);

    /* O timeout deve abortar a ordem e devolver as ações. */
    verificar_acao(0, 0, 10, 0);

    CHECK(ordem_esperar(0, id) == -1);

    verificar_invariantes();

    mercado_destroy();

    printf("7. Timeout de ordem: OK\n");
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
    testar_espera_fundos();
    testar_timeout_fundos();
    testar_timeout_ordem();

    logger_close();

    printf("\nTODOS OS TESTES PASSARAM!\n");

    return EXIT_SUCCESS;
}

