# Makefile do Trabalho Prático #2 - Simulador de Bolsa de Valores

CC      = gcc
CFLAGS  = -std=c11 -Wall -Wextra -Werror -pthread -IParteB

FONTES  = ParteB/main.c ParteB/trader.c ParteB/clearing.c ParteB/supervisor.c ParteB/logger.c ParteA/model.c

# Módulos sem main(): usados pelo programa de testes
MODULOS = ParteA/model.c ParteB/clearing.c ParteB/supervisor.c ParteB/logger.c

.PHONY: all testes simulacoes check testes-tsan tsan asan clean

all: mercado

# Programa principal: ./mercado [n_traders] [duracao_seg] [prob_cruzada] [ficheiro_log]
mercado: $(FONTES)
	$(CC) $(CFLAGS) -o $@ $^

# Testes unitários, de concorrência e de integração (cerca de 10 s)
testes_completos: testes/testes_completos.c $(MODULOS)
	$(CC) $(CFLAGS) -o $@ $^

testes: testes_completos
	./testes_completos

# Testes de caixa preta do programa completo (cerca de 1 a 2 minutos)
simulacoes: mercado
	./testes/simulacoes.sh

# Todos os testes automáticos
check: testes simulacoes

# Os mesmos testes com ThreadSanitizer (deteção de data races)
testes-tsan:
	$(CC) -g -fsanitize=thread $(CFLAGS) -o testes_completos_tsan testes/testes_completos.c $(MODULOS)
	./testes_completos_tsan

# Variantes do programa com sanitizers (compilam para um executável à parte e correm-no)
tsan:
	$(CC) -g -fsanitize=thread $(CFLAGS) -o mercado_tsan $(FONTES)
	./mercado_tsan 8 12 60 tsan.log

asan:
	$(CC) -g -fsanitize=address,undefined $(CFLAGS) -o mercado_asan $(FONTES)
	./mercado_asan 8 12 60 asan.log

clean:
	rm -f mercado mercado_tsan mercado_asan testes_completos testes_completos_tsan *.log
