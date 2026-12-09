#ifndef SUPERVISOR_H
#define SUPERVISOR_H

/**
 * @brief Função executada pela thread supervisora (deteção e resolução de deadlocks).
 */
void *thread_supervisor(void *arg);

/**
 * @brief Sinaliza à thread supervisora que deve terminar a execução de forma limpa.
 */
void supervisor_parar(void);

#endif /* SUPERVISOR_H */
