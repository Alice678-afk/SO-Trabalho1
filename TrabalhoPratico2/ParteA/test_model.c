#include <stdio.h>
#include "model.h"

int main(void)
{
    if (mercado_init(100000, 10) != 0)             // caso normal: tem de devolver 0
        return 1;
    mercado_imprimir();

    struct Conta *c1 = conta_obter(1);       // c1 é uma nota com o endereço da conta1
    if (c1 == NULL)                        // verifica SEMPRE antes de usar um endereço
        return 1;

    if (conta_obter(99) == NULL)            // mesa que não existe
        printf("conta 99: nao existe (NULL)\n");

    printf("caso invalido devolve: %d (esperado -1)\n", mercado_init(-1, 10));   // caso de erro
    return 0;
}