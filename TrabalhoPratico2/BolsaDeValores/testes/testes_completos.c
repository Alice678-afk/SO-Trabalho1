/*
 * testes_completos.c - Bateria de testes do Simulador de Bolsa de Valores
 * (Trabalho Prático #2 de Sistemas Operativos, Univ. de Aveiro / DETI)
 *
 * Testa, sem alterar o código do projeto, as interfaces públicas dos módulos:
 *   modelo (ParteA/model.h), logger, clearing e supervisor (ParteB).
 *
 * Cada grupo corre num processo filho (fork), por três razões:
 *   1. isola o estado global (contas, livros, threads de clearing/supervisor);
 *   2. um deadlock ou bloqueio infinito é apanhado por um alarm() e é reportado
 *      como falha, em vez de bloquear a bateria inteira;
 *   3. uma falha grave (crash) num grupo não impede os restantes.
 *
 * Compilar e correr (a partir da raiz do projeto):  make testes
 * Correr só um grupo:                               ./testes_completos 4
 * Código de saída: 0 se todas as verificações passaram, 1 caso contrário.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "../ParteA/model.h"
#include "clearing.h"
#include "logger.h"
#include "supervisor.h"

#define SALDO_INICIAL  10000LL
#define ACOES_INICIAIS 10

/* ------------------------------------------------------------------------ */
/* Infraestrutura de testes                                                  */
/* ------------------------------------------------------------------------ */

typedef struct {
    int verificacoes;
    int falhas;
} Contadores;

/* Memória partilhada entre o processo pai e os filhos (um grupo por filho).
 * Só a thread principal de cada grupo chama VERIFICAR; as threads auxiliares
 * guardam resultados em variáveis que a principal verifica depois. */
static Contadores *cont;

static void verificar(int ok, const char *descricao, int linha)
{
    cont->verificacoes++;
    if (ok) {
        printf("  [ OK ] %s\n", descricao);
    } else {
        cont->falhas++;
        printf("  [FALHA] %s (linha %d)\n", descricao, linha);
    }
    fflush(stdout);
}

#define VERIFICAR(cond, desc) verificar((cond) ? 1 : 0, (desc), __LINE__)

static double relogio(clockid_t id)
{
    struct timespec ts;
    clock_gettime(id, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static void dormir_ms(long ms)
{
    struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
}

/* Prepara um grupo: abre o log (se pedido) e inicializa o mercado. */
static void preparar(const char *ficheiro_log)
{
    if (ficheiro_log != NULL) {
        VERIFICAR(logger_init(ficheiro_log) == 0, "logger_init abre o ficheiro de log");
    }
    VERIFICAR(mercado_init(SALDO_INICIAL, ACOES_INICIAIS) == 0,
              "mercado_init com valores válidos");
}

static void terminar(void)
{
    mercado_destroy();
    logger_close();
}

static EstadoRecursos estado_conta(int id)
{
    EstadoRecursos r[N_CONTAS];
    memset(r, 0, sizeof(r));
    recursos_obter(r, N_CONTAS);
    return r[id];
}

/* Aborta e liberta todas as ordens pendentes (deixa os livros vazios). */
static void limpar_ordens(void)
{
    Ordem p[N_ORDENS_TOTAL_MAX];
    int n = ordens_pendentes_obter(p, N_ORDENS_TOTAL_MAX);
    for (int i = 0; i < n; i++) {
        ordem_abortar(p[i].acao, p[i].id);
        ordem_esperar(p[i].acao, p[i].id);
    }
}

/*
 * Invariantes do sistema (só válidos com o sistema "quieto"):
 *  1. o dinheiro total (disponível + reservado) nunca muda;
 *  2. o total de cada ação (disponível + reservada) nunca muda;
 *  3. o dinheiro reservado é igual ao valor das compras pendentes;
 *  4. as ações reservadas são iguais às quantidades das vendas pendentes.
 */
static int invariantes_ok(void)
{
    EstadoRecursos r[N_CONTAS];
    Ordem p[N_ORDENS_TOTAL_MAX];

    if (recursos_obter(r, N_CONTAS) != N_CONTAS) {
        return 0;
    }
    int n = ordens_pendentes_obter(p, N_ORDENS_TOTAL_MAX);
    if (n < 0) {
        return 0;
    }

    long long dinheiro = 0, reservado = 0, compras = 0;
    long long acoes[N_ACOES] = {0}, acoes_res[N_ACOES] = {0}, vendas[N_ACOES] = {0};

    for (int i = 0; i < N_CONTAS; i++) {
        dinheiro  += r[i].saldo_disponivel + r[i].saldo_reservado;
        reservado += r[i].saldo_reservado;
        for (int a = 0; a < N_ACOES; a++) {
            acoes[a]     += r[i].acoes_disponiveis[a] + r[i].acoes_reservadas[a];
            acoes_res[a] += r[i].acoes_reservadas[a];
        }
    }
    for (int i = 0; i < n; i++) {
        if (p[i].tipo == ORDEM_COMPRA) {
            compras += (long long)p[i].qtd * p[i].preco;
        } else {
            vendas[p[i].acao] += p[i].qtd;
        }
    }

    if (dinheiro != (long long)N_CONTAS * SALDO_INICIAL || reservado != compras) {
        return 0;
    }
    for (int a = 0; a < N_ACOES; a++) {
        if (acoes[a] != (long long)N_CONTAS * ACOES_INICIAIS || acoes_res[a] != vendas[a]) {
            return 0;
        }
    }
    return 1;
}

static int contar_no_log(const char *ficheiro, const char *padrao)
{
    FILE *f = fopen(ficheiro, "r");
    if (f == NULL) {
        return -1;
    }
    char linha[512];
    int total = 0;
    while (fgets(linha, sizeof(linha), f) != NULL) {
        if (strstr(linha, padrao) != NULL) {
            total++;
        }
    }
    fclose(f);
    return total;
}

/* ------------------------------------------------------------------------ */
/* Grupo 1: contas, carteiras e reservas                                     */
/* ------------------------------------------------------------------------ */

static void grupo_contas(void)
{
    VERIFICAR(mercado_init(-1, ACOES_INICIAIS) == -1, "mercado_init rejeita saldo negativo");
    VERIFICAR(mercado_init(SALDO_INICIAL, -1) == -1, "mercado_init rejeita ações negativas");

    preparar("testes_1_contas.log");

    VERIFICAR(conta_obter(-1) == NULL, "conta_obter(-1) devolve NULL");
    VERIFICAR(conta_obter(N_CONTAS) == NULL, "conta_obter(N_CONTAS) devolve NULL");

    struct Conta *c0 = conta_obter(0);
    struct Conta *c1 = conta_obter(1);
    VERIFICAR(c0 != NULL && c1 != NULL, "conta_obter devolve contas válidas");
    if (c0 == NULL || c1 == NULL) {
        return;
    }
    VERIFICAR(c0->corretora == 0 && c1->corretora == 1 && conta_obter(2)->corretora == 0,
              "contas distribuídas alternadamente pelas corretoras");

    EstadoRecursos r[N_CONTAS];
    int iniciais = (recursos_obter(r, N_CONTAS) == N_CONTAS);
    for (int i = 0; iniciais && i < N_CONTAS; i++) {
        iniciais = r[i].saldo_disponivel == SALDO_INICIAL && r[i].saldo_reservado == 0;
        for (int a = 0; a < N_ACOES; a++) {
            iniciais = iniciais && r[i].acoes_disponiveis[a] == ACOES_INICIAIS &&
                       r[i].acoes_reservadas[a] == 0;
        }
    }
    VERIFICAR(iniciais, "estado inicial: 10000 de saldo e 10 ações de cada título, sem reservas");
    VERIFICAR(recursos_obter(r, N_CONTAS - 1) == -1, "recursos_obter rejeita capacidade insuficiente");
    VERIFICAR(recursos_obter(NULL, N_CONTAS) == -1, "recursos_obter rejeita destino NULL");

    /* Fundos */
    VERIFICAR(conta_reservar_fundos(c0, 3000) == 0, "reservar 3000 de fundos com saldo suficiente");
    EstadoRecursos e = estado_conta(0);
    VERIFICAR(e.saldo_disponivel == 7000 && e.saldo_reservado == 3000,
              "saldo passa de disponível (7000) para reservado (3000)");
    VERIFICAR(conta_libertar_fundos(c0, 3000) == 0, "libertar os 3000 reservados");
    e = estado_conta(0);
    VERIFICAR(e.saldo_disponivel == SALDO_INICIAL && e.saldo_reservado == 0,
              "saldo volta ao valor inicial");
    VERIFICAR(conta_libertar_fundos(c0, 1) == -1, "libertar mais do que o reservado falha");
    VERIFICAR(conta_reservar_fundos(NULL, 1) == -1, "reservar fundos com conta NULL falha");
    VERIFICAR(conta_reservar_fundos(c0, 0) == -1, "reservar valor 0 falha");
    VERIFICAR(conta_reservar_fundos(c0, -5) == -1, "reservar valor negativo falha");

    /* Ações */
    VERIFICAR(conta_reservar_acoes(c0, 2, 4) == 0, "reservar 4 ações do título 2");
    e = estado_conta(0);
    VERIFICAR(e.acoes_disponiveis[2] == 6 && e.acoes_reservadas[2] == 4,
              "ações passam de disponíveis (6) para reservadas (4)");
    VERIFICAR(conta_reservar_acoes(c0, 2, 7) == -1, "reservar mais ações do que as disponíveis falha");
    VERIFICAR(conta_libertar_acoes(c0, 2, 5) == -1, "libertar mais ações do que as reservadas falha");
    VERIFICAR(conta_libertar_acoes(c0, 2, 4) == 0, "libertar as 4 ações reservadas");
    VERIFICAR(conta_reservar_acoes(c0, -1, 1) == -1, "título -1 é inválido");
    VERIFICAR(conta_reservar_acoes(c0, N_ACOES, 1) == -1, "título N_ACOES é inválido");
    VERIFICAR(conta_reservar_acoes(c0, 0, 0) == -1, "quantidade 0 é inválida");
    VERIFICAR(conta_reservar_acoes(NULL, 0, 1) == -1, "reservar ações com conta NULL falha");

    VERIFICAR(invariantes_ok(), "invariantes de conservação mantêm-se");
    terminar();
}

/* ------------------------------------------------------------------------ */
/* Grupo 2: ordens e gestão de recursos                                      */
/* ------------------------------------------------------------------------ */

static void grupo_ordens(void)
{
    preparar("testes_2_ordens.log");

    int idc = 0, idv = 0, id_tmp = 0;

    VERIFICAR(ordem_submeter(0, ORDEM_COMPRA, 0, 2, 100, &idc) == 0 && idc > 0,
              "submeter compra de 2 ações a 100");
    EstadoRecursos e = estado_conta(0);
    VERIFICAR(e.saldo_reservado == 200 && e.saldo_disponivel == SALDO_INICIAL - 200,
              "a compra reserva 200 de fundos (2 x 100)");

    VERIFICAR(ordem_submeter(1, ORDEM_VENDA, 0, 2, 100, &idv) == 0 && idv > 0 && idv != idc,
              "submeter venda de 2 ações a 100 (identificador distinto)");
    e = estado_conta(1);
    VERIFICAR(e.acoes_reservadas[0] == 2 && e.acoes_disponiveis[0] == ACOES_INICIAIS - 2,
              "a venda reserva 2 ações");

    Ordem p[N_ORDENS_TOTAL_MAX];
    int n = ordens_pendentes_obter(p, N_ORDENS_TOTAL_MAX);
    int campos = (n == 2);
    for (int i = 0; campos && i < n; i++) {
        campos = p[i].estado == ORDEM_PENDENTE && p[i].qtd == 2 && p[i].preco == 100 && p[i].acao == 0;
    }
    VERIFICAR(campos, "ordens_pendentes_obter devolve as 2 ordens pendentes com os campos certos");
    VERIFICAR(ordens_pendentes_obter(p, 1) == -1, "capacidade insuficiente é rejeitada");
    VERIFICAR(ordens_pendentes_obter(NULL, 10) == -1, "destino NULL é rejeitado");
    VERIFICAR(ordens_pendentes_obter(p, 0) == -1, "capacidade 0 é rejeitada");

    /* Validação de argumentos */
    VERIFICAR(ordem_submeter(-1, ORDEM_COMPRA, 0, 1, 1, &id_tmp) == -1, "conta -1 é rejeitada");
    VERIFICAR(ordem_submeter(N_CONTAS, ORDEM_COMPRA, 0, 1, 1, &id_tmp) == -1, "conta inexistente é rejeitada");
    VERIFICAR(ordem_submeter(0, ORDEM_COMPRA, -1, 1, 1, &id_tmp) == -1, "título -1 é rejeitado");
    VERIFICAR(ordem_submeter(0, ORDEM_COMPRA, N_ACOES, 1, 1, &id_tmp) == -1, "título inexistente é rejeitado");
    VERIFICAR(ordem_submeter(0, ORDEM_COMPRA, 0, 0, 1, &id_tmp) == -1, "quantidade 0 é rejeitada");
    VERIFICAR(ordem_submeter(0, ORDEM_COMPRA, 0, -3, 1, &id_tmp) == -1, "quantidade negativa é rejeitada");
    VERIFICAR(ordem_submeter(0, ORDEM_COMPRA, 0, 1, 0, &id_tmp) == -1, "preço 0 é rejeitado");
    VERIFICAR(ordem_submeter(0, ORDEM_COMPRA, 0, 1, -1, &id_tmp) == -1, "preço negativo é rejeitado");
    VERIFICAR(ordem_submeter(0, (TipoOrdem)7, 0, 1, 1, &id_tmp) == -1, "tipo de ordem inválido é rejeitado");
    VERIFICAR(ordem_submeter(0, ORDEM_COMPRA, 0, 1, 1, NULL) == -1, "ponteiro de identificador NULL é rejeitado");
    VERIFICAR(ordem_submeter(0, ORDEM_COMPRA, 0, 2, LLONG_MAX, &id_tmp) == -1,
              "overflow de preço x quantidade é rejeitado");
    VERIFICAR(ordem_submeter(2, ORDEM_VENDA, 0, ACOES_INICIAIS + 1, 10, &id_tmp) == -1,
              "vender mais ações do que as que se tem é rejeitado");
    e = estado_conta(2);
    VERIFICAR(e.acoes_disponiveis[0] == ACOES_INICIAIS && e.acoes_reservadas[0] == 0,
              "uma ordem rejeitada não altera a carteira");

    /* Aborto devolve os recursos */
    VERIFICAR(ordem_abortar(0, idc) == 0, "abortar a compra pendente");
    e = estado_conta(0);
    VERIFICAR(e.saldo_reservado == 0 && e.saldo_disponivel == SALDO_INICIAL,
              "o aborto devolve os fundos reservados");
    VERIFICAR(ordem_abortar(0, idc) == -1, "abortar duas vezes a mesma ordem falha");
    VERIFICAR(ordem_abortar(0, 9999) == -1, "abortar ordem inexistente falha");
    VERIFICAR(ordem_abortar(-1, idc) == -1 && ordem_abortar(N_ACOES, idc) == -1,
              "abortar com título inválido falha");
    VERIFICAR(ordem_esperar(0, idc) == ORDEM_ABORTADA, "ordem_esperar devolve o estado ABORTADA");
    VERIFICAR(ordem_esperar(0, idc) == -1, "a posição foi libertada (a ordem já não existe)");
    VERIFICAR(ordem_abortar(0, idv) == 0, "abortar a venda pendente");
    e = estado_conta(1);
    VERIFICAR(e.acoes_reservadas[0] == 0 && e.acoes_disponiveis[0] == ACOES_INICIAIS,
              "o aborto devolve as ações reservadas");
    ordem_esperar(0, idv);

    /* Livro cheio e reutilização de posições */
    int ids[N_ORDENS_MAX];
    int aceites = 0;
    for (int i = 0; i < N_ORDENS_MAX; i++) {
        if (ordem_submeter(0, ORDEM_COMPRA, 1, 1, 1, &ids[i]) == 0) {
            aceites++;
        }
    }
    VERIFICAR(aceites == N_ORDENS_MAX, "o livro aceita exatamente N_ORDENS_MAX (64) ordens");
    VERIFICAR(ordem_submeter(0, ORDEM_COMPRA, 1, 1, 1, &id_tmp) == -1, "a ordem 65 é rejeitada (livro cheio)");
    e = estado_conta(0);
    VERIFICAR(e.saldo_reservado == N_ORDENS_MAX, "a ordem rejeitada devolveu a sua reserva");
    VERIFICAR(invariantes_ok(), "invariantes com o livro cheio");
    for (int i = 0; i < N_ORDENS_MAX; i++) {
        ordem_abortar(1, ids[i]);
        ordem_esperar(1, ids[i]);
    }
    e = estado_conta(0);
    VERIFICAR(e.saldo_reservado == 0 && e.saldo_disponivel == SALDO_INICIAL,
              "abortar as 64 ordens devolve todos os fundos");
    VERIFICAR(ordem_submeter(0, ORDEM_COMPRA, 1, 1, 1, &id_tmp) == 0,
              "uma posição libertada pode ser reutilizada");
    limpar_ordens();

    VERIFICAR(invariantes_ok(), "invariantes de conservação no fim do grupo");
    terminar();
}

/* ------------------------------------------------------------------------ */
/* Grupo 3: execução de ordens (transações)                                  */
/* ------------------------------------------------------------------------ */

static void grupo_execucao(void)
{
    preparar("testes_3_execucao.log");

    int idc = 0, idv = 0, idv2 = 0, ic5 = 0, iv5 = 0;
    ordem_submeter(2, ORDEM_COMPRA, 1, 3, 120, &idc);   /* reserva 360 */
    ordem_submeter(3, ORDEM_VENDA, 1, 3, 100, &idv);    /* reserva 3 ações */
    ordem_submeter(4, ORDEM_VENDA, 1, 2, 100, &idv2);   /* quantidade diferente */
    ordem_submeter(5, ORDEM_COMPRA, 1, 1, 100, &ic5);
    ordem_submeter(5, ORDEM_VENDA, 1, 1, 100, &iv5);    /* mesma conta */

    VERIFICAR(ordens_executar(1, idc, idv, 130) == -1, "preço de execução acima do limite do comprador é rejeitado");
    VERIFICAR(ordens_executar(1, idc, idv, 90) == -1, "preço de execução abaixo do mínimo do vendedor é rejeitado");
    VERIFICAR(ordens_executar(1, idc, idv2, 100) == -1, "quantidades diferentes são rejeitadas");
    VERIFICAR(ordens_executar(1, ic5, iv5, 100) == -1, "comprador e vendedor na mesma conta são rejeitados");
    VERIFICAR(ordens_executar(1, idv, idc, 100) == -1, "ordens com os papéis trocados são rejeitadas");
    VERIFICAR(ordens_executar(-1, idc, idv, 100) == -1, "título inválido é rejeitado");
    VERIFICAR(ordens_executar(1, 0, idv, 100) == -1, "identificador 0 é rejeitado");
    VERIFICAR(ordens_executar(1, idc, idc, 100) == -1, "mesma ordem nos dois lados é rejeitada");
    VERIFICAR(ordens_executar(1, idc, idv, 0) == -1, "preço de execução 0 é rejeitado");
    VERIFICAR(ordens_executar(1, 9999, idv, 100) == -1, "ordem inexistente é rejeitada");
    EstadoRecursos e = estado_conta(2);
    VERIFICAR(e.saldo_reservado == 360 && e.acoes_disponiveis[1] == ACOES_INICIAIS,
              "execuções rejeitadas não alteram nenhuma conta");

    VERIFICAR(ordens_executar(1, idc, idv, 100) == 0, "execução válida (compra a 120, venda a 100, preço 100)");
    e = estado_conta(2);
    VERIFICAR(e.saldo_disponivel == 9700 && e.saldo_reservado == 0 && e.acoes_disponiveis[1] == 13,
              "comprador: paga 300, recebe o reembolso de 60 e ganha 3 ações");
    e = estado_conta(3);
    VERIFICAR(e.saldo_disponivel == 10300 && e.acoes_reservadas[1] == 0 && e.acoes_disponiveis[1] == 7,
              "vendedor: recebe 300 e perde 3 ações");
    VERIFICAR(ordens_executar(1, idc, idv, 100) == -1, "executar duas vezes o mesmo par falha");
    VERIFICAR(ordem_esperar(1, idc) == ORDEM_EXECUTADA, "ordem de compra fica no estado EXECUTADA");
    VERIFICAR(ordem_esperar(1, idv) == ORDEM_EXECUTADA, "ordem de venda fica no estado EXECUTADA");

    /* Limites exatos: preço de execução igual ao limite de compra e de venda */
    int ia = 0, ib = 0;
    ordem_submeter(6, ORDEM_COMPRA, 2, 1, 50, &ia);
    ordem_submeter(7, ORDEM_VENDA, 2, 1, 50, &ib);
    VERIFICAR(ordens_executar(2, ia, ib, 50) == 0, "execução ao preço limite exato é aceite");
    ordem_esperar(2, ia);
    ordem_esperar(2, ib);

    limpar_ordens();
    VERIFICAR(invariantes_ok(), "invariantes de conservação no fim do grupo");
    terminar();
}

/* ------------------------------------------------------------------------ */
/* Grupo 4: esperas, timeouts e ausência de espera ativa                     */
/* ------------------------------------------------------------------------ */

typedef struct {
    int acao, id, conta;
    long long valor;
    int resultado;
    double duracao;
} ArgEspera;

static void *t_reservar_fundos(void *p)
{
    ArgEspera *a = p;
    double t0 = relogio(CLOCK_MONOTONIC);
    a->resultado = conta_reservar_fundos(conta_obter(a->conta), a->valor);
    a->duracao = relogio(CLOCK_MONOTONIC) - t0;
    return NULL;
}

static void *t_esperar_ordem(void *p)
{
    ArgEspera *a = p;
    double t0 = relogio(CLOCK_MONOTONIC);
    a->resultado = ordem_esperar(a->acao, a->id);
    a->duracao = relogio(CLOCK_MONOTONIC) - t0;
    return NULL;
}

static void grupo_esperas(void)
{
    preparar("testes_4_esperas.log");

    VERIFICAR(ordem_esperar(0, 0) == -1, "ordem_esperar com identificador 0 falha");
    VERIFICAR(ordem_esperar(0, 9999) == -1, "ordem_esperar com ordem inexistente falha");
    VERIFICAR(ordem_esperar(-1, 1) == -1, "ordem_esperar com título inválido falha");

    double cpu0 = relogio(CLOCK_PROCESS_CPUTIME_ID);
    double parede0 = relogio(CLOCK_MONOTONIC);

    /* T1: pede mais fundos do que a conta tem -> timeout */
    ArgEspera t1 = { .conta = 0, .valor = 2 * SALDO_INICIAL };

    /* T2: espera por uma ordem sem contraparte -> timeout e aborto */
    ArgEspera t2 = { .acao = 0 };
    ordem_submeter(1, ORDEM_COMPRA, 0, 1, 100, &t2.id);

    /* T3: espera por fundos que vão ser libertados ao fim de ~1 s */
    conta_reservar_fundos(conta_obter(2), SALDO_INICIAL);       /* conta 2 fica sem saldo */
    ArgEspera t3 = { .conta = 2, .valor = 5000 };

    /* T4: espera por uma ordem que vai ser executada ao fim de ~1 s */
    ArgEspera t4 = { .acao = 1 };
    int idv = 0;
    ordem_submeter(3, ORDEM_COMPRA, 1, 1, 100, &t4.id);
    ordem_submeter(4, ORDEM_VENDA, 1, 1, 100, &idv);

    pthread_t th[4];
    int criadas = 0;
    criadas += (pthread_create(&th[0], NULL, t_reservar_fundos, &t1) == 0);
    criadas += (pthread_create(&th[1], NULL, t_esperar_ordem, &t2) == 0);
    criadas += (pthread_create(&th[2], NULL, t_reservar_fundos, &t3) == 0);
    criadas += (pthread_create(&th[3], NULL, t_esperar_ordem, &t4) == 0);
    VERIFICAR(criadas == 4, "criadas as 4 threads em espera");
    if (criadas != 4) {
        return;
    }

    dormir_ms(1000);
    VERIFICAR(conta_libertar_fundos(conta_obter(2), 6000) == 0, "libertar 6000 de fundos na conta 2 (acorda a thread à espera)");
    VERIFICAR(ordens_executar(1, t4.id, idv, 100) == 0, "executar a ordem pela qual outra thread espera");

    for (int i = 0; i < 4; i++) {
        pthread_join(th[i], NULL);
    }
    double parede = relogio(CLOCK_MONOTONIC) - parede0;
    double cpu = relogio(CLOCK_PROCESS_CPUTIME_ID) - cpu0;

    VERIFICAR(t1.resultado == ETIMEDOUT && t1.duracao >= 4.5 && t1.duracao < 8.0,
              "pedido de fundos sem saldo termina com ETIMEDOUT ao fim de ~5 s");
    VERIFICAR(t2.resultado == ETIMEDOUT && t2.duracao >= 4.5 && t2.duracao < 8.0,
              "espera por ordem sem contraparte termina com ETIMEDOUT ao fim de ~5 s");
    VERIFICAR(t3.resultado == 0 && t3.duracao < 3.0,
              "a espera por fundos acorda assim que há saldo (muito antes do timeout)");
    VERIFICAR(t4.resultado == ORDEM_EXECUTADA && t4.duracao < 3.0,
              "a espera por uma ordem acorda assim que ela é executada");

    EstadoRecursos e = estado_conta(1);
    VERIFICAR(e.saldo_reservado == 0 && e.saldo_disponivel == SALDO_INICIAL,
              "a ordem expirada devolveu os fundos reservados");
    e = estado_conta(0);
    VERIFICAR(e.fundos_pedidos == 0, "não ficou nenhum pedido de fundos pendente");

    char msg[160];
    snprintf(msg, sizeof(msg), "sem espera ativa: %.1f s de relógio com apenas %.3f s de CPU", parede, cpu);
    VERIFICAR(parede >= 4.5 && cpu < 1.0, msg);

    ordem_esperar(1, idv);
    conta_libertar_fundos(conta_obter(2), conta_obter(2)->saldo_reservado);
    limpar_ordens();
    VERIFICAR(invariantes_ok(), "invariantes de conservação no fim do grupo");
    terminar();
}

/* ------------------------------------------------------------------------ */
/* Grupo 5: concorrência e sincronização                                     */
/* ------------------------------------------------------------------------ */

#define N_THREADS_CONTA 8
#define ITER_CONTA      20000

static void *t_mesma_conta(void *p)
{
    int *erros = p;
    struct Conta *c = conta_obter(0);
    for (int i = 0; i < ITER_CONTA; i++) {
        if (conta_reservar_fundos(c, 1) != 0) (*erros)++;
        if (conta_libertar_fundos(c, 1) != 0) (*erros)++;
        if (conta_reservar_acoes(c, 0, 1) != 0) (*erros)++;
        if (conta_libertar_acoes(c, 0, 1) != 0) (*erros)++;
    }
    return NULL;
}

/* Uma transferência completa: o vendedor vende 1 ação ao comprador por 100. */
static int transferir(int vendedor, int comprador, int acao)
{
    int idv = 0, idc = 0;
    if (ordem_submeter(vendedor, ORDEM_VENDA, acao, 1, 100, &idv) != 0) {
        return -1;
    }
    if (ordem_submeter(comprador, ORDEM_COMPRA, acao, 1, 100, &idc) != 0) {
        ordem_abortar(acao, idv);
        ordem_esperar(acao, idv);
        return -1;
    }
    int ret = ordens_executar(acao, idc, idv, 100);
    if (ret != 0) {
        ordem_abortar(acao, idc);
        ordem_abortar(acao, idv);
    }
    ordem_esperar(acao, idc);
    ordem_esperar(acao, idv);
    return ret;
}

typedef struct {
    int a, b, acao, iteracoes, erros;
} ArgCruzado;

/* Cada thread vende de a para b e logo a seguir de b para a, pelo que o saldo
 * líquido de cada conta é nulo ao fim de cada iteração. A thread "gémea" faz o
 * mesmo com a e b trocados, e as duas bloqueiam as mesmas contas em sentidos
 * opostos: é o cenário clássico de deadlock se a ordem dos mutexes falhar. */
static void *t_cruzado(void *p)
{
    ArgCruzado *x = p;
    for (int i = 0; i < x->iteracoes; i++) {
        if (transferir(x->a, x->b, x->acao) != 0) x->erros++;
        if (transferir(x->b, x->a, x->acao) != 0) x->erros++;
    }
    return NULL;
}

typedef struct {
    int conta, aceites, rejeitadas;
} ArgLivro;

static void *t_livro_cheio(void *p)
{
    ArgLivro *a = p;
    for (int i = 0; i < 10; i++) {
        int id = 0;
        if (ordem_submeter(a->conta, ORDEM_COMPRA, 3, 1, 1, &id) == 0) {
            a->aceites++;
        } else {
            a->rejeitadas++;
        }
    }
    return NULL;
}

typedef struct {
    int acao, idc, idv;
    pthread_barrier_t *barreira;
    int resultado;
} ArgCorrida;

static void *t_corrida_executar(void *p)
{
    ArgCorrida *a = p;
    pthread_barrier_wait(a->barreira);
    a->resultado = ordens_executar(a->acao, a->idc, a->idv, 100);
    return NULL;
}

static void *t_corrida_abortar(void *p)
{
    ArgCorrida *a = p;
    pthread_barrier_wait(a->barreira);
    a->resultado = ordem_abortar(a->acao, a->idc);
    return NULL;
}

static void grupo_concorrencia(void)
{
    /* Sem logger: evita que o ficheiro de log domine o tempo destes testes. */
    preparar(NULL);

    /* (a) Várias threads a mexer na mesma conta */
    pthread_t th[16];
    int erros[N_THREADS_CONTA] = {0};
    int criadas = 0;
    for (int i = 0; i < N_THREADS_CONTA; i++) {
        criadas += (pthread_create(&th[i], NULL, t_mesma_conta, &erros[i]) == 0);
    }
    VERIFICAR(criadas == N_THREADS_CONTA, "criadas 8 threads a reservar e libertar na mesma conta");
    int soma_erros = 0;
    for (int i = 0; i < criadas; i++) {
        pthread_join(th[i], NULL);
        soma_erros += erros[i];
    }
    EstadoRecursos e = estado_conta(0);
    VERIFICAR(soma_erros == 0, "nenhuma operação falhou (8 x 20000 iterações x 4 operações)");
    VERIFICAR(e.saldo_disponivel == SALDO_INICIAL && e.saldo_reservado == 0 &&
              e.acoes_disponiveis[0] == ACOES_INICIAIS && e.acoes_reservadas[0] == 0,
              "a conta termina exatamente no estado inicial (sem race conditions)");

    /* (b) Transações cruzadas em sentidos opostos (hierarquia de mutexes) */
    ArgCruzado cz[4] = {
        { .a = 0, .b = 1, .acao = 0, .iteracoes = 3000 },
        { .a = 1, .b = 0, .acao = 0, .iteracoes = 3000 },
        { .a = 2, .b = 3, .acao = 0, .iteracoes = 3000 },
        { .a = 3, .b = 2, .acao = 0, .iteracoes = 3000 },
    };
    criadas = 0;
    for (int i = 0; i < 4; i++) {
        criadas += (pthread_create(&th[i], NULL, t_cruzado, &cz[i]) == 0);
    }
    VERIFICAR(criadas == 4, "criadas 4 threads com transações em sentidos opostos");
    soma_erros = 0;
    for (int i = 0; i < criadas; i++) {
        pthread_join(th[i], NULL);
        soma_erros += cz[i].erros;
    }
    VERIFICAR(soma_erros == 0, "24000 transações em sentidos opostos concluídas sem erros nem deadlock");
    int iguais = 1;
    for (int i = 0; i < 4; i++) {
        e = estado_conta(i);
        iguais = iguais && e.saldo_disponivel == SALDO_INICIAL && e.saldo_reservado == 0 &&
                 e.acoes_disponiveis[0] == ACOES_INICIAIS && e.acoes_reservadas[0] == 0;
    }
    VERIFICAR(iguais, "transferências simétricas deixam as contas como estavam");
    VERIFICAR(invariantes_ok(), "invariantes de conservação após as transações cruzadas");

    /* (c) Livro cheio com 16 threads a submeter em simultâneo */
    ArgLivro lv[16];
    memset(lv, 0, sizeof(lv));
    criadas = 0;
    for (int i = 0; i < 16; i++) {
        lv[i].conta = i % N_CONTAS;
        criadas += (pthread_create(&th[i], NULL, t_livro_cheio, &lv[i]) == 0);
    }
    int aceites = 0, rejeitadas = 0;
    for (int i = 0; i < criadas; i++) {
        pthread_join(th[i], NULL);
        aceites += lv[i].aceites;
        rejeitadas += lv[i].rejeitadas;
    }
    VERIFICAR(criadas == 16 && aceites == N_ORDENS_MAX && rejeitadas == 160 - N_ORDENS_MAX,
              "16 threads x 10 submissões: aceites exatamente 64, rejeitadas 96");
    VERIFICAR(invariantes_ok(), "invariantes com o livro cheio e várias threads");
    limpar_ordens();
    VERIFICAR(invariantes_ok(), "invariantes depois de abortar todas as ordens");

    /* (d) Corrida entre executar e abortar a mesma ordem */
    int violacoes = 0, execucoes = 0, abortos = 0;
    for (int it = 0; it < 300; it++) {
        int idc = 0, idv = 0;
        if (ordem_submeter(2, ORDEM_COMPRA, 0, 1, 100, &idc) != 0 ||
            ordem_submeter(3, ORDEM_VENDA, 0, 1, 100, &idv) != 0) {
            violacoes++;
            break;
        }
        pthread_barrier_t barreira;
        pthread_barrier_init(&barreira, NULL, 2);
        ArgCorrida ex = { .acao = 0, .idc = idc, .idv = idv, .barreira = &barreira, .resultado = -2 };
        ArgCorrida ab = { .acao = 0, .idc = idc, .idv = idv, .barreira = &barreira, .resultado = -2 };
        pthread_create(&th[0], NULL, t_corrida_executar, &ex);
        pthread_create(&th[1], NULL, t_corrida_abortar, &ab);
        pthread_join(th[0], NULL);
        pthread_join(th[1], NULL);
        pthread_barrier_destroy(&barreira);

        if ((ex.resultado == 0) == (ab.resultado == 0)) {
            violacoes++;            /* ou ganharam os dois, ou perderam os dois */
        }
        execucoes += (ex.resultado == 0);
        abortos += (ab.resultado == 0);
        ordem_abortar(0, idv);
        ordem_esperar(0, idc);
        ordem_esperar(0, idv);
        if (ex.resultado == 0 && transferir(2, 3, 0) != 0) {
            violacoes++;            /* repõe a ação e o dinheiro para a iteração seguinte */
            break;
        }
    }
    char msg[160];
    snprintf(msg, sizeof(msg), "executar e abortar a mesma ordem: só um vence (%d execuções, %d abortos em 300)",
             execucoes, abortos);
    VERIFICAR(violacoes == 0, msg);
    VERIFICAR(invariantes_ok(), "invariantes de conservação no fim do grupo");
    terminar();
}

/* ------------------------------------------------------------------------ */
/* Grupo 6: logger (auditoria)                                               */
/* ------------------------------------------------------------------------ */

#define N_THREADS_LOG 8
#define LINHAS_LOG    200

static void *t_escrever_log(void *p)
{
    int t = *(int *)p;
    for (int i = 0; i < LINHAS_LOG; i++) {
        log_event("TESTE", "t=%d i=%d fim", t, i);
    }
    return NULL;
}

static void grupo_logger(void)
{
    const char *ficheiro = "testes_6_logger.log";

    VERIFICAR(logger_init("/nao/existe/x.log") == -1, "logger_init com caminho inválido devolve erro");
    log_event("TESTE", "sem logger ativo %d", 1);
    VERIFICAR(1, "log_event sem logger ativo não rebenta");

    VERIFICAR(logger_init(ficheiro) == 0, "logger_init com caminho válido");
    pthread_t th[N_THREADS_LOG];
    int ids[N_THREADS_LOG];
    int criadas = 0;
    for (int i = 0; i < N_THREADS_LOG; i++) {
        ids[i] = i;
        criadas += (pthread_create(&th[i], NULL, t_escrever_log, &ids[i]) == 0);
    }
    for (int i = 0; i < criadas; i++) {
        pthread_join(th[i], NULL);
    }
    logger_close();

    FILE *f = fopen(ficheiro, "r");
    VERIFICAR(f != NULL, "o ficheiro de log foi criado");
    if (f == NULL) {
        return;
    }
    char linha[512];
    int total = 0, validas = 0;
    int vistas[N_THREADS_LOG][LINHAS_LOG];
    memset(vistas, 0, sizeof(vistas));
    while (fgets(linha, sizeof(linha), f) != NULL) {
        long s = 0, ms = 0;
        char cat[32];
        int t = -1, i = -1;
        total++;
        if (sscanf(linha, "[%ld.%ld] [%31[A-Z_]] t=%d i=%d fim", &s, &ms, cat, &t, &i) == 5 &&
            strcmp(cat, "TESTE") == 0 && t >= 0 && t < N_THREADS_LOG && i >= 0 && i < LINHAS_LOG) {
            validas++;
            vistas[t][i]++;
        }
    }
    fclose(f);
    int uma_vez = 1;
    for (int t = 0; t < N_THREADS_LOG; t++) {
        for (int i = 0; i < LINHAS_LOG; i++) {
            uma_vez = uma_vez && vistas[t][i] == 1;
        }
    }
    VERIFICAR(criadas == N_THREADS_LOG && total == N_THREADS_LOG * LINHAS_LOG,
              "8 threads x 200 eventos: o ficheiro tem exatamente 1600 linhas");
    VERIFICAR(validas == total, "todas as linhas têm formato [segundos.ms] [CATEGORIA] mensagem (sem linhas misturadas)");
    VERIFICAR(uma_vez, "cada evento aparece uma única vez (nenhum perdido ou duplicado)");

    log_event("TESTE", "depois de fechar %d", 1);
    VERIFICAR(1, "log_event depois de logger_close não rebenta");

    VERIFICAR(logger_init(ficheiro) == 0, "reabrir o mesmo ficheiro");
    logger_close();
    f = fopen(ficheiro, "r");
    long tamanho = -1;
    if (f != NULL) {
        fseek(f, 0, SEEK_END);
        tamanho = ftell(f);
        fclose(f);
    }
    VERIFICAR(tamanho == 0, "reabrir o ficheiro apaga o conteúdo anterior (modo \"w\")");
}

/* ------------------------------------------------------------------------ */
/* Grupo 7: integração com Clearing House e Supervisor                       */
/* ------------------------------------------------------------------------ */

static int esperar_pendentes_ate(int maximo, int limite_ms)
{
    Ordem p[N_ORDENS_TOTAL_MAX];
    for (int t = 0; t <= limite_ms; t += 50) {
        int n = ordens_pendentes_obter(p, N_ORDENS_TOTAL_MAX);
        if (n >= 0 && n <= maximo) {
            return 1;
        }
        dormir_ms(50);
    }
    return 0;
}

static int n_pendentes(void)
{
    Ordem p[N_ORDENS_TOTAL_MAX];
    return ordens_pendentes_obter(p, N_ORDENS_TOTAL_MAX);
}

static void grupo_integracao(void)
{
    const char *log = "testes_7_integracao.log";
    preparar(log);

    pthread_t th_clearing, th_supervisor;
    VERIFICAR(pthread_create(&th_clearing, NULL, thread_clearing, NULL) == 0, "thread da Clearing House criada");
    VERIFICAR(pthread_create(&th_supervisor, NULL, thread_supervisor, NULL) == 0, "thread do Supervisor criada");

    /* A) Compra e venda compatíveis: a Clearing House executa-as sozinha */
    int idc = 0, idv = 0;
    double t0 = relogio(CLOCK_MONOTONIC);
    ordem_submeter(2, ORDEM_COMPRA, 1, 3, 120, &idc);
    ordem_submeter(3, ORDEM_VENDA, 1, 3, 100, &idv);
    VERIFICAR(ordem_esperar(1, idc) == ORDEM_EXECUTADA && ordem_esperar(1, idv) == ORDEM_EXECUTADA,
              "A) a Clearing House executou o par compatível");
    VERIFICAR(relogio(CLOCK_MONOTONIC) - t0 < 3.0, "A) a execução ocorreu em menos de 3 s");
    EstadoRecursos e = estado_conta(2);
    VERIFICAR(e.saldo_disponivel == 9700 && e.acoes_disponiveis[1] == 13,
              "A) comprador: saldo 9700 e 13 ações (preço de execução 100)");
    e = estado_conta(3);
    VERIFICAR(e.saldo_disponivel == 10300 && e.acoes_disponiveis[1] == 7,
              "A) vendedor: saldo 10300 e 7 ações");

    /* B) Deadlock de duas contas: o Supervisor aborta uma ordem */
    int b[4] = {0};
    int antes = contar_no_log(log, "[DEADLOCK]");
    ordem_submeter(0, ORDEM_COMPRA, 0, 2, 80, &b[0]);
    ordem_submeter(0, ORDEM_VENDA, 0, 2, 100, &b[1]);
    ordem_submeter(1, ORDEM_COMPRA, 0, 2, 80, &b[2]);
    ordem_submeter(1, ORDEM_VENDA, 0, 2, 100, &b[3]);
    VERIFICAR(esperar_pendentes_ate(3, 4000), "B) o Supervisor abortou uma ordem do ciclo de 2 contas");
    VERIFICAR(contar_no_log(log, "[DEADLOCK]") > antes, "B) o evento DEADLOCK ficou registado no log");
    for (int i = 0; i < 4; i++) {
        ordem_abortar(0, b[i]);
        ordem_esperar(0, b[i]);
    }
    VERIFICAR(invariantes_ok(), "B) rollback: nenhum recurso ficou preso (invariantes OK)");

    /* C) Sem ciclo não há aborto (nenhum falso positivo) */
    int c1 = 0, c2 = 0;
    antes = contar_no_log(log, "[DEADLOCK]");
    ordem_submeter(4, ORDEM_COMPRA, 2, 1, 50, &c1);
    ordem_submeter(5, ORDEM_VENDA, 2, 1, 90, &c2);
    dormir_ms(2500);
    VERIFICAR(n_pendentes() == 2 && contar_no_log(log, "[DEADLOCK]") == antes,
              "C) duas ordens incompatíveis sem ciclo não são abortadas (2,5 s observados)");
    ordem_abortar(2, c1);
    ordem_abortar(2, c2);
    ordem_esperar(2, c1);
    ordem_esperar(2, c2);

    /* D) Ciclo de 3 contas: 0 -> 1 -> 2 -> 0 */
    int d[6] = {0};
    antes = contar_no_log(log, "[DEADLOCK]");
    ordem_submeter(0, ORDEM_COMPRA, 0, 1, 80, &d[0]);
    ordem_submeter(1, ORDEM_VENDA, 0, 1, 100, &d[1]);
    ordem_submeter(1, ORDEM_COMPRA, 1, 1, 80, &d[2]);
    ordem_submeter(2, ORDEM_VENDA, 1, 1, 100, &d[3]);
    ordem_submeter(2, ORDEM_COMPRA, 2, 1, 80, &d[4]);
    ordem_submeter(0, ORDEM_VENDA, 2, 1, 100, &d[5]);
    VERIFICAR(esperar_pendentes_ate(5, 4000), "D) o Supervisor abortou uma ordem do ciclo de 3 contas");
    VERIFICAR(contar_no_log(log, "[DEADLOCK]") > antes, "D) o evento DEADLOCK do ciclo de 3 contas ficou no log");
    int acao_ordem[6] = {0, 0, 1, 1, 2, 2};
    for (int i = 0; i < 6; i++) {
        ordem_abortar(acao_ordem[i], d[i]);
        ordem_esperar(acao_ordem[i], d[i]);
    }
    VERIFICAR(invariantes_ok(), "D) invariantes de conservação após o rollback");

    supervisor_parar();
    clearing_parar();
    VERIFICAR(pthread_join(th_supervisor, NULL) == 0, "thread do Supervisor terminou com pthread_join");
    VERIFICAR(pthread_join(th_clearing, NULL) == 0, "thread da Clearing House terminou com pthread_join");
    VERIFICAR(contar_no_log(log, "[TRANSACAO]") >= 1 && contar_no_log(log, "[ORDEM_SUBMETIDA]") >= 10,
              "o log contém transações e submissões de ordens");
    terminar();
}

/* ------------------------------------------------------------------------ */
/* Execução dos grupos                                                       */
/* ------------------------------------------------------------------------ */

typedef void (*FuncGrupo)(void);

static void executar_grupo(int numero, const char *titulo, FuncGrupo f, int limite_s)
{
    printf("\n== Grupo %d: %s ==\n", numero, titulo);
    fflush(stdout);
    int v0 = cont->verificacoes, f0 = cont->falhas;

    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        cont->verificacoes++;
        cont->falhas++;
        return;
    }
    if (pid == 0) {
        alarm((unsigned)limite_s);          /* rede de segurança contra deadlocks */
        f();
        fflush(stdout);
        _exit(0);
    }

    int estado = 0;
    waitpid(pid, &estado, 0);
    if (WIFSIGNALED(estado)) {
        int sinal = WTERMSIG(estado);
        cont->verificacoes++;
        cont->falhas++;
        if (sinal == SIGALRM) {
            printf("  [FALHA] limite de %d s excedido: possível deadlock ou bloqueio infinito\n", limite_s);
        } else {
            printf("  [FALHA] o grupo terminou abruptamente (sinal %d: %s)\n", sinal, strsignal(sinal));
        }
    } else if (WEXITSTATUS(estado) != 0) {
        cont->verificacoes++;
        cont->falhas++;
        printf("  [FALHA] o grupo terminou com código %d\n", WEXITSTATUS(estado));
    }
    printf("  -> %d verificações, %d falhas\n", cont->verificacoes - v0, cont->falhas - f0);
    fflush(stdout);
}

int main(int argc, char **argv)
{
    int so_grupo = (argc > 1) ? atoi(argv[1]) : 0;

    cont = mmap(NULL, sizeof(*cont), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (cont == MAP_FAILED) {
        perror("mmap");
        return 2;
    }
    memset(cont, 0, sizeof(*cont));
    setvbuf(stdout, NULL, _IOLBF, 0);

    static const struct {
        const char *titulo;
        FuncGrupo f;
        int limite_s;
    } grupos[] = {
        { "Modelo: contas, carteiras e reservas",           grupo_contas,       30 },
        { "Ordens e gestão de recursos",                    grupo_ordens,       30 },
        { "Execução de ordens (transações)",                grupo_execucao,     30 },
        { "Esperas, timeouts e ausência de espera ativa",   grupo_esperas,      40 },
        { "Concorrência e sincronização",                   grupo_concorrencia, 120 },
        { "Logger (auditoria)",                             grupo_logger,       30 },
        { "Integração: Clearing House e Supervisor",        grupo_integracao,   90 },
    };
    int n_grupos = (int)(sizeof(grupos) / sizeof(grupos[0]));

    printf("Testes completos do Simulador de Bolsa de Valores\n");
    double t0 = relogio(CLOCK_MONOTONIC);
    for (int i = 0; i < n_grupos; i++) {
        if (so_grupo == 0 || so_grupo == i + 1) {
            executar_grupo(i + 1, grupos[i].titulo, grupos[i].f, grupos[i].limite_s);
        }
    }

    printf("\n==============================================================\n");
    printf("RESUMO: %d verificações, %d falhas (%.1f s)\n", cont->verificacoes, cont->falhas,
           relogio(CLOCK_MONOTONIC) - t0);
    printf("%s\n", cont->falhas == 0 ? "TODOS OS TESTES PASSARAM" : "HÁ TESTES A FALHAR");
    printf("Logs de cada grupo: testes_*.log\n");

    int falhas = cont->falhas;
    munmap(cont, sizeof(*cont));
    return falhas == 0 ? 0 : 1;
}