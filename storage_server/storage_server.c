// File: docs++/storage_server/storage_server.c
//############## LLM Generated Code #######
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <sys/stat.h> // For mkdir
#include <pthread.h>
#include <netinet/tcp.h> // <--- ADD THIS HEADER
#include "../common/common.h"
#include "../common/common_utils.h"
#include "ss_utils.h"

// --- Configuration ---
// SS_IP will be auto-detected or passed as argument
// #define SS_CLIENT_PORT 9090  // Now taken as command-line argument
// #define global_storage_dir "ss_storage_9090" // Now taken as command-line argument

// --- Global Variables ---
int nm_sock_global; // To allow client handlers to talk to NM if needed
int global_client_port; // Global port for client connections
char global_storage_dir[MAX_PATH_LEN]; // Global storage directory
char nm_ip_addr[INET_ADDRSTRLEN]; // Name Server IP address
char ss_ip_addr[INET_ADDRSTRLEN]; // This Storage Server's IP address

// --- Forward Declarations ---
void *listen_for_nm_commands(void *arg);
void *listen_for_clients(void *arg);
void *handle_client_connection(void *socket_desc);

// --- Main Function ---
int main(int argc, char *argv[])
{
    // Parse command-line arguments
    if (argc < 3 || argc > 5) {
        fprintf(stderr, "Usage: %s <client_port> <storage_directory> [nm_ip] [ss_ip]\n", argv[0]);
        fprintf(stderr, "  <client_port>       : Port for clients to connect to this SS\n");
        fprintf(stderr, "  <storage_directory> : Directory to store files\n");
        fprintf(stderr, "  [nm_ip]            : Name Server IP (default: 127.0.0.1)\n");
        fprintf(stderr, "  [ss_ip]            : This SS's IP to register (default: auto-detect)\n");
        fprintf(stderr, "Example: %s 9090 ss_storage_9090\n", argv[0]);
        fprintf(stderr, "Example: %s 9090 ss_storage_9090 192.168.1.100\n", argv[0]);
        fprintf(stderr, "Example: %s 9090 ss_storage_9090 192.168.1.100 192.168.1.101\n", argv[0]);
        return 1;
    }

    global_client_port = atoi(argv[1]);
    strncpy(global_storage_dir, argv[2], MAX_PATH_LEN - 1);
    global_storage_dir[MAX_PATH_LEN - 1] = '\0';

    // Name Server IP (default to localhost)
    if (argc >= 4) {
        strncpy(nm_ip_addr, argv[3], INET_ADDRSTRLEN - 1);
        nm_ip_addr[INET_ADDRSTRLEN - 1] = '\0';
    } else {
        strcpy(nm_ip_addr, "127.0.0.1");
    }

    // This Storage Server's IP (default to auto-detect or localhost)
    if (argc >= 5) {
        strncpy(ss_ip_addr, argv[4], INET_ADDRSTRLEN - 1);
        ss_ip_addr[INET_ADDRSTRLEN - 1] = '\0';
    } else {
        strcpy(ss_ip_addr, "127.0.0.1"); // Will be auto-detected after connecting to NM
    }

    if (global_client_port <= 1024 || global_client_port > 65535) {
        fprintf(stderr, "Error: Port must be between 1025 and 65535\n");
        return 1;
    }

    printf("Starting Storage Server on port %d with storage directory '%s'\n", 
           global_client_port, global_storage_dir);
    printf("Name Server IP: %s:%d\n", nm_ip_addr, NM_PORT);
    printf("This SS will register as: %s:%d\n", ss_ip_addr, global_client_port);

    // Create storage directory if it doesn't exist
    mkdir(global_storage_dir, 0777);

    // Initialize in-memory file cache from disk
    ss_init(global_storage_dir);

    printf("Storage Server starting...\n");

    // --- Connect to Name Server ---
    struct sockaddr_in nm_addr;
    nm_sock_global = socket(AF_INET, SOCK_STREAM, 0);
    if (nm_sock_global == -1)
    {
        perror("Could not create NM socket");
        return 1;
    }

    nm_addr.sin_family = AF_INET;
    nm_addr.sin_port = htons(NM_PORT);
    if (inet_pton(AF_INET, nm_ip_addr, &nm_addr.sin_addr) <= 0)
    {
        perror("Invalid NM address");
        close(nm_sock_global);
        return 1;
    }

    if (connect(nm_sock_global, (struct sockaddr *)&nm_addr, sizeof(nm_addr)) < 0)
    {
        perror("Connect to Name Server failed");
        close(nm_sock_global);
        return 1;
    }
    printf("Connected to Name Server.\n");

    // Auto-detect this SS's IP if not explicitly provided
    if (strcmp(ss_ip_addr, "127.0.0.1") == 0 && strcmp(nm_ip_addr, "127.0.0.1") != 0) {
        // Get the local IP address used to connect to NM
        struct sockaddr_in local_addr;
        socklen_t addr_len = sizeof(local_addr);
        if (getsockname(nm_sock_global, (struct sockaddr*)&local_addr, &addr_len) == 0) {
            inet_ntop(AF_INET, &local_addr.sin_addr, ss_ip_addr, INET_ADDRSTRLEN);
            printf("Auto-detected SS IP: %s\n", ss_ip_addr);
        }
    }

    // --- Register with Name Server ---
    char message[MAX_MSG_LEN];
    snprintf(message, sizeof(message), "%s %s %d", CMD_SS_REGISTER, ss_ip_addr, global_client_port);
    if (send(nm_sock_global, message, strlen(message), 0) < 0)
    {
        perror("Send registration failed");
        close(nm_sock_global);
        return 1;
    }
    printf("Registration message sent: %s %s %d\n", CMD_SS_REGISTER, ss_ip_addr, global_client_port);

    // --- Start Listener Threads ---
    pthread_t nm_thread, client_thread;

    // Thread 1: Listen for commands from the Name Server
    if (pthread_create(&nm_thread, NULL, listen_for_nm_commands, (void *)&nm_sock_global) < 0)
    {
        perror("Could not create NM listener thread");
        return 1;
    }

    // Thread 2: Listen for connections from clients
    if (pthread_create(&client_thread, NULL, listen_for_clients, NULL) < 0)
    {
        perror("Could not create client listener thread");
        return 1;
    }

    // Wait for threads to complete (they won't in this design)
    pthread_join(nm_thread, NULL);
    pthread_join(client_thread, NULL);

    printf("Storage Server shutting down.\n");
    close(nm_sock_global);
    hm_destroy(file_cache, free_in_mem_file);
    return 0;
}

// --- Thread for NM Communication ---
void *listen_for_nm_commands(void *arg)
{
    int nm_sock = *(int *)arg;
    char buffer[MAX_MSG_LEN];
    int read_size;

    printf("Now listening for commands from the Name Server...\n");

    while ((read_size = recv(nm_sock, buffer, sizeof(buffer) - 1, 0)) > 0)
    {
        buffer[read_size] = '\0';
        printf("DEBUG: Received %d bytes from NM: %.*s\n", read_size, 
               (read_size > 100 ? 100 : read_size), buffer);
        
        char command[64], filename[MAX_PATH_LEN];  // Increased from 32 to 64 for long commands
        sscanf(buffer, "%s %s", command, filename);
        printf("DEBUG: Parsed command='%s', filename='%s'\n", command, filename);

        char filepath[MAX_PATH_LEN + 100];
        snprintf(filepath, sizeof(filepath), "%s/%s", global_storage_dir, filename);

        if (strcmp(command, REQ_CREATE) == 0)
        {
            // Ensure parent directory exists
            char parent_dir[MAX_PATH_LEN];
            snprintf(parent_dir, sizeof(parent_dir), "%s", filepath);
            char* last_slash = strrchr(parent_dir, '/');
            if (last_slash && last_slash != parent_dir) {
                *last_slash = '\0';
                char mkdir_cmd[MAX_PATH_LEN + 50];
                snprintf(mkdir_cmd, sizeof(mkdir_cmd), "mkdir -p \"%s\"", parent_dir);
                system(mkdir_cmd);
            }
            
            FILE *fp = fopen(filepath, "w");
            if (fp)
            {
                fclose(fp);
                // Create an empty in-memory representation
                InMemFile *new_file = malloc(sizeof(InMemFile));
                new_file->content = create_file_content();
                new_file->undo_backup = NULL;
                new_file->last_op_was_undo = 0; // Initialize undo flag
                hm_put(file_cache, filename, new_file);

                send(nm_sock, RESP_SUCCESS, strlen(RESP_SUCCESS), 0);
                printf("CMD: Created file '%s'\n", filename);
            }
            else
            {
                send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                printf("CMD: FAILED to create file '%s'\n", filename);
            }
        }
        else if (strcmp(command, REQ_CREATE_WITH_CONTENT) == 0)
        {
            // Format: REQ_CREATE_WITH_CONTENT <filename>\n<content>
            // Content follows the command on subsequent lines
            char* content_start = strchr(buffer, '\n');
            if (content_start) {
                content_start++; // Skip newline
                
                // Ensure parent directory exists
                char parent_dir[MAX_PATH_LEN];
                snprintf(parent_dir, sizeof(parent_dir), "%s", filepath);
                char* last_slash = strrchr(parent_dir, '/');
                if (last_slash && last_slash != parent_dir) {
                    *last_slash = '\0';
                    char mkdir_cmd[MAX_PATH_LEN + 50];
                    snprintf(mkdir_cmd, sizeof(mkdir_cmd), "mkdir -p \"%s\"", parent_dir);
                    system(mkdir_cmd);
                }
                
                // Write content to file
                FILE *fp = fopen(filepath, "w");
                if (fp) {
                    fprintf(fp, "%s", content_start);
                    fclose(fp);
                    
                    // Load into in-memory cache
                    InMemFile* file_data = load_file_from_disk(filepath);
                    if (file_data) {
                        hm_put(file_cache, filename, file_data);
                        send(nm_sock, RESP_SUCCESS, strlen(RESP_SUCCESS), 0);
                        printf("CMD: Created file '%s' with content (%zu bytes)\n", filename, strlen(content_start));
                    } else {
                        send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                        printf("CMD: Created file but failed to load into cache: '%s'\n", filename);
                    }
                } else {
                    send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                    printf("CMD: FAILED to create file with content '%s'\n", filename);
                }
            } else {
                send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                printf("CMD: INVALID REQ_CREATE_WITH_CONTENT format\n");
            }
        }
        else if (strcmp(command, REQ_DELETE) == 0)
        {
            // Check if any sentence in the file is currently locked
            if (is_file_locked(filename)) {
                char error_msg[MAX_MSG_LEN];
                snprintf(error_msg, sizeof(error_msg), "FAILURE File is currently being edited. Cannot delete.");
                send(nm_sock, error_msg, strlen(error_msg), 0);
                printf("CMD: FAILED to delete file '%s' - file is locked\n", filename);
            }
            else if (remove(filepath) == 0)
            {
                // Remove from in-memory cache
                void *val = hm_get(file_cache, filename);
                hm_remove(file_cache, filename);
                free_in_mem_file(val);

                send(nm_sock, RESP_SUCCESS, strlen(RESP_SUCCESS), 0);
                printf("CMD: Deleted file '%s'\n", filename);
            }
            else
            {
                send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                printf("CMD: FAILED to delete file '%s'\n", filename);
            }
        }
        else if (strcmp(command, REQ_GET_CONTENT) == 0) { 
            printf("CMD: Received content request for '%s'\n", filename);
            InMemFile* file = (InMemFile*)hm_get(file_cache, filename);
            if (!file) {
                // Send failure if file not found on this SS
                send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
            } else {
                char* content_str = file_content_to_string(file->content);
                if (!content_str) {
                    send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                } else {
                    // Send SUCCESS header followed by the content
                    char response[MAX_MSG_LEN * 2]; // Use a larger buffer
                    snprintf(response, sizeof(response), "%s\n%s", RESP_SUCCESS, content_str);
                    send(nm_sock, response, strlen(response), 0);
                    free(content_str);
                }
            }
        }
        else if (strcmp(command, REQ_CREATE_FOLDER) == 0) {
            // Create a folder in the storage directory
            char folderpath[MAX_PATH_LEN];
            snprintf(folderpath, sizeof(folderpath), "%s/%s", global_storage_dir, filename);
            
            // Create folder with mkdir -p equivalent (recursive)
            char mkdir_cmd[MAX_PATH_LEN + 50];
            snprintf(mkdir_cmd, sizeof(mkdir_cmd), "mkdir -p \"%s\"", folderpath);
            
            if (system(mkdir_cmd) == 0) {
                send(nm_sock, RESP_SUCCESS, strlen(RESP_SUCCESS), 0);
                printf("CMD: Created folder '%s'\n", filename);
            } else {
                send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                printf("CMD: FAILED to create folder '%s'\n", filename);
            }
        }
        else if (strcmp(command, REQ_MOVE) == 0) {
            // Parse: REQ_MOVE <old_filename> <new_filename>
            char old_filename[MAX_PATH_LEN], new_filename[MAX_PATH_LEN];
            if (sscanf(buffer, "%*s %s %s", old_filename, new_filename) == 2) {
                char old_path[MAX_PATH_LEN], new_path[MAX_PATH_LEN];
                snprintf(old_path, sizeof(old_path), "%s/%s", global_storage_dir, old_filename);
                snprintf(new_path, sizeof(new_path), "%s/%s", global_storage_dir, new_filename);
                
                // Ensure parent directory of destination exists
                char parent_dir[MAX_PATH_LEN];
                snprintf(parent_dir, sizeof(parent_dir), "%s/%s", global_storage_dir, new_filename);
                char* last_slash = strrchr(parent_dir, '/');
                if (last_slash) {
                    *last_slash = '\0';
                    char mkdir_cmd[MAX_PATH_LEN + 50];
                    snprintf(mkdir_cmd, sizeof(mkdir_cmd), "mkdir -p \"%s\"", parent_dir);
                    system(mkdir_cmd);
                }
                
                // Move the file
                if (rename(old_path, new_path) == 0) {
                    // Update in-memory cache
                    InMemFile* file = (InMemFile*)hm_get(file_cache, old_filename);
                    if (file) {
                        hm_remove(file_cache, old_filename);
                        hm_put(file_cache, new_filename, file);
                    }
                    
                    send(nm_sock, RESP_SUCCESS, strlen(RESP_SUCCESS), 0);
                    printf("CMD: Moved file '%s' to '%s'\n", old_filename, new_filename);
                } else {
                    send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                    printf("CMD: FAILED to move file '%s' to '%s'\n", old_filename, new_filename);
                }
            } else {
                send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                printf("CMD: INVALID move command format\n");
            }
        }
        else if (strcmp(command, REQ_CHECKPOINT) == 0) {
            // Parse: REQ_CHECKPOINT <filename> <tag>
            char tag[MAX_CHECKPOINT_TAG_LEN];
            if (sscanf(buffer, "%*s %s %s", filename, tag) == 2) {
                InMemFile* file = (InMemFile*)hm_get(file_cache, filename);
                if (file && file->content) {
                    // Create checkpoint directory if it doesn't exist
                    char checkpoint_dir[MAX_PATH_LEN];
                    snprintf(checkpoint_dir, sizeof(checkpoint_dir), "%s/.checkpoints", global_storage_dir);
                    char mkdir_cmd[MAX_PATH_LEN + 50];
                    snprintf(mkdir_cmd, sizeof(mkdir_cmd), "mkdir -p \"%s\"", checkpoint_dir);
                    system(mkdir_cmd);
                    
                    // Create checkpoint file with tag
                    char checkpoint_path[MAX_PATH_LEN];
                    snprintf(checkpoint_path, sizeof(checkpoint_path), "%s/%s.%s", 
                            checkpoint_dir, filename, tag);
                    
                    // Replace '/' in filename with '_' for checkpoint file
                    for (int i = 0; checkpoint_path[i]; i++) {
                        if (checkpoint_path[i] == '/' && i > strlen(checkpoint_dir)) {
                            checkpoint_path[i] = '_';
                        }
                    }
                    
                    // Save current content as checkpoint
                    InMemFile checkpoint_copy;
                    checkpoint_copy.content = clone_file_content(file->content);
                    checkpoint_copy.undo_backup = NULL;
                    
                    if (save_file_to_disk(checkpoint_path, &checkpoint_copy) == 0) {
                        free_file_content(checkpoint_copy.content);
                        send(nm_sock, RESP_SUCCESS, strlen(RESP_SUCCESS), 0);
                        printf("CMD: Created checkpoint '%s' for file '%s'\n", tag, filename);
                    } else {
                        if (checkpoint_copy.content) free_file_content(checkpoint_copy.content);
                        send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                        printf("CMD: FAILED to create checkpoint '%s' for '%s'\n", tag, filename);
                    }
                } else {
                    send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                    printf("CMD: File '%s' not found for checkpoint\n", filename);
                }
            } else {
                send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
            }
        }
        else if (strcmp(command, REQ_VIEWCHECKPOINT) == 0) {
            // Parse: REQ_VIEWCHECKPOINT <filename> <tag>
            char tag[MAX_CHECKPOINT_TAG_LEN];
            if (sscanf(buffer, "%*s %s %s", filename, tag) == 2) {
                char checkpoint_dir[MAX_PATH_LEN];
                snprintf(checkpoint_dir, sizeof(checkpoint_dir), "%s/.checkpoints", global_storage_dir);
                
                char checkpoint_path[MAX_PATH_LEN];
                snprintf(checkpoint_path, sizeof(checkpoint_path), "%s/%s.%s", 
                        checkpoint_dir, filename, tag);
                
                // Replace '/' with '_'
                for (int i = 0; checkpoint_path[i]; i++) {
                    if (checkpoint_path[i] == '/' && i > strlen(checkpoint_dir)) {
                        checkpoint_path[i] = '_';
                    }
                }
                
                // Load checkpoint file
                InMemFile* checkpoint = load_file_from_disk(checkpoint_path);
                if (checkpoint && checkpoint->content) {
                    char* content_str = file_content_to_string(checkpoint->content);
                    if (content_str) {
                        char response[MAX_MSG_LEN * 2];
                        snprintf(response, sizeof(response), "%s\n%s", RESP_SUCCESS, content_str);
                        send(nm_sock, response, strlen(response), 0);
                        free(content_str);
                        printf("CMD: Sent checkpoint '%s' content for '%s'\n", tag, filename);
                    } else {
                        send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                    }
                    free_in_mem_file(checkpoint);
                } else {
                    send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                    printf("CMD: Checkpoint '%s' not found for '%s'\n", tag, filename);
                }
            } else {
                send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
            }
        }
        else if (strcmp(command, REQ_REVERT) == 0) {
            // Parse: REQ_REVERT <filename> <tag>
            char tag[MAX_CHECKPOINT_TAG_LEN];
            if (sscanf(buffer, "%*s %s %s", filename, tag) == 2) {
                char checkpoint_dir[MAX_PATH_LEN];
                snprintf(checkpoint_dir, sizeof(checkpoint_dir), "%s/.checkpoints", global_storage_dir);
                
                char checkpoint_path[MAX_PATH_LEN];
                snprintf(checkpoint_path, sizeof(checkpoint_path), "%s/%s.%s", 
                        checkpoint_dir, filename, tag);
                
                // Replace '/' with '_'
                for (int i = 0; checkpoint_path[i]; i++) {
                    if (checkpoint_path[i] == '/' && i > strlen(checkpoint_dir)) {
                        checkpoint_path[i] = '_';
                    }
                }
                
                // Load checkpoint
                InMemFile* checkpoint = load_file_from_disk(checkpoint_path);
                if (checkpoint && checkpoint->content) {
                    // Replace current file content with checkpoint
                    InMemFile* current_file = (InMemFile*)hm_get(file_cache, filename);
                    if (current_file) {
                        // Free old content
                        if (current_file->content) free_file_content(current_file->content);
                        if (current_file->undo_backup) free_file_content(current_file->undo_backup);
                        
                        // Set new content from checkpoint
                        current_file->content = checkpoint->content;
                        current_file->undo_backup = NULL;
                        checkpoint->content = NULL;  // Prevent double free
                        
                        // Save to disk
                        char filepath[MAX_PATH_LEN];
                        snprintf(filepath, sizeof(filepath), "%s/%s", global_storage_dir, filename);
                        if (save_file_to_disk(filepath, current_file) == 0) {
                            send(nm_sock, RESP_SUCCESS, strlen(RESP_SUCCESS), 0);
                            printf("CMD: Reverted file '%s' to checkpoint '%s'\n", filename, tag);
                        } else {
                            send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                            printf("CMD: FAILED to save reverted file '%s'\n", filename);
                        }
                    } else {
                        send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                        printf("CMD: Current file '%s' not found in cache\n", filename);
                    }
                    free_in_mem_file(checkpoint);
                } else {
                    send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                    printf("CMD: Checkpoint '%s' not found for '%s'\n", tag, filename);
                }
            } else {
                send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
            }
        }
        else if (strcmp(command, REQ_GET_CHECKPOINT) == 0) {
            // Parse: REQ_GET_CHECKPOINT <filename> <tag>
            char tag[MAX_CHECKPOINT_TAG_LEN];
            if (sscanf(buffer, "%*s %s %s", filename, tag) == 2) {
                char checkpoint_dir[MAX_PATH_LEN];
                snprintf(checkpoint_dir, sizeof(checkpoint_dir), "%s/.checkpoints", global_storage_dir);
                
                char checkpoint_path[MAX_PATH_LEN];
                snprintf(checkpoint_path, sizeof(checkpoint_path), "%s/%s.%s", 
                        checkpoint_dir, filename, tag);
                
                // Replace '/' with '_'
                for (int i = 0; checkpoint_path[i]; i++) {
                    if (checkpoint_path[i] == '/' && i > strlen(checkpoint_dir)) {
                        checkpoint_path[i] = '_';
                    }
                }
                
                // Load checkpoint
                InMemFile* checkpoint = load_file_from_disk(checkpoint_path);
                if (checkpoint && checkpoint->content) {
                    // Convert content to string
                    char* content_str = file_content_to_string(checkpoint->content);
                    if (!content_str) {
                        send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                        free_in_mem_file(checkpoint);
                    } else {
                        // Send SUCCESS header followed by the content
                        char response[MAX_MSG_LEN * 2];
                        snprintf(response, sizeof(response), "%s\n%s", RESP_SUCCESS, content_str);
                        send(nm_sock, response, strlen(response), 0);
                        
                        printf("CMD: Sent checkpoint '%s' for '%s' (%zu bytes)\n", 
                               tag, filename, strlen(content_str));
                        free(content_str);
                        free_in_mem_file(checkpoint);
                    }
                } else {
                    send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                    printf("CMD: Checkpoint '%s' not found for '%s'\n", tag, filename);
                }
            } else {
                send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
            }
        }
        else if (strcmp(command, REQ_CREATE_CHECKPOINT_WITH_CONTENT) == 0) {
            // Parse: REQ_CREATE_CHECKPOINT_WITH_CONTENT <filename> <tag>\n<content>
            // Content follows the command line
            char tag[MAX_CHECKPOINT_TAG_LEN];
            char first_line[MAX_MSG_LEN];
            
            // Find the newline separating command from content
            char* content_start = strchr(buffer, '\n');
            if (content_start) {
                // Copy first line for parsing
                int first_line_len = content_start - buffer;
                strncpy(first_line, buffer, first_line_len);
                first_line[first_line_len] = '\0';
                content_start++; // Skip newline to point to content
                
                if (sscanf(first_line, "%*s %s %s", filename, tag) == 2) {
                    // Create checkpoint directory if needed
                    char checkpoint_dir[MAX_PATH_LEN];
                    snprintf(checkpoint_dir, sizeof(checkpoint_dir), "%s/.checkpoints", global_storage_dir);
                    mkdir(checkpoint_dir, 0755);
                    
                    char checkpoint_path[MAX_PATH_LEN];
                    snprintf(checkpoint_path, sizeof(checkpoint_path), "%s/%s.%s", 
                            checkpoint_dir, filename, tag);
                    
                    // Replace '/' with '_' in filename part only
                    char* filename_part = checkpoint_path + strlen(checkpoint_dir) + 1;
                    for (int i = 0; filename_part[i]; i++) {
                        if (filename_part[i] == '/') {
                            filename_part[i] = '_';
                        }
                    }
                    
                    // Write content to checkpoint file
                    FILE* fp = fopen(checkpoint_path, "w");
                    if (fp) {
                        int content_len = strlen(content_start);
                        fwrite(content_start, 1, content_len, fp);
                        fclose(fp);
                        send(nm_sock, RESP_SUCCESS, strlen(RESP_SUCCESS), 0);
                        printf("CMD: Created checkpoint '%s' for '%s' (%d bytes)\n", 
                               tag, filename, content_len);
                    } else {
                        send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                        printf("CMD: FAILED to create checkpoint file\n");
                    }
                } else {
                    send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                    printf("CMD: INVALID parse for checkpoint creation\n");
                }
            } else {
                send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                printf("CMD: INVALID REQ_CREATE_CHECKPOINT_WITH_CONTENT format - no newline\n");
            }
        }
        else if (strcmp(command, REQ_DELETE_CHECKPOINT) == 0) {
            // Parse: REQ_DELETE_CHECKPOINT <filename> <tag>
            char tag[MAX_CHECKPOINT_TAG_LEN];
            if (sscanf(buffer, "%*s %s %s", filename, tag) == 2) {
                char checkpoint_dir[MAX_PATH_LEN];
                snprintf(checkpoint_dir, sizeof(checkpoint_dir), "%s/.checkpoints", global_storage_dir);
                
                char checkpoint_path[MAX_PATH_LEN];
                snprintf(checkpoint_path, sizeof(checkpoint_path), "%s/%s.%s", 
                        checkpoint_dir, filename, tag);
                
                // Replace '/' with '_'
                for (int i = 0; checkpoint_path[i]; i++) {
                    if (checkpoint_path[i] == '/' && i > strlen(checkpoint_dir)) {
                        checkpoint_path[i] = '_';
                    }
                }
                
                // Delete checkpoint file
                if (unlink(checkpoint_path) == 0) {
                    send(nm_sock, RESP_SUCCESS, strlen(RESP_SUCCESS), 0);
                    printf("CMD: Deleted checkpoint '%s' for '%s'\n", tag, filename);
                } else {
                    send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                    printf("CMD: FAILED to delete checkpoint '%s' for '%s'\n", tag, filename);
                }
            } else {
                send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
            }
        }
    }

    if (read_size == 0)
    {
        printf("Name Server disconnected. Shutting down.\n");
        exit(1); // If NM goes down, SS should stop
    }
    else if (read_size == -1)
    {
        perror("recv from NM failed");
    }
    return NULL;
}

// --- Thread for Listening for Clients ---
void *listen_for_clients(void *arg)
{
    int server_sock, client_sock;
    struct sockaddr_in server_addr, client_addr;
    socklen_t client_len = sizeof(struct sockaddr_in);

    server_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (server_sock == -1)
    {
        perror("Could not create client socket");
        exit(1);
    }

    // Enable SO_REUSEADDR to avoid "Address already in use" errors
    int reuse = 1;
    if (setsockopt(server_sock, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        perror("setsockopt(SO_REUSEADDR) failed");
    }

    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(global_client_port);

    if (bind(server_sock, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0)
    {
        perror("Client listener bind failed");
        exit(1);
    }

    listen(server_sock, 10);
    printf("Storage Server listening for clients on port %d...\n", global_client_port);

    while ((client_sock = accept(server_sock, (struct sockaddr *)&client_addr, &client_len)))
    {
        char client_ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, INET_ADDRSTRLEN);
        printf("Accepted connection from client %s:%d\n", client_ip, ntohs(client_addr.sin_port));

        // --- NEW: DISABLE NAGLE'S ALGORITHM ---
        int flag = 1;
        if (setsockopt(client_sock, IPPROTO_TCP, TCP_NODELAY, (char *)&flag, sizeof(int)) < 0)
        {
            perror("setsockopt(TCP_NODELAY) failed");
            // Continue without it, but it might hang
        }
        // --- END OF NEW BLOCK ---

        pthread_t conn_thread;
        int *new_sock_ptr = malloc(sizeof(int));
        *new_sock_ptr = client_sock;
        if (pthread_create(&conn_thread, NULL, handle_client_connection, (void *)new_sock_ptr) < 0)
        {
            perror("Could not create client handler thread");
            free(new_sock_ptr);
        }
        pthread_detach(conn_thread); // Detach thread for automatic cleanup
    }

    if (client_sock < 0)
    {
        perror("Client accept failed");
    }
    return NULL;
}

// --- Thread for Handling a Single Client Connection ---
void *handle_client_connection(void *socket_desc)
{
    int sock = *(int *)socket_desc;
    char buffer[MAX_MSG_LEN];
    int read_size;

    // The first message from the client determines the operation
    if ((read_size = recv(sock, buffer, sizeof(buffer) - 1, 0)) > 0)
    {
        buffer[read_size] = '\0';
        char command[32], filename[MAX_PATH_LEN];
        int sentence_num; // NEW
        // Now parse all three parts
        sscanf(buffer, "%s %s %d", command, filename, &sentence_num);

        printf("LOG: Client request on socket %d: %s\n", sock, buffer);

        if (strcmp(command, "READ") == 0)
        {
            handle_client_read(sock, filename);
        }
        else if (strcmp(command, "WRITE") == 0)
        {
            // Pass the parsed sentence_num to the handler
            handle_client_write(sock, filename, sentence_num, nm_sock_global);
        }
        else if (strcmp(command, "UNDO") == 0)
        {
            handle_client_undo(sock, filename);
        }
        else if (strcmp(command, "STREAM") == 0)
        {
            handle_client_stream(sock, filename);
        }
        else
        {
            send(sock, "FAILURE Invalid command for direct SS connection.", 49, 0);
        }
    }

    if (read_size == 0)
    {
        printf("Client on socket %d disconnected.\n", sock);
    }
    else if (read_size == -1)
    {
        perror("recv from client failed");
    }

    close(sock);
    free(socket_desc);
    return NULL;
}
//############## LLM Generated Code #######