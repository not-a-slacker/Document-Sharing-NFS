// File: docs++/storage_server/ss_utils.h
//############## LLM Generated Code #######
#ifndef SS_UTILS_H
#define SS_UTILS_H

#include "../common/common.h"
#include "../name_server/ns_utils.h" // Re-use the HashMap implementation
// STORAGE_DIR is now passed as command-line argument (removed define)

// Structure to hold a file's content and its backup for UNDO
typedef struct {
    FileContent* content;
    FileContent* undo_backup; // Stores a copy of the content before the last WRITE
    int last_op_was_undo; // Flag: 1 if last operation was UNDO, 0 otherwise
} InMemFile;

// --- Global Data ---
extern HashMap* file_cache; // Global hash map for in-memory files (filename -> InMemFile*)

// --- Core Utility Functions ---

// Initializes the storage server's file cache and loads files from disk.
void ss_init(const char* storage_dir);

// Loads a single file from disk into an InMemFile struct.
InMemFile* load_file_from_disk(const char* filepath);

// Saves an InMemFile's content back to a physical file on disk.
int save_file_to_disk(const char* filepath, InMemFile* file);

// Frees the memory used by an InMemFile struct.
void free_in_mem_file(void* data);

// --- Command Handling Helpers ---
void handle_client_read(int client_sock, const char* filename);
void handle_client_write(int client_sock, const char* filename, int sentence_num, int nm_sock);
void handle_client_undo(int client_sock, const char* filename);
void handle_client_stream(int client_sock, const char* filename);

// --- Utility Functions ---
int is_file_locked(const char* filename); // Check if any sentence is locked

// --- Debug Functions ---
void print_file_structure(const char* filename, const char* operation); // Debug: print file structure

#endif // SS_UTILS_H
//############## LLM Generated Code #######