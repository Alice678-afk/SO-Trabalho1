#include <pthread.h>
#include <unistd.h>
#include "clearing.h"
#include "../ParteA/model.h"
#include "logger.h"

static volatile int ativo = 1;

void clearing_parar(void) {
    ativo = 0;
}

void *thread_clearing(void *arg) {
    (void)arg;
    Ordem pendentes[N_ORDENS_TOTAL_MAX];

    while (ativo) {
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

        usleep(100000);
    }

    return NULL;
}
