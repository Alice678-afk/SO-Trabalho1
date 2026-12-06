#include <stdio.h>
#include <pthread.h>
#include <unistd.h>
#include "../ParteA/model.h"
#include "logger.h"
#include "clearing.h"
#include "supervisor.h"

int main(void) {
    pthread_t tid_clr, tid_sup;
    int id;

    if (logger_init("teste_parteB.log") != 0) {
        fprintf(stderr, "Erro ao inicializar logger\n");
        return 1;
    }

    if (mercado_init(10000, 10) != 0) {
        fprintf(stderr, "Erro ao inicializar mercado\n");
        logger_close();
        return 1;
    }

    printf("=== Estado Inicial ===\n");
    mercado_imprimir();

    /* Clearing */
    ordem_submeter(2, ORDEM_COMPRA, 1, 3, 120, &id);
    ordem_submeter(3, ORDEM_VENDA,  1, 3, 100, &id);

    /* Supervisor */
    ordem_submeter(0, ORDEM_COMPRA, 0, 2, 80,  &id);
    ordem_submeter(1, ORDEM_VENDA,  0, 2, 100, &id);
    ordem_submeter(1, ORDEM_COMPRA, 0, 2, 80,  &id);
    ordem_submeter(0, ORDEM_VENDA,  0, 2, 100, &id);

    pthread_create(&tid_clr, NULL, thread_clearing, NULL);
    pthread_create(&tid_sup, NULL, thread_supervisor, NULL);

    /* Aguarda execucao do clearing (100ms) e supervisor (500ms) */
    usleep(1200000);

    clearing_parar();
    supervisor_parar();
    pthread_join(tid_clr, NULL);
    pthread_join(tid_sup, NULL);

    printf("\n=== Estado Final ===\n");
    mercado_imprimir();

    mercado_destroy();
    logger_close();
    return 0;
}
