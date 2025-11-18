// File: docs++/storage_server/ss_utils.c
//############## LLM Generated Code #######
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h> // For reading directories
#include <sys/stat.h>
#include <fcntl.h> // For file locking
#include "ss_utils.h"
#include "../common/common_utils.h"
#include <time.h>   // For nanosleep

// --- Global Data Definition ---
HashMap* file_cache;
extern char global_storage_dir[MAX_PATH_LEN]; // Declared in storage_server.c

// --- Core Utility Functions Implementation ---

// Helper function to recursively load files from a directory
void load_files_recursive(const char* storage_dir, const char* relative_path) {
    char full_path[MAX_PATH_LEN];
    if (relative_path && strlen(relative_path) > 0) {
        snprintf(full_path, sizeof(full_path), "%s/%s", storage_dir, relative_path);
    } else {
        snprintf(full_path, sizeof(full_path), "%s", storage_dir);
    }
    
    DIR *d = opendir(full_path);
    if (!d) return;
    
    struct dirent *dir;
    while ((dir = readdir(d)) != NULL) {
        // Skip '.' and '..'
        if (strcmp(dir->d_name, ".") == 0 || strcmp(dir->d_name, "..") == 0) {
            continue;
        }
        
        // Construct relative path for this entry
        char entry_relative[MAX_PATH_LEN];
        if (relative_path && strlen(relative_path) > 0) {
            snprintf(entry_relative, sizeof(entry_relative), "%s/%s", relative_path, dir->d_name);
        } else {
            snprintf(entry_relative, sizeof(entry_relative), "%s", dir->d_name);
        }
        
        // Construct full path for this entry
        char entry_full[MAX_PATH_LEN];
        snprintf(entry_full, sizeof(entry_full), "%s/%s", full_path, dir->d_name);
        
        struct stat st;
        if (stat(entry_full, &st) == 0) {
            if (S_ISDIR(st.st_mode)) {
                // Recursively load files from subdirectory
                load_files_recursive(storage_dir, entry_relative);
            } else if (S_ISREG(st.st_mode)) {
                // Load regular file
                InMemFile* file_data = load_file_from_disk(entry_full);
                if (file_data) {
                    hm_put(file_cache, entry_relative, file_data);
                    printf("  - Loaded file '%s'.\n", entry_relative);
                } else {
                    fprintf(stderr, "ERROR: Could not load file '%s'.\n", entry_relative);
                }
            }
        }
    }
    closedir(d);
}

void ss_init(const char* storage_dir) {
    file_cache = hm_create();
    DIR *d = opendir(storage_dir);
    if (d) {
        closedir(d);
        printf("INFO: Loading existing files from '%s' (recursive)...\n", storage_dir);
        load_files_recursive(storage_dir, NULL);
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
    in_mem_file->last_op_was_undo = 0; // No undo performed yet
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

    // Debug: Print file structure before READ
    print_file_structure(filename, "READ");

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

    InMemFile* file = (InMemFile*)hm_get(file_cache, filename);
    if (!file) {
        send(client_sock, "FAILURE File not found on this server.\n", 38, 0);
        return;
    }

    // --- START: UNDO FEATURE ---
    // Before any modification, create a backup for the undo operation.
    // First, free any existing backup to enforce the one-level undo rule.
    if (file->undo_backup) {
        free_file_content(file->undo_backup);
        file->undo_backup = NULL;
    }
    // Now, create a deep copy of the current state.
    file->undo_backup = clone_file_content(file->content);
    if (!file->undo_backup) {
        // Handle potential memory allocation failure during clone
        send(client_sock, "FAILURE 10 Internal server error: could not create undo backup.\n", 67, 0);
        return;
    }
    // Clear the undo flag since we're performing a write
    file->last_op_was_undo = 0;
    // --- END: UNDO FEATURE ---

    // --- CORRECTED LOGIC FOR NEW SENTENCES ---
    // Auto-create a sentence when:
    // 1. Writing to empty file (sentence 0, sentence_count == 0)
    // 2. Writing to sentence_count when previous sentence ends with delimiter
    if (sentence_num == file->content->sentence_count) {
        if (file->content->sentence_count == 0) {
            // Empty file - create first sentence
            printf("LOG: Creating first sentence for empty file '%s'.\n", filename);
            SentenceNode* new_sentence = create_sentence_node();
            if (!new_sentence) {
                send(client_sock, "FAILURE 10 Internal server error: could not create sentence.\n", 63, 0);
                return;
            }
            add_sentence_to_file(file->content, new_sentence);
        } else {
            // Check if previous sentence ends with a delimiter
            SentenceNode* prev_sentence = get_sentence_at_index(file->content, file->content->sentence_count - 1);
            if (prev_sentence && prev_sentence->tail_word) {
                char* last_word = prev_sentence->tail_word->word;
                if (strlen(last_word) == 1 && is_sentence_delimiter(last_word[0])) {
                    // Previous sentence ends with delimiter - create new sentence
                    printf("LOG: Creating new sentence %d after delimiter in file '%s'.\n", sentence_num, filename);
                    SentenceNode* new_sentence = create_sentence_node();
                    if (!new_sentence) {
                        send(client_sock, "FAILURE 10 Internal server error: could not create sentence.\n", 63, 0);
                        return;
                    }
                    add_sentence_to_file(file->content, new_sentence);
                }
            }
        }
    }
    // --- END OF CORRECTED LOGIC ---

    // Validate sentence index AFTER potentially creating sentence
    SentenceNode* target_sentence = get_sentence_at_index(file->content, sentence_num);
    if (!target_sentence) {
        char err_msg[100];
        snprintf(err_msg, sizeof(err_msg), "FAILURE %d Sentence index out of range.\n", ERR_SENTENCE_INDEX_OUT_OF_RANGE);
        send(client_sock, err_msg, strlen(err_msg), 0);
        return;
    }

    // Try to lock the sentence (non-blocking)
    printf("[SERVER DEBUG] Attempting to lock sentence %d...\n", sentence_num);
    int lock_result = pthread_mutex_trylock(&target_sentence->lock);
    
    if (lock_result != 0) {
        // Lock is already held by another client
        printf("[SERVER DEBUG] Sentence %d is already locked by another user.\n", sentence_num);
        char err_msg[MAX_MSG_LEN];
        snprintf(err_msg, sizeof(err_msg), "FAILURE %d Sentence is currently locked for editing by another user.\n", ERR_SENTENCE_LOCKED);
        send(client_sock, err_msg, strlen(err_msg), 0);
        return;
    }
    
    printf("[SERVER DEBUG] Successfully locked sentence %d.\n", sentence_num);
    
    // --- SENTENCE-LEVEL COPY-ON-WRITE ---
    // Create a working copy of ONLY this sentence so changes aren't visible to readers until ETIRW
    // We clone the sentence structure but keep it detached from the file
    SentenceNode* working_sentence = create_sentence_node();
    if (!working_sentence) {
        pthread_mutex_unlock(&target_sentence->lock);
        send(client_sock, "FAILURE 10 Internal server error: could not create working copy.\n", 67, 0);
        return;
    }
    
    // Deep copy all words from target_sentence to working_sentence
    // CRITICAL FIX: Store trailing_spaces BEFORE calling add_word_to_sentence
    WordNode* current_word = target_sentence->head_word;
    while (current_word) {
        int saved_trailing_spaces = current_word->trailing_spaces;
        add_word_to_sentence(working_sentence, current_word->word);
        // Copy trailing_spaces from the saved value
        if (working_sentence->tail_word) {
            int _old_ts_ws = working_sentence->tail_word->trailing_spaces;
            working_sentence->tail_word->trailing_spaces = saved_trailing_spaces;
            printf("[TS DEBUG] %s:%s copied trailing_spaces for word '%s' from %d to %d (source '%s')\n", __FILE__, __func__, working_sentence->tail_word->word, _old_ts_ws, saved_trailing_spaces, current_word->word);
        }
        current_word = current_word->next;
    }
    
    // Validation pass: Ensure proper spacing between non-delimiter words
    // If a word has trailing_spaces=0 and next node is NOT a delimiter, set to 1
    WordNode* validate_word = working_sentence->head_word;
    while (validate_word) {
        if (validate_word->trailing_spaces == 0 && validate_word->next != NULL) {
            // Check if next word is NOT a delimiter
            int next_is_delimiter = (strlen(validate_word->next->word) == 1 && 
                                    is_sentence_delimiter(validate_word->next->word[0]));
            if (!next_is_delimiter && !validate_word->next->is_newline) {
                // Next word is a regular word, should have at least 1 space
                validate_word->trailing_spaces = 1;
                printf("[TS DEBUG] %s:%s corrected trailing_spaces for word '%s' from 0 to 1 (next word '%s' is not a delimiter)\n", 
                       __FILE__, __func__, validate_word->word, validate_word->next->word);
            }
        }
        validate_word = validate_word->next;
    }
    
    printf("[SERVER DEBUG] Sending lock confirmation...\n");
    send(client_sock, "SUCCESS Sentence locked. Ready for word updates.\n", 50, 0);
    printf("[SERVER DEBUG] Sent lock confirmation.\n");

    // --- NEW ROBUST WRITE LOGIC WITH SENTENCE SPLITTING ---

    int write_aborted = 0;
    
    // Loop to receive word updates until "ETIRW"
    while (1) {
        printf("[SERVER DEBUG] Waiting for client update...\n");
        read_size = recv(client_sock, buffer, sizeof(buffer) - 1, 0);
        printf("[SERVER DEBUG] Received client update.\n");

        if (read_size <= 0) {
            printf("[SERVER DEBUG] Client disconnected or recv error. Unlocking sentence.\n");
            write_aborted = 1;
            break;
        }
        
        buffer[read_size] = '\0';
        printf("[SERVER DEBUG] Client sent: '%s'\n", buffer);
        
        if (strcmp(buffer, "ETIRW") == 0) {
            break; // Exit loop on ETIRW
        }

        int word_index;
        char word_content[MAX_WORD_LEN * 10]; // Allow for multi-word input
        if (sscanf(buffer, "%d %[^\n]", &word_index, word_content) != 2) {
            send(client_sock, "FAILURE Invalid format. Use: <index> <content>\n", 48, 0);
            continue;
        }

        // Calculate the valid word count (excluding delimiter-only nodes)
        int valid_word_count = count_non_delimiter_words(working_sentence);
        
        // Basic validation using non-delimiter word count
        if (word_index < 0 || word_index > valid_word_count) {
             send(client_sock, "FAILURE Word index out of range.\n", 33, 0);
             continue;
        }

        // Map word_index to actual node index (skip delimiter nodes only when counting)
        int actual_index = 0;
        int non_delim_count = 0;
        WordNode* current = working_sentence->head_word;
        
        while (current && non_delim_count < word_index) {
            if (strlen(current->word) == 1 && is_sentence_delimiter(current->word[0])) {
                actual_index++; // Skip delimiter node in counting
            } else {
                non_delim_count++;
                actual_index++;
            }
            current = current->next;
        }
        
        // Do NOT skip delimiter nodes at insertion point - user can insert before delimiters

        // Parse input: handle multiple spaces, split delimiters, and handle \n sequences
        // KEY: Preserve exact spacing from user input
        const char* ptr = word_content;
        int space_count = 0;
        char word_buf[MAX_WORD_LEN];
        int word_buf_idx = 0;
        
        while (*ptr != '\0') {
            // Check for literal "\n" sequence (backslash followed by 'n')
            if (*ptr == '\\' && *(ptr + 1) == 'n') {
                // Found \n in input - save current word first (if any)
                if (word_buf_idx > 0) {
                    word_buf[word_buf_idx] = '\0';
                    
                    // Check if word contains delimiter
                    int len = strlen(word_buf);
                    int has_delimiter = 0;
                    for (int i = 0; i < len; i++) {
                        if (is_sentence_delimiter(word_buf[i])) {
                            has_delimiter = 1;
                            break;
                        }
                    }
                    
                    if (has_delimiter) {
                        // Split word and delimiters before inserting newline
                        int i = 0;
                        while (i < len) {
                            if (is_sentence_delimiter(word_buf[i])) {
                                if (i > 0) {
                                    char word_part[MAX_WORD_LEN];
                                    strncpy(word_part, word_buf, i);
                                    word_part[i] = '\0';
                                    
                                    // Manual insertion
                                    WordNode* nl_word_part = create_word_node(word_part);
                                    if (nl_word_part) {
                                        if (actual_index == 0) {
                                            nl_word_part->next = working_sentence->head_word;
                                            working_sentence->head_word = nl_word_part;
                                            if (working_sentence->tail_word == NULL) {
                                                working_sentence->tail_word = nl_word_part;
                                            }
                                        } else {
                                            WordNode* prev = working_sentence->head_word;
                                            for (int j = 0; j < actual_index - 1 && prev; j++) {
                                                prev = prev->next;
                                            }
                                            if (prev) {
                                                nl_word_part->next = prev->next;
                                                prev->next = nl_word_part;
                                                if (nl_word_part->next == NULL) {
                                                    working_sentence->tail_word = nl_word_part;
                                                }
                                            }
                                        }
                                        working_sentence->word_count++;
                                    }
                                    
                                    WordNode* inserted = get_word_at_index(working_sentence, actual_index);
                                    if (inserted) {
                                        int _old_ts = inserted->trailing_spaces;
                                        inserted->trailing_spaces = 0;
                                        printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d\n", __FILE__, __func__, inserted->word, _old_ts, inserted->trailing_spaces);
                                    }
                                    actual_index++;
                                }
                                char delim[2] = {word_buf[i], '\0'};
                                
                                // Manual insertion
                                WordNode* nl_delim = create_word_node(delim);
                                if (nl_delim) {
                                    if (actual_index == 0) {
                                        nl_delim->next = working_sentence->head_word;
                                        working_sentence->head_word = nl_delim;
                                        if (working_sentence->tail_word == NULL) {
                                            working_sentence->tail_word = nl_delim;
                                        }
                                    } else {
                                        WordNode* prev = working_sentence->head_word;
                                        for (int j = 0; j < actual_index - 1 && prev; j++) {
                                            prev = prev->next;
                                        }
                                        if (prev) {
                                            nl_delim->next = prev->next;
                                            prev->next = nl_delim;
                                            if (nl_delim->next == NULL) {
                                                working_sentence->tail_word = nl_delim;
                                            }
                                        }
                                    }
                                    working_sentence->word_count++;
                                }
                                
                                WordNode* delim_node = get_word_at_index(working_sentence, actual_index);
                                if (delim_node) {
                                    int _old = delim_node->trailing_spaces;
                                    delim_node->trailing_spaces = 0;
                                    printf("[TS DEBUG] %s:%s changed trailing_spaces of delimiter '%s' from %d to %d\n", __FILE__, __func__, delim_node->word, _old, delim_node->trailing_spaces);
                                }
                                actual_index++;
                                int remaining = len - i - 1;
                                if (remaining > 0) {
                                    memmove(word_buf, word_buf + i + 1, remaining);
                                    word_buf[remaining] = '\0';
                                    len = remaining;
                                    i = 0;
                                } else {
                                    word_buf[0] = '\0';
                                    len = 0;
                                    break;
                                }
                            } else {
                                i++;
                            }
                        }
                        if (len > 0 && word_buf[0] != '\0') {
                            // Manual insertion
                            WordNode* nl_remaining = create_word_node(word_buf);
                            if (nl_remaining) {
                                if (actual_index == 0) {
                                    nl_remaining->next = working_sentence->head_word;
                                    working_sentence->head_word = nl_remaining;
                                    if (working_sentence->tail_word == NULL) {
                                        working_sentence->tail_word = nl_remaining;
                                    }
                                } else {
                                    WordNode* prev = working_sentence->head_word;
                                    for (int j = 0; j < actual_index - 1 && prev; j++) {
                                        prev = prev->next;
                                    }
                                    if (prev) {
                                        nl_remaining->next = prev->next;
                                        prev->next = nl_remaining;
                                        if (nl_remaining->next == NULL) {
                                            working_sentence->tail_word = nl_remaining;
                                        }
                                    }
                                }
                                working_sentence->word_count++;
                            }
                            
                            WordNode* inserted = get_word_at_index(working_sentence, actual_index);
                            if (inserted) {
                                int _old = inserted->trailing_spaces;
                                inserted->trailing_spaces = 0;
                                printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d\n", __FILE__, __func__, inserted->word, _old, inserted->trailing_spaces);
                            }
                            actual_index++;
                        }
                    } else {
                        // Regular word without delimiter
                        // Manual insertion
                        WordNode* nl_regular = create_word_node(word_buf);
                        if (nl_regular) {
                            if (actual_index == 0) {
                                nl_regular->next = working_sentence->head_word;
                                working_sentence->head_word = nl_regular;
                                if (working_sentence->tail_word == NULL) {
                                    working_sentence->tail_word = nl_regular;
                                }
                            } else {
                                WordNode* prev = working_sentence->head_word;
                                for (int j = 0; j < actual_index - 1 && prev; j++) {
                                    prev = prev->next;
                                }
                                if (prev) {
                                    nl_regular->next = prev->next;
                                    prev->next = nl_regular;
                                    if (nl_regular->next == NULL) {
                                        working_sentence->tail_word = nl_regular;
                                    }
                                }
                            }
                            working_sentence->word_count++;
                        }
                        
                        WordNode* inserted_node = get_word_at_index(working_sentence, actual_index);
                        if (inserted_node) {
                            int _old = inserted_node->trailing_spaces;
                            inserted_node->trailing_spaces = 0;
                            printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d\n", __FILE__, __func__, inserted_node->word, _old, inserted_node->trailing_spaces);
                        }
                        actual_index++;
                    }
                    word_buf_idx = 0;
                }
                
                // Apply accumulated spaces to previous word
                if (actual_index > 0 && space_count > 0) {
                    WordNode* prev_word = get_word_at_index(working_sentence, actual_index - 1);
                    if (prev_word) {
                        int _old = prev_word->trailing_spaces;
                        prev_word->trailing_spaces = space_count;
                        printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d (before \\n)\n", __FILE__, __func__, prev_word->word, _old, prev_word->trailing_spaces);
                    }
                }
                
                // Create and insert newline node
                WordNode* newline_node = create_newline_node();
                if (newline_node) {
                    newline_node->trailing_spaces = 0; // Newlines don't have trailing spaces
                    
                    // Manually insert at actual_index
                    if (actual_index == 0) {
                        newline_node->next = working_sentence->head_word;
                        working_sentence->head_word = newline_node;
                        if (working_sentence->tail_word == NULL) {
                            working_sentence->tail_word = newline_node;
                        }
                    } else {
                        WordNode* prev = working_sentence->head_word;
                        for (int i = 0; i < actual_index - 1 && prev; i++) {
                            prev = prev->next;
                        }
                        if (prev) {
                            newline_node->next = prev->next;
                            prev->next = newline_node;
                            if (newline_node->next == NULL) {
                                working_sentence->tail_word = newline_node;
                            }
                        }
                    }
                    // CRITICAL: We don't increment word_count for newline nodes, 
                    // but we DO increment actual_index to track position in linked list
                    actual_index++;
                    printf("[NEWLINE DEBUG] Inserted newline node at actual_index %d\n", actual_index - 1);
                }
                
                space_count = 0;
                word_buf_idx = 0; // Reset word buffer after newline
                ptr += 2; // Skip both '\\' and 'n'
            } else if (*ptr == ' ') {
                if (word_buf_idx > 0) {
                    // We have accumulated a word/delimiter sequence, now process it
                    word_buf[word_buf_idx] = '\0';
                    
                    // Check if word contains delimiter
                    int len = strlen(word_buf);
                    int has_delimiter = 0;
                    for (int i = 0; i < len; i++) {
                        if (is_sentence_delimiter(word_buf[i])) {
                            has_delimiter = 1;
                            break;
                        }
                    }
                    
                    if (has_delimiter) {
                        // Split word and delimiters, preserving internal spacing
                        int i = 0;
                        while (i < len) {
                            if (is_sentence_delimiter(word_buf[i])) {
                                // Save accumulated chars as word (before delimiter)
                                if (i > 0) {
                                    char word_part[MAX_WORD_LEN];
                                    strncpy(word_part, word_buf, i);
                                    word_part[i] = '\0';
                                    
                                    // Use manual insertion to avoid word_count validation issues
                                    WordNode* new_word = create_word_node(word_part);
                                    if (new_word) {
                                        if (actual_index == 0) {
                                            new_word->next = working_sentence->head_word;
                                            working_sentence->head_word = new_word;
                                            if (working_sentence->tail_word == NULL) {
                                                working_sentence->tail_word = new_word;
                                            }
                                        } else {
                                            WordNode* prev = working_sentence->head_word;
                                            for (int j = 0; j < actual_index - 1 && prev; j++) {
                                                prev = prev->next;
                                            }
                                            if (prev) {
                                                new_word->next = prev->next;
                                                prev->next = new_word;
                                                if (new_word->next == NULL) {
                                                    working_sentence->tail_word = new_word;
                                                }
                                            }
                                        }
                                        working_sentence->word_count++;
                                    }
                                    // Set trailing_spaces = 0 since delimiter immediately follows
                                    WordNode* inserted = get_word_at_index(working_sentence, actual_index);
                                    
                                    if (inserted) {
                                        int _old_ts = inserted->trailing_spaces;
                                        inserted->trailing_spaces = 0;
                                        printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d\n", __FILE__, __func__, inserted->word, _old_ts, inserted->trailing_spaces);
                                    }
                                    actual_index++;
                                }
                                // Save delimiter as separate node
                                char delim[2] = {word_buf[i], '\0'};
                                
                                // Manual insertion
                                WordNode* delim_word = create_word_node(delim);
                                if (delim_word) {
                                    if (actual_index == 0) {
                                        delim_word->next = working_sentence->head_word;
                                        working_sentence->head_word = delim_word;
                                        if (working_sentence->tail_word == NULL) {
                                            working_sentence->tail_word = delim_word;
                                        }
                                    } else {
                                        WordNode* prev = working_sentence->head_word;
                                        for (int j = 0; j < actual_index - 1 && prev; j++) {
                                            prev = prev->next;
                                        }
                                        if (prev) {
                                            delim_word->next = prev->next;
                                            prev->next = delim_word;
                                            if (delim_word->next == NULL) {
                                                working_sentence->tail_word = delim_word;
                                            }
                                        }
                                    }
                                    working_sentence->word_count++;
                                }
                                
                                // CRITICAL FIX: Set delimiter trailing_spaces IMMEDIATELY after insertion
                                // Check what immediately follows this delimiter in the buffer
                                WordNode* delim_node = get_word_at_index(working_sentence, actual_index);
                                if (delim_node) {
                                    int _old = delim_node->trailing_spaces;
                                    delim_node->trailing_spaces = 0; // no space between delimiters
                                    printf("[TS DEBUG] %s:%s changed trailing_spaces of delimiter '%s' from %d to %d\n", __FILE__, __func__, delim_node->word, _old, delim_node->trailing_spaces);
                                    if (i + 1 < len && is_sentence_delimiter(word_buf[i + 1])) {
                                        delim_node->trailing_spaces = 0; // followed by word immediately
                                        printf("[TS DEBUG] %s:%s changed trailing_spaces of delimiter '%s' from %d to %d\n", __FILE__, __func__, delim_node->word, _old, delim_node->trailing_spaces);
                                    } else {
                                        delim_node->trailing_spaces = 0; // End of this token
                                        printf("[TS DEBUG] %s:%s set trailing_spaces of delimiter '%s' from %d to %d\n", __FILE__, __func__, delim_node->word, _old, delim_node->trailing_spaces);
                                    }
                                }
                                
                                actual_index++;
                                // Move remaining part to start of buffer
                                int remaining = len - i - 1;
                                if (remaining > 0) {
                                    memmove(word_buf, word_buf + i + 1, remaining);
                                    word_buf[remaining] = '\0'; // Null-terminate
                                    len = remaining;
                                    i = 0; // Reset to check from start
                                } else {
                                    word_buf[0] = '\0';
                                    len = 0;
                                    break;
                                }
                            } else {
                                i++;
                            }
                        }
                        // Save any remaining part after last delimiter
                        if (len > 0 && word_buf[0] != '\0') {
                            // Manual insertion
                            WordNode* remaining_word = create_word_node(word_buf);
                            if (remaining_word) {
                                if (actual_index == 0) {
                                    remaining_word->next = working_sentence->head_word;
                                    working_sentence->head_word = remaining_word;
                                    if (working_sentence->tail_word == NULL) {
                                        working_sentence->tail_word = remaining_word;
                                    }
                                } else {
                                    WordNode* prev = working_sentence->head_word;
                                    for (int j = 0; j < actual_index - 1 && prev; j++) {
                                        prev = prev->next;
                                    }
                                    if (prev) {
                                        remaining_word->next = prev->next;
                                        prev->next = remaining_word;
                                        if (remaining_word->next == NULL) {
                                            working_sentence->tail_word = remaining_word;
                                        }
                                    }
                                }
                                working_sentence->word_count++;
                            }
                            
                            // Only override trailing_spaces if next word is NOT a delimiter
                            WordNode* inserted = get_word_at_index(working_sentence, actual_index);
                            if (inserted && inserted->next) {
                                int _old = inserted->trailing_spaces;
                                inserted->trailing_spaces = 0; // Will be set by space_count
                                printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d\n", __FILE__, __func__, inserted->word, _old, inserted->trailing_spaces);
                            } else if (inserted && !inserted->next) {
                                int _old = inserted->trailing_spaces;
                                inserted->trailing_spaces = 0;
                                printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d\n", __FILE__, __func__, inserted->word, _old, inserted->trailing_spaces);
                            }
                            
                            actual_index++;
                        }
                    } else {
                        // Regular word without delimiter
                        // Manual insertion
                        WordNode* regular_word = create_word_node(word_buf);
                        if (regular_word) {
                            if (actual_index == 0) {
                                regular_word->next = working_sentence->head_word;
                                working_sentence->head_word = regular_word;
                                if (working_sentence->tail_word == NULL) {
                                    working_sentence->tail_word = regular_word;
                                }
                            } else {
                                WordNode* prev = working_sentence->head_word;
                                for (int j = 0; j < actual_index - 1 && prev; j++) {
                                    prev = prev->next;
                                }
                                if (prev) {
                                    regular_word->next = prev->next;
                                    prev->next = regular_word;
                                    if (regular_word->next == NULL) {
                                        working_sentence->tail_word = regular_word;
                                    }
                                }
                            }
                            working_sentence->word_count++;
                        }
                        
                        // Only override trailing_spaces if next word is NOT a delimiter
                        WordNode* inserted_node = get_word_at_index(working_sentence, actual_index);
                            if (inserted_node && inserted_node->next) {
                            // Check if next word is NOT a delimiter before overriding
                            int next_is_delim = (strlen(inserted_node->next->word) == 1 && 
                                                is_sentence_delimiter(inserted_node->next->word[0]));
                            if (!next_is_delim) {
                                int _old = inserted_node->trailing_spaces;
                                inserted_node->trailing_spaces = 0; // Will be set by space_count
                                printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d\n", __FILE__, __func__, inserted_node->word, _old, inserted_node->trailing_spaces);
                            }
                        } else if (inserted_node && !inserted_node->next) {
                            // No next word, safe to set to 0
                            int _old = inserted_node->trailing_spaces;
                            inserted_node->trailing_spaces = 0;
                            printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d\n", __FILE__, __func__, inserted_node->word, _old, inserted_node->trailing_spaces);
                        }
                        
                        actual_index++;
                    }
                    
                    word_buf_idx = 0;
                    space_count = 1; // Start counting spaces after this word
                } else {
                    // Multiple consecutive spaces
                    space_count++;
                }
                ptr++;
            } else {
                // Non-space character
                // If we have accumulated spaces, apply them to the previous inserted node
                if (word_buf_idx == 0 && actual_index > 0 && space_count > 0) {
                    WordNode* prev_word = get_word_at_index(working_sentence, actual_index - 1);
                    if (prev_word) {
                        int _old = prev_word->trailing_spaces;
                        prev_word->trailing_spaces = space_count;
                        printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d (space_count applied)\n", __FILE__, __func__, prev_word->word, _old, prev_word->trailing_spaces);
                    }
                    space_count = 0;
                }
                
                // Accumulate character
                if (word_buf_idx < MAX_WORD_LEN - 1) {
                    word_buf[word_buf_idx++] = *ptr;
                }
                ptr++;
            }
        }
        
        // Handle final word
        if (word_buf_idx > 0) {
            word_buf[word_buf_idx] = '\0';
            
            // Check for delimiters
            int len = strlen(word_buf);
            int has_delimiter = 0;
            for (int i = 0; i < len; i++) {
                if (is_sentence_delimiter(word_buf[i])) {
                    has_delimiter = 1;
                    break;
                }
            }
            
            if (has_delimiter) {
                // Split word and delimiters
                int i = 0;
                while (i < len) {
                    if (is_sentence_delimiter(word_buf[i])) {
                        // Save accumulated chars as word (before delimiter)
                        if (i > 0) {
                            char word_part[MAX_WORD_LEN];
                            strncpy(word_part, word_buf, i);
                            word_part[i] = '\0';
                            
                            // Manual insertion
                            WordNode* word_part_node = create_word_node(word_part);
                            if (word_part_node) {
                                if (actual_index == 0) {
                                    word_part_node->next = working_sentence->head_word;
                                    working_sentence->head_word = word_part_node;
                                    if (working_sentence->tail_word == NULL) {
                                        working_sentence->tail_word = word_part_node;
                                    }
                                } else {
                                    WordNode* prev = working_sentence->head_word;
                                    for (int j = 0; j < actual_index - 1 && prev; j++) {
                                        prev = prev->next;
                                    }
                                    if (prev) {
                                        word_part_node->next = prev->next;
                                        prev->next = word_part_node;
                                        if (word_part_node->next == NULL) {
                                            working_sentence->tail_word = word_part_node;
                                        }
                                    }
                                }
                                working_sentence->word_count++;
                            }
                            
                            // Set trailing_spaces = 0 since delimiter immediately follows
                            WordNode* inserted = get_word_at_index(working_sentence, actual_index);
                        
                            if (inserted) {
                                int _old = inserted->trailing_spaces;
                                inserted->trailing_spaces = 0;
                                printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d\n", __FILE__, __func__, inserted->word, _old, inserted->trailing_spaces);
                            }
                            actual_index++;
                        }
                        // Save delimiter as separate node
                        char delim[2] = {word_buf[i], '\0'};
                        
                        // Manual insertion
                        WordNode* delim_final = create_word_node(delim);
                        if (delim_final) {
                            if (actual_index == 0) {
                                delim_final->next = working_sentence->head_word;
                                working_sentence->head_word = delim_final;
                                if (working_sentence->tail_word == NULL) {
                                    working_sentence->tail_word = delim_final;
                                }
                            } else {
                                WordNode* prev = working_sentence->head_word;
                                for (int j = 0; j < actual_index - 1 && prev; j++) {
                                    prev = prev->next;
                                }
                                if (prev) {
                                    delim_final->next = prev->next;
                                    prev->next = delim_final;
                                    if (delim_final->next == NULL) {
                                        working_sentence->tail_word = delim_final;
                                    }
                                }
                            }
                            working_sentence->word_count++;
                        }
                        
                        // CRITICAL FIX: Same logic as earlier - check what follows
                        WordNode* delim_node = get_word_at_index(working_sentence, actual_index);
                        if (delim_node) {
                            if (i + 1 < len && is_sentence_delimiter(word_buf[i + 1])) {
                                int _old = delim_node->trailing_spaces;
                                delim_node->trailing_spaces = 0; // no space between delimiters
                                printf("[TS DEBUG] %s:%s changed trailing_spaces of delimiter '%s' from %d to %d\n", __FILE__, __func__, delim_node->word, _old, delim_node->trailing_spaces);
                            } else if (i + 1 < len) {
                                int _old = delim_node->trailing_spaces;
                                delim_node->trailing_spaces = 0; // followed by word immediately
                                printf("[TS DEBUG] %s:%s changed trailing_spaces of delimiter '%s' from %d to %d\n", __FILE__, __func__, delim_node->word, _old, delim_node->trailing_spaces);
                            } else {
                                int _old = delim_node->trailing_spaces;
                                delim_node->trailing_spaces = 1; // end of token -> default space
                                printf("[TS DEBUG] %s:%s changed trailing_spaces of delimiter '%s' from %d to %d\n", __FILE__, __func__, delim_node->word, _old, delim_node->trailing_spaces);
                            }
                        }
                        
                        actual_index++;
                        // Move remaining part to start of buffer
                        int remaining = len - i - 1;
                        if (remaining > 0) {
                            memmove(word_buf, word_buf + i + 1, remaining);
                            word_buf[remaining] = '\0'; // Null-terminate
                            len = remaining;
                            i = 0; // Reset to check from start
                        } else {
                            word_buf[0] = '\0';
                            len = 0;
                            break;
                        }
                    } else {
                        i++;
                    }
                }
                // Save any remaining part after last delimiter
                if (len > 0 && word_buf[0] != '\0') {
                    // Manual insertion
                    WordNode* remaining_final = create_word_node(word_buf);
                    if (remaining_final) {
                        if (actual_index == 0) {
                            remaining_final->next = working_sentence->head_word;
                            working_sentence->head_word = remaining_final;
                            if (working_sentence->tail_word == NULL) {
                                working_sentence->tail_word = remaining_final;
                            }
                        } else {
                            WordNode* prev = working_sentence->head_word;
                            for (int j = 0; j < actual_index - 1 && prev; j++) {
                                prev = prev->next;
                            }
                            if (prev) {
                                remaining_final->next = prev->next;
                                prev->next = remaining_final;
                                if (remaining_final->next == NULL) {
                                    working_sentence->tail_word = remaining_final;
                                }
                            }
                        }
                        working_sentence->word_count++;
                    }
                    
                    // Final word gets default trailing_spaces = 1
                    WordNode* inserted_node = get_word_at_index(working_sentence, actual_index);
                    if (inserted_node) {
                        int _old = inserted_node->trailing_spaces;
                        inserted_node->trailing_spaces = 1;
                        printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d\n", __FILE__, __func__, inserted_node->word, _old, inserted_node->trailing_spaces);
                    }
                    
                    actual_index++;
                }
            } else {
                // Regular word without delimiter at the end
                // Manual insertion
                WordNode* regular_final = create_word_node(word_buf);
                if (regular_final) {
                    if (actual_index == 0) {
                        regular_final->next = working_sentence->head_word;
                        working_sentence->head_word = regular_final;
                        if (working_sentence->tail_word == NULL) {
                            working_sentence->tail_word = regular_final;
                        }
                    } else {
                        WordNode* prev = working_sentence->head_word;
                        for (int j = 0; j < actual_index - 1 && prev; j++) {
                            prev = prev->next;
                        }
                        if (prev) {
                            regular_final->next = prev->next;
                            prev->next = regular_final;
                            if (regular_final->next == NULL) {
                                working_sentence->tail_word = regular_final;
                            }
                        }
                    }
                    working_sentence->word_count++;
                }
                
                // Only override trailing_spaces if next word is NOT a delimiter
                WordNode* inserted_node = get_word_at_index(working_sentence, actual_index);
                if (inserted_node && inserted_node->next) {
                    // Check if next word is NOT a delimiter before overriding
                    int _old = inserted_node->trailing_spaces;
                    inserted_node->trailing_spaces = 1; // Default for non-delimiter following
                    printf("[TS DEBUG] %s:%s changed trailing_spaces of word '%s' from %d to %d\n", __FILE__, __func__, inserted_node->word, _old, inserted_node->trailing_spaces);
                    // If next IS a delimiter, keep the value set by insert_word_into_sentence (0)
                } else if (inserted_node && !inserted_node->next) {
                    // No next word, safe to set to 1
                    inserted_node->trailing_spaces = 1;
                }
                
                actual_index++;
            }
        }
        
        printf("[SERVER DEBUG] Sending ACK...\n");
        send(client_sock, "ACK\n", 4, 0);
        printf("[SERVER DEBUG] Sent ACK.\n");
    }

    // If write was aborted (client disconnected), discard changes
    if (write_aborted) {
        printf("[SERVER DEBUG] Write aborted, discarding working copy and releasing lock.\n");
        // Free the working sentence (it was never committed)
        pthread_mutex_destroy(&working_sentence->lock);
        free_word_list(working_sentence->head_word);
        free(working_sentence);
        pthread_mutex_unlock(&target_sentence->lock);
        return;
    }

    // Final validation pass: Ensure proper spacing after all insertions
    // If a word has trailing_spaces=0 and next node is NOT a delimiter, set to 1
    printf("[SERVER DEBUG] Running final validation pass on working_sentence...\n");
    WordNode* final_validate = working_sentence->head_word;
    while (final_validate) {
        if (final_validate->trailing_spaces == 0 && final_validate->next != NULL) {
            // Check if next word is NOT a delimiter
            int next_is_delimiter = (strlen(final_validate->next->word) == 1 && 
                                    is_sentence_delimiter(final_validate->next->word[0]));
            int next_is_newline = final_validate->next->is_newline;
            
            if (!next_is_delimiter && !next_is_newline) {
                // Next word is a regular word, should have at least 1 space
                final_validate->trailing_spaces = 1;
                printf("[TS DEBUG] %s:%s FINAL corrected trailing_spaces for word '%s' from 0 to 1 (next word '%s' is not a delimiter)\n", 
                       __FILE__, __func__, final_validate->word, final_validate->next->word);
            }
        }
        final_validate = final_validate->next;
    }

    // --- SPLIT SENTENCE AT DELIMITERS ---
    // Split whenever there are ANY delimiters in the sentence
    // Each delimiter creates its own sentence according to the spec
    // PRESERVE trailing_spaces values by manually splitting instead of re-parsing
    FileContent* target_content = file->content;
    SentenceNode* sentence_to_process = working_sentence;
    
    // Check if sentence contains any delimiter nodes
    WordNode* curr = sentence_to_process->head_word;
    int has_delimiters = 0;
    
    while (curr) {
        if (strlen(curr->word) == 1 && is_sentence_delimiter(curr->word[0])) {
            has_delimiters = 1;
            break;
        }
        curr = curr->next;
    }
    
    if (has_delimiters) {
        // Manually split at delimiters while preserving trailing_spaces
        // CRITICAL: Find the actual position of target_sentence in the linked list
        // because concurrent operations may have shifted indices
        int actual_position = 0;
        SentenceNode* prev_sentence = NULL;
        SentenceNode* current_search = target_content->head_sentence;
        
        while (current_search && current_search != target_sentence) {
            prev_sentence = current_search;
            current_search = current_search->next;
            actual_position++;
        }
        
        if (current_search != target_sentence) {
            // This shouldn't happen, but handle gracefully
            printf("[ERROR] Could not find target_sentence in file structure!\n");
            pthread_mutex_destroy(&working_sentence->lock);
            free_word_list(working_sentence->head_word);
            free(working_sentence);
            pthread_mutex_unlock(&target_sentence->lock);
            send(client_sock, "FAILURE Internal error during sentence split.\n", 47, 0);
            return;
        }
        
        // Unlink using the actual position we found
        SentenceNode* old_sentence = unlink_sentence_from_file(target_content, actual_position);
        
        
        int insert_index = actual_position;
        SentenceNode* new_sentence = create_sentence_node();
        if (!new_sentence) {
            // Restore old sentence on error at the actual position
            insert_sentence_into_file(target_content, actual_position, old_sentence);
            pthread_mutex_destroy(&working_sentence->lock);
            free_word_list(working_sentence->head_word);
            free(working_sentence);
            pthread_mutex_unlock(&target_sentence->lock);
            return;
        }
        
        WordNode* word = sentence_to_process->head_word;
        while (word) {
            WordNode* next = word->next;
            
            // Check if this word is a delimiter
            if (strlen(word->word) == 1 && is_sentence_delimiter(word->word[0])) {
                // Add delimiter to current sentence
                word->next = NULL; // Detach from original list
                if (new_sentence->head_word == NULL) {
                    new_sentence->head_word = word;
                    new_sentence->tail_word = word;
                } else {
                    new_sentence->tail_word->next = word;
                    new_sentence->tail_word = word;
                }
                new_sentence->word_count++;
                
                // End current sentence and insert it
                insert_sentence_into_file(target_content, insert_index, new_sentence);
                insert_index++;
                
                // Create new sentence for next words
                new_sentence = create_sentence_node();
                if (!new_sentence) {
                    break; // Handle error gracefully
                }
            } else {
                // Regular word - add to current sentence
                word->next = NULL; // Detach from original list
                if (new_sentence->head_word == NULL) {
                    new_sentence->head_word = word;
                    new_sentence->tail_word = word;
                } else {
                    new_sentence->tail_word->next = word;
                    new_sentence->tail_word = word;
                }
                new_sentence->word_count++;
            }
            
            word = next;
        }
        
        // Handle any remaining sentence (words after last delimiter)
        if (new_sentence && new_sentence->head_word != NULL) {
            insert_sentence_into_file(target_content, insert_index, new_sentence);
        } else if (new_sentence) {
            // Free empty sentence
            pthread_mutex_destroy(&new_sentence->lock);
            free(new_sentence);
        }
        
        // Free the old sentence structure (words were transferred)
        if (old_sentence) {
            pthread_mutex_destroy(&old_sentence->lock);
            free(old_sentence);
        }
        
        // Free working_sentence shell (words were transferred)
        pthread_mutex_destroy(&working_sentence->lock);
        free(working_sentence);
        
        // Unlock the original target_sentence (which has been replaced)
        pthread_mutex_unlock(&target_sentence->lock);
    } else {
        // --- ATOMIC COMMIT: Replace target_sentence content with working_sentence ---
        // This is where changes become visible to readers
        printf("[SERVER DEBUG] Committing changes to sentence %d...\n", sentence_num);
        
        // No split occurred - we need to swap the sentence content
        // Update file-level word_count before freeing old content
        int old_word_count = target_sentence->word_count;
        int new_word_count = working_sentence->word_count;
        
        // Free old words in target_sentence
        free_word_list(target_sentence->head_word);
        
        // Copy working_sentence structure into target_sentence
        target_sentence->head_word = working_sentence->head_word;
        target_sentence->tail_word = working_sentence->tail_word;
        target_sentence->word_count = working_sentence->word_count;
        
        // Update file-level word count
        file->content->word_count = file->content->word_count - old_word_count + new_word_count;
        
        // Free working_sentence shell (but not its words, we just transferred them)
        pthread_mutex_destroy(&working_sentence->lock);
        free(working_sentence);
        
        // Unlock the sentence - changes are now visible
        printf("[SERVER DEBUG] Unlocking sentence %d...\n", sentence_num);
        pthread_mutex_unlock(&target_sentence->lock);
        printf("[SERVER DEBUG] Unlocked sentence %d.\n", sentence_num);
    }

    // Persist changes to disk
    char filepath[MAX_PATH_LEN];
    snprintf(filepath, sizeof(filepath), "%s/%s", global_storage_dir, filename);
    
    // Debug: Print file structure after WRITE
    print_file_structure(filename, "WRITE");
    
    printf("[SERVER DEBUG] Sending final confirmation...\n");
    if (save_file_to_disk(filepath, file) == 0) {
        send(client_sock, "SUCCESS Write complete and saved.\n", 34, 0);
    } else {
        send(client_sock, "FAILURE Could not save file to disk.\n", 38, 0);
    }
    printf("[SERVER DEBUG] Sent final confirmation.\n");
}


// Add this new function at the end of the file
void handle_client_undo(int client_sock, const char* filename) {
    InMemFile* file = (InMemFile*)hm_get(file_cache, filename);
    if (!file) {
        send(client_sock, "FAILURE File not found on this server.\n", 38, 0);
        return;
    }

    if (!file->undo_backup) {
        send(client_sock, "FAILURE No previous change to undo for this file.\n", 51, 0);
        return;
    }

    // Check if last operation was an undo
    if (file->last_op_was_undo) {
        send(client_sock, "FAILURE Only one level undo supported, no writes since last undo.\n", 67, 0);
        printf("WARN: UNDO rejected for file '%s' - consecutive undo attempt.\n", filename);
        return;
    }

    // Swap the current content with the backup
    printf("INFO: Performing UNDO on file '%s'.\n", filename);
    FileContent* temp = file->content;
    file->content = file->undo_backup;
    file->undo_backup = temp; // The reverted content is now the new backup

    // Set the flag to indicate last operation was an undo
    file->last_op_was_undo = 1;

    // Persist the reverted content to disk
    char filepath[MAX_PATH_LEN];
    snprintf(filepath, sizeof(filepath), "%s/%s", global_storage_dir, filename);

    if (save_file_to_disk(filepath, file) == 0) {
        send(client_sock, "SUCCESS Undo successful.\n", 25, 0);
    } else {
        send(client_sock, "FAILURE Could not save reverted file to disk.\n", 46, 0);
    }
}

void handle_client_stream(int client_sock, const char* filename) {
    InMemFile* file = (InMemFile*)hm_get(file_cache, filename);
    if (!file) {
        // We don't need to send a complex message, just closing the connection is enough
        // for the client to know something is wrong.
        return;
    }

    printf("LOG: Streaming content of '%s' to client socket %d.\n", filename, client_sock);

    SentenceNode* current_sentence = file->content->head_sentence;
    while (current_sentence) {
        WordNode* current_word = current_sentence->head_word;
        while (current_word) {
            char word_buffer[MAX_WORD_LEN + 2]; // +1 for space, +1 for null terminator
            snprintf(word_buffer, sizeof(word_buffer), "%s ", current_word->word);

            // Send the word. If send fails, the client has disconnected.
            if (send(client_sock, word_buffer, strlen(word_buffer), 0) < 0) {
                printf("WARN: Client on socket %d disconnected during stream.\n", client_sock);
                return; // Stop streaming
            }
            usleep(100000);
            current_word = current_word->next;
        }
        current_sentence = current_sentence->next;
    }
    printf("LOG: Finished streaming '%s' to client socket %d.\n", filename, client_sock);
}

// Check if any sentence in the file is currently locked
int is_file_locked(const char* filename) {
    InMemFile* file = (InMemFile*)hm_get(file_cache, filename);
    if (!file) {
        return 0; // File not found, consider it not locked
    }

    SentenceNode* current_sentence = file->content->head_sentence;
    while (current_sentence) {
        // Try to lock the sentence (non-blocking)
        int lock_result = pthread_mutex_trylock(&current_sentence->lock);
        
        if (lock_result != 0) {
            // This sentence is locked
            return 1;
        } else {
            // We successfully locked it, so unlock immediately
            pthread_mutex_unlock(&current_sentence->lock);
        }
        
        current_sentence = current_sentence->next;
    }
    
    return 0; // No sentences are locked
}

// Debug function to print file structure in linked list form
void print_file_structure(const char* filename, const char* operation) {
    InMemFile* file = (InMemFile*)hm_get(file_cache, filename);
    if (!file) {
        printf("\n=== [DEBUG %s] File '%s' not found ===\n", operation, filename);
        return;
    }
    
    printf("\n=== [DEBUG %s] File Structure for '%s' ===\n", operation, filename);
    printf("Total sentences: %d\n", file->content->sentence_count);
    
    SentenceNode* current_sentence = file->content->head_sentence;
    int sentence_idx = 0;
    
    while (current_sentence) {
        printf("Sentence %d (word_count=%d):\n", sentence_idx, current_sentence->word_count);
        
        WordNode* current_word = current_sentence->head_word;
        int word_idx = 0;
        
        while (current_word) {
            printf("  [%d] word=\"%s\" trailing_spaces=%d", 
                   word_idx, current_word->word, current_word->trailing_spaces);
            
            // Mark if it's a delimiter
            if (strlen(current_word->word) == 1 && is_sentence_delimiter(current_word->word[0])) {
                printf(" (DELIMITER)");
            }
            printf("\n");
            
            current_word = current_word->next;
            word_idx++;
        }
        
        // Show the rendered sentence
        char* rendered = sentence_to_string(current_sentence);
        printf("  Rendered: \"%s\"\n", rendered ? rendered : "(null)");
        if (rendered) free(rendered);
        
        current_sentence = current_sentence->next;
        sentence_idx++;
    }
    
    // Show complete file rendering
    char* full_content = file_content_to_string(file->content);
    printf("Complete file: \"%s\"\n", full_content ? full_content : "(null)");
    if (full_content) free(full_content);
    
    printf("=== [DEBUG %s END] ===\n\n", operation);
}
//############## LLM Generated Code #######