#define _POSIX_C_SOURCE 200809L

#include "coleta.h"

#include <ctype.h>
#include <dirent.h>
#include <glob.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    int32_t pid;
    uint64_t ticks_totais;
} proc_tick_prev_t;

static bool eh_numero_positivo(const char *s) {
    if (s == NULL || *s == '\0')
        return false;
    for (const char *p = s; *p != '\0'; p++) {
        if (!isdigit((unsigned char)*p))
            return false;
    }
    return true;
}

static double coleta_cpu_percent(uint64_t *delta_total_out) {
    static uint64_t prev_idle = 0, prev_total = 0;
    static bool primeira = true;

    FILE *f = fopen("/proc/stat", "r");
    if (!f) {
        if (delta_total_out) *delta_total_out = 0;
        return 0.0;
    }

    char linha[256];
    double cpu_pct = 0.0;
    if (fgets(linha, sizeof linha, f) != NULL) {
        uint64_t user = 0, nice = 0, sys = 0, idle = 0;
        uint64_t iowait = 0, irq = 0, softirq = 0, steal = 0;
        int n = sscanf(linha, "cpu %lu %lu %lu %lu %lu %lu %lu %lu",
                       &user, &nice, &sys, &idle, &iowait, &irq, &softirq, &steal);
        if (n >= 4) {
            uint64_t idle_all = idle + iowait;
            uint64_t non_idle = user + nice + sys + irq + softirq + steal;
            uint64_t total = idle_all + non_idle;

            if (!primeira && total > prev_total) {
                uint64_t totald = total - prev_total;
                uint64_t idled = (idle_all >= prev_idle) ? (idle_all - prev_idle) : 0;
                cpu_pct = (double)(totald - idled) * 100.0 / (double)totald;
                if (delta_total_out) *delta_total_out = totald;
            } else {
                if (delta_total_out) *delta_total_out = 0;
            }
            prev_idle = idle_all;
            prev_total = total;
            primeira = false;
        }
    }
    fclose(f);
    return cpu_pct;
}

static void coleta_memoria_mb(uint64_t *used_mb, uint64_t *tot_mb) {
    FILE *f = fopen("/proc/meminfo", "r");
    *used_mb = 0;
    *tot_mb = 0;
    if (!f)
        return;

    uint64_t mem_total_kb = 0, mem_avail_kb = 0, mem_free_kb = 0, buffers_kb = 0, cached_kb = 0;
    bool tem_avail = false;
    char linha[256];

    while (fgets(linha, sizeof linha, f) != NULL) {
        uint64_t val = 0;
        if (sscanf(linha, "MemTotal: %lu kB", &val) == 1) {
            mem_total_kb = val;
        } else if (sscanf(linha, "MemAvailable: %lu kB", &val) == 1) {
            mem_avail_kb = val;
            tem_avail = true;
        } else if (sscanf(linha, "MemFree: %lu kB", &val) == 1) {
            mem_free_kb = val;
        } else if (sscanf(linha, "Buffers: %lu kB", &val) == 1) {
            buffers_kb = val;
        } else if (sscanf(linha, "Cached: %lu kB", &val) == 1) {
            cached_kb = val;
        }
    }
    fclose(f);

    if (!tem_avail)
        mem_avail_kb = mem_free_kb + buffers_kb + cached_kb;

    *tot_mb = mem_total_kb / 1024ULL;
    uint64_t avail_mb = mem_avail_kb / 1024ULL;
    *used_mb = (*tot_mb >= avail_mb) ? (*tot_mb - avail_mb) : 0;
}

static double coleta_load1(void) {
    FILE *f = fopen("/proc/loadavg", "r");
    if (!f)
        return 0.0;
    double l1 = 0.0;
    if (fscanf(f, "%lf", &l1) != 1)
        l1 = 0.0;
    fclose(f);
    return l1;
}

static double coleta_temperatura_c(void) {
    glob_t g;
    double max_temp = -1.0;

    if (glob("/sys/class/thermal/thermal_zone*/temp", 0, NULL, &g) == 0) {
        for (size_t i = 0; i < g.gl_pathc; i++) {
            FILE *f = fopen(g.gl_pathv[i], "r");
            if (!f)
                continue;
            long millideg = 0;
            if (fscanf(f, "%ld", &millideg) == 1 && millideg > 0) {
                double t = (double)millideg / 1000.0;
                if (t > max_temp)
                    max_temp = t;
            }
            fclose(f);
        }
        globfree(&g);
    }
    return max_temp;
}

static int32_t coleta_bateria_pct(void) {
    glob_t g;
    int32_t bat = -1;

    if (glob("/sys/class/power_supply/BAT*/capacity", 0, NULL, &g) == 0) {
        for (size_t i = 0; i < g.gl_pathc; i++) {
            FILE *f = fopen(g.gl_pathv[i], "r");
            if (!f)
                continue;
            int cap = -1;
            if (fscanf(f, "%d", &cap) == 1 && cap >= 0 && cap <= 100) {
                bat = (int32_t)cap;
                fclose(f);
                break;
            }
            fclose(f);
        }
        globfree(&g);
    }
    return bat;
}

static int cmp_proc_cpu_desc(const void *a, const void *b) {
    const struct proto_process *pa = (const struct proto_process *)a;
    const struct proto_process *pb = (const struct proto_process *)b;
    if (pb->cpu_percent > pa->cpu_percent) return 1;
    if (pb->cpu_percent < pa->cpu_percent) return -1;
    return (pa->pid > pb->pid) - (pa->pid < pb->pid);
}

static uint32_t coleta_processos(uint64_t delta_cpu_total,
                                 struct proto_process *out_lista,
                                 size_t max_itens,
                                 size_t *out_qtd) {
    static proc_tick_prev_t prev_procs[MAX_PROC_SCAN];
    static size_t prev_qtd = 0;

    proc_tick_prev_t atual_procs[MAX_PROC_SCAN];
    size_t atual_qtd = 0;
    size_t lista_idx = 0;
    uint32_t total_pids = 0;

    long num_cpus = sysconf(_SC_NPROCESSORS_ONLN);
    if (num_cpus < 1) num_cpus = 1;
    long page_size = sysconf(_SC_PAGESIZE);
    if (page_size <= 0) page_size = 4096;

    DIR *dir = opendir("/proc");
    if (!dir) {
        *out_qtd = 0;
        return 0;
    }

    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (!eh_numero_positivo(ent->d_name))
            continue;

        total_pids++;
        int32_t pid = (int32_t)strtol(ent->d_name, NULL, 10);

        char path[128];
        snprintf(path, sizeof path, "/proc/%d/stat", pid);
        FILE *f = fopen(path, "r");
        if (!f)
            continue;

        char buf[1024];
        size_t lidos = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
        if (lidos == 0)
            continue;
        buf[lidos] = '\0';

        char *abre = strchr(buf, '(');
        char *fecha = strrchr(buf, ')');
        if (!abre || !fecha || fecha <= abre)
            continue;

        char nome[PROTO_MAX_PROCESS_NAME + 1U];
        size_t len_nome = (size_t)(fecha - abre - 1);
        if (len_nome > PROTO_MAX_PROCESS_NAME)
            len_nome = PROTO_MAX_PROCESS_NAME;
        memcpy(nome, abre + 1, len_nome);
        nome[len_nome] = '\0';
        for (size_t i = 0; i < len_nome; i++) {
            if (isspace((unsigned char)nome[i]))
                nome[i] = '_';
        }
        if (len_nome == 0)
            strcpy(nome, "sem_nome");

        unsigned long utime = 0, stime = 0;
        int parsed = sscanf(fecha + 2,
                            "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu",
                            &utime, &stime);
        if (parsed != 2)
            continue;

        uint64_t ticks = (uint64_t)utime + (uint64_t)stime;

        if (atual_qtd < MAX_PROC_SCAN) {
            atual_procs[atual_qtd].pid = pid;
            atual_procs[atual_qtd].ticks_totais = ticks;
            atual_qtd++;
        }

        double cpu_pct = 0.0;
        if (delta_cpu_total > 0) {
            for (size_t i = 0; i < prev_qtd; i++) {
                if (prev_procs[i].pid == pid) {
                    if (ticks >= prev_procs[i].ticks_totais) {
                        uint64_t d_proc = ticks - prev_procs[i].ticks_totais;
                        cpu_pct = ((double)d_proc * 100.0 * (double)num_cpus) /
                                  (double)delta_cpu_total;
                    }
                    break;
                }
            }
        }

        uint64_t mem_mb = 0;
        snprintf(path, sizeof path, "/proc/%d/statm", pid);
        FILE *fm = fopen(path, "r");
        if (fm) {
            unsigned long size_pages = 0, rss_pages = 0;
            if (fscanf(fm, "%lu %lu", &size_pages, &rss_pages) == 2) {
                mem_mb = ((uint64_t)rss_pages * (uint64_t)page_size) / (1024ULL * 1024ULL);
            }
            fclose(fm);
        }

        if (lista_idx < max_itens) {
            out_lista[lista_idx].pid = pid;
            strcpy(out_lista[lista_idx].name, nome);
            out_lista[lista_idx].cpu_percent = cpu_pct;
            out_lista[lista_idx].mem_mb = mem_mb;
            lista_idx++;
        }
    }
    closedir(dir);

    memcpy(prev_procs, atual_procs, atual_qtd * sizeof(proc_tick_prev_t));
    prev_qtd = atual_qtd;

    qsort(out_lista, lista_idx, sizeof(struct proto_process), cmp_proc_cpu_desc);
    *out_qtd = lista_idx;
    return total_pids;
}

void coleta_sistema(struct proto_telemetry *out_tel,
                    struct proto_process *out_procs,
                    size_t max_procs,
                    size_t *out_qtd_procs) {
    uint64_t delta_total = 0;
    out_tel->cpu_percent = coleta_cpu_percent(&delta_total);
    coleta_memoria_mb(&out_tel->mem_used_mb, &out_tel->mem_total_mb);
    out_tel->load = coleta_load1();
    out_tel->temperature_c = coleta_temperatura_c();
    out_tel->battery_percent = coleta_bateria_pct();
    out_tel->process_count = coleta_processos(delta_total, out_procs, max_procs, out_qtd_procs);
}
