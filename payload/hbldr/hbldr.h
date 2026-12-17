/* Copyright (C) 2024 John Törnblom - GPLv3 or later (ver LICENSE-GPL3).
   Adaptado do websrv para o projeto Conquistas. */

#pragma once

#include <unistd.h>

/* Fecha a app app_id (se > 0), lanca title_id e troca o processo pelo ELF em path.
   Devolve o pid da app ou -1. */
pid_t hbldr_lancar(const char* title_id, int app_id, const char* cwd, const char* path);

/* quanto demorou cada passo da ultima hbldr_lancar (ms), para o registo */
extern int hbldr_ms_fechar, hbldr_ms_lancar, hbldr_ms_trocar;
