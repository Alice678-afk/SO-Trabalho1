#include <stdio.h>
#include "model.h"

int main(void)
{
    if (mercado_init(2) != 0)             // caso normal: tem de devolver 0
        return 1;
    mercado_imprimir();
    printf("caso invalido devolve: %d (esperado -1)\n", mercado_init(-5));   // caso de erro
    return 0;
}