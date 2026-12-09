#define _POSIX_C_SOURCE 200809L
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../ParteA/model.h"
#include "logger.h"
#include "clearing.h"
#include "supervisor.h"
#include "trader.h"
 
#define SALDO_INICIAL  10000LL
#define ACOES_INICIAIS 10
#define LOG_FICHEIRO   "teste_integracao.log"
 
static int falhas = 0;
 
#define CHECK(cond, msg) do {                                   \
    if (cond) printf("  [OK]    %s\n", msg);                    \
    else { printf("  [FALHA] %s (linha %d)\n", msg, __LINE__); falhas++; } \
} while (0)
 
/* Dinheiro e ações totais conservam-se e nada fica reservado. */
static int invariantes_ok(void) {
    EstadoRecursos rec[N_CONTAS];
    if (recursos_obter(rec, N_CONTAS) != N_CONTAS)
        return 0;
 
    long long dinheiro = 0, reservado = 0, acoes_res = 0;
    long long acoes[N_ACOES] = {0};
 
    for (int i = 0; i < N_CONTAS; i++) {
        dinheiro += rec[i].saldo_disponivel + rec[i].saldo_reservado;
        reservado += rec[i].saldo_reservado;
        for (int a = 0; a < N_ACOES; a++) {
            acoes[a] += rec[i].acoes_disponiveis[a] + rec[i].acoes_reservadas[a];
            acoes_res += rec[i].acoes_reservadas[a];
        }
    }
    if (dinheiro != SALDO_INICIAL * N_CONTAS || reservado != 0 || acoes_res != 0)
        return 0;
    for (int a = 0; a < N_ACOES; a++)
        if (acoes[a] != (long long)ACOES_INICIAIS * N_CONTAS)
            return 0;
    return 1;
}
 
/* Verifica se o ficheiro de log contém um determinado texto. */
static int log_contem(const char *texto) {
    FILE *f = fopen(LOG_FICHEIRO, "r");
    if (!f)
        return 0;
    char linha[512];
    int achou = 0;
    while (!achou && fgets(linha, sizeof(linha), f))
        achou = strstr(linha, texto) != NULL;
    fclose(f);
    return achou;
}
 
static void dormir_ms(long ms) {
    struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
}
 
/* 1. O clearing casa uma compra com uma venda compatível. */
static void teste_clearing(void) {
    printf("\n[1] Clearing: compra (conta 2) vs venda (conta 3)\n");
    int id_c, id_v;
 
    CHECK(ordem_submeter(2, ORDEM_COMPRA, 1, 3, 120, &id_c) == 0, "compra submetida");
    CHECK(ordem_submeter(3, ORDEM_VENDA, 1, 3, 100, &id_v) == 0, "venda submetida");
 
    CHECK(ordem_esperar(1, id_c) == ORDEM_EXECUTADA, "compra executada");
    CHECK(ordem_esperar(1, id_v) == ORDEM_EXECUTADA, "venda executada");
 
    EstadoRecursos rec[N_CONTAS];
    CHECK(recursos_obter(rec, N_CONTAS) == N_CONTAS, "recursos_obter");
    /* o preço de execução é o da venda (100): 3 x 100 = 300 */
    CHECK(rec[2].saldo_disponivel == SALDO_INICIAL - 300, "comprador pagou 300");
    CHECK(rec[2].acoes_disponiveis[1] == ACOES_INICIAIS + 3, "comprador recebeu 3 ações");
    CHECK(rec[3].saldo_disponivel == SALDO_INICIAL + 300, "vendedor recebeu 300");
    CHECK(rec[3].acoes_disponiveis[1] == ACOES_INICIAIS - 3, "vendedor entregou 3 ações");
    CHECK(invariantes_ok(), "invariantes");
}
 
/* 2. Ordens cruzadas entre duas contas: o supervisor deteta e aborta uma. */
static void teste_deadlock(void) {
    printf("\n[2] Supervisor: ordens cruzadas entre as contas 0 e 1 (demora até ~5 s)\n");
    int id_a_c, id_a_v, id_b_c, id_b_v;
 
    CHECK(ordem_submeter(0, ORDEM_COMPRA, 0, 2, 80, &id_a_c) == 0, "A compra @80");
    CHECK(ordem_submeter(1, ORDEM_VENDA, 0, 2, 100, &id_b_v) == 0, "B venda @100");
    CHECK(ordem_submeter(1, ORDEM_COMPRA, 0, 2, 80, &id_b_c) == 0, "B compra @80");
    CHECK(ordem_submeter(0, ORDEM_VENDA, 0, 2, 100, &id_a_v) == 0, "A venda @100");
 
    int r[4];
    r[0] = ordem_esperar(0, id_a_c);
    r[1] = ordem_esperar(0, id_b_v);
    r[2] = ordem_esperar(0, id_b_c);
    r[3] = ordem_esperar(0, id_a_v);
 
    int abortadas = 0, executadas = 0;
    for (int i = 0; i < 4; i++) {
        if (r[i] == ORDEM_ABORTADA) abortadas++;
        if (r[i] == ORDEM_EXECUTADA) executadas++;
    }
    CHECK(abortadas >= 1, "pelo menos uma ordem abortada pelo supervisor (trader notificado)");
    CHECK(executadas == 0, "nenhuma ordem executada (preços incompatíveis)");
    CHECK(log_contem("[DEADLOCK]"), "log regista o deadlock");
    CHECK(invariantes_ok(), "recursos libertados (rollback) e invariantes");
}
 
/* 3. Várias threads trader a correr em simultâneo. */
static void teste_traders(void) {
    enum { N = 4, SEGUNDOS = 6 };
    printf("\n[3] Traders: %d threads durante %d s (30%% ordens cruzadas)\n", N, SEGUNDOS);
 
    pthread_t tid[N];
    TraderArgs args[N];
 
    for (int i = 0; i < N; i++) {
        memset(&args[i], 0, sizeof(args[i]));
        args[i].conta_id = i;
        args[i].seed = 42u + (unsigned)i;
        args[i].prob_contraparte = 70;
        args[i].prob_cruzada = 30;
        CHECK(pthread_create(&tid[i], NULL, thread_trader, &args[i]) == 0, "trader criado");
    }
 
    dormir_ms(SEGUNDOS * 1000);
    traders_parar();
 
    int exe = 0, sub = 0;
    for (int i = 0; i < N; i++) {
        pthread_join(tid[i], NULL);
        exe += args[i].executadas;
        sub += args[i].ordens_submetidas;
    }
    printf("  submetidas=%d executadas=%d\n", sub, exe);
 
    CHECK(sub > 0, "traders submeteram ordens");
    CHECK(exe > 0, "houve ordens executadas");
    CHECK(log_contem("[CARTEIRA]"), "log regista atualizações de carteira");
    CHECK(invariantes_ok(), "invariantes no fim (dinheiro e ações conservados, nada reservado)");
}
 
int main(void) {
    pthread_t tid_clr, tid_sup;
 
    if (logger_init(LOG_FICHEIRO) != 0) {
        fprintf(stderr, "Erro ao inicializar logger\n");
        return 1;
    }
    if (mercado_init(SALDO_INICIAL, ACOES_INICIAIS) != 0) {
        fprintf(stderr, "Erro ao inicializar mercado\n");
        logger_close();
        return 1;
    }
 
    pthread_create(&tid_clr, NULL, thread_clearing, NULL);
    pthread_create(&tid_sup, NULL, thread_supervisor, NULL);
 
    teste_clearing();
    teste_deadlock();
    teste_traders();
 
    clearing_parar();
    supervisor_parar();
    pthread_join(tid_clr, NULL);
    pthread_join(tid_sup, NULL);
 
    mercado_destroy();
    logger_close();
 
    printf("\n%s (%d falha(s))\n", falhas == 0 ? "TODOS OS TESTES PASSARAM" : "HÁ TESTES A FALHAR", falhas);
    return falhas == 0 ? 0 : 1;
}
 
