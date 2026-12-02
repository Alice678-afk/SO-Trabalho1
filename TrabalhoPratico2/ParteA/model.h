#ifndef MODEL_H //se MODEL_H não existe, lê o que vem a seguir
#define MODEL_H //define MODEL_H, depois este ficheiro é ignorado

#define N_CONTAS 8 //número de contas
#define N_ACOES 4 //número de ações
#define N_CORRETORAS 2 //número de corretoras

struct Conta {
    int id;
    int corretora;
    long long saldo;
    long long saldo_reservado;
    int acoes[N_ACOES];
    int acoes_reservadas[N_ACOES];
};

int mercado_init(long long saldo_inicial, int acoes_iniciais);
void mercado_imprimir(void);

struct Conta *conta_obter(int id);

int conta_reservar_fundos(struct Conta *c, long long valor);

int conta_libertar_fundos(struct Conta *c, long long valor);

int conta_reservar_acoes(struct Conta *c, int acao, int qtd);

int conta_libertar_acoes(struct Conta *c, int acao, int qtd);

#endif