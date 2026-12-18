#include "allocator.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define BUDDY_MIN_ORDER 5U
#define BUDDY_MAX_ORDER 24U
#define BUDDY_MAGIC 0x42554432U

typedef enum node_state {
    NODE_FREE = 0,
    NODE_SPLIT = 1,
    NODE_OCCUPIED = 2
} node_state;

typedef struct buddy_header {
    uint32_t magic;
    allocator_context parent_context;
    deallocate_implementation deallocate;
    allocator_fit_mode fit_mode;

    size_t requested_space_size;
    size_t arena_size;
    unsigned int max_order;
    size_t tree_nodes;

    unsigned char *arena;
    unsigned char *tree;
    size_t *user_sizes;
    size_t total_alloc_bytes;
} buddy_header;

static unsigned int ceil_log2_size(size_t n) {
    unsigned int order = 0;
    size_t v = 1;
    while (v < n && order < BUDDY_MAX_ORDER) {
        v <<= 1;
        order++;
    }
    return order;
}

static size_t align_up_size(size_t n, size_t align) {
    return (n + align - 1) & ~(align - 1);
}

static size_t block_total_size(unsigned int order) {
    return (size_t)1U << order;
}

static size_t node_offset(const buddy_header *h, size_t node_idx, unsigned int order) {
    size_t level_start_idx = ((size_t)1U << (h->max_order - order)) - 1;
    size_t pos_in_level = node_idx - level_start_idx;
    return pos_in_level * block_total_size(order);
}

static void find_best_node(const buddy_header *h,
                           size_t node_idx,
                           unsigned int order,
                           unsigned int target_order,
                           size_t *best_idx,
                           unsigned int *best_order,
                           int *found) {
    if (order < target_order) {
        return;
    }

    unsigned char st = h->tree[node_idx];
    if (st == NODE_OCCUPIED) {
        return;
    }

    if (st == NODE_SPLIT) {
        size_t left = node_idx * 2 + 1;
        size_t right = node_idx * 2 + 2;
        find_best_node(h, left, order - 1, target_order, best_idx, best_order, found);
        find_best_node(h, right, order - 1, target_order, best_idx, best_order, found);
        return;
    }

    int take = 0;
    if (!(*found)) {
        take = 1;
    } else if (h->fit_mode == ALLOCATOR_FIT_MODE_FIRST) {
        take = 0;
    } else if (h->fit_mode == ALLOCATOR_FIT_MODE_BEST) {
        take = (order < *best_order);
    } else if (h->fit_mode == ALLOCATOR_FIT_MODE_WORST) {
        take = (order > *best_order);
    }

    if (take) {
        *found = 1;
        *best_idx = node_idx;
        *best_order = order;
    }
}

static size_t split_node_to_order(buddy_header *h,
                                  size_t node_idx,
                                  unsigned int current_order,
                                  unsigned int target_order) {
    while (current_order > target_order) {
        h->tree[node_idx] = NODE_SPLIT;
        size_t left = node_idx * 2 + 1;
        size_t right = node_idx * 2 + 2;
        h->tree[left] = NODE_FREE;
        h->tree[right] = NODE_FREE;
        node_idx = left;
        current_order--;
    }
    return node_idx;
}

static void coalesce_ancestors(buddy_header *h, size_t node_idx) {
    while (node_idx > 0) {
        size_t parent = (node_idx - 1) / 2;
        size_t left = parent * 2 + 1;
        size_t right = parent * 2 + 2;
        if (h->tree[left] == NODE_FREE && h->tree[right] == NODE_FREE) {
            h->tree[parent] = NODE_FREE;
            node_idx = parent;
        } else {
            break;
        }
    }
}

static int find_node_by_offset(const buddy_header *h,
                               size_t node_idx,
                               unsigned int order,
                               size_t target_offset,
                               size_t *out_idx,
                               unsigned int *out_order) {
    size_t off = node_offset(h, node_idx, order);
    size_t sz = block_total_size(order);
    if (target_offset < off || target_offset >= off + sz) {
        return 0;
    }

    unsigned char st = h->tree[node_idx];
    if (st == NODE_OCCUPIED && off == target_offset) {
        *out_idx = node_idx;
        *out_order = order;
        return 1;
    }
    if (st == NODE_SPLIT && order > 0) {
        if (find_node_by_offset(h, node_idx * 2 + 1, order - 1, target_offset, out_idx, out_order)) {
            return 1;
        }
        if (find_node_by_offset(h, node_idx * 2 + 2, order - 1, target_offset, out_idx, out_order)) {
            return 1;
        }
    }
    return 0;
}

int allocator_init(allocator_context init_context,
                   allocator_context *to_init,
                   allocate_implementation allocate,
                   deallocate_implementation deallocate,
                   size_t available_space_size,
                   allocator_fit_mode initial_fit_mode) {
    if (!to_init || available_space_size == 0) {
        return -1;
    }

    size_t min_need = align_up_size(available_space_size, (size_t)1U << BUDDY_MIN_ORDER);
    unsigned int max_order = ceil_log2_size(min_need);
    if (max_order < BUDDY_MIN_ORDER) {
        max_order = BUDDY_MIN_ORDER;
    }
    if (max_order > BUDDY_MAX_ORDER) {
        return -1;
    }

    size_t arena_size = block_total_size(max_order);
    size_t tree_nodes = ((size_t)1U << (max_order - BUDDY_MIN_ORDER + 1)) - 1;

    size_t header_sz = align_up_size(sizeof(buddy_header), 64);
    size_t tree_sz = align_up_size(tree_nodes * sizeof(unsigned char), 64);
    size_t sizes_sz = align_up_size(tree_nodes * sizeof(size_t), 64);
    size_t total_size = header_sz + tree_sz + sizes_sz + arena_size;

    unsigned char *raw = NULL;
    if (init_context == NULL) {
        raw = (unsigned char *)malloc(total_size);
    } else {
        if (!allocate) {
            return -1;
        }
        raw = (unsigned char *)allocate(init_context, total_size);
    }
    if (!raw) {
        return -1;
    }

    memset(raw, 0, total_size);

    buddy_header *h = (buddy_header *)raw;
    h->magic = BUDDY_MAGIC;
    h->parent_context = init_context;
    h->deallocate = deallocate;
    h->fit_mode = initial_fit_mode;
    h->requested_space_size = available_space_size;
    h->arena_size = arena_size;
    h->max_order = max_order;
    h->tree_nodes = tree_nodes;
    h->tree = raw + header_sz;
    h->user_sizes = (size_t *)(raw + header_sz + tree_sz);
    h->arena = raw + header_sz + tree_sz + sizes_sz;
    h->total_alloc_bytes = total_size;

    h->tree[0] = NODE_FREE;

    *to_init = (allocator_context)h;
    return 0;
}

int allocator_deinit(allocator_context *to_deinit) {
    if (!to_deinit || !(*to_deinit)) {
        return -1;
    }
    buddy_header *h = (buddy_header *)(*to_deinit);
    if (h->magic != BUDDY_MAGIC) {
        return -1;
    }

    allocator_context parent = h->parent_context;
    deallocate_implementation dealloc_fn = h->deallocate;
    h->magic = 0;

    if (parent == NULL) {
        free(h);
    } else if (dealloc_fn) {
        dealloc_fn(parent, h);
    } else {
        return -1;
    }

    *to_deinit = NULL;
    return 0;
}

int allocator_malloc(allocator_context context,
                     size_t block_size,
                     allocator_block *result_target) {
    if (!context || !result_target || block_size == 0) {
        return -1;
    }
    buddy_header *h = (buddy_header *)context;
    if (h->magic != BUDDY_MAGIC) {
        return -1;
    }

    unsigned int target_order = ceil_log2_size(block_size);
    if (target_order < BUDDY_MIN_ORDER) {
        target_order = BUDDY_MIN_ORDER;
    }
    if (target_order > h->max_order) {
        return -1;
    }

    int found = 0;
    size_t best_idx = 0;
    unsigned int best_order = 0;

    find_best_node(h, 0, h->max_order, target_order, &best_idx, &best_order, &found);
    if (!found) {
        return -1;
    }

    size_t leaf_idx = split_node_to_order(h, best_idx, best_order, target_order);
    h->tree[leaf_idx] = NODE_OCCUPIED;
    h->user_sizes[leaf_idx] = block_size;

    size_t off = node_offset(h, leaf_idx, target_order);
    *result_target = (allocator_block)(h->arena + off);
    return 0;
}

int allocator_free(allocator_context context,
                   allocator_block *to_deallocate) {
    if (!context || !to_deallocate || !(*to_deallocate)) {
        return -1;
    }
    buddy_header *h = (buddy_header *)context;
    if (h->magic != BUDDY_MAGIC) {
        return -1;
    }

    unsigned char *ptr = (unsigned char *)(*to_deallocate);
    if (ptr < h->arena || ptr >= h->arena + h->arena_size) {
        return -1;
    }

    size_t off = (size_t)(ptr - h->arena);
    size_t node_idx = 0;
    unsigned int order = 0;
    if (!find_node_by_offset(h, 0, h->max_order, off, &node_idx, &order)) {
        return -1;
    }

    h->tree[node_idx] = NODE_FREE;
    h->user_sizes[node_idx] = 0;
    coalesce_ancestors(h, node_idx);

    *to_deallocate = NULL;
    return 0;
}

static void dump_node(allocator_context ctx,
                      const buddy_header *h,
                      size_t node_idx,
                      unsigned int order,
                      void (*cb)(allocator_context const,
                                 void const *,
                                 size_t,
                                 allocator_block_state)) {
    unsigned char st = h->tree[node_idx];
    if (st == NODE_SPLIT && order > BUDDY_MIN_ORDER) {
        dump_node(ctx, h, node_idx * 2 + 1, order - 1, cb);
        dump_node(ctx, h, node_idx * 2 + 2, order - 1, cb);
        return;
    }
    if (st == NODE_OCCUPIED) {
        size_t off = node_offset(h, node_idx, order);
        size_t sz = h->user_sizes[node_idx] ? h->user_sizes[node_idx] : block_total_size(order);
        cb(ctx, (void const *)(uintptr_t)off, sz, ALLOCATOR_BLOCK_STATE_OCCUPIED);
    }
}

int allocator_dump(allocator_context const custom_manager,
                   void (*block_dump_callback)(
                       allocator_context const custom_manager,
                       void const *block_local_address_shift,
                       size_t block_size,
                       allocator_block_state block_state)) {
    if (!custom_manager || !block_dump_callback) {
        return -1;
    }
    const buddy_header *h = (const buddy_header *)custom_manager;
    if (h->magic != BUDDY_MAGIC) {
        return -1;
    }

    size_t ancillary_sz = (size_t)(h->arena - (const unsigned char *)h);
    block_dump_callback(custom_manager, (void const *)(uintptr_t)0,
                        ancillary_sz, ALLOCATOR_BLOCK_STATE_ANCILLARY);

    dump_node(custom_manager, h, 0, h->max_order, block_dump_callback);
    return 0;
}

int allocator_set_fit_mode(allocator_context target,
                           allocator_fit_mode to_set) {
    if (!target) {
        return -1;
    }
    buddy_header *h = (buddy_header *)target;
    if (h->magic != BUDDY_MAGIC) {
        return -1;
    }
    h->fit_mode = to_set;
    return 0;
}
