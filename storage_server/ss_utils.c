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
#include <time.h>   // For nanosleep

// --- Global Data Definition ---
HashMap* file_cache;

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
    
    // --- COPY-ON-WRITE STRATEGY ---
    // Create a working copy ONLY if the file has content to protect
    // For empty sentences, we work directly on the original
    FileContent* working_copy = NULL;
    SentenceNode* working_sentence = target_sentence; // Default to original
    
    // Only create working copy if the sentence has content (words)
    if (target_sentence->word_count > 0) {
        working_copy = clone_file_content(file->content);
        if (!working_copy) {
            pthread_mutex_unlock(&target_sentence->lock);
            send(client_sock, "FAILURE 10 Internal server error: could not create working copy.\n", 67, 0);
            return;
        }
        
        // Get the target sentence from the working copy
        working_sentence = get_sentence_at_index(working_copy, sentence_num);
        if (!working_sentence) {
            pthread_mutex_unlock(&target_sentence->lock);
            free_file_content(working_copy);
            send(client_sock, "FAILURE 10 Internal server error: could not find sentence in working copy.\n", 77, 0);
            return;
        }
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

        // Map word_index to actual node index (skip delimiter nodes)
        int actual_index = 0;
        int non_delim_count = 0;
        WordNode* current = working_sentence->head_word;
        
        while (current && non_delim_count < word_index) {
            if (strlen(current->word) == 1 && is_sentence_delimiter(current->word[0])) {
                actual_index++; // Skip delimiter node
            } else {
                non_delim_count++;
                actual_index++;
            }
            current = current->next;
        }
        
        // Skip any delimiter nodes at insertion point
        while (current && strlen(current->word) == 1 && is_sentence_delimiter(current->word[0])) {
            actual_index++;
            current = current->next;
        }

        // Parse input: handle multiple spaces and split delimiters
        const char* ptr = word_content;
        int space_count = 0;
        char word_buf[MAX_WORD_LEN];
        int word_buf_idx = 0;
        
        while (*ptr != '\0') {
            if (*ptr == ' ') {
                if (word_buf_idx > 0) {
                    // Save accumulated word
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
                        // Split word and delimiters
                        for (int i = 0; i < len; i++) {
                            if (is_sentence_delimiter(word_buf[i])) {
                                // Save accumulated chars as word
                                if (i > 0) {
                                    char word_part[MAX_WORD_LEN];
                                    strncpy(word_part, word_buf, i);
                                    word_part[i] = '\0';
                                    insert_word_into_sentence(working_sentence, actual_index, word_part);
                                    actual_index++;
                                }
                                // Save delimiter as separate node
                                char delim[2] = {word_buf[i], '\0'};
                                insert_word_into_sentence(working_sentence, actual_index, delim);
                                actual_index++;
                                // Move remaining part to start of buffer
                                memmove(word_buf, word_buf + i + 1, len - i);
                                len = len - i - 1;
                                i = -1; // Reset to check from start
                            }
                        }
                        // Save any remaining part
                        if (strlen(word_buf) > 0) {
                            insert_word_into_sentence(working_sentence, actual_index, word_buf);
                            actual_index++;
                        }
                    } else {
                        // Regular word without delimiter
                        insert_word_into_sentence(working_sentence, actual_index, word_buf);
                        actual_index++;
                    }
                    
                    word_buf_idx = 0;
                    space_count = 1;
                } else {
                    space_count++;
                }
                ptr++;
            } else {
                // Set trailing spaces for previous word
                if (word_buf_idx == 0 && actual_index > 0 && space_count > 0) {
                    WordNode* prev_word = get_word_at_index(working_sentence, actual_index - 1);
                    if (prev_word) {
                        prev_word->trailing_spaces = space_count;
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
                for (int i = 0; i < len; i++) {
                    if (is_sentence_delimiter(word_buf[i])) {
                        if (i > 0) {
                            char word_part[MAX_WORD_LEN];
                            strncpy(word_part, word_buf, i);
                            word_part[i] = '\0';
                            insert_word_into_sentence(working_sentence, actual_index, word_part);
                            actual_index++;
                        }
                        char delim[2] = {word_buf[i], '\0'};
                        insert_word_into_sentence(working_sentence, actual_index, delim);
                        actual_index++;
                        memmove(word_buf, word_buf + i + 1, len - i);
                        len = len - i - 1;
                        i = -1;
                    }
                }
                if (strlen(word_buf) > 0) {
                    insert_word_into_sentence(working_sentence, actual_index, word_buf);
                    actual_index++;
                }
            } else {
                insert_word_into_sentence(working_sentence, actual_index, word_buf);
                actual_index++;
            }
        }
        
        printf("[SERVER DEBUG] Sending ACK...\n");
        send(client_sock, "ACK\n", 4, 0);
        printf("[SERVER DEBUG] Sent ACK.\n");
    }

    // If write was aborted (client disconnected), discard changes
    if (write_aborted) {
        printf("[SERVER DEBUG] Write aborted, discarding changes.\n");
        if (working_copy) {
            free_file_content(working_copy);
        }
        pthread_mutex_unlock(&target_sentence->lock);
        return;
    }

    // --- SPLIT SENTENCE AT DELIMITERS ---
    // Check if sentence contains any delimiter nodes and split accordingly
    FileContent* target_content = working_copy ? working_copy : file->content;
    SentenceNode* sentence_to_process = working_copy ? working_sentence : target_sentence;
    
    // Find delimiter nodes and split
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
        // Convert sentence to string and re-parse to split by delimiters
        char* modified_sentence_str = sentence_to_string(sentence_to_process);
        FileContent* reparsed_content = parse_string_to_file_content(modified_sentence_str);
        free(modified_sentence_str);

        if (reparsed_content && reparsed_content->head_sentence) {
            // Unlink the original sentence
            SentenceNode* old_sentence = unlink_sentence_from_file(target_content, sentence_num);

            // Now, insert the newly parsed sentences back into the target content
            int insert_index = sentence_num;
            SentenceNode* sentence_to_insert = reparsed_content->head_sentence;
            while (sentence_to_insert) {
                SentenceNode* next = sentence_to_insert->next;
                sentence_to_insert->next = NULL; // Detach from the reparsed list
                insert_sentence_into_file(target_content, insert_index, sentence_to_insert);
                insert_index++;
                sentence_to_insert = next;
            }
            // Prevent double-free by nulling the head of the temporary reparsed content
            reparsed_content->head_sentence = NULL;
            
            // Free the old sentence
            if (old_sentence) {
                pthread_mutex_destroy(&old_sentence->lock);
                free_word_list(old_sentence->head_word);
                free(old_sentence);
            }
        }
        // This will now correctly free the temporary reparsed_content wrapper
        free_file_content(reparsed_content);
    }
    // --- END OF RE-PARSE LOGIC ---

    // --- ATOMIC SWAP: Replace original with working copy (if we created one) ---
    if (working_copy) {
        // This is the critical section - we swap the file content atomically
        FileContent* old_content = file->content;
        file->content = working_copy;
        
        // Unlock the sentence in the OLD content (the one we're about to free)
        printf("[SERVER DEBUG] Unlocking sentence %d in old content...\n", sentence_num);
        pthread_mutex_unlock(&target_sentence->lock);
        printf("[SERVER DEBUG] Unlocked sentence %d.\n", sentence_num);
        
        // Free the old content
        free_file_content(old_content);
    } else {
        // No working copy - we modified the original directly
        // Just unlock the sentence
        printf("[SERVER DEBUG] Unlocking sentence %d...\n", sentence_num);
        pthread_mutex_unlock(&target_sentence->lock);
        printf("[SERVER DEBUG] Unlocked sentence %d.\n", sentence_num);
    }

    // Persist changes to disk
    char filepath[MAX_PATH_LEN];
    snprintf(filepath, sizeof(filepath), "%s/%s", STORAGE_DIR, filename); 
    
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

    // Swap the current content with the backup
    printf("INFO: Performing UNDO on file '%s'.\n", filename);
    FileContent* temp = file->content;
    file->content = file->undo_backup;
    file->undo_backup = temp; // The reverted content is now the new backup

    // Persist the reverted content to disk
    char filepath[MAX_PATH_LEN];
    snprintf(filepath, sizeof(filepath), "%s/%s", STORAGE_DIR, filename);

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