#include <stdio.h>
#include "model.h"

int main(void)
{
    if (mercado_init(100000, 10) != 0)             // caso normal: tem de devolver 0
        return 1;
    mercado_imprimir();
    printf("caso invalido devolve: %d (esperado -1)\n", mercado_init(-1, 10));   // caso de erro
    return 0;
}