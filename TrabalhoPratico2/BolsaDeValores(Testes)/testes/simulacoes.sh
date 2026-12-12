#!/usr/bin/env bash
# simulacoes.sh - Testes de caixa preta do programa ./mercado (simulação completa)
#
# Corre o executável como um utilizador: usa só a linha de comandos, o que ele
# escreve no ecrã, o código de saída e o ficheiro de log. Não precisa de ver o código.
#
# Uso (a partir da raiz do projeto, depois de "make"):   ./testes/simulacoes.sh
# Demora cerca de 1 a 2 minutos. Código de saída: 0 se tudo passou, 1 caso contrário.

MERCADO=./mercado
if [ ! -x "$MERCADO" ]; then
    echo "Não encontro $MERCADO. Corra 'make' na raiz do projeto primeiro."
    exit 2
fi

TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

total=0
falhas=0

verificar() {   # verificar "descrição" <código de saída do teste (0 = passou)>
    total=$((total + 1))
    if [ "$2" -eq 0 ]; then
        echo "  [ OK ] $1"
    else
        falhas=$((falhas + 1))
        echo "  [FALHA] $1"
    fi
}

numero() {      # numero <ficheiro> <campo>  -> valor de campo=NN na linha TOTAL (-1 se não existir)
    local v
    v=$(grep "^TOTAL" "$1" | grep -oE "$2=[0-9]+" | head -1 | cut -d= -f2)
    echo "${v:--1}"
}

# Espera até $2 segundos que o processo $1 termine. Devolve 0 se terminou.
esperar_fim() {
    local pid=$1 limite=$2 i=0
    while kill -0 "$pid" 2>/dev/null; do
        sleep 0.5
        i=$((i + 1))
        if [ "$i" -ge $((limite * 2)) ]; then
            return 1
        fi
    done
    return 0
}

echo "== 1. Um só trader (sem contraparte): tudo expira e nada fica preso =="
$MERCADO 1 3 0 "$TMP/s1.log" > "$TMP/s1.out" 2>&1
codigo=$?
verificar "termina com código 0" $((codigo != 0))
verificar "nenhuma transação executada" $(( $(numero "$TMP/s1.out" executadas) != 0 ))
verificar "a ordem expirou por timeout" $(( $(numero "$TMP/s1.out" timeout) < 1 ))
grep -q "Invariantes OK" "$TMP/s1.out"; verificar "dinheiro e ações conservados (Invariantes OK)" $?
grep -q "\[TIMEOUT\]" "$TMP/s1.log"; verificar "o log regista o evento TIMEOUT" $?
grep -q "\[LIBERTACAO_FUNDOS\]" "$TMP/s1.log"; verificar "o log regista a devolução dos fundos" $?

echo "== 2. Seis traders sem ordens cruzadas: o mercado funciona =="
$MERCADO 6 5 0 "$TMP/s2.log" > "$TMP/s2.out" 2>&1
codigo=$?
verificar "termina com código 0" $((codigo != 0))
verificar "há transações executadas" $(( $(numero "$TMP/s2.out" executadas) < 1 ))
verificar "nenhum deadlock sem ordens cruzadas" $(( $(numero "$TMP/s2.out" deadlock) != 0 ))
grep -q "Invariantes OK" "$TMP/s2.out"; verificar "dinheiro e ações conservados (Invariantes OK)" $?
grep -q "\[TRANSACAO\]" "$TMP/s2.log"; verificar "o log regista transações" $?
grep -q "\[RESERVA_FUNDOS\]" "$TMP/s2.log"; verificar "o log regista reservas de fundos" $?
grep -q "\[ORDEM_SUBMETIDA\]" "$TMP/s2.log"; verificar "o log regista ordens submetidas" $?

echo "== 3. Oito traders com 100% de ordens cruzadas: deadlocks detetados e resolvidos =="
$MERCADO 8 15 100 "$TMP/s3.log" > "$TMP/s3.out" 2>&1
codigo=$?
verificar "termina com código 0" $((codigo != 0))
verificar "o supervisor resolveu pelo menos um deadlock" $(( $(numero "$TMP/s3.out" deadlock) < 1 ))
grep -q "\[DEADLOCK\]" "$TMP/s3.log"; verificar "o log regista o evento DEADLOCK" $?
grep -q "\[ABORTO\]" "$TMP/s3.log"; verificar "o log regista o aborto (rollback)" $?
grep -q "Invariantes OK" "$TMP/s3.out"; verificar "o rollback devolveu tudo (Invariantes OK)" $?

echo "== 4. Argumentos inválidos: mensagem de erro e código de saída diferente de 0 =="
for args in "0" "9" "3 0" "3 5 101" "3 abc" "3 2 15 /nao/existe/x.log"; do
    $MERCADO $args > /dev/null 2>&1
    codigo=$?
    verificar "./mercado $args  ->  código $codigo" $((codigo == 0))
done

echo "== 5. Paragem a pedido (Ctrl+C e kill) a meio da simulação =="
for sinal in INT TERM; do
    $MERCADO 6 60 15 "$TMP/sig_$sinal.log" > "$TMP/sig_$sinal.out" 2>&1 &
    pid=$!
    sleep 2
    inicio=$(date +%s)
    kill -$sinal "$pid"
    esperar_fim "$pid" 20; terminou=$?
    wait "$pid" 2>/dev/null; codigo=$?
    duracao=$(( $(date +%s) - inicio ))
    verificar "SIG$sinal: o programa termina em menos de 20 s (demorou ${duracao} s)" $terminou
    verificar "SIG$sinal: termina com código 0" $((codigo != 0))
    grep -q "Invariantes OK" "$TMP/sig_$sinal.out"; verificar "SIG$sinal: estatísticas finais e Invariantes OK" $?
done

echo "== 6. O ficheiro de log é reescrito a cada execução =="
$MERCADO 4 4 15 "$TMP/mesmo.log" > /dev/null 2>&1
linhas_a=$(wc -l < "$TMP/mesmo.log")
$MERCADO 1 1 0 "$TMP/mesmo.log" > /dev/null 2>&1
linhas_b=$(wc -l < "$TMP/mesmo.log")
verificar "segunda execução com menos linhas que a primeira ($linhas_b < $linhas_a): ficheiro substituído" $((linhas_b >= linhas_a))

echo "== 7. A duração pedida é respeitada (com a margem da paragem ordenada) =="
inicio=$(date +%s)
$MERCADO 3 3 0 "$TMP/dur.log" > /dev/null 2>&1
duracao=$(( $(date +%s) - inicio ))
verificar "3 s pedidos, terminou em ${duracao} s (limite: 3 + 12)" $((duracao > 15))

echo "== 8. Nada fica pendurado =="
sleep 1
pgrep -x mercado > /dev/null; verificar "nenhum processo 'mercado' ficou a correr" $((! $?))

echo
echo "=============================================================="
echo "RESUMO: $total verificações, $falhas falhas"
if [ "$falhas" -eq 0 ]; then
    echo "TODAS AS SIMULAÇÕES PASSARAM"
    exit 0
fi
echo "HÁ SIMULAÇÕES A FALHAR"
exit 1
