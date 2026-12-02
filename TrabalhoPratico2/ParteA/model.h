#ifndef MODEL_H
#define MODEL_H

#include <pthread.h>

/* CONSTANTES DE CONFIGURAÇÃO                                                */

#define N_CONTAS     8  /**< Número total de contas no sistema */
#define N_ACOES      4  /**< Número de tipos de ações disponíveis */
#define N_CORRETORAS 2  /**< Número de corretoras ativas */

/* ESTRUTURAS DE DADOS                                                       */

/**
 * @brief Representa a conta de um investidor e os seus ativos bloqueados.
 */
struct Conta {
    int id;
    int corretora;
    
    long long saldo;
    long long saldo_reservado;
    
    int acoes[N_ACOES];
    int acoes_reservadas[N_ACOES];
    
    pthread_mutex_t lock; /**< Mutex para garantir acesso thread-safe à conta */
};

/* GESTÃO DO MERCADO                                                         */

/**
 * @brief Inicializa o estado global do mercado e as respetivas contas.
 * @return 0 em caso de sucesso, ou um valor negativo em caso de erro.
 */
int mercado_init(long long saldo_inicial, int acoes_iniciais);

/**
 * @brief Imprime no ecrã o estado atual de todas as contas e ativos.
 */
void mercado_imprimir(void);

/**
 * @brief Liberta os recursos alocados e destrói os mutexes das contas.
 */
void mercado_destroy(void);

/* OPERAÇÕES SOBRE CONTAS                                                    */

/**
 * @brief Obtém um ponteiro para a conta correspondente ao ID fornecido.
 * @return Ponteiro para a struct Conta, ou NULL se o ID for inválido.
 */
struct Conta *conta_obter(int id);

int conta_reservar_fundos(struct Conta *c, long long valor);
int conta_libertar_fundos(struct Conta *c, long long valor);

int conta_reservar_acoes(struct Conta *c, int acao, int qtd);
int conta_libertar_acoes(struct Conta *c, int acao, int qtd);

#endif /* MODEL_H */
