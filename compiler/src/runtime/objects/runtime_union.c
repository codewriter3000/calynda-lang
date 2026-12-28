#include "runtime_internal.h"

static const CalyndaRtTypeDescriptor *rt_copy_hetero_array_descriptor(
    const CalyndaRtTypeDescriptor *type_desc,
    size_t element_count) {
    CalyndaRtTypeDescriptor *copied_desc;
    CalyndaRtTypeTag *stored_generic_tags = NULL;
    CalyndaRtTypeTag *stored_tags = NULL;

    if (!type_desc || type_desc->variant_count != element_count) {
        return NULL;
    }
    copied_desc = calloc(1, sizeof(*copied_desc));
    if (!copied_desc) {
        return NULL;
    }
    *copied_desc = *type_desc;
    if (type_desc->generic_param_count > 0) {
        stored_generic_tags = calloc(type_desc->generic_param_count, sizeof(*stored_generic_tags));
        if (!stored_generic_tags || !type_desc->generic_param_tags) {
            free(stored_generic_tags);
            free(copied_desc);
            return NULL;
        }
        memcpy(stored_generic_tags,
               type_desc->generic_param_tags,
               type_desc->generic_param_count * sizeof(*stored_generic_tags));
        copied_desc->generic_param_tags = stored_generic_tags;
    }
    if (element_count > 0) {
        stored_tags = calloc(element_count, sizeof(*stored_tags));
        if (!stored_tags) {
            free(stored_generic_tags);
            free(copied_desc);
            return NULL;
        }
        if (!type_desc->variant_payload_tags) {
            free(stored_generic_tags);
            free(stored_tags);
            free(copied_desc);
            return NULL;
        }
        memcpy(stored_tags,
               type_desc->variant_payload_tags,
               element_count * sizeof(*stored_tags));
        copied_desc->variant_payload_tags = stored_tags;
    }
    return copied_desc;
}

static void rt_free_hetero_array_descriptor(const CalyndaRtTypeDescriptor *type_desc) {
    if (!type_desc) {
        return;
    }
    free((CalyndaRtTypeTag *)type_desc->generic_param_tags);
    free((CalyndaRtTypeTag *)type_desc->variant_payload_tags);
    free((CalyndaRtTypeDescriptor *)type_desc);
}

CalyndaRtWord __calynda_rt_union_new(const CalyndaRtTypeDescriptor *type_desc,
                                     uint32_t variant_tag,
                                     CalyndaRtWord payload) {
    CalyndaRtUnion *union_object;

    union_object = rt_alloc_managed(sizeof(*union_object));
    union_object->header.magic = CALYNDA_RT_OBJECT_MAGIC;
    union_object->header.kind = CALYNDA_RT_OBJECT_UNION;
    union_object->type_desc = type_desc;
    union_object->tag = variant_tag;
    union_object->payload = payload;

    return rt_make_object_word(union_object);
}

uint32_t __calynda_rt_union_get_tag(CalyndaRtWord value) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(value);

    if (!header || header->kind != CALYNDA_RT_OBJECT_UNION) {
        fprintf(stderr, "runtime: attempted tag access on non-union value\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
    }

    return ((const CalyndaRtUnion *)(const void *)header)->tag;
}

CalyndaRtWord __calynda_rt_union_get_payload(CalyndaRtWord value) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(value);

    if (!header || header->kind != CALYNDA_RT_OBJECT_UNION) {
        fprintf(stderr, "runtime: attempted payload access on non-union value\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
    }

    return ((const CalyndaRtUnion *)(const void *)header)->payload;
}

bool __calynda_rt_union_check_tag(CalyndaRtWord value, uint32_t expected_tag) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(value);

    if (!header || header->kind != CALYNDA_RT_OBJECT_UNION) {
        return false;
    }

    return ((const CalyndaRtUnion *)(const void *)header)->tag == expected_tag;
}

CalyndaRtWord __calynda_rt_hetero_array_new(const CalyndaRtTypeDescriptor *type_desc,
                                            size_t element_count,
                                            const CalyndaRtWord *elements) {
    CalyndaRtHeteroArray *array_object;

    array_object = rt_alloc_managed(sizeof(*array_object));
    array_object->header.magic = CALYNDA_RT_OBJECT_MAGIC;
    array_object->header.kind = CALYNDA_RT_OBJECT_HETERO_ARRAY;
    array_object->type_desc = rt_copy_hetero_array_descriptor(type_desc, element_count);
    if (!array_object->type_desc) {
        fprintf(stderr, "runtime: out of memory while creating hetero array metadata\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_OOM);
    }
    array_object->count = element_count;
    if (element_count > 0) {
        array_object->elements = calloc(element_count, sizeof(*array_object->elements));
        if (!array_object->elements) {
            rt_free_hetero_array_descriptor(array_object->type_desc);
            fprintf(stderr, "runtime: out of memory while creating hetero array elements\n");
            rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_OOM);
        }
        if (elements) {
            memcpy(array_object->elements, elements, element_count * sizeof(*elements));
        }
    }

    return rt_make_object_word(array_object);
}

CalyndaRtTypeTag __calynda_rt_hetero_array_get_tag(CalyndaRtWord target, CalyndaRtWord index) {    const CalyndaRtObjectHeader *header = calynda_rt_as_object(target);
    const CalyndaRtHeteroArray *arr;
    size_t offset;

    if (!header || header->kind != CALYNDA_RT_OBJECT_HETERO_ARRAY) {
        fprintf(stderr, "runtime: attempted hetero-array tag access on non-hetero-array value\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
    }

    arr = (const CalyndaRtHeteroArray *)(const void *)header;
    offset = (size_t)(int64_t)index;
    if (offset >= arr->count) {
        fprintf(stderr, "runtime: hetero-array tag index out of bounds (%zu)\n", offset);
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
    }

    if (!arr->type_desc || !arr->type_desc->variant_payload_tags ||
        offset >= arr->type_desc->variant_count) {
        fprintf(stderr, "runtime: hetero-array metadata was missing for tag lookup\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
    }

    return arr->type_desc->variant_payload_tags[offset];
}

static CalyndaRtTypeTag rt_tag_of_word(CalyndaRtWord word) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(word);

    if (!header) {
        return CALYNDA_RT_TYPE_INT64;
    }
    switch (header->kind) {
    case CALYNDA_RT_OBJECT_STRING:       return CALYNDA_RT_TYPE_STRING;
    case CALYNDA_RT_OBJECT_ARRAY:        return CALYNDA_RT_TYPE_ARRAY;
    case CALYNDA_RT_OBJECT_CLOSURE:      return CALYNDA_RT_TYPE_CLOSURE;
    case CALYNDA_RT_OBJECT_HETERO_ARRAY: return CALYNDA_RT_TYPE_HETERO_ARRAY;
    case CALYNDA_RT_OBJECT_UNION:        return CALYNDA_RT_TYPE_UNION;
    case CALYNDA_RT_OBJECT_BOX:
        return (CalyndaRtTypeTag)((const CalyndaRtBox *)(const void *)header)->type_tag;
    default:                             return CALYNDA_RT_TYPE_EXTERNAL;
    }
}

CalyndaRtWord __calynda_rt_hetero_array_append(CalyndaRtWord arr_word, CalyndaRtWord element) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(arr_word);
    const CalyndaRtHeteroArray *old_arr;
    CalyndaRtTypeDescriptor new_desc;
    CalyndaRtTypeTag new_gtag;
    CalyndaRtTypeTag *new_vtags;
    CalyndaRtWord *new_elems;
    size_t n;
    CalyndaRtWord result;

    if (!header || header->kind != CALYNDA_RT_OBJECT_HETERO_ARRAY) {
        fprintf(stderr, "runtime: __calynda_rt_hetero_array_append expects a hetero array\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
    }

    old_arr = (const CalyndaRtHeteroArray *)(const void *)header;
    n = old_arr->count;

    new_elems = calloc(n + 1, sizeof(*new_elems));
    if (!new_elems) {
        fprintf(stderr, "runtime: out of memory in hetero_array_append\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_OOM);
    }
    if (n > 0 && old_arr->elements) {
        memcpy(new_elems, old_arr->elements, n * sizeof(*new_elems));
    }
    /* A boxed element stores what it holds, under the type it carries. */
    CalyndaRtTypeTag element_tag;

    if (!rt_unbox(element, &element, &element_tag)) {
        element_tag = rt_tag_of_word(element);
    }
    new_elems[n] = element;

    new_vtags = calloc(n + 1, sizeof(*new_vtags));
    if (!new_vtags) {
        free(new_elems);
        fprintf(stderr, "runtime: out of memory in hetero_array_append\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_OOM);
    }
    if (n > 0 && old_arr->type_desc && old_arr->type_desc->variant_payload_tags) {
        memcpy(new_vtags, old_arr->type_desc->variant_payload_tags, n * sizeof(*new_vtags));
    }
    new_vtags[n] = element_tag;

    new_gtag = CALYNDA_RT_TYPE_RAW_WORD;
    memset(&new_desc, 0, sizeof(new_desc));
    new_desc.name = old_arr->type_desc ? old_arr->type_desc->name : "arr";
    new_desc.generic_param_count = 1;
    new_desc.generic_param_tags = &new_gtag;
    new_desc.variant_count = n + 1;
    new_desc.variant_payload_tags = new_vtags;

    result = __calynda_rt_hetero_array_new(&new_desc, n + 1, new_elems);
    free(new_elems);
    free(new_vtags);
    return result;
}

CalyndaRtWord __calynda_rt_hetero_array_cdr(CalyndaRtWord arr_word) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(arr_word);
    const CalyndaRtHeteroArray *old_arr;
    CalyndaRtTypeDescriptor new_desc;
    CalyndaRtTypeTag new_gtag;
    CalyndaRtTypeTag *new_vtags;
    CalyndaRtWord *new_elems;
    size_t n;
    CalyndaRtWord result;

    if (!header || header->kind != CALYNDA_RT_OBJECT_HETERO_ARRAY) {
        fprintf(stderr, "runtime: __calynda_rt_hetero_array_cdr expects a hetero array\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
    }

    old_arr = (const CalyndaRtHeteroArray *)(const void *)header;
    n = old_arr->count;

    if (n == 0) {
        fprintf(stderr, "runtime: cdr() called on an empty hetero array\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
    }

    if (n == 1) {
        /* Return an empty hetero array */
        memset(&new_desc, 0, sizeof(new_desc));
        new_desc.name = old_arr->type_desc ? old_arr->type_desc->name : "arr";
        return __calynda_rt_hetero_array_new(&new_desc, 0, NULL);
    }

    new_elems = calloc(n - 1, sizeof(*new_elems));
    if (!new_elems) {
        fprintf(stderr, "runtime: out of memory in hetero_array_cdr\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_OOM);
    }
    if (old_arr->elements) {
        memcpy(new_elems, old_arr->elements + 1, (n - 1) * sizeof(*new_elems));
    }

    new_vtags = calloc(n - 1, sizeof(*new_vtags));
    if (!new_vtags) {
        free(new_elems);
        fprintf(stderr, "runtime: out of memory in hetero_array_cdr\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_OOM);
    }
    if (old_arr->type_desc && old_arr->type_desc->variant_payload_tags) {
        memcpy(new_vtags, old_arr->type_desc->variant_payload_tags + 1,
               (n - 1) * sizeof(*new_vtags));
    }

    new_gtag = CALYNDA_RT_TYPE_RAW_WORD;
    memset(&new_desc, 0, sizeof(new_desc));
    new_desc.name = old_arr->type_desc ? old_arr->type_desc->name : "arr";
    new_desc.generic_param_count = 1;
    new_desc.generic_param_tags = &new_gtag;
    new_desc.variant_count = n - 1;
    new_desc.variant_payload_tags = new_vtags;

    result = __calynda_rt_hetero_array_new(&new_desc, n - 1, new_elems);
    free(new_elems);
    free(new_vtags);
    return result;
}CalyndaRtWord __calynda_rt_hetero_array_prepend(CalyndaRtWord element, CalyndaRtWord arr_word) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(arr_word);
    const CalyndaRtHeteroArray *old_arr;
    CalyndaRtTypeDescriptor new_desc;
    CalyndaRtTypeTag new_gtag;
    CalyndaRtTypeTag *new_vtags;
    CalyndaRtWord *new_elems;
    size_t n;
    CalyndaRtWord result;

    if (!header || header->kind != CALYNDA_RT_OBJECT_HETERO_ARRAY) {
        fprintf(stderr, "runtime: __calynda_rt_hetero_array_prepend expects a hetero array\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_ERROR);
    }

    old_arr = (const CalyndaRtHeteroArray *)(const void *)header;
    n = old_arr->count;

    new_elems = calloc(n + 1, sizeof(*new_elems));
    if (!new_elems) {
        fprintf(stderr, "runtime: out of memory in hetero_array_prepend\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_OOM);
    }
    /* A boxed element stores what it holds, under the type it carries. */
    CalyndaRtTypeTag element_tag;

    if (!rt_unbox(element, &element, &element_tag)) {
        element_tag = rt_tag_of_word(element);
    }
    new_elems[0] = element;
    if (n > 0 && old_arr->elements) {
        memcpy(new_elems + 1, old_arr->elements, n * sizeof(*new_elems));
    }

    new_vtags = calloc(n + 1, sizeof(*new_vtags));
    if (!new_vtags) {
        free(new_elems);
        fprintf(stderr, "runtime: out of memory in hetero_array_prepend\n");
        rt_fatal_now(CALYNDA_RT_EXIT_RUNTIME_OOM);
    }
    new_vtags[0] = element_tag;
    if (n > 0 && old_arr->type_desc && old_arr->type_desc->variant_payload_tags) {
        memcpy(new_vtags + 1, old_arr->type_desc->variant_payload_tags, n * sizeof(*new_vtags));
    }

    new_gtag = CALYNDA_RT_TYPE_RAW_WORD;
    memset(&new_desc, 0, sizeof(new_desc));
    new_desc.name = old_arr->type_desc ? old_arr->type_desc->name : "arr";
    new_desc.generic_param_count = 1;
    new_desc.generic_param_tags = &new_gtag;
    new_desc.variant_count = n + 1;
    new_desc.variant_payload_tags = new_vtags;

    result = __calynda_rt_hetero_array_new(&new_desc, n + 1, new_elems);
    free(new_elems);
    free(new_vtags);
    return result;
}

/* ---- Boxed scalars ------------------------------------------------------ */

CalyndaRtWord rt_box_scalar(CalyndaRtWord payload, CalyndaRtTypeTag tag) {
    CalyndaRtBox *box = rt_alloc_managed(sizeof(*box));

    box->header.magic = CALYNDA_RT_OBJECT_MAGIC;
    box->header.kind = CALYNDA_RT_OBJECT_BOX;
    box->type_tag = (uint64_t)tag;
    box->payload = payload;
    return rt_make_object_word(box);
}

bool rt_unbox(CalyndaRtWord word, CalyndaRtWord *payload_out, CalyndaRtTypeTag *tag_out) {
    const CalyndaRtObjectHeader *header = calynda_rt_as_object(word);
    const CalyndaRtBox *box;

    if (!header || header->kind != CALYNDA_RT_OBJECT_BOX) {
        return false;
    }
    box = (const CalyndaRtBox *)(const void *)header;
    if (payload_out) {
        *payload_out = box->payload;
    }
    if (tag_out) {
        *tag_out = (CalyndaRtTypeTag)box->type_tag;
    }
    return true;
}

void rt_dynamic_type_text(CalyndaRtWord value, char *buffer, size_t buffer_size) {
    const CalyndaRtObjectHeader *header;
    const char *name = "external";

    if (value == 0) {
        snprintf(buffer, buffer_size, "null");
        return;
    }
    header = calynda_rt_as_object(value);
    if (!header) {
        /* Not a dynamic value at all: a bare number reached an untyped slot. */
        snprintf(buffer, buffer_size, "int64");
        return;
    }
    switch ((CalyndaRtObjectKind)header->kind) {
    case CALYNDA_RT_OBJECT_BOX:
        name = calynda_type_tag_name(
            (CalyndaRtTypeTag)((const CalyndaRtBox *)(const void *)header)->type_tag);
        break;
    case CALYNDA_RT_OBJECT_STRING:
        name = "string";
        break;
    case CALYNDA_RT_OBJECT_ARRAY:
        snprintf(buffer, buffer_size, "%s[]",
                 calynda_type_tag_name(
                     (CalyndaRtTypeTag)((const CalyndaRtArray *)(const void *)header)->element_tag));
        return;
    case CALYNDA_RT_OBJECT_HETERO_ARRAY:
        name = "arr<?>";
        break;
    case CALYNDA_RT_OBJECT_UNION: {
        const CalyndaRtUnion *u = (const CalyndaRtUnion *)(const void *)header;

        name = (u->type_desc && u->type_desc->name) ? u->type_desc->name : "union";
        break;
    }
    case CALYNDA_RT_OBJECT_CLOSURE:
    case CALYNDA_RT_OBJECT_EXTERN_CALLABLE:
        name = "function";
        break;
    case CALYNDA_RT_OBJECT_PACKAGE:
        name = "package";
        break;
    case CALYNDA_RT_OBJECT_THREAD:
        name = "Thread";
        break;
    case CALYNDA_RT_OBJECT_MUTEX:
        name = "Mutex";
        break;
    case CALYNDA_RT_OBJECT_FUTURE:
        name = "Future";
        break;
    case CALYNDA_RT_OBJECT_ATOMIC:
        name = "Atomic";
        break;
    }
    snprintf(buffer, buffer_size, "%s", name);
}
