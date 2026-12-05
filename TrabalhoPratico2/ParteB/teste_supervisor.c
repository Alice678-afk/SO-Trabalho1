#include <stdio.h>
#include <pthread.h>
#include <unistd.h>
#include "../ParteA/model.h"
#include "logger.h"
#include "supervisor.h"

int main(void) {
    pthread_t tid_sup;
    int id1, id2;

    if (logger_init("teste_sup.log") != 0) {
        perror("logger_init");
        return 1;
    }
    if (mercado_init(10000, 10) != 0) {
        perror("mercado_init");
        return 1;
    }

    printf("=== Estado Inicial ===\n");
    mercado_imprimir();

    /* Ciclo entre conta 0 e conta 1 na ação 0 */
    ordem_submeter(0, ORDEM_COMPRA, 0, 2, 100, &id1);
    ordem_submeter(1, ORDEM_VENDA,  0, 2, 100, &id2);
    ordem_submeter(1, ORDEM_COMPRA, 0, 2, 100, &id1);
    ordem_submeter(0, ORDEM_VENDA,  0, 2, 100, &id2);

    printf("\n Apos submeter ordens cruzadas \n");
    mercado_imprimir();

    pthread_create(&tid_sup, NULL, thread_supervisor, NULL);
    usleep(1500000);

    supervisor_parar();
    pthread_join(tid_sup, NULL);

    printf("\n=== Estado Final ===\n");
    mercado_imprimir();

    mercado_destroy();
    logger_close();
    return 0;
}
