#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <pthread.h>
#include <string.h>
#include <limits.h>
#include <errno.h>
#include <time.h>

#include "model.h"
#include "logger.h"

/* Estado interno do módulo */

static struct Conta contas[N_CONTAS];
static LivroOrdens livros[N_ACOES];

/* Funções auxiliares de sincronização */

static int bloquear(struct Conta *c) {
    int ret = pthread_mutex_lock(&c->lock);

    if (ret != 0) {
        fprintf(stderr, "pthread_mutex_lock: %s\n", strerror(ret));
        return -1;
    }

    return 0;
}

static int desbloquear(struct Conta *c) {
    int ret = pthread_mutex_unlock(&c->lock);

    if (ret != 0) {
        fprintf(stderr, "pthread_mutex_unlock: %s\n", strerror(ret));
        return -1;
    }

    return 0;
}

/* Inicialização dos livros de ordens */

static int livros_inicializar(void) {
    int inicializados = 0;

    for (int i = 0; i < N_ACOES; i++) {
        livros[i].proximo_id = 0;

        memset(livros[i].ordens, 0, sizeof(livros[i].ordens));

        for (int j = 0; j < N_ORDENS_MAX; j++) {
            livros[i].ordens[j].estado = ORDEM_LIVRE;
        }

        int ret = pthread_mutex_init(&livros[i].lock, NULL);

        if (ret != 0) {
            fprintf(stderr, "[ERRO] pthread_mutex_init: %s\n",
                    strerror(ret));
            goto erro;
        }

        ret = pthread_cond_init(&livros[i].cond, NULL);

        if (ret != 0) {
            fprintf(stderr, "[ERRO] pthread_cond_init: %s\n",
                    strerror(ret));

            pthread_mutex_destroy(&livros[i].lock);
            goto erro;
        }

        inicializados++;
    }

    return 0;

erro:
    for (int i = 0; i < inicializados; i++) {
        pthread_cond_destroy(&livros[i].cond);
        pthread_mutex_destroy(&livros[i].lock);
    }

    return -1;
}

/* Inicialização e destruição do mercado */

int mercado_init(long long saldo_inicial, int acoes_iniciais) {
    if (saldo_inicial < 0 || acoes_iniciais < 0) {
        fprintf(stderr,
                "[ERRO] mercado_init: valores iniciais inválidos "
                "(saldo=%lld, acoes=%d)\n",
                saldo_inicial, acoes_iniciais);
        return -1;
    }

    for (int i = 0; i < N_CONTAS; i++) {
        contas[i].id = i;
        contas[i].corretora = i % N_CORRETORAS;
        contas[i].saldo = saldo_inicial;
        contas[i].saldo_reservado = 0;
        contas[i].fundos_pedidos = 0;

        for (int a = 0; a < N_ACOES; a++) {
            contas[i].acoes[a] = acoes_iniciais;
            contas[i].acoes_reservadas[a] = 0;
        }

        int ret = pthread_mutex_init(&contas[i].lock, NULL);

        if (ret != 0) {
            fprintf(stderr, "[ERRO] pthread_mutex_init: %s\n",
                    strerror(ret));

            for (int j = 0; j < i; j++) {
                pthread_cond_destroy(&contas[j].cond_fundos);
                pthread_mutex_destroy(&contas[j].lock);
            }

            return -1;
        }

        ret = pthread_cond_init(&contas[i].cond_fundos, NULL);

        if (ret != 0) {
            fprintf(stderr, "[ERRO] pthread_cond_init: %s\n",
                    strerror(ret));

            pthread_mutex_destroy(&contas[i].lock);

            for (int j = 0; j < i; j++) {
                pthread_cond_destroy(&contas[j].cond_fundos);
                pthread_mutex_destroy(&contas[j].lock);
            }

            return -1;
        }
    }

    if (livros_inicializar() != 0) {
        for (int i = 0; i < N_CONTAS; i++) {
            pthread_cond_destroy(&contas[i].cond_fundos);
            pthread_mutex_destroy(&contas[i].lock);
        }

        return -1;
    }

    return 0;
}

void mercado_destroy(void) {
    for (int i = 0; i < N_ACOES; i++) {
        int ret = pthread_cond_destroy(&livros[i].cond);

        if (ret != 0) {
            fprintf(stderr, "pthread_cond_destroy: %s\n", strerror(ret));
        }

        ret = pthread_mutex_destroy(&livros[i].lock);

        if (ret != 0) {
            fprintf(stderr, "pthread_mutex_destroy: %s\n", strerror(ret));
        }
    }

    for (int i = 0; i < N_CONTAS; i++) {
        int ret = pthread_cond_destroy(&contas[i].cond_fundos);

        if (ret != 0) {
            fprintf(stderr, "pthread_cond_destroy: %s\n", strerror(ret));
        }

        ret = pthread_mutex_destroy(&contas[i].lock);

        if (ret != 0) {
            fprintf(stderr, "pthread_mutex_destroy: %s\n", strerror(ret));
        }
    }
}

void mercado_imprimir(void) {
    for (int i = 0; i < N_CONTAS; i++) {
        struct Conta *c = &contas[i];

        if (bloquear(c) != 0) {
            continue;
        }

        printf("Conta %d (Corretora %d) | Saldo: %10lld (Res: %10lld) | Ações: [",
               c->id, c->corretora, c->saldo, c->saldo_reservado);

        for (int a = 0; a < N_ACOES; a++) {
            printf("%d ", c->acoes[a]);
        }

        printf("]\n");

        desbloquear(c);
    }
}

/* Operações sobre contas */

struct Conta *conta_obter(int id) {
    if (id < 0 || id >= N_CONTAS) {
        return NULL;
    }

    return &contas[id];
}

int conta_reservar_fundos(struct Conta *c, long long valor) {
    if (c == NULL || valor <= 0) {
        return -1;
    }

    if (bloquear(c) != 0) {
        return -1;
    }

    if (c->saldo_reservado > LLONG_MAX - valor) {
        desbloquear(c);
        return -1;
    }

    int expirou = 0;
    int erro = 0;

    if (c->saldo < valor) {
        struct timespec prazo;

        if (clock_gettime(CLOCK_REALTIME, &prazo) != 0) {
            desbloquear(c);
            return -1;
        }

        prazo.tv_sec += TIMEOUT_FUNDOS_SEG;

        if (c->fundos_pedidos > LLONG_MAX - valor) {
            desbloquear(c);
            return -1;
        }

        c->fundos_pedidos += valor;

        log_event("BLOQUEIO",
                  "conta=%d recurso=fundos pedido=%lld saldo=%lld",
                  c->id, valor, c->saldo);

        while (c->saldo < valor) {
            int ret = pthread_cond_timedwait(
                &c->cond_fundos,
                &c->lock,
                &prazo
            );

            if (ret == ETIMEDOUT) {
                if (c->saldo < valor) {
                    expirou = 1;
                    break;
                }
            } else if (ret != 0) {
                fprintf(stderr,
                        "[ERRO] pthread_cond_timedwait: %s\n",
                        strerror(ret));

                erro = 1;
                break;
            }
        }

        c->fundos_pedidos -= valor;
    }

    int resultado = -1;

    if (!expirou && !erro && c->saldo >= valor &&
        c->saldo_reservado <= LLONG_MAX - valor) {
        c->saldo -= valor;
        c->saldo_reservado += valor;
        resultado = 0;
    }

    desbloquear(c);

    if (resultado == 0) {
        log_event("RESERVA_FUNDOS",
                  "conta=%d valor=%lld",
                  c->id, valor);
    }

    if (expirou) {
        log_event("TIMEOUT",
                  "conta=%d pedido_fundos=%lld",
                  c->id, valor);

        return ETIMEDOUT;
    }

    return resultado;
}

int conta_libertar_fundos(struct Conta *c, long long valor) {
    if (c == NULL || valor <= 0) {
        return -1;
    }

    if (bloquear(c) != 0) {
        return -1;
    }

    int resultado = -1;

    if (c->saldo_reservado >= valor &&
        c->saldo <= LLONG_MAX - valor) {
        c->saldo_reservado -= valor;
        c->saldo += valor;
        resultado = 0;

        pthread_cond_broadcast(&c->cond_fundos);
    }

    desbloquear(c);

    if (resultado == 0) {
        log_event("LIBERTACAO_FUNDOS",
                  "conta=%d valor=%lld",
                  c->id, valor);
    }

    return resultado;
}

int conta_reservar_acoes(struct Conta *c, int acao, int qtd) {
    if (c == NULL || acao < 0 || acao >= N_ACOES || qtd <= 0) {
        return -1;
    }

    if (bloquear(c) != 0) {
        return -1;
    }

    int resultado = -1;

    if (c->acoes[acao] >= qtd &&
        c->acoes_reservadas[acao] <= INT_MAX - qtd) {
        c->acoes[acao] -= qtd;
        c->acoes_reservadas[acao] += qtd;
        resultado = 0;
    }

    desbloquear(c);

    if (resultado == 0) {
        log_event("RESERVA_ACOES",
                  "conta=%d acao=%d quantidade=%d",
                  c->id, acao, qtd);
    }

    return resultado;
}

int conta_libertar_acoes(struct Conta *c, int acao, int qtd) {
    if (c == NULL || acao < 0 || acao >= N_ACOES || qtd <= 0) {
        return -1;
    }

    if (bloquear(c) != 0) {
        return -1;
    }

    int resultado = -1;

    if (c->acoes_reservadas[acao] >= qtd &&
        c->acoes[acao] <= INT_MAX - qtd) {
        c->acoes_reservadas[acao] -= qtd;
        c->acoes[acao] += qtd;
        resultado = 0;
    }

    desbloquear(c);

    if (resultado == 0) {
        log_event("LIBERTACAO_ACOES",
                  "conta=%d acao=%d quantidade=%d",
                  c->id, acao, qtd);
    }

    return resultado;
}

/* Gestão de ordens */

int ordem_submeter(int conta_id, TipoOrdem tipo, int acao,
                   int qtd, long long preco, int *id_ordem) {
    struct Conta *c = conta_obter(conta_id);

    if (c == NULL || id_ordem == NULL ||
        acao < 0 || acao >= N_ACOES ||
        qtd <= 0 || preco <= 0) {
        return -1;
    }

    if (preco > LLONG_MAX / qtd) {
        return -1;
    }

    long long total = (long long) qtd * preco;

    if (tipo == ORDEM_COMPRA) {
        int ret_fundos = conta_reservar_fundos(c, total);

        if (ret_fundos == ETIMEDOUT) {
            /* O evento TIMEOUT já foi registado em conta_reservar_fundos. */
            return ETIMEDOUT;
        }

        if (ret_fundos != 0) {
            log_event("REJEITADA",
                      "conta=%d tipo=%d acao=%d quantidade=%d preco=%lld",
                      conta_id, tipo, acao, qtd, preco);

            return -1;
        }

    } else if (tipo == ORDEM_VENDA) {
        if (conta_reservar_acoes(c, acao, qtd) != 0) {
            log_event("REJEITADA",
                      "conta=%d tipo=%d acao=%d quantidade=%d preco=%lld",
                      conta_id, tipo, acao, qtd, preco);

            return -1;
        }

    } else {
        return -1;
    }

    LivroOrdens *livro = &livros[acao];

    int ret = pthread_mutex_lock(&livro->lock);

    if (ret != 0) {
        fprintf(stderr, "[ERRO] pthread_mutex_lock: %s\n",
                strerror(ret));

        if (tipo == ORDEM_COMPRA) {
            conta_libertar_fundos(c, total);
        } else {
            conta_libertar_acoes(c, acao, qtd);
        }

        return -1;
    }

    int posicao = -1;

    for (int i = 0; i < N_ORDENS_MAX; i++) {
        if (livro->ordens[i].estado == ORDEM_LIVRE) {
            posicao = i;
            break;
        }
    }

    if (posicao == -1) {
        pthread_mutex_unlock(&livro->lock);

        if (tipo == ORDEM_COMPRA) {
            conta_libertar_fundos(c, total);
        } else {
            conta_libertar_acoes(c, acao, qtd);
        }

        log_event("REJEITADA",
                  "conta=%d tipo=%d acao=%d quantidade=%d preco=%lld motivo=livro_cheio",
                  conta_id, tipo, acao, qtd, preco);

        return -1;
    }

    Ordem *ordem = &livro->ordens[posicao];

    ordem->id = ++livro->proximo_id;
    ordem->conta_id = conta_id;
    ordem->tipo = tipo;
    ordem->acao = acao;
    ordem->qtd = qtd;
    ordem->preco = preco;
    ordem->estado = ORDEM_PENDENTE;

    *id_ordem = ordem->id;

    int novo_id = ordem->id;

    pthread_cond_broadcast(&livro->cond);
    pthread_mutex_unlock(&livro->lock);

    log_event("ORDEM_SUBMETIDA",
              "ordem=%d conta=%d tipo=%d acao=%d quantidade=%d preco=%lld",
              novo_id, conta_id, tipo, acao, qtd, preco);

    return 0;
}

static int ordem_abortar_com_lock(int acao, Ordem *ordem,
                                  const char *categoria) {
    if (ordem == NULL) {
        return -1;
    }

    struct Conta *c = conta_obter(ordem->conta_id);

    if (c == NULL) {
        return -1;
    }

    int resultado = -1;

    if (ordem->tipo == ORDEM_COMPRA) {
        if (ordem->qtd <= 0 || ordem->preco <= 0 ||
            ordem->preco > LLONG_MAX / ordem->qtd) {
            return -1;
        }

        long long total = ordem->preco * (long long) ordem->qtd;
        resultado = conta_libertar_fundos(c, total);

    } else if (ordem->tipo == ORDEM_VENDA) {
        resultado = conta_libertar_acoes(c, ordem->acao, ordem->qtd);
    }

    if (resultado != 0) {
        return -1;
    }

    ordem->estado = ORDEM_ABORTADA;

    log_event(categoria,
              "ordem=%d conta=%d acao=%d quantidade=%d",
              ordem->id, c->id, acao, ordem->qtd);

    pthread_cond_broadcast(&livros[acao].cond);

    return 0;
}

int ordens_pendentes_obter(Ordem *destino, int capacidade) {
    if (destino == NULL || capacidade <= 0) {
        return -1;
    }

    int bloqueados = 0;

    for (int a = 0; a < N_ACOES; a++) {
        int ret = pthread_mutex_lock(&livros[a].lock);

        if (ret != 0) {
            fprintf(stderr, "[ERRO] pthread_mutex_lock: %s\n",
                    strerror(ret));

            for (int j = bloqueados - 1; j >= 0; j--) {
                pthread_mutex_unlock(&livros[j].lock);
            }

            return -1;
        }

        bloqueados++;
    }

    int total = 0;

    for (int a = 0; a < N_ACOES; a++) {
        for (int i = 0; i < N_ORDENS_MAX; i++) {
            if (livros[a].ordens[i].estado == ORDEM_PENDENTE) {
                if (total >= capacidade) {
                    for (int j = N_ACOES - 1; j >= 0; j--) {
                        pthread_mutex_unlock(&livros[j].lock);
                    }

                    return -1;
                }

                destino[total] = livros[a].ordens[i];
                total++;
            }
        }
    }

    for (int a = N_ACOES - 1; a >= 0; a--) {
        pthread_mutex_unlock(&livros[a].lock);
    }

    return total;
}

int ordem_abortar(int acao, int id_ordem) {
    if (acao < 0 || acao >= N_ACOES || id_ordem <= 0) {
        return -1;
    }

    LivroOrdens *livro = &livros[acao];

    int ret = pthread_mutex_lock(&livro->lock);

    if (ret != 0) {
        fprintf(stderr, "[ERRO] pthread_mutex_lock: %s\n",
                strerror(ret));
        return -1;
    }

    Ordem *ordem = NULL;

    for (int i = 0; i < N_ORDENS_MAX; i++) {
        if (livro->ordens[i].id == id_ordem &&
            livro->ordens[i].estado == ORDEM_PENDENTE) {
            ordem = &livro->ordens[i];
            break;
        }
    }

    if (ordem == NULL) {
        pthread_mutex_unlock(&livro->lock);
        return -1;
    }

    ret = ordem_abortar_com_lock(acao, ordem, "ABORTO");

    pthread_mutex_unlock(&livro->lock);

    return ret;
}

int ordem_esperar(int acao, int id_ordem) {
    if (acao < 0 || acao >= N_ACOES || id_ordem <= 0) {
        return -1;
    }

    LivroOrdens *livro = &livros[acao];

    int ret = pthread_mutex_lock(&livro->lock);

    if (ret != 0) {
        fprintf(stderr, "[ERRO] pthread_mutex_lock: %s\n",
                strerror(ret));
        return -1;
    }

    Ordem *ordem = NULL;

    for (int i = 0; i < N_ORDENS_MAX; i++) {
        if (livro->ordens[i].id == id_ordem &&
            livro->ordens[i].estado != ORDEM_LIVRE) {
            ordem = &livro->ordens[i];
            break;
        }
    }

    if (ordem == NULL) {
        pthread_mutex_unlock(&livro->lock);
        return -1;
    }

    int expirou = 0;

    if (ordem->estado == ORDEM_PENDENTE) {
        struct timespec prazo;

        if (clock_gettime(CLOCK_REALTIME, &prazo) != 0) {
            pthread_mutex_unlock(&livro->lock);
            return -1;
        }

        prazo.tv_sec += TIMEOUT_ORDEM_SEG;

        log_event("BLOQUEIO",
                  "conta=%d ordem=%d acao=%d",
                  ordem->conta_id, ordem->id, acao);

        while (ordem->estado == ORDEM_PENDENTE) {
            ret = pthread_cond_timedwait(
                &livro->cond,
                &livro->lock,
                &prazo
            );

            if (ret == ETIMEDOUT) {
                if (ordem->estado == ORDEM_PENDENTE) {
                    if (ordem_abortar_com_lock(
                            acao, ordem, "TIMEOUT") != 0) {
                        pthread_mutex_unlock(&livro->lock);
                        return -1;
                    }

                    expirou = 1;
                    break;
                }

            } else if (ret != 0) {
                fprintf(stderr,
                        "[ERRO] pthread_cond_timedwait: %s\n",
                        strerror(ret));

                pthread_mutex_unlock(&livro->lock);
                return -1;
            }
        }
    }

    int estado = ordem->estado;

    memset(ordem, 0, sizeof(*ordem));

    pthread_mutex_unlock(&livro->lock);

    if (expirou) {
        return ETIMEDOUT;
    }

    return estado;
}

/* Execução de ordens */

int ordens_executar(int acao, int id_compra, int id_venda,
                    long long preco_execucao) {
    if (acao < 0 || acao >= N_ACOES ||
        id_compra <= 0 || id_venda <= 0 ||
        id_compra == id_venda || preco_execucao <= 0) {
        return -1;
    }

    LivroOrdens *livro = &livros[acao];

    int ret = pthread_mutex_lock(&livro->lock);

    if (ret != 0) {
        fprintf(stderr, "[ERRO] pthread_mutex_lock: %s\n",
                strerror(ret));
        return -1;
    }

    Ordem *compra = NULL;
    Ordem *venda = NULL;

    for (int i = 0; i < N_ORDENS_MAX; i++) {
        Ordem *o = &livro->ordens[i];

        if (o->estado != ORDEM_PENDENTE) {
            continue;
        }

        if (o->id == id_compra && o->tipo == ORDEM_COMPRA) {
            compra = o;
        }

        if (o->id == id_venda && o->tipo == ORDEM_VENDA) {
            venda = o;
        }
    }

    if (compra == NULL || venda == NULL) {
        pthread_mutex_unlock(&livro->lock);
        return -1;
    }

    if (compra->conta_id == venda->conta_id ||
        compra->qtd != venda->qtd ||
        preco_execucao > compra->preco ||
        preco_execucao < venda->preco) {
        pthread_mutex_unlock(&livro->lock);
        return -1;
    }

    struct Conta *comprador = conta_obter(compra->conta_id);
    struct Conta *vendedor = conta_obter(venda->conta_id);

    if (comprador == NULL || vendedor == NULL) {
        pthread_mutex_unlock(&livro->lock);
        return -1;
    }

    int qtd = compra->qtd;

    if (qtd <= 0 ||
        compra->preco > LLONG_MAX / qtd ||
        preco_execucao > LLONG_MAX / qtd) {
        pthread_mutex_unlock(&livro->lock);
        return -1;
    }

    long long valor_reservado = compra->preco * (long long) qtd;
    long long valor_execucao = preco_execucao * (long long) qtd;
    long long reembolso = valor_reservado - valor_execucao;

    struct Conta *primeira;
    struct Conta *segunda;

    if (comprador->id < vendedor->id) {
        primeira = comprador;
        segunda = vendedor;
    } else {
        primeira = vendedor;
        segunda = comprador;
    }

    ret = pthread_mutex_lock(&primeira->lock);

    if (ret != 0) {
        pthread_mutex_unlock(&livro->lock);
        return -1;
    }

    ret = pthread_mutex_lock(&segunda->lock);

    if (ret != 0) {
        pthread_mutex_unlock(&primeira->lock);
        pthread_mutex_unlock(&livro->lock);
        return -1;
    }

    int valido =
        comprador->saldo_reservado >= valor_reservado &&
        vendedor->acoes_reservadas[acao] >= qtd &&
        comprador->saldo <= LLONG_MAX - reembolso &&
        vendedor->saldo <= LLONG_MAX - valor_execucao &&
        comprador->acoes[acao] <= INT_MAX - qtd;

    if (!valido) {
        pthread_mutex_unlock(&segunda->lock);
        pthread_mutex_unlock(&primeira->lock);
        pthread_mutex_unlock(&livro->lock);
        return -1;
    }

    comprador->saldo_reservado -= valor_reservado;
    comprador->saldo += reembolso;

    vendedor->acoes_reservadas[acao] -= qtd;
    comprador->acoes[acao] += qtd;

    vendedor->saldo += valor_execucao;

    pthread_cond_broadcast(&vendedor->cond_fundos);

    if (reembolso > 0) {
        pthread_cond_broadcast(&comprador->cond_fundos);
    }

    compra->estado = ORDEM_EXECUTADA;
    venda->estado = ORDEM_EXECUTADA;

    int id_compra_log = compra->id;
    int id_venda_log = venda->id;
    int conta_compradora = comprador->id;
    int conta_vendedora = vendedor->id;

    pthread_cond_broadcast(&livro->cond);

    pthread_mutex_unlock(&segunda->lock);
    pthread_mutex_unlock(&primeira->lock);
    pthread_mutex_unlock(&livro->lock);

    log_event("TRANSACAO",
              "acao=%d ordem_compra=%d ordem_venda=%d conta_compradora=%d conta_vendedora=%d quantidade=%d preco_execucao=%lld",
              acao, id_compra_log, id_venda_log,
              conta_compradora, conta_vendedora,
              qtd, preco_execucao);

    return 0;
}

/* Consulta do estado dos recursos */

int recursos_obter(EstadoRecursos *destino, int capacidade) {
    if (destino == NULL || capacidade < N_CONTAS) {
        return -1;
    }

    for (int i = 0; i < N_CONTAS; i++) {
        struct Conta *c = &contas[i];

        if (bloquear(c) != 0) {
            return -1;
        }

        destino[i].conta_id = c->id;

        destino[i].saldo_disponivel = c->saldo;
        destino[i].saldo_reservado = c->saldo_reservado;
        destino[i].fundos_pedidos = c->fundos_pedidos;

        for (int a = 0; a < N_ACOES; a++) {
            destino[i].acoes_disponiveis[a] = c->acoes[a];
            destino[i].acoes_reservadas[a] = c->acoes_reservadas[a];
        }

        desbloquear(c);
    }

    return N_CONTAS;
}