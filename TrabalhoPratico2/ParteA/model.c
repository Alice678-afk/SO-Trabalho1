#include <stdio.h>
#include "model.h"

static struct Conta contas[N_CONTAS];

int mercado_init(long long saldo_inicial, int acoes_iniciais) {

    if (saldo_inicial < 0 || acoes_iniciais < 0) {
        fprintf(stderr, "mercado_init: saldo_inicial negativo (%lld) e acoes_iniciais negativas (%d)\n", saldo_inicial, acoes_iniciais);
        return -1;
    }

    for (int i = 0; i < N_CONTAS; i++) {
        contas[i].id = i;
        contas[i].corretora = i % N_CORRETORAS;
        contas[i].saldo = saldo_inicial;
        contas[i].saldo_reservado = 0;
        for (int a = 0; a < N_ACOES; a++) {
                contas[i].acoes[a] = acoes_iniciais;
                contas[i].acoes_reservadas[a] = 0;
        }        
    }
    return 0; 
}

struct Conta *conta_obter(int id){

    if (id < 0 || id >= N_CONTAS)
        return NULL;
    return &contas[id];
}

int conta_reservar_fundos(struct Conta *c, long long valor){
    if (c == NULL || valor <= 0)
        return -1;
    if (c->saldo < valor)
        return -1;
    c->saldo -= valor;
    c->saldo_reservado += valor;
    return 0;
}

int conta_libertar_fundos(struct Conta *c, long long valor){
    if (c == NULL || valor <= 0)
        return -1;
    if (c->saldo_reservado < valor)
        return -1;
    c->saldo_reservado -= valor;
    c->saldo += valor;
    return 0;
}

int conta_reservar_acoes(struct Conta *c, int acao, int qtd){
    if (c == NULL || acao < 0 || acao >= N_ACOES || qtd <= 0)
        return -1;
    if (c->acoes[acao] < qtd)
        return -1;
    c->acoes[acao] -= qtd;
    c->acoes_reservadas[acao] += qtd;
    return 0;
}

int conta_libertar_acoes(struct Conta *c, int acao, int qtd){
    if (c == NULL || acao < 0 || acao >= N_ACOES || qtd <= 0)
        return -1;
    if (c->acoes_reservadas[acao] < qtd)
        return -1;
    c->acoes_reservadas[acao] -= qtd;
    c->acoes[acao] += qtd;
    return 0;    
}

void mercado_imprimir(void) {
    for (int i = 0; i < N_CONTAS; i++) {
        printf("conta %d (corretora %d): saldo=%lld reservado=%lld acoes=[", contas[i].id, contas[i].corretora, contas[i].saldo, contas[i].saldo_reservado);
        for (int a = 0; a < N_ACOES; a++)
            printf("%d ", contas[i].acoes[a]);
        printf("]\n");
    }
}