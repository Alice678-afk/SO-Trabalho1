#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <time.h>
#include "trader.h"
#include "../ParteA/model.h"
#include "logger.h"

#define QTD_MAX         3     /* quantidades 1..QTD_MAX: poucas, para haver correspondência */
#define SPREAD          5     /* preço = base +/- SPREAD */
#define PAUSA_MIN_MS    50
#define PAUSA_VAR_MS    150

static atomic_int ativo = 1;

static void dormir_ms(long ms) {
    struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
}

void traders_parar(void) {
    atomic_store(&ativo, 0);
}

static long long preco_base(int acao) {
    return 100 + 10 * (long long)acao;
}

static int aleatorio(unsigned *seed, int n) {
    return (int)(rand_r(seed) % (unsigned)n);
}

/* Regista a carteira do trader após a ordem (passo "atualização da carteira"). */
static void atualizar_carteira(int conta_id) {
    EstadoRecursos rec[N_CONTAS];

    if (recursos_obter(rec, N_CONTAS) != N_CONTAS) {
        log_event("TRADER", "conta=%d erro ao consultar carteira", conta_id);
        return;
    }
    const EstadoRecursos *e = &rec[conta_id];
    log_event("CARTEIRA",
              "conta=%d saldo=%lld reservado=%lld acoes=[%d %d %d %d]",
              conta_id, e->saldo_disponivel, e->saldo_reservado,
              e->acoes_disponiveis[0], e->acoes_disponiveis[1],
              e->acoes_disponiveis[2], e->acoes_disponiveis[3]);
}

/* Contabiliza o resultado devolvido por ordem_esperar. */
static void registar_resultado(TraderArgs *t, int estado, int id, int acao) {
    if (estado == ORDEM_EXECUTADA) {
        t->executadas++;
    } else if (estado == ORDEM_ABORTADA) {
        t->abortadas_deadlock++;
        log_event("TRADER", "conta=%d notificada: ordem=%d acao=%d abortada (deadlock)",
                  t->conta_id, id, acao);
    } else if (estado == ETIMEDOUT) {
        t->timeouts++;
    } else {
        t->rejeitadas++;
        log_event("TRADER", "conta=%d erro ao esperar ordem=%d", t->conta_id, id);
    }
}

/*
 * Ordem cruzada: submete uma compra E uma venda do mesmo ativo antes de esperar.
 * Retém fundos e ações ao mesmo tempo, o que cria arestas nos dois sentidos no grafo
 * de espera e permite o deadlock (A quer o que B retém e B quer o que A retém).
 * Os preços são "pouco atrativos" (compra baixa, venda alta) para não fecharem logo.
 */
static void ordem_cruzada(TraderArgs *t, const EstadoRecursos *eu) {
    int acao = aleatorio(&t->seed, N_ACOES);
    int qtd = 1;
    long long p_compra = preco_base(acao) - SPREAD;
    long long p_venda = preco_base(acao) + SPREAD;

    if (eu->acoes_disponiveis[acao] < qtd || eu->saldo_disponivel < p_compra * qtd)
        return;

    int id_c = 0, id_v = 0;

    if (ordem_submeter(t->conta_id, ORDEM_COMPRA, acao, qtd, p_compra, &id_c) != 0) {
        t->rejeitadas++;
        return;
    }
    t->ordens_submetidas++;

    int ret_v = ordem_submeter(t->conta_id, ORDEM_VENDA, acao, qtd, p_venda, &id_v);
    if (ret_v == 0)
        t->ordens_submetidas++;
    else
        t->rejeitadas++;

    registar_resultado(t, ordem_esperar(acao, id_c), id_c, acao);
    if (ret_v == 0)
        registar_resultado(t, ordem_esperar(acao, id_v), id_v, acao);
}

void *thread_trader(void *arg) {
    TraderArgs *t = arg;

    while (atomic_load(&ativo)) {
        EstadoRecursos rec[N_CONTAS];

        /* 1. Análise de mercado: consulta a própria carteira. */
        if (recursos_obter(rec, N_CONTAS) != N_CONTAS) {
            log_event("TRADER", "conta=%d erro ao consultar recursos", t->conta_id);
            dormir_ms(PAUSA_MIN_MS);
            continue;
        }
        const EstadoRecursos *eu = &rec[t->conta_id];

        if (aleatorio(&t->seed, 100) < t->prob_cruzada) {
            ordem_cruzada(t, eu);
            atualizar_carteira(t->conta_id);
            dormir_ms(PAUSA_MIN_MS + aleatorio(&t->seed, PAUSA_VAR_MS));
            continue;
        }

        /* Ordens pendentes de outras contas: oportunidades de contraparte. */
        Ordem pend[N_ORDENS_TOTAL_MAX];
        int n_pend = ordens_pendentes_obter(pend, N_ORDENS_TOTAL_MAX);
        int alvo = -1;

        if (n_pend > 0 && aleatorio(&t->seed, 100) < t->prob_contraparte) {
            int inicio = aleatorio(&t->seed, n_pend);
            for (int k = 0; k < n_pend; k++) {
                int idx = (inicio + k) % n_pend;
                if (pend[idx].conta_id != t->conta_id) {
                    alvo = idx;
                    break;
                }
            }
        }

        int acao, qtd;
        long long preco;
        TipoOrdem tipo;

        if (alvo >= 0) {
            /* Responde a uma ordem existente: lado oposto, mesmo ativo/quantidade/preço. */
            acao = pend[alvo].acao;
            qtd = pend[alvo].qtd;
            preco = pend[alvo].preco;
            tipo = (pend[alvo].tipo == ORDEM_COMPRA) ? ORDEM_VENDA : ORDEM_COMPRA;
            if (tipo == ORDEM_VENDA ? eu->acoes_disponiveis[acao] < qtd
                                    : eu->saldo_disponivel < preco * qtd)
                alvo = -1;      /* sem recursos para responder: cai para ordem nova */
        }

        if (alvo < 0) {
            acao = aleatorio(&t->seed, N_ACOES);
            qtd = 1 + aleatorio(&t->seed, QTD_MAX);
            preco = preco_base(acao) + aleatorio(&t->seed, 2 * SPREAD + 1) - SPREAD;

            int pode_vender = eu->acoes_disponiveis[acao] >= qtd;
            int pode_comprar = eu->saldo_disponivel >= preco * qtd;

            if (pode_vender && pode_comprar)
                tipo = aleatorio(&t->seed, 2) ? ORDEM_COMPRA : ORDEM_VENDA;
            else if (pode_vender)
                tipo = ORDEM_VENDA;
            else if (pode_comprar)
                tipo = ORDEM_COMPRA;
            else {
                dormir_ms(PAUSA_MIN_MS);   /* sem recursos para nenhuma ordem */
                continue;
            }
        }

        /* 2. Submissão. */
        int id = 0;
        int ret = ordem_submeter(t->conta_id, tipo, acao, qtd, preco, &id);

        if (ret == ETIMEDOUT) {
            t->timeouts++;
        } else if (ret != 0) {
            t->rejeitadas++;
        } else {
            t->ordens_submetidas++;

            /* 3. Espera eficiente (pthread_cond_timedwait dentro do modelo). */
            registar_resultado(t, ordem_esperar(acao, id), id, acao);
        }

        /* 4. Atualização da carteira. */
        atualizar_carteira(t->conta_id);

        dormir_ms(PAUSA_MIN_MS + aleatorio(&t->seed, PAUSA_VAR_MS));
    }

    return NULL;
}
