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

    SentenceNode* target_sentence = get_sentence_at_index(file->content, sentence_num);

    // --- CORRECTED LOGIC FOR EMPTY FILES ---
    if (!target_sentence && sentence_num == 0 && file->content->sentence_count == 0) {
        printf("LOG: Creating first sentence for empty file '%s'.\n", filename);
        SentenceNode* new_sentence = create_sentence_node();
        if (!new_sentence) {
            send(client_sock, "FAILURE 10 Internal server error: could not create sentence.\n", 63, 0);
            return;
        }
        add_sentence_to_file(file->content, new_sentence);
        target_sentence = new_sentence;
    } 
    else if (!target_sentence) {
        char err_msg[100];
        snprintf(err_msg, sizeof(err_msg), "FAILURE %d Sentence index out of range.\n", ERR_SENTENCE_INDEX_OUT_OF_RANGE);
        send(client_sock, err_msg, strlen(err_msg), 0);
        return;
    }
    // --- END OF CORRECTED LOGIC ---

    // Lock the sentence
    printf("[SERVER DEBUG] Locking sentence %d...\n", sentence_num);
    pthread_mutex_lock(&target_sentence->lock);
    
    printf("[SERVER DEBUG] Sending lock confirmation...\n");
    send(client_sock, "SUCCESS Sentence locked. Ready for word updates.\n", 50, 0);
    printf("[SERVER DEBUG] Sent lock confirmation.\n");

    // --- ROBUST WRITE LOGIC ---

    // Track if any NEW sentence delimiters were added during this WRITE session
    int new_delimiters_added = 0;
    
    // Loop to receive word updates until "ETIRW"
    while (1) {
        printf("[SERVER DEBUG] Waiting for client update...\n");
        read_size = recv(client_sock, buffer, sizeof(buffer) - 1, 0);
        printf("[SERVER DEBUG] Received client update.\n");

        if (read_size <= 0) {
            printf("[SERVER DEBUG] Client disconnected or recv error. Unlocking sentence.\n");
            pthread_mutex_unlock(&target_sentence->lock); // IMPORTANT: Unlock before exiting
            return;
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

        // Check if we're inserting at/after a word that has a sentence delimiter
        // If so, we need to handle it specially
        char saved_delimiter = '\0';
        WordNode* delimiter_word = NULL;
        int insert_before_delimiter = 0;
        
        // If inserting at position that equals word_count, check if last word has delimiter
        if (word_index == target_sentence->word_count && target_sentence->word_count > 0) {
            WordNode* last_word = get_word_at_index(target_sentence, target_sentence->word_count - 1);
            if (last_word && strlen(last_word->word) > 0) {
                char last_char = last_word->word[strlen(last_word->word) - 1];
                if (is_sentence_delimiter(last_char)) {
                    // We're trying to insert after a word with delimiter
                    // Remove the delimiter from the last word, insert new words after it,
                    // then add delimiter to the last inserted word
                    saved_delimiter = last_char;
                    delimiter_word = last_word;
                    insert_before_delimiter = 1;
                    // Remove delimiter temporarily
                    last_word->word[strlen(last_word->word) - 1] = '\0';
                    // If word is now empty, delete it
                    if (strlen(last_word->word) == 0) {
                        delete_word_from_sentence(target_sentence, target_sentence->word_count - 1);
                        delimiter_word = NULL;
                        word_index = target_sentence->word_count; // word_index stays the same (now pointing after deletion)
                    }
                    // else: word_index stays as word_count, which now correctly points AFTER the delimiter-less word
                }
            }
        }

        // Basic validation (after adjustment)
        if (word_index < 0 || word_index > target_sentence->word_count) {
             send(client_sock, "FAILURE Word index out of range.\n", 33, 0);
             // Restore delimiter if needed
             if (insert_before_delimiter && delimiter_word) {
                 size_t len = strlen(delimiter_word->word);
                 delimiter_word->word[len] = saved_delimiter;
                 delimiter_word->word[len + 1] = '\0';
             }
             continue;
        }

        // Tokenize the multi-word input and insert each word
        char* saveptr;
        char* new_word = strtok_r(word_content, " ", &saveptr);
        WordNode* last_inserted_word = NULL;
        
        while (new_word != NULL) {
            // Check if this new word contains a sentence delimiter
            if (strlen(new_word) > 0) {
                char last_char = new_word[strlen(new_word) - 1];
                if (is_sentence_delimiter(last_char)) {
                    new_delimiters_added = 1;
                }
            }
            
            insert_word_into_sentence(target_sentence, word_index, new_word);
            last_inserted_word = get_word_at_index(target_sentence, word_index);
            word_index++; // Increment index for the next word in the same input line
            new_word = strtok_r(NULL, " ", &saveptr);
        }
        
        // If we removed a delimiter earlier and didn't add new ones, restore it to the last inserted word
        if (insert_before_delimiter && saved_delimiter && !new_delimiters_added && last_inserted_word) {
            size_t len = strlen(last_inserted_word->word);
            if (len < MAX_WORD_LEN - 1) {
                last_inserted_word->word[len] = saved_delimiter;
                last_inserted_word->word[len + 1] = '\0';
            }
            // If we had deleted the delimiter word entirely and the delimiter wasn't on the original word,
            // we've now attached it to the last inserted word
            if (!delimiter_word) {
                // All good, delimiter is on last_inserted_word
            } else {
                // delimiter_word still exists but without delimiter - that's fine too
            }
        } else if (insert_before_delimiter && saved_delimiter && delimiter_word) {
            // We added new delimiters, so restore the original delimiter to its word
            size_t len = strlen(delimiter_word->word);
            delimiter_word->word[len] = saved_delimiter;
            delimiter_word->word[len + 1] = '\0';
        } else if (insert_before_delimiter && saved_delimiter && !delimiter_word) {
            // We deleted the delimiter word and added new delimiters - need to add it back at the end
            char delim_str[2] = {saved_delimiter, '\0'};
            add_word_to_sentence(target_sentence, delim_str);
        }
        
        printf("[SERVER DEBUG] Sending ACK...\n");
        send(client_sock, "ACK\n", 4, 0);
        printf("[SERVER DEBUG] Sent ACK.\n");
    }

    // // --- RE-PARSE THE MODIFIED SENTENCE ---
    // char* modified_sentence_str = sentence_to_string(target_sentence);
    // FileContent* reparsed_content = parse_string_to_file_content(modified_sentence_str);
    // free(modified_sentence_str);

    // SentenceNode* original_node_to_free = NULL;

    // if (reparsed_content && reparsed_content->head_sentence) {
    //     int original_sentence_index = -1;
    //     SentenceNode* current = file->content->head_sentence;
    //     for (int i = 0; current != NULL; i++) {
    //         if (current == target_sentence) {
    //             original_sentence_index = i;
    //             break;
    //         }
    //         current = current->next;
    //     }

    //     if (original_sentence_index != -1) {
    //         // First, UNLINK the old sentence node without freeing it.
    //         original_node_to_free = unlink_sentence_from_file(file->content, original_sentence_index);

    //         // Now, insert the newly parsed sentences back into the file
    //         int insert_index = original_sentence_index;
    //         SentenceNode* sentence_to_insert = reparsed_content->head_sentence;
    //         while (sentence_to_insert) {
    //             SentenceNode* next = sentence_to_insert->next;
    //             sentence_to_insert->next = NULL;
    //             insert_sentence_into_file(file->content, insert_index, sentence_to_insert);
    //             insert_index++;
    //             sentence_to_insert = next;
    //         }
    //         reparsed_content->head_sentence = NULL; 
    //     }
    // }
    // free_file_content(reparsed_content);

    // // --- END OF RE-PARSE LOGIC ---

    // --- RE-PARSE THE MODIFIED SENTENCE (ONLY IF NEW DELIMITERS WERE ADDED) ---
    // Only re-parse if the user inserted new sentence delimiters.
    // This prevents breaking existing delimiters in the sentence.
    SentenceNode* original_node_to_free = NULL;
    
    if (new_delimiters_added) {
        char* modified_sentence_str = sentence_to_string(target_sentence);
        FileContent* reparsed_content = parse_string_to_file_content(modified_sentence_str);
        free(modified_sentence_str);

        if (reparsed_content && reparsed_content->head_sentence) {
            int original_sentence_index = sentence_num;

            // First, UNLINK the old sentence node without freeing it.
            original_node_to_free = unlink_sentence_from_file(file->content, original_sentence_index);

            // Now, insert the newly parsed sentences back into the file
            int insert_index = original_sentence_index;
            SentenceNode* sentence_to_insert = reparsed_content->head_sentence;
            while (sentence_to_insert) {
                SentenceNode* next = sentence_to_insert->next;
                sentence_to_insert->next = NULL; // Detach from the reparsed list
                insert_sentence_into_file(file->content, insert_index, sentence_to_insert);
                insert_index++;
                sentence_to_insert = next;
            }
            // Prevent double-free by nulling the head of the temporary reparsed content
            reparsed_content->head_sentence = NULL;
        }
        // This will now correctly free the temporary reparsed_content wrapper
        free_file_content(reparsed_content);
    }
    // --- END OF RE-PARSE LOGIC ---

    // Unlock the sentence mutex
    printf("[SERVER DEBUG] Unlocking sentence %d...\n", sentence_num);
    pthread_mutex_unlock(&target_sentence->lock);
    printf("[SERVER DEBUG] Unlocked sentence %d.\n", sentence_num);

    // NOW it is safe to free the original sentence node's memory (only if we re-parsed)
    if (original_node_to_free) {
        pthread_mutex_destroy(&original_node_to_free->lock);
        free_word_list(original_node_to_free->head_word);
        free(original_node_to_free);
    }

    // Persist changes to disk
    char filepath[MAX_PATH_LEN];
    snprintf(filepath, sizeof(filepath), "%s/%s", STORAGE_DIR, filename); 
    
    printf("[SERVER DEBUG] Sending final confirmation...\n");
    if (save_file_to_disk(filepath, file) == 0) {
        send(client_sock, "SUCCESS Write complete and saved.\n", 33, 0);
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