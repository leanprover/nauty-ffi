/*
 * Lean bridge for the pinned dense-nauty 2.9.3 configuration used by
 * hex-graph-iso. See NautyFFI/Basic.lean for the wire format. Callbacks
 * only collect data; the vendored nauty sources are unmodified.
 */
#include <lean/lean.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "nauty.h"

static lean_obj_res empty_result(void) {
    return lean_alloc_sarray(1, 0, 0);
}

static uint32_t read_u32_le(uint8_t const *p) {
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void write_u32_le(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

/* Scratch state for one call. The callbacks only record what nauty reports;
 * `_Thread_local` matches the vendored build's USE_TLS. */
static _Thread_local int *gen_buffer;
static _Thread_local size_t gen_capacity, gen_count, index_count;
static _Thread_local int *level_indices;
static _Thread_local int collect_failed;

static void collect_generator(int count, int *perm, int *orbits, int numorbits,
                              int stabvertex, int n) {
    (void)count; (void)orbits; (void)numorbits; (void)stabvertex;
    if (collect_failed) return;
    if (gen_count >= SIZE_MAX / sizeof(int) / (size_t)n - 1) {
        collect_failed = 1;
        return;
    }
    size_t need = (gen_count + 1) * (size_t)n;
    if (need > gen_capacity) {
        size_t grown_capacity = need <= SIZE_MAX / 2 / sizeof(int) ? 2 * need : need;
        int *grown = realloc(gen_buffer, grown_capacity * sizeof(int));
        if (grown == NULL) {
            collect_failed = 1;
            return;
        }
        gen_buffer = grown;
        gen_capacity = grown_capacity;
    }
    memcpy(gen_buffer + gen_count * (size_t)n, perm, (size_t)n * sizeof(int));
    ++gen_count;
}

/* nauty calls this once per level of the first path, leaf first. The product
 * of the non-leaf indices is the exact group order. */
static void collect_level(int *lab, int *ptn, int level, int *orbits,
                          statsblk *stats, int tv, int index, int tcellsize,
                          int numcells, int childcount, int n) {
    (void)lab; (void)ptn; (void)level; (void)orbits; (void)stats;
    (void)tv; (void)tcellsize; (void)childcount;
    if (numcells == n) {
        index_count = 0;
    } else if (index < 1 || index_count >= (size_t)n) {
        collect_failed = 1;
    } else {
        level_indices[index_count++] = index;
    }
}

struct nauty_run {
    int n, m;
    graph *g, *canong;
    int *lab, *ptn, *orbits;
    statsblk stats;
};

static void free_run(struct nauty_run *run) {
    free(run->g); free(run->canong); free(run->lab); free(run->ptn);
    free(run->orbits);
}

/* Validate the wire input and run dense nauty under the pinned option block.
 * Returns 0 on success; on failure everything is freed. */
static int run_nauty(struct nauty_run *run, size_t n_in, size_t color_count_in,
                     b_lean_obj_arg colors_obj, b_lean_obj_arg adjacency_obj,
                     int collect) {
    memset(run, 0, sizeof *run);
    if (n_in == 0 || n_in > INT_MAX || color_count_in == 0 ||
            color_count_in > n_in || n_in > SIZE_MAX / n_in ||
            n_in > SIZE_MAX / 4 ||
            lean_sarray_size(colors_obj) != 4 * n_in ||
            lean_sarray_size(adjacency_obj) != n_in * n_in) {
        return 1;
    }
    int n = (int)n_in;
    int color_count = (int)color_count_in;
    uint8_t const *colors = lean_sarray_cptr(colors_obj);
    uint8_t const *adjacency = lean_sarray_cptr(adjacency_obj);
    int m = SETWORDSNEEDED(n);
    nauty_check(WORDSIZE, m, n, NAUTYVERSIONID);
    run->n = n;
    run->m = m;

    run->g = malloc((size_t)m * (size_t)n * sizeof(graph));
    run->canong = malloc((size_t)m * (size_t)n * sizeof(graph));
    run->lab = malloc((size_t)n * sizeof(int));
    run->ptn = malloc((size_t)n * sizeof(int));
    run->orbits = malloc((size_t)n * sizeof(int));
    if (run->g == NULL || run->canong == NULL || run->lab == NULL ||
            run->ptn == NULL || run->orbits == NULL) {
        free_run(run);
        return 1;
    }
    graph *g = run->g;
    int *lab = run->lab, *ptn = run->ptn;

    DEFAULTOPTIONS_GRAPH(options);
    options.getcanon = TRUE;
    options.digraph = FALSE;
    options.defaultptn = FALSE;
    options.writeautoms = FALSE;
    options.writemarkers = FALSE;
    options.tc_level = 100;
    options.invarproc = NULL;
    options.mininvarlevel = 0;
    options.maxinvarlevel = 1;
    options.invararg = 0;
    options.schreier = FALSE;
    if (collect) {
        options.userautomproc = collect_generator;
        options.userlevelproc = collect_level;
    }

    EMPTYGRAPH(g, m, n);
    for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
            if (adjacency[(size_t)i * (size_t)n + (size_t)j] != 0) {
                ADDONEEDGE(g, i, j, m);
            }
        }
    }

    int position = 0;
    for (int color = 0; color < color_count; ++color) {
        int start = position;
        for (int vertex = 0; vertex < n; ++vertex) {
            uint32_t vertex_color = read_u32_le(colors + 4 * (size_t)vertex);
            if (vertex_color >= (uint32_t)color_count) {
                free_run(run);
                return 1;
            }
            if (vertex_color == (uint32_t)color) {
                lab[position++] = vertex;
            }
        }
        if (position == start) {
            free_run(run);
            return 1;
        }
        for (int i = start; i < position; ++i) ptn[i] = 1;
        ptn[position - 1] = 0;
    }

    densenauty(g, lab, ptn, run->orbits, &options, &run->stats, m, n, run->canong);
    if (run->stats.errstatus != 0) {
        free_run(run);
        return 1;
    }
    return 0;
}

LEAN_EXPORT lean_obj_res lean_nauty_canonicalize(
        size_t n_in, size_t color_count_in,
        b_lean_obj_arg colors_obj, b_lean_obj_arg adjacency_obj) {
    struct nauty_run run;
    if (run_nauty(&run, n_in, color_count_in, colors_obj, adjacency_obj, 0) != 0) {
        return empty_result();
    }
    int n = run.n, m = run.m;
    size_t triangle_size = (size_t)n * (size_t)(n - 1) / 2;
    size_t output_size = 4 * (size_t)n + triangle_size;
    lean_obj_res output = lean_alloc_sarray(1, output_size, output_size);
    uint8_t *out = lean_sarray_cptr(output);
    for (int i = 0; i < n; ++i) write_u32_le(out + 4 * (size_t)i, (uint32_t)run.lab[i]);
    out += 4 * (size_t)n;
    for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
            *out++ = ISELEMENT(GRAPHROW(run.canong, i, m), j) ? 1 : 0;
        }
    }
    free_run(&run);
    return output;
}

/* Automorphism output, all little-endian u32 unless noted:
 *   generator count g, then g permutations of n entries each, in emission order;
 *   n orbit representatives; stats.numorbits; stats.numgenerators;
 *   stats.grpsize1 as an IEEE-754 double (8 bytes); stats.grpsize2;
 *   level-index count c, then c level indices whose product is the order. */
static void reset_collection(void) {
    free(gen_buffer); gen_buffer = NULL; gen_capacity = 0; gen_count = 0;
    free(level_indices); level_indices = NULL; index_count = 0;
    collect_failed = 0;
}

LEAN_EXPORT lean_obj_res lean_nauty_automorphisms(
        size_t n_in, size_t color_count_in,
        b_lean_obj_arg colors_obj, b_lean_obj_arg adjacency_obj) {
    reset_collection();
    if (n_in == 0 || n_in > INT_MAX) return empty_result();
    level_indices = malloc(n_in * sizeof(int));
    if (level_indices == NULL) return empty_result();
    struct nauty_run run;
    if (run_nauty(&run, n_in, color_count_in, colors_obj, adjacency_obj, 1) != 0) {
        reset_collection();
        return empty_result();
    }
    size_t n = (size_t)run.n;
    if (collect_failed || gen_count > (SIZE_MAX / 4 - 64) / n - 2) {
        free_run(&run);
        reset_collection();
        return empty_result();
    }
    size_t words = 1 + gen_count * n + n + 2 + 1 + 1 + index_count;
    size_t output_size = 4 * words + 8;
    lean_obj_res output = lean_alloc_sarray(1, output_size, output_size);
    uint8_t *out = lean_sarray_cptr(output);
    write_u32_le(out, (uint32_t)gen_count); out += 4;
    for (size_t i = 0; i < gen_count * n; ++i) {
        write_u32_le(out, (uint32_t)gen_buffer[i]); out += 4;
    }
    for (size_t i = 0; i < n; ++i) {
        write_u32_le(out, (uint32_t)run.orbits[i]); out += 4;
    }
    write_u32_le(out, (uint32_t)run.stats.numorbits); out += 4;
    write_u32_le(out, (uint32_t)run.stats.numgenerators); out += 4;
    uint64_t grpsize1;
    memcpy(&grpsize1, &run.stats.grpsize1, sizeof grpsize1);
    for (int i = 0; i < 8; ++i) *out++ = (uint8_t)(grpsize1 >> (8 * i));
    write_u32_le(out, (uint32_t)run.stats.grpsize2); out += 4;
    write_u32_le(out, (uint32_t)index_count); out += 4;
    for (size_t i = 0; i < index_count; ++i) {
        write_u32_le(out, (uint32_t)level_indices[i]); out += 4;
    }
    free_run(&run);
    reset_collection();
    return output;
}
