#include <stdio.h>
#include "model.h"

int main(void)
{
    if (mercado_init(100000, 10) != 0)      /* 1000,00 EUR e 10 ações de cada título por conta */
        return 1;

    struct Conta *c = conta_obter(0);       /* pega na conta 0 */
    if (c == NULL) {
        mercado_destroy();
        return 1;
    }

    printf("reservar 30000: %d (esperado 0)\n", conta_reservar_fundos(c, 30000));
    printf("saldo=%lld reservado=%lld (esperado 70000 e 30000)\n", c->saldo, c->saldo_reservado);
    printf("reservar 80000: %d (esperado -1, so ha 70000 livres)\n", conta_reservar_fundos(c, 80000));
    printf("libertar 30000: %d (esperado 0)\n", conta_libertar_fundos(c, 30000));
    printf("reservar 5 acoes do titulo 2: %d (esperado 0)\n", conta_reservar_acoes(c, 2, 5));
    printf("reservar 9 acoes do titulo 2: %d (esperado -1, so ha 5 livres)\n", conta_reservar_acoes(c, 2, 9));

    mercado_imprimir();                     /* mostra o estado de todas as contas */
    mercado_destroy();                      /* liberta os mutexes */
    return 0;
}