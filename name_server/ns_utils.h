// File: docs++/name_server/ns_utils.h
//############## LLM Generated Code #######
#ifndef NS_UTILS_H
#define NS_UTILS_H

#include <pthread.h>

#define HASH_MAP_SIZE 100

// Node for the linked list in each hash map bucket
typedef struct Node {
    char *key;
    void *value;
    struct Node *next;
} Node;

// The hash map structure
typedef struct {
    Node *buckets[HASH_MAP_SIZE];
    pthread_mutex_t lock; // Each hash map has its own lock
} HashMap;

// --- Hash Map Functions ---
HashMap* hm_create();
void hm_put(HashMap *map, const char *key, void *value);
void* hm_get(HashMap *map, const char *key);
void hm_remove(HashMap *map, const char *key);
void hm_destroy(HashMap *map, void (*free_value)(void*));

// Helper to free info structs
void free_file_info(void* info);

#endif // NS_UTILS_H
//############## LLM Generated Code #######