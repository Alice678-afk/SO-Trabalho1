# Makefile do Trabalho Prático #2 - Simulador de Bolsa de Valores
# Estrutura esperada:  ParteA/ (modelo)  e  ParteB/ (logger, clearing, supervisor, traders, main)

CC      = gcc
CFLAGS  = -std=c11 -Wall -Wextra -Werror -pthread -IParteB

FONTES  = ParteB/main.c ParteB/trader.c ParteB/clearing.c ParteB/supervisor.c ParteB/logger.c ParteA/model.c

.PHONY: all tsan asan clean

all: mercado

# Programa principal: ./mercado [n_traders] [duracao_seg] [prob_cruzada] [ficheiro_log]
mercado: $(FONTES)
	$(CC) $(CFLAGS) -o $@ $^

# Variantes com sanitizers (compilam para um executável à parte e correm-no)
tsan:
	$(CC) -g -fsanitize=thread $(CFLAGS) -o mercado_tsan $(FONTES)
	./mercado_tsan 8 12 60 tsan.log

asan:
	$(CC) -g -fsanitize=address,undefined $(CFLAGS) -o mercado_asan $(FONTES)
	./mercado_asan 8 12 60 asan.log

clean:
	rm -f mercado mercado_tsan mercado_asan *.log
