/* Copyright (C) 2024 John Törnblom

This program is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the
Free Software Foundation; either version 3, or (at your option) any
later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; see the file COPYING. If not, see
<http://www.gnu.org/licenses/>.  */

/* Adaptado do websrv (src/ps5/hbldr.c) para o projeto Conquistas, 2026-12-11:
 *  - o title id e um parametro (o websrv usa sempre FAKE00000); aqui lanca-se o icone CONQ00001,
 *    por isso a app corre dentro do proprio icone e nao aparece o "Homebrew Launcher";
 *  - sem criacao da app falsa (o CONQ00001 e instalado por app-ps5/instalar_icone.c);
 *  - leitura do ELF sem o fs.c do websrv. */

#include <errno.h>
#include <stdarg.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <libgen.h>

#include <sys/event.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <sys/wait.h>

#include <ps5/kernel.h>

#include "elfldr.h"
#include "hbldr.h"
#include "pt.h"


typedef struct app_launch_ctx {
  uint32_t structsize;
  uint32_t user_id;
  uint32_t app_opt;
  uint64_t crash_report;
  uint32_t check_flag;
} app_launch_ctx_t;


int sceUserServiceInitialize(void*);
int sceUserServiceGetForegroundUser(uint32_t *user_id);

int sceSystemServiceKillApp(int app_id, int how, int reason, int core_dump);
int sceSystemServiceLaunchApp(const char* title_id, char** argv,
			      app_launch_ctx_t* ctx);

int sceKernelGetAppState(int app_id, int*, int*);


static uint8_t*
ler_ficheiro(const char* path) {
  struct stat st;
  uint8_t* buf;
  int fd;

  if((fd=open(path, O_RDONLY)) < 0) {
    return 0;
  }
  if(fstat(fd, &st) || st.st_size <= 0 || !(buf=malloc(st.st_size))) {
    close(fd);
    return 0;
  }
  for(off_t n=0; n<st.st_size;) {
    ssize_t r = read(fd, buf+n, st.st_size-n);
    if(r <= 0) {
      free(buf);
      close(fd);
      return 0;
    }
    n += r;
  }
  close(fd);
  return buf;
}


/**
 * Get the pid of a process with the given name.
 **/
static pid_t
find_pid(const char* name) {
  int mib[4] = {1, 14, 8, 0};
  pid_t mypid = getpid();
  pid_t pid = -1;
  size_t buf_size;
  uint8_t *buf;

  if(sysctl(mib, 4, 0, &buf_size, 0, 0)) {
    return -1;
  }

  if(!(buf=malloc(buf_size))) {
    return -1;
  }

  if(sysctl(mib, 4, buf, &buf_size, 0, 0)) {
    free(buf);
    return -1;
  }

  for(uint8_t *ptr=buf; ptr<(buf+buf_size);) {
    int ki_structsize = *(int*)ptr;
    pid_t ki_pid = *(pid_t*)&ptr[72];
    char *ki_tdname = (char*)&ptr[447];

    ptr += ki_structsize;
    if(!strcmp(name, ki_tdname) && mypid != ki_pid) {
      pid = ki_pid;
    }
  }

  free(buf);

  return pid;
}


typedef struct {
  const char* title_id;
  char** argv;
} lancar_t;


static void*
bigapp_launch_thread(void* arg) {
  lancar_t* l = (lancar_t*)arg;
  app_launch_ctx_t ctx = {0};

  if(sceUserServiceGetForegroundUser(&ctx.user_id)) {
    return 0;
  }

  sceSystemServiceLaunchApp(l->title_id, l->argv, &ctx);

  return 0;
}


static void hlog(const char *fmt, ...);

static pid_t
bigapp_launch(const char* title_id, char** argv) {
  static lancar_t l;
  struct kevent evt = {0};
  struct timespec espera = {20, 0};
  pid_t parent = -1;
  pid_t child = -1;
  pthread_t trd;
  int kq = -1;

  if((parent=find_pid("SceSysCore.elf")) < 0) {
    return -1;
  }

  if((kq=kqueue()) < 0) {
    return -1;
  }

  EV_SET(&evt, parent, EVFILT_PROC, EV_ADD | EV_ENABLE | EV_CLEAR,
	 NOTE_FORK | NOTE_EXEC | NOTE_TRACK, 0, 0);
  if(kevent(kq, &evt, 1, 0, 0, 0) < 0) {
    close(kq);
    return -1;
  }

  l.title_id = title_id;
  l.argv = argv;
  pthread_create(&trd, 0, &bigapp_launch_thread, (void*)&l);
  pthread_detach(trd);

  /* com limite de tempo: se o sistema recusar o lancamento, o vigia nao fica preso */
  if(kevent(kq, 0, 0, &evt, 1, &espera) <= 0) {
    close(kq);
    return -1;
  }

  close(kq);

  if(!(evt.fflags & NOTE_CHILD)) {
    return -1;
  }

  child = evt.ident;

  if(pt_attach(child)) {
    hlog("hbldr: pt_attach falhou (errno %d)", errno);
    return -1;
  }

  if(pt_follow_exec(child) < 0) {
    hlog("hbldr: pt_follow_exec falhou (errno %d)", errno);
    pt_detach(child, SIGKILL);
    return -1;
  }

  if(pt_continue(child, SIGCONT) < 0) {
    pt_detach(child, SIGKILL);
    return -1;
  }

  if(pt_await_exec(child)) {
    hlog("hbldr: pt_await_exec falhou (errno %d)", errno);
    pt_detach(child, SIGKILL);
    return -1;
  }

  return child;
}


static int
bigapp_set_argv0(pid_t pid, const char* argv0) {
  intptr_t pos = pt_getargv(pid);
  intptr_t buf = 0;

  if((buf=pt_mmap(pid, 0, PAGE_SIZE, PROT_WRITE | PROT_READ,
		  MAP_ANONYMOUS | MAP_PRIVATE,
		  -1, 0)) == -1) {
    return -1;
  }

  if(pt_copyin(pid, argv0, buf, strlen(argv0)+1)) {
    pt_munmap(pid, buf, PAGE_SIZE);
    return -1;
  }

  if(pt_setlong(pid, pos, buf)) {
    pt_munmap(pid, buf, PAGE_SIZE);
    return -1;
  }

  return 0;
}



/* diagnostico do lancamento da app: /data/conquistas/hbldr.txt */
static void hlog(const char *fmt, ...) {
  FILE *f = fopen("/data/conquistas/hbldr.txt", "a");
  if(!f) return;
  va_list ap;
  va_start(ap, fmt);
  vfprintf(f, fmt, ap);
  va_end(ap);
  fputc('\n', f);
  fclose(f);
}

/* continua o processo ate um ponto de paragem num endereco (como o pt_breakat do elfldr oficial) */
static int
parar_em(pid_t pid, intptr_t addr) {
  uint8_t int3instr = 0xcc;
  uint8_t orginstr;

  if(kernel_mprotect(pid, addr, PAGE_SIZE, PROT_READ | PROT_WRITE | PROT_EXEC)) { hlog("parar_em: mprotect"); return -1; }
  if(pt_copyout(pid, addr, &orginstr, sizeof(orginstr))) { hlog("parar_em: copyout errno %d", errno); return -1; }
  if(pt_copyin(pid, &int3instr, addr, sizeof(int3instr))) { hlog("parar_em: copyin errno %d", errno); return -1; }
  if(pt_continue(pid, SIGCONT)) { hlog("parar_em: continue errno %d", errno); return -1; }
  int st = 0;
  if(waitpid(pid, &st, 0) == -1) { hlog("parar_em: waitpid errno %d", errno); return -1; }
  if(pt_copyin(pid, &orginstr, addr, sizeof(orginstr))) { hlog("parar_em: repor errno %d", errno); return -1; }
  hlog("parar_em %lx ok (estado %x)", (long)addr, st);
  return 0;
}


static pid_t
bigapp_replace(pid_t pid, uint8_t* elf, const char* progname,
	       const char* cwd, char** envp) {
  uint8_t int3instr = 0xcc;
  intptr_t brkpoint;
  uint8_t orginstr;
  int main_offset = 58;

  hlog("bigapp_replace pid %d fw %x libk %lx eboot %lx", pid, kernel_get_fw_version(),
       (long)kernel_dynlib_entry_addr(pid, 1), (long)kernel_dynlib_entry_addr(pid, 0));

  if(kernel_get_fw_version() < 0x14000000) {
    // Let the kernel assign process parameters accessed via sceKernelGetProcParam()
    pt_syscall(pid, 599);
  } else {
    // 14.00+: injetar a syscall 599 ja nao funciona; deixa a propria libkernel fazê-la e para logo a
    // seguir (libkernel entry + 15), e main() passa a estar em eboot entry + 63 (como o elfldr oficial)
    // numa app lancada pelo sistema a libkernel nao e o handle 1; logo apos o exec o processo esta parado
    // na entrada da libkernel, por isso serve o rip atual
    intptr_t libk = kernel_dynlib_entry_addr(pid, 1);
    if(!libk) {
      struct reg r;
      if(pt_getregs(pid, &r)) {
        hlog("hbldr: pt_getregs falhou (errno %d)", errno);
        return -1;
      }
      libk = r.r_rip;
      hlog("hbldr: libkernel pelo rip %lx", (long)libk);
    }
    if(parar_em(pid, libk + 15)) {
      hlog("hbldr: parar_em libkernel+15 falhou (errno %d)", errno);
      return -1;
    }
    main_offset = 63;
  }

  // Allow libc to allocate arbitrary amount of memory.
  elfldr_set_heap_size(pid, -1);

  if(!(brkpoint=kernel_dynlib_entry_addr(pid, 0))) {
    hlog("hbldr: kernel_dynlib_entry_addr(0) falhou");
    return -1;
  }
  brkpoint += main_offset;// offset to invocation of main()

  if(kernel_mprotect(pid, brkpoint, PAGE_SIZE, PROT_READ | PROT_WRITE | PROT_EXEC)) {
    hlog("hbldr: kernel_mprotect falhou");
    return -1;
  }

  if(pt_copyout(pid, brkpoint, &orginstr, sizeof(orginstr))) {
    return -1;
  }
  if(pt_copyin(pid, &int3instr, brkpoint, sizeof(int3instr))) {
    return -1;
  }

  // Continue execution until we hit the breakpoint, then remove it.
  if(pt_continue(pid, SIGCONT)) {
    hlog("hbldr: pt_continue falhou (errno %d)", errno);
    return -1;
  }
  if(waitpid(pid, 0, 0) == -1) {
    hlog("hbldr: waitpid falhou (errno %d)", errno);
    return -1;
  }
  if(pt_copyin(pid, &orginstr, brkpoint, sizeof(orginstr))) {
    return -1;
  }

  bigapp_set_argv0(pid, progname);
  elfldr_raise_privileges(pid);
  elfldr_set_procname(pid, basename((char*)progname));
  elfldr_set_environ(pid, envp);
  elfldr_set_cwd(pid, cwd);

  // sys_set_budget(0), como no websrv (so em firmwares > 1.00)
  if(kernel_get_fw_version() > 0x10000000) {
    pt_syscall(pid, 0x23b, 0);
  }

  if(elfldr_exec(pid, elf)) {
    hlog("hbldr: elfldr_exec falhou");
    return -1;
  }

  return pid;
}


int hbldr_ms_fechar, hbldr_ms_lancar, hbldr_ms_trocar;

static long
agora_ms(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1000L + ts.tv_nsec / 1000000;
}

pid_t
hbldr_lancar(const char* title_id, int app_id, const char* cwd, const char* path) {
  static char* argv[] = {0};
  static char* envp[] = {0};
  static int iniciado = 0;
  uint8_t* elf;
  pid_t pid;
  long t0;

  hbldr_ms_fechar = hbldr_ms_lancar = hbldr_ms_trocar = -1;

  if(!iniciado) {
    sceUserServiceInitialize(0); /* para sceUserServiceGetForegroundUser */
    iniciado = 1;
  }

  if(!(elf=ler_ficheiro(path))) {
    return -1;
  }

  /* fecha a app que esta aberta (o ecra vazio do icone) e espera que termine */
  t0 = agora_ms();
  if(app_id > 0) {
    sceSystemServiceKillApp(app_id, -1, 0, 0);
    for(int i=0; i<100 && !sceKernelGetAppState(app_id, 0, 0); i++) {
      usleep(100000);
    }
  }
  hbldr_ms_fechar = (int)(agora_ms() - t0);

  t0 = agora_ms();
  if((pid=bigapp_launch(title_id, argv)) < 0) {
    free(elf);
    return -1;
  }
  hbldr_ms_lancar = (int)(agora_ms() - t0);

  t0 = agora_ms();
  if(bigapp_replace(pid, elf, path, cwd, envp) < 0) {
    pt_detach(pid, SIGKILL);
    pid = -1;
  }
  hbldr_ms_trocar = (int)(agora_ms() - t0);

  free(elf);

  return pid;
}
