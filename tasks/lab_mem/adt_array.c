#include "adt_array.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static long long ymd_to_days(int y, int m, int d) {
    if (m <= 2) {
        y -= 1;
        m += 12;
    }
    return 365LL * y + y / 4 - y / 100 + y / 400 + (153 * m - 457) / 5 + d - 306;
}

static long long compute_age_days(int d, int m, int y) {
    time_t now = time(NULL);
    struct tm *tm_now = gmtime(&now);
    if (!tm_now) {
        return 0;
    }
    long long today = ymd_to_days(tm_now->tm_year + 1900,
                                  tm_now->tm_mon + 1,
                                  tm_now->tm_mday);
    long long birth = ymd_to_days(y, m, d);
    return today - birth;
}

static int compare_desc_age(const person_record *a, const person_record *b) {
    if (a->age_days > b->age_days) return -1;
    if (a->age_days < b->age_days) return 1;
    if (a->id < b->id) return -1;
    if (a->id > b->id) return 1;
    return 0;
}

int adt_init(adt_array *arr, allocator_context alloc) {
    if (!arr || !alloc) {
        return -1;
    }
    arr->alloc = alloc;
    arr->buffer = NULL;
    arr->capacity = 0;
    arr->size = 0;
    return 0;
}

static int adt_reserve(adt_array *arr, size_t new_cap) {
    if (new_cap <= arr->capacity) {
        return 0;
    }
    allocator_block new_blk = NULL;
    if (allocator_malloc(arr->alloc, new_cap * sizeof(person_record), &new_blk) != 0) {
        return -1;
    }
    person_record *new_buf = (person_record *)new_blk;
    if (arr->buffer && arr->size > 0) {
        memcpy(new_buf, arr->buffer, arr->size * sizeof(person_record));
    }
    if (arr->buffer) {
        allocator_block old_blk = (allocator_block)arr->buffer;
        allocator_free(arr->alloc, &old_blk);
    }
    arr->buffer = new_buf;
    arr->capacity = new_cap;
    return 0;
}

int adt_add_from_format(adt_array *arr, const char *format_line) {
    if (!arr || !format_line) {
        return -1;
    }

    person_record rec;
    memset(&rec, 0, sizeof(rec));
    int d = 0, m = 0, y = 0;

    int parsed = sscanf(format_line, "%llu %10s %15s %2d.%2d.%4d",
                        &rec.id, rec.name, rec.surname, &d, &m, &y);
    if (parsed != 6) {
        return -1;
    }
    snprintf(rec.birthday, sizeof(rec.birthday), "%02d.%02d.%04d", d, m, y);
    rec.age_days = compute_age_days(d, m, y);

    if (arr->size == arr->capacity) {
        size_t next_cap = (arr->capacity == 0) ? 4 : arr->capacity * 2;
        if (adt_reserve(arr, next_cap) != 0) {
            return -1;
        }
    }

    size_t pos = arr->size;
    while (pos > 0 && compare_desc_age(&rec, &arr->buffer[pos - 1]) < 0) {
        arr->buffer[pos] = arr->buffer[pos - 1];
        pos--;
    }
    arr->buffer[pos] = rec;
    arr->size++;
    return 0;
}

int adt_remove_by_id(adt_array *arr, unsigned long long id) {
    if (!arr || arr->size == 0) {
        return 0;
    }
    size_t write_idx = 0;
    for (size_t i = 0; i < arr->size; i++) {
        if (arr->buffer[i].id != id) {
            arr->buffer[write_idx++] = arr->buffer[i];
        }
    }
    arr->size = write_idx;
    return 0;
}

void adt_print(const adt_array *arr) {
    printf("=== ADT (size=%zu, cap=%zu) ===\n", arr->size, arr->capacity);
    for (size_t i = 0; i < arr->size; i++) {
        const person_record *r = &arr->buffer[i];
        printf("[%zu] id=%llu | %s %s | born=%s | age_days=%lld\n",
               i, r->id, r->name, r->surname, r->birthday, r->age_days);
    }
}

void adt_free(adt_array *arr) {
    if (!arr) {
        return;
    }
    if (arr->buffer) {
        allocator_block blk = (allocator_block)arr->buffer;
        allocator_free(arr->alloc, &blk);
        arr->buffer = NULL;
    }
    arr->capacity = 0;
    arr->size = 0;
}
