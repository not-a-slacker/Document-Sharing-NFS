// File: docs++/name_server/ns_utils.c
//############## LLM Generated Code #######
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ns_utils.h"
#include "../common/common.h"
#include "../common/common_utils.h" // NEW: For free_file_content if needed

// Simple hash function
unsigned int hash(const char *key) {
    unsigned long int value = 0;
    unsigned int i = 0;
    unsigned int key_len = strlen(key);

    for (; i < key_len; ++i) {
        value = value * 37 + key[i];
    }
    return value % HASH_MAP_SIZE;
}

HashMap* hm_create() {
    HashMap *map = (HashMap*) malloc(sizeof(HashMap));
    if (!map) return NULL;

    for (int i = 0; i < HASH_MAP_SIZE; i++) {
        map->buckets[i] = NULL;
    }
    pthread_mutex_init(&map->lock, NULL);
    return map;
}

void hm_put(HashMap *map, const char *key, void *value) {
    unsigned int index = hash(key);

    pthread_mutex_lock(&map->lock);

    Node *current = map->buckets[index];
    while (current) {
        if (strcmp(current->key, key) == 0) {
            // Key already exists, update value (caller must free old value if applicable)
            current->value = value;
            pthread_mutex_unlock(&map->lock);
            return;
        }
        current = current->next;
    }

    // Key does not exist, create new node
    Node *new_node = (Node*) malloc(sizeof(Node));
    if (!new_node) {
        perror("Failed to allocate hash map node");
        pthread_mutex_unlock(&map->lock);
        return;
    }
    new_node->key = strdup(key);
    if (!new_node->key) {
        perror("Failed to duplicate key string");
        free(new_node);
        pthread_mutex_unlock(&map->lock);
        return;
    }
    new_node->value = value;
    new_node->next = map->buckets[index];
    map->buckets[index] = new_node;

    pthread_mutex_unlock(&map->lock);
}

void* hm_get(HashMap *map, const char *key) {
    unsigned int index = hash(key);

    pthread_mutex_lock(&map->lock);

    Node *current = map->buckets[index];
    while (current) {
        if (strcmp(current->key, key) == 0) {
            pthread_mutex_unlock(&map->lock);
            return current->value;
        }
        current = current->next;
    }

    pthread_mutex_unlock(&map->lock);
    return NULL;
}

void hm_remove(HashMap *map, const char *key) {
    unsigned int index = hash(key);

    pthread_mutex_lock(&map->lock);

    Node *current = map->buckets[index];
    Node *prev = NULL;

    while (current) {
        if (strcmp(current->key, key) == 0) {
            if (prev) {
                prev->next = current->next;
            } else {
                map->buckets[index] = current->next;
            }
            free(current->key);
            // The caller is responsible for freeing the value if it's heap-allocated
            free(current);
            pthread_mutex_unlock(&map->lock);
            return;
        }
        prev = current;
        current = current->next;
    }

    pthread_mutex_unlock(&map->lock);
}


void hm_destroy(HashMap *map, void (*free_value)(void*)) {
    pthread_mutex_lock(&map->lock);
    for (int i = 0; i < HASH_MAP_SIZE; i++) {
        Node *current = map->buckets[i];
        while (current) {
            Node *temp = current;
            current = current->next;
            free(temp->key);
            if (free_value && temp->value) {
                free_value(temp->value);
            }
            free(temp);
        }
    }
    pthread_mutex_unlock(&map->lock);
    pthread_mutex_destroy(&map->lock);
    free(map);
}

// Helper to free file info structs
void free_file_info(void* info) {
    if (info) {
        // FileInfo itself is a single block of memory, so just free is enough.
        // If FileInfo contained a pointer to FileContent, we would free it here.
        // For NM, FileInfo does NOT contain FileContent directly.
        free(info);
    }
}
//############## LLM Generated Code #######