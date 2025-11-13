// File: docs++/storage_server/ss_utils.c

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h> // For reading directories
#include <sys/stat.h>
#include <fcntl.h> // For file locking
#include "ss_utils.h"
#include "../common/common_utils.h"

// --- Global Data Definition ---
HashMap* file_cache;

// --- Core Utility Functions Implementation ---

void ss_init(const char* storage_dir) {
    file_cache = hm_create();
    DIR *d;
    struct dirent *dir;
    d = opendir(storage_dir);
    if (d) {
        printf("INFO: Loading existing files from '%s'...\n", storage_dir);
        while ((dir = readdir(d)) != NULL) {
            // Skip '.' and '..'
            if (strcmp(dir->d_name, ".") == 0 || strcmp(dir->d_name, "..") == 0) {
                continue;
            }
            // Skip directories for now (no hierarchical support yet)
            if (dir->d_type == DT_REG) { // Regular file
                char filepath[MAX_PATH_LEN];
                snprintf(filepath, sizeof(filepath), "%s/%s", storage_dir, dir->d_name);
                
                InMemFile* file_data = load_file_from_disk(filepath);
                if (file_data) {
                    hm_put(file_cache, dir->d_name, file_data);
                    printf("  - Loaded file '%s'.\n", dir->d_name);
                } else {
                    fprintf(stderr, "ERROR: Could not load file '%s'.\n", dir->d_name);
                }
            }
        }
        closedir(d);
    } else {
        perror("Could not open storage directory");
    }
}

InMemFile* load_file_from_disk(const char* filepath) {
    FILE* fp = fopen(filepath, "r");
    if (!fp) {
        perror("fopen failed in load_file_from_disk");
        return NULL;
    }

    fseek(fp, 0, SEEK_END);
    long fsize = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    char *raw_content = malloc(fsize + 1);
    if (!raw_content) {
        perror("malloc failed for raw_content");
        fclose(fp);
        return NULL;
    }
    fread(raw_content, 1, fsize, fp);
    fclose(fp);
    raw_content[fsize] = '\0';

    InMemFile* in_mem_file = malloc(sizeof(InMemFile));
    if (!in_mem_file) {
        perror("malloc failed for InMemFile");
        free(raw_content);
        return NULL;
    }

    in_mem_file->content = parse_string_to_file_content(raw_content);
    in_mem_file->undo_backup = NULL; // No undo state initially
    free(raw_content);

    return in_mem_file;
}

int save_file_to_disk(const char* filepath, InMemFile* file) {
    if (!file || !file->content) return -1;

    char* content_str = file_content_to_string(file->content);
    if (!content_str) return -1;

    // Write to a temporary file first, then rename for atomicity
    char temp_filepath[MAX_PATH_LEN + 10];
    snprintf(temp_filepath, sizeof(temp_filepath), "%s.tmp", filepath);

    FILE* fp = fopen(temp_filepath, "w");
    if (!fp) {
        perror("fopen for temp file failed");
        free(content_str);
        return -1;
    }
    
    fprintf(fp, "%s", content_str);
    fclose(fp);
    free(content_str);

    // Rename temp file to the original file path
    if (rename(temp_filepath, filepath) != 0) {
        perror("rename failed");
        return -1;
    }
    
    printf("INFO: Saved file '%s' to disk.\n", filepath);
    return 0;
}


void free_in_mem_file(void* data) {
    InMemFile* file = (InMemFile*)data;
    if (file) {
        if (file->content) free_file_content(file->content);
        if (file->undo_backup) free_file_content(file->undo_backup);
        free(file);
    }
}

// --- Command Handling Helpers ---

void handle_client_read(int client_sock, const char* filename) {
    InMemFile* file = (InMemFile*)hm_get(file_cache, filename);
    if (!file) {
        send(client_sock, "FAILURE File not found on this server.", 37, 0);
        return;
    }

    char* content_str = file_content_to_string(file->content);
    if (!content_str) {
        send(client_sock, "FAILURE Could not serialize file content.", 41, 0);
        return;
    }

    // Send success header then content
    char success_header[MAX_MSG_LEN];
    snprintf(success_header, sizeof(success_header), "SUCCESS\n");
    
    send(client_sock, success_header, strlen(success_header), 0);
    send(client_sock, content_str, strlen(content_str), 0);

    printf("LOG: Sent content of '%s' to client socket %d.\n", filename, client_sock);
    free(content_str);
}


void handle_client_write(int client_sock, const char* filename, int sentence_num, int nm_sock) {
    char buffer[MAX_MSG_LEN];
    int read_size;
    // The sentence_num is now passed as an argument, so we remove the recv() block.

    InMemFile* file = (InMemFile*)hm_get(file_cache, filename);
    if (!file) {
        send(client_sock, "FAILURE File not found on this server.", 37, 0);
        return;
    }

    SentenceNode* target_sentence = get_sentence_at_index(file->content, sentence_num);

// --- NEW LOGIC TO HANDLE APPENDING ---
// Check if the user is trying to write to the next available sentence index
// (e.g., index 0 for an empty file, or index 3 for a file with 3 sentences).
if (!target_sentence && sentence_num == file->content->sentence_count) {
    printf("LOG: Appending new sentence at index %d for file '%s'.\n", sentence_num, filename);
    SentenceNode* new_sentence = create_sentence_node();
    if (!new_sentence) {
        send(client_sock, "FAILURE 10 Internal server error: could not create sentence.", 62, 0);
        return;
    }
    add_sentence_to_file(file->content, new_sentence);
    target_sentence = new_sentence; // This is now our valid target
} 
// If it's still NULL after the append check, then the index is truly out of range.
else if (!target_sentence) {
    char err_msg[100];
    snprintf(err_msg, sizeof(err_msg), "FAILURE %d Sentence index out of range.", ERR_SENTENCE_INDEX_OUT_OF_RANGE);
    send(client_sock, err_msg, strlen(err_msg), 0);
    return;
}
// --- END OF NEW LOGIC ---

    // Lock the sentence
    printf("LOG: Locking sentence %d of file '%s'.\n", sentence_num, filename);
    pthread_mutex_lock(&target_sentence->lock);
    send(client_sock, "SUCCESS Sentence locked. Ready for word updates.", 49, 0);

    // Loop to receive word updates until "ETIRW"
    while ((read_size = recv(client_sock, buffer, sizeof(buffer) - 1, 0)) > 0) {
        buffer[read_size] = '\0';
        
        if (strcmp(buffer, "ETIRW") == 0) {
            break; // Exit loop on ETIRW
        }

        int word_index;
        char word_content[MAX_WORD_LEN];
        sscanf(buffer, "%d %[^\n]", &word_index, word_content);

        // TODO: Handle sentence splitting if word_content contains delimiters.
        // For now, assume a simple word update.

        if (word_index < 0 || word_index > target_sentence->word_count) {
             send(client_sock, "FAILURE Word index out of range.", 32, 0);
             continue;
        }

        // Replace or Insert logic
        if (word_index < target_sentence->word_count) {
            // Replace existing word
            replace_word_in_sentence(target_sentence, word_index, word_content);
        } else {
            // Insert new word at the end of the sentence
            add_word_to_sentence(target_sentence, word_content);
        }
        send(client_sock, "ACK", 3, 0); // Acknowledge the word update
    }

    // Unlock the sentence
    pthread_mutex_unlock(&target_sentence->lock);
    printf("LOG: Unlocked sentence %d of file '%s'.\n", sentence_num, filename);

    // Persist changes to disk
    char filepath[MAX_PATH_LEN];
    // This assumes a global STORAGE_DIR variable is accessible or passed down.
    // For now, let's hardcode it to match storage_server.c
    snprintf(filepath, sizeof(filepath), "ss_storage_9090/%s", filename); 
    if (save_file_to_disk(filepath, file) == 0) {
        send(client_sock, "SUCCESS Write complete and saved.", 32, 0);
    } else {
        send(client_sock, "FAILURE Could not save file to disk.", 37, 0);
    }

    // TODO: Send metadata update to Name Server
    // This requires a new command, e.g., "UPDATE_META <filename> <word_count> <char_count> ..."
    // For now, this step is omitted.
}