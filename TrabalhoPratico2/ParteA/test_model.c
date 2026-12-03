#include <stdio.h>
#include <assert.h>
#include <pthread.h>
#include "model.h"

    int main(void) {
        assert(mercado_init(1000, 10) == 0);

        int id_compra;
        int id_venda;

        /* Submeter uma compra de 2 ações a 100 */
        assert(ordem_submeter(0, ORDEM_COMPRA, 0,
                            2, 100, &id_compra) == 0);

        /* Submeter uma venda de 2 ações a 80 */
        assert(ordem_submeter(1, ORDEM_VENDA, 0,
                            2, 80, &id_venda) == 0);

        /* Confirmar que existem duas ordens pendentes */
        Ordem pendentes[N_ORDENS_TOTAL_MAX];

        int total = ordens_pendentes_obter(
            pendentes, N_ORDENS_TOTAL_MAX
        );

        assert(total == 2);

        /* Executar a transação por 90 por ação */
        assert(ordens_executar(
            0, id_compra, id_venda, 90
        ) == 0);

        /* Confirmar que ambas foram executadas */
        assert(ordem_esperar(0, id_compra) == ORDEM_EXECUTADA);
        assert(ordem_esperar(0, id_venda) == ORDEM_EXECUTADA);

        /* Verificar o estado final das contas */
        struct Conta *comprador = conta_obter(0);
        struct Conta *vendedor = conta_obter(1);

        pthread_mutex_lock(&comprador->lock);

        assert(comprador->saldo == 820);
        assert(comprador->saldo_reservado == 0);
        assert(comprador->acoes[0] == 12);
        assert(comprador->acoes_reservadas[0] == 0);

        pthread_mutex_unlock(&comprador->lock);

        pthread_mutex_lock(&vendedor->lock);

        assert(vendedor->saldo == 1090);
        assert(vendedor->acoes[0] == 8);
        assert(vendedor->acoes_reservadas[0] == 0);

        pthread_mutex_unlock(&vendedor->lock);

        printf("Teste de compra e venda: OK!\n");

        /* Testar o aborto de uma ordem */
        int id_aborto;

        assert(ordem_submeter(0, ORDEM_COMPRA, 1,
                            1, 50, &id_aborto) == 0);

        assert(ordem_abortar(1, id_aborto) == 0);

        assert(ordem_esperar(1, id_aborto) == ORDEM_ABORTADA);

        assert(comprador->saldo == 820);
        assert(comprador->saldo_reservado == 0);

        printf("Teste de aborto: OK!\n");

        mercado_destroy();

        printf("Todos os testes passaram!\n");

        return 0;
    }