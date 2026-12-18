#ifndef ADT_ARRAY_H
#define ADT_ARRAY_H

#include "allocator.h"
#include <stddef.h>

typedef struct person_record {
    unsigned long long id;
    char name[11];
    char surname[16];
    char birthday[11];
    long long age_days;
} person_record;

typedef struct adt_array {
    allocator_context alloc;
    person_record *buffer;
    size_t capacity;
    size_t size;
} adt_array;

int adt_init(adt_array *arr, allocator_context alloc);
int adt_add_from_format(adt_array *arr, const char *format_line);
int adt_remove_by_id(adt_array *arr, unsigned long long id);
void adt_print(const adt_array *arr);
void adt_free(adt_array *arr);

#endif
