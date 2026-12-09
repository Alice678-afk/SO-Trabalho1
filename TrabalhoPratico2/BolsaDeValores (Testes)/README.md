# SO-Trabalho1

Simulador de uma Bolsa de Valores desenvolvido no âmbito da unidade curricular de **Sistemas Operativos**.

O projeto utiliza a linguagem C e mecanismos de programação concorrente POSIX para simular operações de compra e venda de ações entre diferentes investidores.

## Grupo

| Nome | Número mecanográfico |
|---|---|
| Adriana Martins | 132842 |
| Alice Tembe | 134713 |

## Estrutura da entrega

```text
TrabalhoPratico2/
│
├── ParteA/
│   ├── model.c
│   ├── model.h
│   ├── teste_model.c
│   └── teste_model_completo.c
│
├── ParteB/
│   ├── logger.c
│   ├── logger.h
│   └── teste_logger.c
│
├── clearing.c
├── clearing.h
├── supervisor.c
├── supervisor.h
├── teste.c
│
└── README.md
```

*Nota: a estrutura deverá ser atualizada quando forem integrados os restantes módulos do projeto.*

## Requisitos

Para compilar e executar o projeto é necessário:

- Sistema operativo Linux.
- Compilador GCC.
- Suporte para a linguagem C.
- Biblioteca POSIX Threads (`pthread`).
- Terminal Linux.

## Instalação

Instalar as ferramentas necessárias através de:

```bash
sudo apt update
sudo apt install build-essential
```

Clonar o repositório:

```bash
git clone URL_DO_REPOSITORIO
```

Entrar na pasta do projeto:

```bash
cd TrabalhoPratico2
```

## Início rápido

Para compilar os testes do modelo de mercado com o logger:

```bash
cd ParteA

gcc -Wall -Wextra -Werror -pthread \
-I../ParteB model.c teste_model_completo.c \
../ParteB/logger.c -o teste_model_completo
```

Executar os testes:

```bash
timeout 15s ./teste_model_completo
```

## Como correr o projeto

Atualmente, é possível compilar e executar os testes individuais da componente de gestão do mercado.

A execução do simulador completo depende da integração dos restantes módulos, incluindo os traders, a Clearing House e a thread supervisora.

## Sintaxe

A compilação utiliza a seguinte estrutura geral:

```bash
gcc [opções] ficheiros.c -pthread -o nome_executavel
```

## Opções

| Opção | O que faz |
|---|---|
| `-Wall` | Ativa avisos comuns |
| `-Wextra` | Ativa avisos adicionais |
| `-Werror` | Trata qualquer aviso como erro (a compilação falha se houver avisos) |
| `-pthread` | Ativa o suporte para POSIX Threads |
| `-I../ParteB` | Indica onde se encontra o ficheiro logger.h |

## Exemplos

Compilar apenas o módulo de mercado:

```bash
gcc -Wall -Wextra -Werror -pthread \
-c model.c -o model.o
```

Compilar o módulo de mercado com os testes:

```bash
gcc -Wall -Wextra -Werror -pthread \
-I../ParteB model.c teste_model_completo.c \
../ParteB/logger.c -o teste_model_completo
```

Executar os testes:

```bash
./teste_model_completo
```

## Como ler os resultados

Durante a execução dos testes são apresentadas mensagens que indicam o sucesso de cada grupo de testes.

Exemplo:

```text
1. Operacoes basicas e aborto: OK
2. Livro cheio e reutilizacao: OK
3. Submissoes simultaneas e esperas: OK
4. Transacoes concorrentes e mutexes: OK

TODOS OS TESTES PASSARAM!
```

Os eventos de auditoria são guardados no ficheiro de log, permitindo acompanhar as operações realizadas.

## Resolução de problemas

| Problema | Solução |
|---|---|
| `gcc: command not found` | Instalar o GCC através de `sudo apt install build-essential` |
| `logger.h: No such file or directory` | Verificar o caminho indicado em `-I../ParteB` |
| `undefined reference to log_event` | Confirmar que `logger.c` está incluído na compilação |
| `teste_model_completo: No such file or directory` | Compilar primeiro o executável |
| O teste termina por timeout | Investigar possíveis bloqueios entre threads |
| Um teste apresenta `FALHOU` | Consultar a linha indicada e verificar a condição que falhou |

## Tecnologias utilizadas

- Linguagem C.
- Linux.
- GCC.
- POSIX Threads.
- Mutexes e variáveis de condição.
- Logging em ficheiro.

## Estado do projeto

A componente de gestão de contas, reservas e livros de ordens encontra-se implementada e dispõe de testes individuais.

A integração com os restantes componentes e a validação do simulador completo serão realizadas posteriormente.
