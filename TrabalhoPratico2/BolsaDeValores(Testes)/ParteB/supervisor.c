#define _POSIX_C_SOURCE 200809L
#include <pthread.h>
#include <string.h>
#include <stdatomic.h>
#include <time.h>
#include "supervisor.h"
#include "../ParteA/model.h"
#include "logger.h"
 
static atomic_int ativo = 1;
 
/* Grafo para esperar entre as contas */
static int grafo[N_CONTAS][N_CONTAS];
static int aresta_acao[N_CONTAS][N_CONTAS];  
static int aresta_id[N_CONTAS][N_CONTAS];
static int cor[N_CONTAS];                    /* 0 = livre, 1 = na pilha, 2 = terminado */
 
 
static int vitima_acao, vitima_id;
 
void supervisor_parar(void) {
    atomic_store(&ativo, 0);
}
 
static void construir_grafo(const Ordem *o, int n) {
    memset(grafo, 0, sizeof(grafo));
 
    for (int i = 0; i < n; i++) {
        if (o[i].estado != ORDEM_PENDENTE || o[i].tipo != ORDEM_COMPRA)
            continue;
        if (o[i].conta_id < 0 || o[i].conta_id >= N_CONTAS)
            continue;
 
        for (int j = 0; j < n; j++) {
            if (o[j].estado != ORDEM_PENDENTE || o[j].tipo != ORDEM_VENDA)
                continue;
            if (o[j].conta_id < 0 || o[j].conta_id >= N_CONTAS)
                continue;
            if (o[i].acao != o[j].acao || o[i].conta_id == o[j].conta_id)
                continue;
 
            if (o[i].qtd != o[j].qtd || o[i].preco < o[j].preco) {
                int u = o[i].conta_id;   
                int v = o[j].conta_id;  
                grafo[u][v] = 1;
                aresta_acao[u][v] = o[i].acao;
                aresta_id[u][v]   = o[i].id;
            }
        }
    }
}
 
/* Devolve 1 se encontrar ciclo a partir de u e devolve o se não encontrar */
static int dfs(int u) {
    cor[u] = 1;
    for (int v = 0; v < N_CONTAS; v++) {
        if (!grafo[u][v]) continue;
 
        if (cor[v] == 1) {                       
            vitima_acao = aresta_acao[u][v];
            vitima_id   = aresta_id[u][v];
            return 1;
        }
        if (cor[v] == 0 && dfs(v))
            return 1;
    }
    cor[u] = 2;
    return 0;
}
 
static int tem_ciclo(void) {
    memset(cor, 0, sizeof(cor));
    for (int i = 0; i < N_CONTAS; i++) {
        if (cor[i] == 0 && dfs(i))
            return 1;
    }
    return 0;
}
 
void *thread_supervisor(void *arg) {
    (void)arg;
    Ordem pendentes[N_ORDENS_TOTAL_MAX];
 
    while (atomic_load(&ativo)) {
        int n = ordens_pendentes_obter(pendentes, N_ORDENS_TOTAL_MAX);
 
        if (n > 0) {
            construir_grafo(pendentes, n);
 
            if (tem_ciclo()) {
                if (ordem_abortar(vitima_acao, vitima_id) == 0) {
                    log_event("DEADLOCK", "Deadlock detetado: ordem %d (acao %d) abortada com sucesso",
                              vitima_id, vitima_acao);
                }
            }
        }
        struct timespec ts = {0, 500000000L};   /* 500 ms */
        nanosleep(&ts, NULL);
    }
    return NULL;
}
 
