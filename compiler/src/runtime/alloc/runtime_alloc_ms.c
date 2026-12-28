/*
 * runtime_alloc_ms.c — Conservative mark-and-sweep GC backend.
 *
 * Implements the five-symbol GC interface declared in runtime_gc.h.
 * The GC uses a conservative stack scan: every word on the stack that looks
 * like a valid managed pointer (passes the magic-number check) is treated as
 * a live root.  This works correctly on x86-64, aarch64, and riscv64 without
 * any changes to the compiler pipeline.
 *
 * Collection is triggered by rt_gc_hint() after every CALYNDA_GC_COLLECT_INTERVAL
 * allocations (default 10 000; override via the environment variable of the
 * same name at run-time).
 *
 * Thread safety: a single mutex serialises all registry mutations and
 * collection cycles.  rt_gc_hint() uses a non-blocking trylock so that
 * allocation threads are never stalled waiting for another in-flight
 * collection.
 *
 * This backend is linked into calynda_runtime_ms.a and is the default when
 * no --gc flag is passed to the compiler.
 */

#define _POSIX_C_SOURCE 200809L
#include "runtime_internal.h"

#include <pthread.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* -------------------------------------------------------------------------
 * Tuning defaults
 * ---------------------------------------------------------------------- */

#define MS_DEFAULT_COLLECT_INTERVAL 10000u
#define MS_INITIAL_CAPACITY         64u

/* -------------------------------------------------------------------------
 * Open-addressing pointer hash set
 *
 * Slots:  NULL  = empty
 *         0x1   = tombstone (deleted)
 *         other = live pointer
 * ---------------------------------------------------------------------- */

#define MS_TOMBSTONE ((void *)(uintptr_t)1)

static size_t ms_slot(void *ptr, size_t cap) {
    return ((uintptr_t)ptr >> 4) & (cap - 1);
}

/* Grow set to new_cap (must be a power of two ≥ count).  Returns false OOM. */
static bool ms_set_grow(void ***slots, size_t *cap, size_t *count, size_t new_cap) {
    void **ns = calloc(new_cap, sizeof(*ns));
    size_t i;

    if (!ns) {
        return false;
    }
    for (i = 0; i < *cap; i++) {
        void *p = (*slots)[i];
        if (!p || p == MS_TOMBSTONE) {
            continue;
        }
        /* re-insert without tombstones */
        size_t h = ms_slot(p, new_cap);
        size_t j;
        for (j = 0; j < new_cap; j++) {
            size_t idx = (h + j) & (new_cap - 1);
            if (!ns[idx]) {
                ns[idx] = p;
                break;
            }
        }
    }
    free(*slots);
    *slots = ns;
    *cap   = new_cap;
    (void)count; /* count unchanged; just rehash */
    return true;
}

static bool ms_set_insert(void ***slots, size_t *cap, size_t *count, void *ptr) {
    size_t h, i, idx;

    /* Grow when load factor > 0.6 */
    if (*count + 1 > (*cap * 3) / 5) {
        size_t new_cap = (*cap == 0) ? MS_INITIAL_CAPACITY : (*cap * 2);
        if (!ms_set_grow(slots, cap, count, new_cap)) {
            return false;
        }
    }
    h = ms_slot(ptr, *cap);
    for (i = 0; i < *cap; i++) {
        idx = (h + i) & (*cap - 1);
        if (!(*slots)[idx] || (*slots)[idx] == MS_TOMBSTONE) {
            (*slots)[idx] = ptr;
            (*count)++;
            return true;
        }
        if ((*slots)[idx] == ptr) {
            return true; /* already present */
        }
    }
    return false; /* shouldn't happen after grow */
}

static bool ms_set_contains(void **slots, size_t cap, void *ptr) {
    size_t h, i, idx;

    if (!cap) {
        return false;
    }
    h = ms_slot(ptr, cap);
    for (i = 0; i < cap; i++) {
        idx = (h + i) & (cap - 1);
        if (!slots[idx]) {
            return false;
        }
        if (slots[idx] == MS_TOMBSTONE) {
            continue;
        }
        if (slots[idx] == ptr) {
            return true;
        }
    }
    return false;
}

/* -------------------------------------------------------------------------
 * GC state
 * ---------------------------------------------------------------------- */

static void         **gc_slots;       /* managed objects (owned) */
static size_t         gc_cap;
static size_t         gc_count;

static void         **gc_static_slots; /* static-root objects (not owned) */
static size_t         gc_static_cap;
static size_t         gc_static_count;

static size_t         gc_threshold = MS_DEFAULT_COLLECT_INTERVAL;
static size_t         gc_alloc_count;
static void          *gc_stack_base;  /* recorded at rt_gc_init() */

static pthread_mutex_t gc_mutex = PTHREAD_MUTEX_INITIALIZER;

/* -------------------------------------------------------------------------
 * Implementation (mark, sweep, collect) is in the companion include file.
 * ---------------------------------------------------------------------- */

/*
 * runtime_alloc_ms_p2.inc — continuation of runtime_alloc_ms.c.
 *
 * Contains:
 *   - gc_mark_value / gc_mark_object_fields  (recursive mark traversal)
 *   - gc_mark_stack                          (conservative stack scan)
 *   - gc_mark_statics                        (scan registered static roots)
 *   - gc_sweep                               (reclaim unmarked objects)
 *   - gc_do_collect                          (full collection cycle)
 *
 * Included directly into runtime_alloc_ms.c; not a standalone translation
 * unit.  All symbols are static except gc_do_collect which is called from
 * rt_gc_hint() / rt_gc_shutdown() in the parent file.
 *
 * Mark bit: bit 0 of CalyndaRtObjectHeader.gc_word.
 */

/* -------------------------------------------------------------------------
 * Mark helpers
 * ---------------------------------------------------------------------- */

static void gc_mark_value(CalyndaRtWord word);

static void gc_mark_object_fields(CalyndaRtObjectHeader *header) {
    size_t i;

    switch ((CalyndaRtObjectKind)header->kind) {
    case CALYNDA_RT_OBJECT_ARRAY: {
        const CalyndaRtArray *arr = (const CalyndaRtArray *)(const void *)header;
        for (i = 0; i < arr->count; i++) {
            gc_mark_value(arr->elements[i]);
        }
        break;
    }
    case CALYNDA_RT_OBJECT_CLOSURE: {
        const CalyndaRtClosure *cl = (const CalyndaRtClosure *)(const void *)header;
        for (i = 0; i < cl->capture_count; i++) {
            gc_mark_value(cl->captures[i]);
        }
        break;
    }
    case CALYNDA_RT_OBJECT_UNION: {
        const CalyndaRtUnion *u = (const CalyndaRtUnion *)(const void *)header;
        gc_mark_value(u->payload);
        break;
    }
    case CALYNDA_RT_OBJECT_HETERO_ARRAY: {
        const CalyndaRtHeteroArray *ha =
            (const CalyndaRtHeteroArray *)(const void *)header;
        for (i = 0; i < ha->count; i++) {
            gc_mark_value(ha->elements[i]);
        }
        break;
    }
    case CALYNDA_RT_OBJECT_FUTURE: {
        const CalyndaRtFuture *f = (const CalyndaRtFuture *)(const void *)header;
        gc_mark_value(f->callable);
        gc_mark_value(f->result);
        break;
    }
    default:
        /* string, thread, mutex, atomic, package, extern_callable: no refs */
        break;
    }
}

static void gc_mark_value(CalyndaRtWord word) {
    CalyndaRtObjectHeader *header;

    /* Fast magic check (O(1)); rejects non-pointers and non-objects. */
    header = (CalyndaRtObjectHeader *)calynda_rt_as_object(word);
    if (!header) {
        return;
    }
    /* Verify the pointer is actually in our managed set. */
    if (!ms_set_contains(gc_slots, gc_cap, (void *)header)) {
        return;
    }
    if (header->gc_word & 1) {
        return; /* already marked */
    }
    header->gc_word |= 1;
    gc_mark_object_fields(header);
}

/* -------------------------------------------------------------------------
 * Conservative stack scan
 * ---------------------------------------------------------------------- */

static void gc_mark_stack(void) {
    volatile char anchor = 0;
    void *stack_top = (void *)&anchor;
    uintptr_t *p_start;
    uintptr_t *p_end;
    uintptr_t *p;

    if (!gc_stack_base) {
        return;
    }

    /* Stack grows downward: top < base on all supported platforms. */
    if ((uintptr_t)stack_top < (uintptr_t)gc_stack_base) {
        p_start = (uintptr_t *)stack_top;
        p_end   = (uintptr_t *)gc_stack_base;
    } else {
        p_start = (uintptr_t *)gc_stack_base;
        p_end   = (uintptr_t *)stack_top;
    }

    for (p = p_start; p < p_end; p++) {
        gc_mark_value((CalyndaRtWord)*p);
    }
}

/* -------------------------------------------------------------------------
 * Static root scan
 * ---------------------------------------------------------------------- */

static void gc_mark_statics(void) {
    size_t i;

    for (i = 0; i < gc_static_cap; i++) {
        void *p = gc_static_slots[i];
        if (p && p != MS_TOMBSTONE) {
            gc_mark_value((CalyndaRtWord)(uintptr_t)p);
        }
    }
}

/* -------------------------------------------------------------------------
 * Sweep phase
 * ---------------------------------------------------------------------- */

static void gc_sweep(void) {
    size_t i;

    for (i = 0; i < gc_cap; i++) {
        void *p = gc_slots[i];
        CalyndaRtObjectHeader *header;

        if (!p || p == MS_TOMBSTONE) {
            continue;
        }
        header = (CalyndaRtObjectHeader *)p;
        if (header->gc_word & 1) {
            header->gc_word &= ~(uintptr_t)1; /* clear mark bit for next cycle */
        } else {
            /* Unreachable: free and remove from set. */
            gc_slots[i] = MS_TOMBSTONE;
            gc_count--;
            rt_free_managed_object(p);
        }
    }
}

/* -------------------------------------------------------------------------
 * Full collection cycle  (called with gc_mutex held)
 * ---------------------------------------------------------------------- */

static void gc_do_collect(void) {
    jmp_buf spill_buf;

    /* If rt_gc_init() was never called (e.g. boot-mode programs) we have no
     * stack base, so we cannot identify any roots.  Skip the collection to
     * avoid freeing live objects. */
    if (!gc_stack_base) {
        return;
    }

    /*
     * setjmp spills all callee-saved (and, for many ABIs, caller-saved)
     * registers to the stack so that gc_mark_stack() can find any object
     * pointers they contain.  The return value is discarded; we never longjmp
     * back here.
     */
    (void)setjmp(spill_buf);

    gc_mark_stack();
    gc_mark_statics();
    gc_sweep();
}

/* -------------------------------------------------------------------------
 * GC backend interface
 * ---------------------------------------------------------------------- */

void rt_gc_init(void) {
    const char *env;
    volatile char anchor = 0;

    gc_stack_base = (void *)&anchor;

    gc_threshold = MS_DEFAULT_COLLECT_INTERVAL;
    env = getenv("CALYNDA_GC_COLLECT_INTERVAL");
    if (env) {
        unsigned long v = strtoul(env, NULL, 10);
        if (v > 0) {
            gc_threshold = (size_t)v;
        }
    }
}

void *rt_alloc_managed(size_t size) {
    void *ptr;

    /* Trigger collection BEFORE allocating so the GC never encounters a
     * freshly-calloc'd block with an uninitialised magic field. */
    rt_gc_hint();

    ptr = calloc(1, size);

    if (!ptr) {
        fprintf(stderr, "runtime: out of memory\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_OOM);
    }

    pthread_mutex_lock(&gc_mutex);
    if (!ms_set_insert(&gc_slots, &gc_cap, &gc_count, ptr)) {
        pthread_mutex_unlock(&gc_mutex);
        free(ptr);
        fprintf(stderr, "runtime: out of memory registering object\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_OOM);
    }
    gc_alloc_count++;
    pthread_mutex_unlock(&gc_mutex);

    return ptr;
}

void rt_register_static_managed(void *ptr) {
    pthread_mutex_lock(&gc_mutex);
    ms_set_insert(&gc_static_slots, &gc_static_cap, &gc_static_count, ptr);
    pthread_mutex_unlock(&gc_mutex);
}

void rt_gc_hint(void) {
    if (pthread_mutex_trylock(&gc_mutex) != 0) {
        return; /* another thread is already collecting or allocating */
    }
    if (gc_alloc_count >= gc_threshold) {
        gc_alloc_count = 0;
        gc_do_collect(); /* defined in runtime_alloc_ms_p2.inc */
    }
    pthread_mutex_unlock(&gc_mutex);
}

void rt_gc_shutdown(void) {
    size_t i;

    pthread_mutex_lock(&gc_mutex);
    for (i = 0; i < gc_cap; i++) {
        void *p = gc_slots[i];
        if (p && p != MS_TOMBSTONE) {
            rt_free_managed_object(p);
        }
    }
    free(gc_slots);
    free(gc_static_slots);
    gc_slots        = NULL;
    gc_static_slots = NULL;
    gc_cap = gc_count = gc_static_cap = gc_static_count = 0;
    pthread_mutex_unlock(&gc_mutex);
}
