#define _POSIX_C_SOURCE 200809L
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>
#include "clearing.h"
#include "../ParteA/model.h"
#include "logger.h"

static atomic_int ativo = 1;

void clearing_parar(void) {
    atomic_store(&ativo, 0);
}

void *thread_clearing(void *arg) {
    (void)arg;
    Ordem pendentes[N_ORDENS_TOTAL_MAX];

    while (atomic_load(&ativo)) {
        int n = ordens_pendentes_obter(pendentes, N_ORDENS_TOTAL_MAX);

        for (int i = 0; i < n; i++) {
            if (pendentes[i].estado != ORDEM_PENDENTE || pendentes[i].tipo != ORDEM_COMPRA)
                continue;

            for (int j = 0; j < n; j++) {
                if (pendentes[j].estado != ORDEM_PENDENTE || pendentes[j].tipo != ORDEM_VENDA)
                    continue;

                if (pendentes[i].acao != pendentes[j].acao ||
                    pendentes[i].conta_id == pendentes[j].conta_id ||
                    pendentes[i].qtd != pendentes[j].qtd ||
                    pendentes[i].preco < pendentes[j].preco) {
                    continue;
                }

                long long preco_execucao = pendentes[j].preco;

                if (ordens_executar(pendentes[i].acao, pendentes[i].id, pendentes[j].id, preco_execucao) == 0) {
                    pendentes[i].estado = ORDEM_EXECUTADA;
                    pendentes[j].estado = ORDEM_EXECUTADA;
                    break;
                } else {
                    log_event("CLEARING", "Falha ao executar compra=%d com venda=%d acao=%d",
                              pendentes[i].id, pendentes[j].id, pendentes[i].acao);
                }
            }
        }

        struct timespec ts = {0, 100000000L};   /* 100 ms */
        nanosleep(&ts, NULL);
    }

    return NULL;
}
