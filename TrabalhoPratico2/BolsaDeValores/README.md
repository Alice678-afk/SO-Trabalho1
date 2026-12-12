# Simulador de Bolsa de Valores

Trabalho Prático 2 de **Sistemas Operativos** — Licenciatura em Engenharia Informática, Universidade de Aveiro / DETI (2026).

O projeto implementa um simulador concorrente de uma bolsa de valores em C, em Linux, utilizando POSIX Threads. Os traders submetem ordens de compra e venda; a Clearing House procura correspondências e executa transações; o Supervisor analisa dependências entre ordens pendentes e pode abortar uma ordem; o modelo protege contas e livros de ordens com mutexes e variáveis de condição.

## Estrutura

```text
BolsaDeValores/
├── SO-Relatório.pdf
├── SO-Relatório.docx
├── Makefile
├── README.md
├── ParteA/
│   ├── model.c          # contas, reservas, livros e execução de ordens
│   └── model.h          # estruturas e interface pública do modelo
├── ParteB/
│   ├── main.c           # arranque, argumentos, sinais, estatísticas e invariantes
│   ├── trader.c         # threads dos investidores
│   ├── trader.h
│   ├── clearing.c       # correspondência e liquidação
│   ├── clearing.h
│   ├── supervisor.c     # grafo simplificado e deteção de ciclos
│   ├── supervisor.h
│   ├── logger.c         # registo sincronizado em ficheiro
│   └── logger.h
└── testes/
    ├── testes_completos.c   # bateria automática: modelo, ordens, esperas, concorrência, logger, integração
    └── simulacoes.sh        # testes de caixa preta do programa ./mercado
```

## Requisitos

- Linux;
- GCC com suporte para C11 e POSIX Threads;
- `make` e `bash` (os testes de simulação usam `bash` e `pgrep`, incluídos no Ubuntu);
- Opcional, para os ensaios de análise: Valgrind.

Em Debian/Ubuntu, as ferramentas base podem ser instaladas com:

```bash
sudo apt update
sudo apt install build-essential valgrind
```

## Compilar

Na pasta raiz do projeto:

```bash
make
```

O comando cria o executável `mercado`. A compilação usa `-std=c11 -Wall -Wextra -Werror -pthread` e inclui os cabeçalhos da `ParteB`.

Para forçar uma recompilação:

```bash
make -B
```

## Executar

A sintaxe é:

```bash
./mercado [n_traders] [duracao_seg] [prob_cruzada] [ficheiro_log]
```

| Argumento | Intervalo | Valor por omissão | Significado |
|---|---:|---:|---|
| `n_traders` | 1 a 8 | 6 | Número de threads trader criadas. |
| `duracao_seg` | 1 a 86400 | 15 | Duração pretendida da simulação, em segundos. |
| `prob_cruzada` | 0 a 100 | 15 | Probabilidade, em percentagem, de um trader tentar o cenário de ordens cruzadas. |
| `ficheiro_log` | caminho válido | `auditoria.log` | Ficheiro onde são escritos os eventos. O diretório indicado tem de existir e permitir escrita. |

Exemplos:

```bash
# Valores por omissão: 6 traders, 15 segundos, 15% de ordens cruzadas
./mercado

# Oito traders durante 30 segundos, com 60% de ordens cruzadas
./mercado 8 30 60 c1.log

# Um trader sem contraparte: útil para observar timeouts
./mercado 1 10 0 t1.log
```

O programa apresenta o estado inicial e final das oito contas, estatísticas por trader e a verificação de invariantes. No final, as threads são terminadas e juntadas antes de destruir os mutexes e as variáveis de condição. `Ctrl+C` (`SIGINT`) e `SIGTERM` pedem uma paragem ordenada.

## Configuração do modelo

A configuração do modelo é fixa no código:

- 8 contas;
- 4 ações por conta;
- 2 corretoras, atribuídas alternadamente;
- 10 000 unidades monetárias e 10 ações de cada título por conta, no início;
- 64 posições por livro de ordens (256 no total);
- timeout de 5 segundos para a espera por fundos e para o resultado de uma ordem.

O total inicial é, portanto, de 80 000 unidades monetárias e 80 ações de cada título. Estes valores não são parâmetros da linha de comandos.

## Auditoria

O logger abre o ficheiro em modo de escrita (`"w"`), pelo que uma nova execução com o mesmo caminho substitui o conteúdo anterior. Cada linha contém uma marca temporal baseada em `CLOCK_REALTIME`, em segundos e milissegundos desde a época Unix, seguida da categoria do evento e dos dados associados. O acesso ao ficheiro é protegido por um mutex.

As categorias incluem, entre outras, `SISTEMA`, `ORDEM_SUBMETIDA`, `RESERVA_FUNDOS`, `RESERVA_ACOES`, `LIBERTACAO_FUNDOS`, `LIBERTACAO_ACOES`, `TRANSACAO`, `ABORTO`, `TIMEOUT`, `DEADLOCK`, `TRADER` e `CARTEIRA`.

Exemplo de consulta:

```bash
grep -E 'TRANSACAO|DEADLOCK|TIMEOUT' auditoria.log
```

## Testes e análise

### Testes automáticos

Na pasta raiz do projeto:

```bash
make testes       # bateria completa em C: cerca de 10 segundos
make simulacoes   # simulação completa, vista de fora: cerca de 1 a 2 minutos
make check        # os dois anteriores
make testes-tsan  # a bateria em C com ThreadSanitizer (deteção de data races)
```

`make testes` compila `testes/testes_completos.c` com as mesmas flags do projeto e corre sete grupos de verificações. Cada grupo corre num processo próprio, com um limite de tempo: um deadlock ou bloqueio infinito é reportado como falha, em vez de bloquear a bateria.

| Grupo | O que testa | Secção do relatório |
|---|---|---|
| 1. Contas, carteiras e reservas | `mercado_init`, `conta_*`, estado inicial, argumentos inválidos | 7.1 |
| 2. Ordens e gestão de recursos | submissão, validação, aborto, livro cheio, reutilização de posições | 7.3 |
| 3. Execução de ordens | transações válidas e todos os casos de rejeição, reembolso, limites de preço | 7.3 |
| 4. Esperas e timeouts | `ETIMEDOUT` ao fim de 5 s, despertar antecipado, CPU próximo de zero durante a espera | 7.4 |
| 5. Concorrência e sincronização | 8 threads na mesma conta, 24 000 transações em sentidos opostos, livro cheio em paralelo, corrida entre executar e abortar | 7.2 |
| 6. Logger | 8 threads a escrever, linhas íntegras, caminho inválido, reabertura | 7.1 / 7.6 |
| 7. Integração | Clearing House executa pares compatíveis; Supervisor resolve ciclos de 2 e 3 contas e não aborta quando não há ciclo | 7.6 |

No fim aparece o resumo (`RESUMO: N verificações, 0 falhas`) e `TODOS OS TESTES PASSARAM`. O código de saída é 0 se tudo passou e 1 caso contrário. Para correr só um grupo: `./testes_completos 4`. Cada grupo escreve o seu log em `testes_*.log`.

`make simulacoes` corre `testes/simulacoes.sh`, que usa o programa como um utilizador (linha de comandos, ecrã, código de saída e log): um trader sem contraparte, seis traders sem ordens cruzadas, oito traders com 100% de ordens cruzadas, argumentos inválidos, `Ctrl+C` e `SIGTERM` a meio, reescrita do log, duração e ausência de processos pendurados (secção 7.7 do relatório).

### Capturas de ecrã e ensaios manuais

As capturas de ecrã estão em `testes/`; o relatório descreve o comando, o resultado observado e a conclusão de cada grupo. Alguns nomes originais das capturas não coincidem com o comando efetivamente visível na imagem. O ficheiro `testes/LEIA-ME.md` identifica essas situações.

### Ferramentas de análise

Alvos do Makefile:

```bash
make tsan   # compila com ThreadSanitizer e executa um cenário de concorrência
make asan   # compila com AddressSanitizer e UndefinedBehaviorSanitizer
```

Outros ensaios usados:

```bash
valgrind --leak-check=full --error-exitcode=1 ./mercado 4 5 30 v.log
valgrind --tool=helgrind ./mercado 3 5 30 h.log
```

Em alguns Ubuntu recentes o ThreadSanitizer termina com `FATAL: ThreadSanitizer: unexpected memory mapping`. Não é um erro do projeto: é a randomização de endereços do kernel. Resolve-se com `sudo sysctl vm.mmap_rnd_bits=28` (temporário, até reiniciar) ou correndo o executável com `setarch $(uname -m) -R ./mercado_tsan 8 12 60 tsan.log`.

O resultado de uma execução pode variar com o escalonamento das threads. As seeds iniciais dos traders são fixas, mas a ordem de intercalação das threads não é controlada; por isso, os contadores não devem ser tratados como constantes.

## Limitações conhecidas

1. O número de contas, ações, corretoras, saldo inicial, carteira inicial e capacidade dos livros está fixo no código.
2. A execução exige a mesma quantidade do lado da compra e da venda; não há execuções parciais. O preço da transação é o preço da venda.
3. O Supervisor usa um grafo simplificado de incompatibilidades entre ordens pendentes, não um grafo completo de alocação/pedido de recursos. Pode, por isso, detetar ciclos que não correspondam a um impasse real e abortar uma ordem desnecessariamente.
4. A Clearing House e o Supervisor consultam o estado por polling, respetivamente a cada 100 ms e 500 ms, introduzindo alguma latência.
5. Uma posição de livro só volta a ficar livre quando o trader que espera chama `ordem_esperar()` e recolhe o resultado.
6. A paragem pode demorar até cerca de 10 segundos adicionais, porque um trader no cenário cruzado pode esperar sequencialmente por duas ordens, cada uma com timeout de 5 segundos.
7. O ficheiro de log é reescrito em cada execução. O número de linhas pode variar; não é garantido que duas execuções produzam o mesmo tamanho de log.
8. Os identificadores de ordem são atribuídos por livro; a identificação completa é o par (ação, ID).
9. `recursos_obter()` devolve um retrato coerente de cada conta individualmente, mas não bloqueia todas as contas em simultâneo para criar uma fotografia global atómica.
10. A ausência de avisos numa execução do ThreadSanitizer ou do Helgrind não constitui uma prova matemática de ausência de data races.
11. O Helgrind pode suprimir alguns avisos internos da biblioteca e, na captura incluída, terminou sem erros não suprimidos.
12. A validação foi realizada em Linux com GCC; falta repetir os ensaios nas máquinas dos laboratórios do DETI.
13. Os testes de concorrência comparam estados finais, que só revelam uma race condition quando ela acontece de facto; por isso a bateria também deve correr com ThreadSanitizer (`make testes-tsan`), que deteta acessos concorrentes mesmo quando não estragam nenhum valor.
14. Ordens rejeitadas por falta de recursos só se observam nos testes de `make testes`: na simulação, os traders só submetem ordens que conseguem cobrir.

## Limpar ficheiros gerados

```bash
make clean
```

**Atenção:** o alvo `clean` remove os executáveis (`mercado`, `testes_completos` e as variantes com sanitizers) e também os ficheiros `*.log` na pasta raiz. Não o execute antes de guardar os logs que pretende conservar.
