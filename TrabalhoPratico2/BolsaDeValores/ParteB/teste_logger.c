#include <stdio.h>
#include <pthread.h>
#include "logger.h"

void *thread_teste(void *arg) {
    int id = *(int *)arg;
    for (int i = 0; i < 5; i++) {
        log_event("TRADER", "Trader %d -> operacao %d", id, i);
    }
    return NULL;
}

int main(void) {
    // 1. Caso de erro (caminho invalido)
    printf("caso invalido devolve: %d (esperado -1)\n", logger_init("/pasta_inexistente/log.txt"));

    // 2. Caso normal
    if (logger_init("teste.log") != 0)
        return 1;

    pthread_t t[2];
    int ids[2] = {0, 1};

    pthread_create(&t[0], NULL, thread_teste, &ids[0]);
    pthread_create(&t[1], NULL, thread_teste, &ids[1]);

    pthread_join(t[0], NULL);
    pthread_join(t[1], NULL);

    logger_close();
    printf("Teste concluido .\n");
    return 0;
}
