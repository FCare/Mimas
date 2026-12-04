/* Interface entre le banc (banc.c) et l'interpréteur testé (kronos_glue.c).
   Le banc ne voit aucun en-tête de Kronos ; la colle ne voit que cette interface. */
#ifndef BANC_DUT_H
#define BANC_DUT_H

#include <stdint.h>

#include "sh2ref.h"

/* Mémoire de test, fournie par le banc. */
uint32_t tm_read(uint32_t addr, int size);
void tm_write(uint32_t addr, int size, uint32_t value);
uint16_t tm_fetch(uint32_t addr);

/* Interpréteur testé, fourni par la colle. */
void dut_init(void);
const char *dut_name(void);
void dut_set(const Sh2RefRegs *g);
void dut_get(Sh2RefRegs *g);
/* Lance l'interpréteur pour au moins `cycles` cycles ; rend les cycles consommés. */
uint32_t dut_run(uint32_t cycles);
/* Le code a changé à ces adresses : oublier ce qui y a été décodé. */
void dut_invalidate(uint32_t addr, uint32_t len);
/* 1 si le processeur s'est mis en sommeil (SLEEP). */
int dut_sleeping(void);

#endif
