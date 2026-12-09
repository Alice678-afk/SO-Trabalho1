#ifndef TRADER_H
#define TRADER_H
 
typedef struct {
    int conta_id;
    unsigned seed;          
    int prob_contraparte;   
    int prob_cruzada;       
 

    int ordens_submetidas;
    int executadas;
    int abortadas_deadlock; 
    int timeouts;           
    int rejeitadas;
} TraderArgs;
 
void *thread_trader(void *arg);
 
void traders_parar(void);
 
#endif
 
