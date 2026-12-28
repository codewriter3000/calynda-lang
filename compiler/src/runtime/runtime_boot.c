#include "runtime.h"

#include <stddef.h>
#include <stdint.h>

/*
 * The heap is one fixed block inside the image: there is nobody to ask for
 * more memory. Build the runtime with -DCALYNDA_RT_BOOT_HEAP_CAPACITY=<bytes>
 * to change its size.
 */
#ifndef CALYNDA_RT_BOOT_HEAP_CAPACITY
#define CALYNDA_RT_BOOT_HEAP_CAPACITY (64u * 1024u)
#endif

#define FRT_HEAP_ALIGNMENT ((size_t)16)
#define FRT_BLOCK_FREE     ((size_t)0x46524545u)
#define FRT_BLOCK_USED     ((size_t)0x55534544u)

/*
 * The heap is a row of blocks, each a header followed by its bytes. A block
 * is found by walking the row from the start, so there are no free lists to
 * corrupt, and the same walk answers "is this address inside a live
 * allocation?" for checked pointers.
 */
typedef struct {
    size_t capacity;  /* bytes that follow the header: a multiple of 16 */
    size_t requested; /* bytes the program asked for; 0 when free */
    size_t state;     /* FRT_BLOCK_FREE or FRT_BLOCK_USED */
    size_t reserved;  /* keeps the header 16-byte aligned on 64-bit targets */
} FrtBlock;

static union {
    FrtBlock      first;
    unsigned char bytes[CALYNDA_RT_BOOT_HEAP_CAPACITY];
} BOOT_HEAP;
static int BOOT_HEAP_READY = 0;

static _Noreturn void frt_fail(void) {
    __builtin_trap();
    for (;;) {
    }
}

static unsigned char *frt_heap_end(void) {
    return BOOT_HEAP.bytes + (sizeof(BOOT_HEAP.bytes) & ~(FRT_HEAP_ALIGNMENT - 1));
}

static FrtBlock *frt_first_block(void) {
    if (!BOOT_HEAP_READY) {
        BOOT_HEAP.first.capacity =
            (size_t)(frt_heap_end() - BOOT_HEAP.bytes) - sizeof(FrtBlock);
        BOOT_HEAP.first.requested = 0;
        BOOT_HEAP.first.state = FRT_BLOCK_FREE;
        BOOT_HEAP_READY = 1;
    }
    return &BOOT_HEAP.first;
}

static unsigned char *frt_block_bytes(FrtBlock *block) {
    return (unsigned char *)block + sizeof(FrtBlock);
}

/* The block after `block`, or NULL at the end of the heap. */
static FrtBlock *frt_next_block(FrtBlock *block) {
    unsigned char *next = frt_block_bytes(block) + block->capacity;

    return next < frt_heap_end() ? (FrtBlock *)(void *)next : NULL;
}

/* Joins `block` with the free blocks that follow it. */
static void frt_merge_free_run(FrtBlock *block) {
    FrtBlock *next;

    while ((next = frt_next_block(block)) != NULL && next->state == FRT_BLOCK_FREE) {
        block->capacity += sizeof(FrtBlock) + next->capacity;
    }
}

/* Cuts the tail off `block` when what is left over can hold another block. */
static void frt_split_block(FrtBlock *block, size_t capacity) {
    if (block->capacity - capacity >= sizeof(FrtBlock) + FRT_HEAP_ALIGNMENT) {
        FrtBlock *rest = (FrtBlock *)(void *)(frt_block_bytes(block) + capacity);

        rest->capacity = block->capacity - capacity - sizeof(FrtBlock);
        rest->requested = 0;
        rest->state = FRT_BLOCK_FREE;
        block->capacity = capacity;
        frt_merge_free_run(rest);
    }
}

static void *frt_heap_allocate(size_t size) {
    size_t capacity;
    FrtBlock *block;

    if (size > sizeof(BOOT_HEAP.bytes)) {
        return NULL;
    }
    capacity = (size == 0 ? FRT_HEAP_ALIGNMENT : size + FRT_HEAP_ALIGNMENT - 1) &
               ~(FRT_HEAP_ALIGNMENT - 1);
    for (block = frt_first_block(); block != NULL; block = frt_next_block(block)) {
        if (block->state == FRT_BLOCK_USED) {
            continue;
        }
        if (block->state != FRT_BLOCK_FREE) {
            frt_fail(); /* a header was overwritten */
        }
        frt_merge_free_run(block);
        if (block->capacity >= capacity) {
            frt_split_block(block, capacity);
            block->requested = size;
            block->state = FRT_BLOCK_USED;
            return frt_block_bytes(block);
        }
    }
    return NULL;
}

/* The live block whose bytes start at `address`. Anything else is a
 * program error: a double free, or an address that was never allocated. */
static FrtBlock *frt_block_of(void *address) {
    FrtBlock *block;

    if ((unsigned char *)address < BOOT_HEAP.bytes + sizeof(FrtBlock) ||
        (unsigned char *)address >= frt_heap_end() || !BOOT_HEAP_READY) {
        frt_fail();
    }
    block = (FrtBlock *)(void *)((unsigned char *)address - sizeof(FrtBlock));
    if (block->state != FRT_BLOCK_USED) {
        frt_fail();
    }
    return block;
}

static void frt_heap_release(void *address) {
    FrtBlock *block;

    if (!address) {
        return;
    }
    block = frt_block_of(address);
    block->state = FRT_BLOCK_FREE;
    block->requested = 0;
    frt_merge_free_run(block);
}

static void *frt_heap_resize(void *address, size_t size) {
    FrtBlock *block;
    unsigned char *copy;
    size_t i;

    if (!address) {
        return frt_heap_allocate(size);
    }
    block = frt_block_of(address);
    if (size > block->capacity) {
        /* Grow in place when the blocks that follow are free. */
        size_t wanted = (size + FRT_HEAP_ALIGNMENT - 1) & ~(FRT_HEAP_ALIGNMENT - 1);
        FrtBlock *next = frt_next_block(block);

        if (next != NULL && next->state == FRT_BLOCK_FREE && wanted >= size) {
            frt_merge_free_run(next);
            if (block->capacity + sizeof(FrtBlock) + next->capacity >= wanted) {
                block->capacity += sizeof(FrtBlock) + next->capacity;
                frt_split_block(block, wanted);
            }
        }
    }
    if (size <= block->capacity) {
        block->requested = size;
        return address;
    }
    copy = frt_heap_allocate(size);
    if (!copy) {
        return NULL; /* the old block is left as it was */
    }
    for (i = 0; i < block->requested; i++) {
        copy[i] = ((unsigned char *)address)[i];
    }
    frt_heap_release(address);
    return copy;
}

/* True if the `size` bytes at `address` lie inside one live allocation. */
static int frt_heap_owns(uintptr_t address, size_t size) {
    FrtBlock *block;

    if (!BOOT_HEAP_READY) {
        return 0;
    }
    for (block = frt_first_block(); block != NULL; block = frt_next_block(block)) {
        uintptr_t start = (uintptr_t)frt_block_bytes(block);

        if (block->state == FRT_BLOCK_USED && address >= start &&
            address - start < block->requested) {
            return size <= block->requested - (size_t)(address - start);
        }
    }
    return 0;
}

static void frt_zero_bytes(unsigned char *bytes, size_t size) {
    size_t i;

    for (i = 0; i < size; i++) {
        bytes[i] = 0;
    }
}

/* Memory for the runtime's own objects (arrays and strings), zeroed.
 * Running out here cannot be reported to the program, so it stops. */
static void *frt_alloc_bytes(size_t size) {
    unsigned char *memory = frt_heap_allocate(size);

    if (!memory) {
        frt_fail();
    }
    frt_zero_bytes(memory, size);
    return memory;
}

static CalyndaRtWord frt_word_from_signed(long long value) {
    return (CalyndaRtWord)(int64_t)value;
}

static long long frt_signed_from_word(CalyndaRtWord value) {
    return (long long)(int64_t)value;
}

static const CalyndaRtObjectHeader *frt_as_object(CalyndaRtWord word) {
    const CalyndaRtObjectHeader *header = (const CalyndaRtObjectHeader *)(uintptr_t)word;

    if (!header || header->magic != CALYNDA_RT_OBJECT_MAGIC) {
        return NULL;
    }
    return header;
}

static const CalyndaRtArray *frt_require_array(CalyndaRtWord target) {
    const CalyndaRtObjectHeader *header = frt_as_object(target);

    if (!header || header->kind != CALYNDA_RT_OBJECT_ARRAY) {
        frt_fail();
    }
    return (const CalyndaRtArray *)(const void *)header;
}

static CalyndaRtArray *frt_require_mut_array(CalyndaRtWord target) {
    return (CalyndaRtArray *)(void *)frt_require_array(target);
}

static const CalyndaRtString *frt_require_string(CalyndaRtWord target) {
    const CalyndaRtObjectHeader *header = frt_as_object(target);

    if (!header || header->kind != CALYNDA_RT_OBJECT_STRING) {
        frt_fail();
    }
    return (const CalyndaRtString *)(const void *)header;
}

static char *frt_copy_bytes(const char *source, size_t length) {
    char *bytes = (char *)frt_alloc_bytes(length + 1);
    size_t i;

    for (i = 0; i < length; i++) {
        bytes[i] = source[i];
    }
    bytes[length] = '\0';
    return bytes;
}

static CalyndaRtWord *frt_copy_words(const CalyndaRtWord *source, size_t count) {
    CalyndaRtWord *copy;
    size_t i;

    if (count == 0) {
        return NULL;
    }

    copy = (CalyndaRtWord *)frt_alloc_bytes(count * sizeof(*copy));
    for (i = 0; i < count; i++) {
        copy[i] = source[i];
    }
    return copy;
}

static CalyndaRtWord frt_mmio_load_bytes(const volatile unsigned char *source,
                                         size_t size) {
    CalyndaRtWord result = 0;
    unsigned char *result_bytes = (unsigned char *)&result;
    size_t i;

    for (i = 0; i < size && i < sizeof(result); i++) {
        result_bytes[i] = source[i];
    }

    return result;
}

static void frt_mmio_store_bytes(volatile unsigned char *target,
                                 CalyndaRtWord value,
                                 size_t size) {
    const unsigned char *value_bytes = (const unsigned char *)&value;
    size_t i;

    for (i = 0; i < size && i < sizeof(value); i++) {
        target[i] = value_bytes[i];
    }
}

static CalyndaRtArray *frt_new_array(size_t count,
                                     const CalyndaRtWord *elements,
                                     uint64_t element_tag) {
    CalyndaRtArray *array = (CalyndaRtArray *)frt_alloc_bytes(sizeof(*array));

    array->header.magic = CALYNDA_RT_OBJECT_MAGIC;
    array->header.kind = CALYNDA_RT_OBJECT_ARRAY;
    array->count = count;
    array->elements = frt_copy_words(elements, count);
    array->element_tag = element_tag;
    return array;
}

static CalyndaRtString *frt_new_string(const char *bytes, size_t length) {
    CalyndaRtString *string = (CalyndaRtString *)frt_alloc_bytes(sizeof(*string));

    string->header.magic = CALYNDA_RT_OBJECT_MAGIC;
    string->header.kind = CALYNDA_RT_OBJECT_STRING;
    string->length = length;
    string->bytes = frt_copy_bytes(bytes, length);
    return string;
}

CalyndaRtWord __calynda_rt_string_equals(CalyndaRtWord left, CalyndaRtWord right) {
    const CalyndaRtString *left_string;
    const CalyndaRtString *right_string;
    size_t i;

    if (left == right) {
        return 1;
    }
    if (left == 0 || right == 0) {
        return 0;
    }
    left_string = frt_require_string(left);
    right_string = frt_require_string(right);
    if (left_string->length != right_string->length) {
        return 0;
    }
    for (i = 0; i < left_string->length; i++) {
        if (left_string->bytes[i] != right_string->bytes[i]) {
            return 0;
        }
    }
    return 1;
}

void __calynda_rt_division_by_zero(void) {
    frt_fail();
}

CalyndaRtWord __calynda_rt_member_load(CalyndaRtWord target, const char *member) {
    const CalyndaRtObjectHeader *header = frt_as_object(target);

    if (!header || !member || member[0] != 'l' || member[1] != 'e' || member[2] != 'n' ||
        member[3] != 'g' || member[4] != 't' || member[5] != 'h' || member[6] != '\0') {
        frt_fail();
    }

    if (header->kind == CALYNDA_RT_OBJECT_STRING) {
        return frt_word_from_signed((long long)((const CalyndaRtString *)(const void *)header)->length);
    }
    if (header->kind == CALYNDA_RT_OBJECT_ARRAY) {
        return frt_word_from_signed((long long)((const CalyndaRtArray *)(const void *)header)->count);
    }

    frt_fail();
}

CalyndaRtWord __calynda_rt_index_load(CalyndaRtWord target, CalyndaRtWord index) {
    const CalyndaRtObjectHeader *header = frt_as_object(target);
    long long signed_index = frt_signed_from_word(index);
    size_t offset;

    if (!header || signed_index < 0) {
        frt_fail();
    }

    offset = (size_t)signed_index;
    if (header->kind == CALYNDA_RT_OBJECT_STRING) {
        const CalyndaRtString *string = (const CalyndaRtString *)(const void *)header;

        if (offset >= string->length) {
            frt_fail();
        }
        return frt_word_from_signed((long long)(unsigned char)string->bytes[offset]);
    }

    if (header->kind == CALYNDA_RT_OBJECT_ARRAY) {
        const CalyndaRtArray *array = (const CalyndaRtArray *)(const void *)header;

        if (offset >= array->count) {
            frt_fail();
        }
        return array->elements[offset];
    }

    frt_fail();
}

CalyndaRtWord __calynda_rt_array_literal(size_t element_count,
                                         const CalyndaRtWord *elements,
                                         CalyndaRtWord element_type_tag) {
    return (CalyndaRtWord)(uintptr_t)frt_new_array(element_count, elements, element_type_tag);
}

CalyndaRtWord __calynda_rt_array_car(CalyndaRtWord target) {
    const CalyndaRtArray *array = frt_require_array(target);

    if (array->count == 0) {
        frt_fail();
    }
    return array->elements[0];
}

CalyndaRtWord __calynda_rt_array_cdr(CalyndaRtWord target) {
    const CalyndaRtArray *array = frt_require_array(target);

    if (array->count == 0) {
        frt_fail();
    }
    return (CalyndaRtWord)(uintptr_t)frt_new_array(array->count - 1,
                                                    array->count > 1 ? array->elements + 1 : NULL,
                                                    array->element_tag);
}

CalyndaRtWord __calynda_rt_string_cdr(CalyndaRtWord target) {
    const CalyndaRtString *string = frt_require_string(target);

    if (string->length == 0) {
        frt_fail();
    }
    return (CalyndaRtWord)(uintptr_t)frt_new_string(string->bytes + 1, string->length - 1);
}

void __calynda_rt_store_index(CalyndaRtWord target,
                              CalyndaRtWord index,
                              CalyndaRtWord value) {
    CalyndaRtArray *array = frt_require_mut_array(target);
    long long signed_index = frt_signed_from_word(index);
    size_t offset;

    if (signed_index < 0) {
        frt_fail();
    }

    offset = (size_t)signed_index;
    if (offset >= array->count) {
        frt_fail();
    }
    array->elements[offset] = value;
}

CalyndaRtWord __calynda_mmio_deref(CalyndaRtWord ptr) {
    return frt_mmio_load_bytes((const volatile unsigned char *)(uintptr_t)ptr,
                               sizeof(CalyndaRtWord));
}

CalyndaRtWord __calynda_mmio_deref_sized(CalyndaRtWord ptr, CalyndaRtWord size) {
    return frt_mmio_load_bytes((const volatile unsigned char *)(uintptr_t)ptr,
                               (size_t)size);
}

void __calynda_mmio_store(CalyndaRtWord ptr, CalyndaRtWord value) {
    frt_mmio_store_bytes((volatile unsigned char *)(uintptr_t)ptr,
                         value,
                         sizeof(CalyndaRtWord));
}

void __calynda_mmio_store_sized(CalyndaRtWord ptr,
                                CalyndaRtWord value,
                                CalyndaRtWord size) {
    frt_mmio_store_bytes((volatile unsigned char *)(uintptr_t)ptr,
                         value,
                         (size_t)size);
}

/*
 * Plain memory through ptr<T>: deref, store, offset and addr. Bytes are
 * copied one at a time (there is no libc here) in the target's byte order,
 * which is little-endian on all three targets.
 */
static CalyndaRtWord frt_load_bytes(const unsigned char *address, size_t size) {
    CalyndaRtWord value = 0;
    size_t i;

    for (i = 0; i < size && i < sizeof(value); i++) {
        value |= (CalyndaRtWord)address[i] << (8 * i);
    }
    return value;
}

static void frt_store_bytes(unsigned char *address, CalyndaRtWord value, size_t size) {
    size_t i;

    for (i = 0; i < size && i < sizeof(value); i++) {
        address[i] = (unsigned char)(value >> (8 * i));
    }
}

CalyndaRtWord __calynda_deref(CalyndaRtWord ptr) {
    return frt_load_bytes((const unsigned char *)(uintptr_t)ptr, sizeof(CalyndaRtWord));
}

CalyndaRtWord __calynda_deref_sized(CalyndaRtWord ptr, CalyndaRtWord size) {
    return frt_load_bytes((const unsigned char *)(uintptr_t)ptr, (size_t)size);
}

void __calynda_store(CalyndaRtWord ptr, CalyndaRtWord value) {
    frt_store_bytes((unsigned char *)(uintptr_t)ptr, value, sizeof(CalyndaRtWord));
}

void __calynda_store_sized(CalyndaRtWord ptr, CalyndaRtWord value, CalyndaRtWord size) {
    frt_store_bytes((unsigned char *)(uintptr_t)ptr, value, (size_t)size);
}

CalyndaRtWord __calynda_addr(CalyndaRtWord value) {
    return value;
}

CalyndaRtWord __calynda_offset(CalyndaRtWord ptr, CalyndaRtWord count) {
    return ptr + count * sizeof(CalyndaRtWord);
}

CalyndaRtWord __calynda_offset_stride(CalyndaRtWord ptr, CalyndaRtWord count,
                                      CalyndaRtWord stride) {
    return ptr + count * stride;
}

void __calynda_rt_fence(void) {
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
}

void __calynda_rt_cache_clean(CalyndaRtWord address) {
    uintptr_t raw_address = (uintptr_t)address;

#if defined(__aarch64__)
    __asm__ volatile("dc cvau, %0" : : "r"(raw_address) : "memory");
#else
    (void)raw_address;
#endif
}

void __calynda_rt_cache_final(void) {
#if defined(__aarch64__)
    __asm__ volatile("dsb ish\n\tisb" : : : "memory");
#elif defined(__riscv)
    __asm__ volatile("fence.i" : : : "memory");
#else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
}

/* ---- The heap, as the program sees it --------------------------------- */

/*
 * malloc, calloc, realloc and free inside a manual block. They are weak so
 * that an image linked with its own allocator uses that one instead. Like
 * their C namesakes, the allocating three answer 0 when the heap is full.
 */
__attribute__((weak)) void *malloc(size_t size) {
    return frt_heap_allocate(size);
}

__attribute__((weak)) void *calloc(size_t count, size_t size) {
    unsigned char *memory;

    if (size != 0 && count > (size_t)-1 / size) {
        return NULL;
    }
    memory = frt_heap_allocate(count * size);
    if (memory) {
        frt_zero_bytes(memory, count * size);
    }
    return memory;
}

__attribute__((weak)) void *realloc(void *address, size_t size) {
    return frt_heap_resize(address, size);
}

__attribute__((weak)) void free(void *address) {
    frt_heap_release(address);
}

/* stackalloc is scratch memory the compiler frees when the manual block
 * ends; it comes from the same heap. */
CalyndaRtWord __calynda_stackalloc(CalyndaRtWord size) {
    return (CalyndaRtWord)(uintptr_t)frt_heap_allocate((size_t)size);
}

/*
 * Checked memory: `manual checked` blocks and ptr<T, checked>. Every access
 * must fall inside a live allocation. There is no console to explain a
 * failure on, so a bad access, or a full heap, stops the image at a trap
 * instruction.
 */
static void *frt_checked(void *memory) {
    if (!memory) {
        frt_fail();
    }
    return memory;
}

static void frt_check_access(CalyndaRtWord ptr, size_t size) {
    if (!frt_heap_owns((uintptr_t)ptr, size)) {
        frt_fail();
    }
}

CalyndaRtWord __calynda_bc_malloc(CalyndaRtWord size) {
    return (CalyndaRtWord)(uintptr_t)frt_checked(frt_heap_allocate((size_t)size));
}

CalyndaRtWord __calynda_bc_calloc(CalyndaRtWord count, CalyndaRtWord size) {
    unsigned char *memory;

    if (size != 0 && count > (CalyndaRtWord)-1 / size) {
        frt_fail();
    }
    memory = frt_checked(frt_heap_allocate((size_t)(count * size)));
    frt_zero_bytes(memory, (size_t)(count * size));
    return (CalyndaRtWord)(uintptr_t)memory;
}

CalyndaRtWord __calynda_bc_realloc(CalyndaRtWord ptr, CalyndaRtWord new_size) {
    return (CalyndaRtWord)(uintptr_t)frt_checked(
        frt_heap_resize((void *)(uintptr_t)ptr, (size_t)new_size));
}

void __calynda_bc_free(CalyndaRtWord ptr) {
    frt_heap_release((void *)(uintptr_t)ptr);
}

CalyndaRtWord __calynda_bc_stackalloc(CalyndaRtWord size) {
    return __calynda_bc_malloc(size);
}

CalyndaRtWord __calynda_bc_deref(CalyndaRtWord ptr, CalyndaRtWord size) {
    frt_check_access(ptr, (size_t)size);
    return frt_load_bytes((const unsigned char *)(uintptr_t)ptr, (size_t)size);
}

void __calynda_bc_store(CalyndaRtWord ptr, CalyndaRtWord value, CalyndaRtWord size) {
    frt_check_access(ptr, (size_t)size);
    frt_store_bytes((unsigned char *)(uintptr_t)ptr, value, (size_t)size);
}

CalyndaRtWord __calynda_bc_offset(CalyndaRtWord ptr, CalyndaRtWord idx,
                                  CalyndaRtWord elem_size) {
    frt_check_access(ptr, 1);
    return ptr + idx * elem_size;
}

/*
 * A float32 is four bytes in memory and a double in a register. These
 * convert between the two for deref() and store() through ptr<float32>.
 * The bit patterns go through unions: there is no memcpy here.
 */
CalyndaRtWord __calynda_float32_from_bits(CalyndaRtWord bits) {
    union { uint32_t bits; float value; } single;
    union { double value; CalyndaRtWord word; } wide;

    single.bits = (uint32_t)bits;
    wide.value = (double)single.value;
    return wide.word;
}

CalyndaRtWord __calynda_float32_to_bits(CalyndaRtWord word) {
    union { double value; CalyndaRtWord word; } wide;
    union { uint32_t bits; float value; } single;

    wide.word = word;
    single.value = (float)wide.value;
    return (CalyndaRtWord)single.bits;
}
