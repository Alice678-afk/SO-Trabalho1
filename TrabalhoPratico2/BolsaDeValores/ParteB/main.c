#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>
#include "../ParteA/model.h"
#include "logger.h"
#include "clearing.h"
#include "supervisor.h"
#include "trader.h"

#define SALDO_INICIAL  10000LL
#define ACOES_INICIAIS 10

static atomic_int interrompido = 0;

static void dormir_ms(long ms) {
    struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
}


static void tratar_sinal(int sig) {
    (void)sig;
    atomic_store(&interrompido, 1);
}

static int ler_inteiro(const char *s, int min, int max, int *out) {
    char *fim;
    errno = 0;
    long v = strtol(s, &fim, 10);
    if (errno != 0 || *fim != '\0' || v < min || v > max)
        return -1;
    *out = (int)v;
    return 0;
}

/* Invariantes: dinheiro e ações totais conservam-se, e nada fica reservado. */
static int verificar_invariantes(void) {
    EstadoRecursos rec[N_CONTAS];
    if (recursos_obter(rec, N_CONTAS) != N_CONTAS)
        return -1;

    long long dinheiro = 0, reservado = 0;
    long long acoes[N_ACOES] = {0};
    long long acoes_res = 0;

    for (int i = 0; i < N_CONTAS; i++) {
        dinheiro += rec[i].saldo_disponivel + rec[i].saldo_reservado;
        reservado += rec[i].saldo_reservado;
        for (int a = 0; a < N_ACOES; a++) {
            acoes[a] += rec[i].acoes_disponiveis[a] + rec[i].acoes_reservadas[a];
            acoes_res += rec[i].acoes_reservadas[a];
        }
    }

    int ok = 1;
    if (dinheiro != SALDO_INICIAL * N_CONTAS) {
        printf("INVARIANTE FALHOU: dinheiro total = %lld (esperado %lld)\n",
               dinheiro, SALDO_INICIAL * N_CONTAS);
        ok = 0;
    }
    for (int a = 0; a < N_ACOES; a++) {
        if (acoes[a] != (long long)ACOES_INICIAIS * N_CONTAS) {
            printf("INVARIANTE FALHOU: acao %d total = %lld (esperado %d)\n",
                   a, acoes[a], ACOES_INICIAIS * N_CONTAS);
            ok = 0;
        }
    }
    if (reservado != 0 || acoes_res != 0) {
        printf("INVARIANTE FALHOU: recursos reservados por libertar (fundos=%lld acoes=%lld)\n",
               reservado, acoes_res);
        ok = 0;
    }
    if (ok)
        printf("Invariantes OK: dinheiro e ações conservados, nada reservado.\n");
    return ok ? 0 : -1;
}

int main(int argc, char **argv) {
    int n_traders = 6;
    int duracao = 15;
    int prob_cruzada = 15;
    const char *log_path = "auditoria.log";

    if (argc > 1 && ler_inteiro(argv[1], 1, N_CONTAS, &n_traders) != 0) {
        fprintf(stderr, "Uso: %s [n_traders 1..%d] [duracao_seg] [prob_cruzada 0..100] [ficheiro_log]\n", argv[0], N_CONTAS);
        return 1;
    }
    if (argc > 2 && ler_inteiro(argv[2], 1, 86400, &duracao) != 0) {
        fprintf(stderr, "duracao_seg inválida\n");
        return 1;
    }
    if (argc > 3 && ler_inteiro(argv[3], 0, 100, &prob_cruzada) != 0) {
        fprintf(stderr, "prob_cruzada inválida (0..100)\n");
        return 1;
    }
    if (argc > 4)
        log_path = argv[4];

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = tratar_sinal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    if (logger_init(log_path) != 0) {
        fprintf(stderr, "Erro ao inicializar logger (%s)\n", log_path);
        return 1;
    }
    if (mercado_init(SALDO_INICIAL, ACOES_INICIAIS) != 0) {
        fprintf(stderr, "Erro ao inicializar mercado\n");
        logger_close();
        return 1;
    }

    log_event("SISTEMA", "inicio: traders=%d duracao=%ds", n_traders, duracao);
    printf("=== Estado inicial ===\n");
    mercado_imprimir();

    pthread_t tid_clr, tid_sup;
    pthread_t tid_tr[N_CONTAS];
    TraderArgs args[N_CONTAS];
    int criados = 0;
    int erro = 0;

    if (pthread_create(&tid_clr, NULL, thread_clearing, NULL) != 0 ||
        pthread_create(&tid_sup, NULL, thread_supervisor, NULL) != 0) {
        fprintf(stderr, "Erro ao criar threads de clearing/supervisor\n");
        /* simplificação: sem estas threads não vale a pena continuar */
        mercado_destroy();
        logger_close();
        return 1;
    }

    for (int i = 0; i < n_traders; i++) {
        memset(&args[i], 0, sizeof(args[i]));
        args[i].conta_id = i;
        args[i].prob_contraparte = 70;
        args[i].prob_cruzada = prob_cruzada;
        args[i].seed = 1234u + (unsigned)i * 7919u;   /* reprodutível */

        int ret = pthread_create(&tid_tr[i], NULL, thread_trader, &args[i]);
        if (ret != 0) {
            fprintf(stderr, "pthread_create trader %d: %s\n", i, strerror(ret));
            erro = 1;
            break;
        }
        criados++;
    }

    /* Corre pelo tempo pedido (ou até Ctrl+C). */
    for (int ms = 0; ms < duracao * 1000 && !erro && !atomic_load(&interrompido); ms += 100)
        dormir_ms(100);

    /* Paragem ordenada: primeiro os traders, depois clearing e supervisor. */
    traders_parar();
    for (int i = 0; i < criados; i++)
        pthread_join(tid_tr[i], NULL);

    clearing_parar();
    supervisor_parar();
    pthread_join(tid_clr, NULL);
    pthread_join(tid_sup, NULL);

    printf("\n=== Estado final ===\n");
    mercado_imprimir();

    printf("\n=== Estatísticas por trader ===\n");
    int tot_sub = 0, tot_exe = 0, tot_dl = 0, tot_to = 0, tot_rej = 0;
    for (int i = 0; i < criados; i++) {
        printf("Trader %d: submetidas=%d executadas=%d deadlock=%d timeout=%d rejeitadas=%d\n",
               i, args[i].ordens_submetidas, args[i].executadas,
               args[i].abortadas_deadlock, args[i].timeouts, args[i].rejeitadas);
        tot_sub += args[i].ordens_submetidas;
        tot_exe += args[i].executadas;
        tot_dl += args[i].abortadas_deadlock;
        tot_to += args[i].timeouts;
        tot_rej += args[i].rejeitadas;
    }
    printf("TOTAL:    submetidas=%d executadas=%d deadlock=%d timeout=%d rejeitadas=%d\n",
           tot_sub, tot_exe, tot_dl, tot_to, tot_rej);

    printf("\n");
    int inv = verificar_invariantes();
    log_event("SISTEMA", "fim: submetidas=%d executadas=%d deadlock=%d timeout=%d rejeitadas=%d invariantes=%s",
              tot_sub, tot_exe, tot_dl, tot_to, tot_rej, inv == 0 ? "OK" : "FALHOU");

    mercado_destroy();
    logger_close();
    return (erro || inv != 0) ? 1 : 0;
}
