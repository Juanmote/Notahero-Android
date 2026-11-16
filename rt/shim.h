#pragma once
#include "rt.h"
#include <stdio.h>

extern __thread Cpu *rt_cur;
Cpu *rt_new_cpu(void);
uint64_t rt_callback(Cpu *c, uint64_t fn, int n, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3);
void rt_log_open(const char *path);
void rt_log(const char *fmt, ...);
void rt_init_image(void);
int rt_run_main(int argc, char **argv);
