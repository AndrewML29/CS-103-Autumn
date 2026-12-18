#include "adt_array.h"
#include "allocator.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static allocator_fit_mode parse_fit_mode(const char *s) {
    if (strcmp(s, "best") == 0 || strcmp(s, "BEST") == 0) {
        return ALLOCATOR_FIT_MODE_BEST;
    }
    if (strcmp(s, "worst") == 0 || strcmp(s, "WORST") == 0) {
        return ALLOCATOR_FIT_MODE_WORST;
    }
    return ALLOCATOR_FIT_MODE_FIRST;
}

static void dump_cb(allocator_context const custom_manager,
                    void const *block_local_address_shift,
                    size_t block_size,
                    allocator_block_state block_state) {
    (void)custom_manager;
    if (block_state == ALLOCATOR_BLOCK_STATE_OCCUPIED) {
        printf("[0x%zx|%zu]\n", (size_t)block_local_address_shift, block_size);
    }
}

static int is_prime(int n) {
    if (n < 2) return 0;
    for (int d = 2; d * d <= n; d++) {
        if (n % d == 0) return 0;
    }
    return 1;
}

static void trim_newline(char *s) {
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r')) {
        s[--len] = '\0';
    }
}

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "Usage: %s <space_bytes> <first|best|worst> <commands_file>\n", argv[0]);
        return 1;
    }

    size_t space_size = (size_t)strtoull(argv[1], NULL, 10);
    allocator_fit_mode mode = parse_fit_mode(argv[2]);
    const char *cmd_path = argv[3];

    allocator_context mgr = NULL;
    if (allocator_init(NULL, &mgr, NULL, NULL, space_size, mode) != 0) {
        fprintf(stderr, "allocator_init failed\n");
        return 1;
    }

    const char *msg = "It works!";
    size_t msg_len = strlen(msg) + 1;
    allocator_block str_blk = NULL;
    if (allocator_malloc(mgr, msg_len, &str_blk) != 0) {
        fprintf(stderr, "malloc for string failed\n");
        allocator_deinit(&mgr);
        return 1;
    }
    memcpy(str_blk, msg, msg_len);

    allocator_block primes_blk = NULL;
    if (allocator_malloc(mgr, sizeof(int) * 25, &primes_blk) != 0) {
        fprintf(stderr, "malloc for primes failed\n");
        allocator_free(mgr, &str_blk);
        allocator_deinit(&mgr);
        return 1;
    }
    int *primes = (int *)primes_blk;
    int found = 0;
    for (int candidate = 2; found < 25; candidate++) {
        if (is_prime(candidate)) {
            primes[found++] = candidate;
        }
    }

    adt_array adt;
    adt_init(&adt, mgr);

    FILE *fp = fopen(cmd_path, "r");
    if (!fp) {
        perror("fopen");
    } else {
        char line[512];
        while (fgets(line, sizeof(line), fp)) {
            trim_newline(line);
            if (strncmp(line, "add ", 4) == 0) {
                adt_add_from_format(&adt, line + 4);
            } else if (strncmp(line, "remove ", 7) == 0) {
                unsigned long long id = strtoull(line + 7, NULL, 10);
                adt_remove_by_id(&adt, id);
            }
        }
        fclose(fp);
    }

    printf("String: %s\n", (char *)str_blk);
    printf("Primes[0..4]: %d, %d, %d, %d, %d\n",
           primes[0], primes[1], primes[2], primes[3], primes[4]);
    adt_print(&adt);

    printf("=== Allocator dump ===\n");
    allocator_dump(mgr, dump_cb);

    adt_free(&adt);
    allocator_free(mgr, &str_blk);
    allocator_free(mgr, &primes_blk);

    if (allocator_deinit(&mgr) != 0) {
        fprintf(stderr, "allocator_deinit failed\n");
        return 1;
    }
    return 0;
}
