// File: docs++/name_server/name_server.c
//############## LLM Generated Code #######
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <time.h>
#include <errno.h> // For errno
#include <ctype.h> // For isspace
#include "../common/common.h"
#include "../common/common_utils.h" // NEW: Include common utilities for file content parsing
#include "ns_utils.h"

// --- Global Data Stores ---
HashMap *client_map;
HashMap *registered_users_map; // Persist all users registered since NM start (online+offline)
HashMap *ss_map;
HashMap *file_map;
HashMap *folder_map;  // Track created folders (foldername -> StorageServerInfo*)

// For Round-Robin SS selection
StorageServerInfo* ss_list[100]; // Static array for simplicity
int ss_count = 0;
int next_ss_idx = 0;
pthread_mutex_t ss_list_lock = PTHREAD_MUTEX_INITIALIZER;

// --- Search Result Cache (LRU) ---
#define CACHE_SIZE 50
typedef struct CacheEntry {
    char key[MAX_PATH_LEN];           // Filename being searched
    FileInfo* cached_file;            // Pointer to FileInfo (not owned by cache)
    time_t last_access;               // Timestamp for LRU eviction
    int valid;                        // 1 if entry is valid, 0 if empty
} CacheEntry;

CacheEntry search_cache[CACHE_SIZE];
pthread_mutex_t cache_lock = PTHREAD_MUTEX_INITIALIZER;

// Initialize cache
void init_cache() {
    pthread_mutex_lock(&cache_lock);
    for (int i = 0; i < CACHE_SIZE; i++) {
        search_cache[i].valid = 0;
        search_cache[i].cached_file = NULL;
        search_cache[i].last_access = 0;
    }
    pthread_mutex_unlock(&cache_lock);
}

// Get from cache (returns NULL if not found or invalid)
FileInfo* cache_get(const char* filename) {
    pthread_mutex_lock(&cache_lock);
    
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (search_cache[i].valid && strcmp(search_cache[i].key, filename) == 0) {
            // Cache hit! Update access time
            search_cache[i].last_access = time(NULL);
            FileInfo* result = search_cache[i].cached_file;
            pthread_mutex_unlock(&cache_lock);
            printf("CACHE HIT: '%s'\n", filename);
            return result;
        }
    }
    
    pthread_mutex_unlock(&cache_lock);
    printf("CACHE MISS: '%s'\n", filename);
    return NULL;
}

// Put into cache (uses LRU eviction)
void cache_put(const char* filename, FileInfo* file) {
    pthread_mutex_lock(&cache_lock);
    
    // Check if already in cache
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (search_cache[i].valid && strcmp(search_cache[i].key, filename) == 0) {
            // Update existing entry
            search_cache[i].cached_file = file;
            search_cache[i].last_access = time(NULL);
            pthread_mutex_unlock(&cache_lock);
            return;
        }
    }
    
    // Find empty slot or LRU slot
    int lru_idx = 0;
    time_t oldest_time = time(NULL);
    int found_empty = 0;
    
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (!search_cache[i].valid) {
            lru_idx = i;
            found_empty = 1;
            break;
        }
        if (search_cache[i].last_access < oldest_time) {
            oldest_time = search_cache[i].last_access;
            lru_idx = i;
        }
    }
    
    // Insert into cache
    strncpy(search_cache[lru_idx].key, filename, MAX_PATH_LEN - 1);
    search_cache[lru_idx].key[MAX_PATH_LEN - 1] = '\0';
    search_cache[lru_idx].cached_file = file;
    search_cache[lru_idx].last_access = time(NULL);
    search_cache[lru_idx].valid = 1;
    
    if (found_empty) {
        printf("CACHE INSERT: '%s' (empty slot)\n", filename);
    } else {
        printf("CACHE INSERT: '%s' (LRU eviction)\n", filename);
    }
    
    pthread_mutex_unlock(&cache_lock);
}

// Invalidate cache entry (called when file is deleted or modified)
void cache_invalidate(const char* filename) {
    pthread_mutex_lock(&cache_lock);
    
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (search_cache[i].valid && strcmp(search_cache[i].key, filename) == 0) {
            search_cache[i].valid = 0;
            search_cache[i].cached_file = NULL;
            printf("CACHE INVALIDATE: '%s'\n", filename);
            pthread_mutex_unlock(&cache_lock);
            return;
        }
    }
    
    pthread_mutex_unlock(&cache_lock);
}

// --- Helper Function Prototypes ---
void free_client_info(void* data) { if(data) free(data); }
void free_ss_info(void* data) { if(data) free(data); }
void free_file_info(void* data); // Definition is in ns_utils.c
AccessPermission get_permission(FileInfo* file, const char* username);
void send_response(int sock, ErrorCode code, const char* message); // Helper for consistent responses
void update_file_metadata(FileInfo* file); // Helper to update file metadata from storage server
FileInfo* get_file_with_cache(const char* filename); // Helper to get file with caching
void format_time_offset(time_t t, const char* fmt, char* buf, size_t bufsize); // Format time with +5.5 hour offset
StorageServerInfo* get_storage_server_for_path(const char* path); // Get SS for a path based on folder hierarchy

// Command handlers
void handle_client_register(int sock, const char* buffer, char* current_user);
void handle_ss_register(int sock, const char* buffer);
void handle_create(int sock, const char* buffer, const char* user);
void handle_delete(int sock, const char* buffer, const char* user);
void handle_view(int sock, const char* buffer, const char* user);
void handle_info(int sock, const char* buffer, const char* user);
void handle_access(int sock, const char* buffer, const char* user);
void handle_read(int sock, const char* buffer, const char* user); // NEW
void handle_write(int sock, const char* buffer, const char* user); // NEW
void handle_list_users(int sock); // NEW
void handle_undo(int sock, const char* buffer, const char* user); // NEW
void handle_stream(int sock, const char* buffer, const char* user); // NEW
void handle_exec(int sock, const char* buffer, const char* user); // NEW
void handle_create_folder(int sock, const char* buffer, const char* user); // Folder operations
void handle_move(int sock, const char* buffer, const char* user); // Move file to folder
void handle_view_folder(int sock, const char* buffer, const char* user); // View folder contents
void handle_request_access(int sock, const char* buffer, const char* user); // Request access to file
void handle_view_requests(int sock, const char* buffer, const char* user); // View pending requests
void handle_approve_request(int sock, const char* buffer, const char* user); // Approve access request
void handle_deny_request(int sock, const char* buffer, const char* user); // Deny access request
void handle_checkpoint(int sock, const char* buffer, const char* user); // Create checkpoint
void handle_view_checkpoint(int sock, const char* buffer, const char* user); // View checkpoint content
void handle_revert(int sock, const char* buffer, const char* user); // Revert to checkpoint
void handle_list_checkpoints(int sock, const char* buffer, const char* user); // List all checkpoints

// --- Main Connection Handler ---
void *handle_connection(void *socket_desc) {
    int sock = *(int*)socket_desc;
    char buffer[MAX_MSG_LEN];
    char current_user[MAX_USERNAME_LEN] = {0};
    int read_size;

    // --- NEW SIMPLIFIED REGISTRATION LOGIC ---
    // Perform one initial read to get the registration command.
    if ((read_size = recv(sock, buffer, MAX_MSG_LEN - 1, 0)) <= 0) {
        if (read_size == 0) printf("INFO: Connection closed before registration.\n");
        else perror("Initial recv failed");
        close(sock);
        free(socket_desc);
        return 0;
    }
    buffer[read_size] = '\0';

    char command[32];
    sscanf(buffer, "%s", command);

    if (strcmp(command, CMD_CLIENT_REGISTER) == 0) {
        handle_client_register(sock, buffer, current_user);
        // After registration, the thread will continue below to the command loop.
    } else if (strcmp(command, CMD_SS_REGISTER) == 0) {
        handle_ss_register(sock, buffer);
        // The SS handler has its own internal loop and does not return.
        // The thread's job is done, so we clean up and exit.
        free(socket_desc);
        return 0;
    } else {
        printf("WARN: Unrecognized initial command '%s'. Closing connection.\n", command);
        close(sock);
        free(socket_desc);
        return 0;
    }
    // --- END OF NEW LOGIC ---

    // Loop to handle further commands from a registered client
    while ((read_size = recv(sock, buffer, MAX_MSG_LEN - 1, 0)) > 0) {
        buffer[read_size] = '\0';
        char command[32];
        sscanf(buffer, "%s", command);
        
        printf("DEBUG: Client '%s' received command: %s\n", current_user, buffer); // Log client command

        if (strcmp(command, CMD_CREATE) == 0) {
            handle_create(sock, buffer, current_user);
        } else if (strcmp(command, CMD_DELETE) == 0) {
            handle_delete(sock, buffer, current_user);
        } else if (strcmp(command, CMD_VIEW) == 0) {
            handle_view(sock, buffer, current_user);
        } else if (strcmp(command, CMD_INFO) == 0) {
            handle_info(sock, buffer, current_user);
        } else if (strcmp(command, CMD_ADDACCESS) == 0 || strcmp(command, CMD_REMACCESS) == 0) {
            handle_access(sock, buffer, current_user);
        } else if (strcmp(command, CMD_READ) == 0) { // NEW
            handle_read(sock, buffer, current_user);
        } else if (strcmp(command, CMD_WRITE) == 0) { // NEW
            handle_write(sock, buffer, current_user);
        }else if (strcmp(command, CMD_UNDO) == 0) { 
            handle_undo(sock, buffer, current_user);
        }else if (strcmp(command, CMD_STREAM) == 0) { 
            handle_stream(sock, buffer, current_user);
        } else if (strcmp(command, CMD_LIST) == 0) { // NEW
            handle_list_users(sock);
        }
        else if (strcmp(command, CMD_EXEC) == 0) { 
            handle_exec(sock, buffer, current_user);
        }
        else if (strcmp(command, CMD_CREATEFOLDER) == 0) { 
            handle_create_folder(sock, buffer, current_user);
        }
        else if (strcmp(command, CMD_MOVE) == 0) { 
            handle_move(sock, buffer, current_user);
        }
        else if (strcmp(command, CMD_VIEWFOLDER) == 0) { 
            handle_view_folder(sock, buffer, current_user);
        }
        else if (strcmp(command, CMD_REQUESTACCESS) == 0) { 
            handle_request_access(sock, buffer, current_user);
        }
        else if (strcmp(command, CMD_VIEWREQUESTS) == 0) { 
            handle_view_requests(sock, buffer, current_user);
        }
        else if (strcmp(command, CMD_APPROVEREQUEST) == 0) { 
            handle_approve_request(sock, buffer, current_user);
        }
        else if (strcmp(command, CMD_DENYREQUEST) == 0) { 
            handle_deny_request(sock, buffer, current_user);
        }
        else if (strcmp(command, CMD_CHECKPOINT) == 0) { 
            handle_checkpoint(sock, buffer, current_user);
        }
        else if (strcmp(command, CMD_VIEWCHECKPOINT) == 0) { 
            handle_view_checkpoint(sock, buffer, current_user);
        }
        else if (strcmp(command, CMD_REVERT) == 0) { 
            handle_revert(sock, buffer, current_user);
        }
        else if (strcmp(command, CMD_LISTCHECKPOINTS) == 0) { 
            handle_list_checkpoints(sock, buffer, current_user);
        }
        else {
            send_response(sock, ERR_INVALID_COMMAND, "Unknown command.");
        }
    }
    
    // Cleanup on client disconnection
    if (read_size == 0) {
        printf("INFO: Client '%s' disconnected.\n", current_user);
        void* val = hm_get(client_map, current_user);
        if (val) {
            hm_remove(client_map, current_user);
            free_client_info(val);
        }
    } else if (read_size == -1) {
        perror("recv failed");
    }

    free(socket_desc);
    close(sock);
    return 0;
}

// --- Main Function ---
int main() {
    client_map = hm_create();
    registered_users_map = hm_create();
    ss_map = hm_create();
    file_map = hm_create();
    folder_map = hm_create();  // Initialize folder tracking
    init_cache();  // Initialize search result cache
    
    int server_sock;
    struct sockaddr_in server_addr;
    
    server_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (server_sock == -1) { perror("Could not create socket"); return 1; }
    printf("Name Server socket created.\n");

    // Allow socket reuse
    int optval = 1;
    if (setsockopt(server_sock, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval)) < 0) {
        perror("setsockopt failed");
        close(server_sock);
        return 1;
    }

    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(NM_PORT);

    if (bind(server_sock, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("Bind failed"); close(server_sock); return 1;
    }
    printf("Bind successful on port %d.\n", NM_PORT);

    listen(server_sock, 10);
    printf("Name Server waiting for incoming connections...\n");

    while (1) {
        int new_sock;
        if ((new_sock = accept(server_sock, NULL, NULL)) < 0) {
            perror("accept failed");
            continue;
        }
        printf("Connection accepted (socket %d)...\n", new_sock);
        pthread_t conn_thread;
        int *new_sock_ptr = malloc(sizeof(int));
        if (!new_sock_ptr) {
            perror("Failed to allocate socket pointer");
            close(new_sock);
            continue;
        }
        *new_sock_ptr = new_sock;
        if (pthread_create(&conn_thread, NULL, handle_connection, (void*) new_sock_ptr) < 0) {
            perror("Could not create thread");
            free(new_sock_ptr); close(new_sock);
        }
        pthread_detach(conn_thread); // Detach thread to clean up resources automatically
    }
    
    // Cleanup (this part might not be reached in an infinite loop)
    hm_destroy(client_map, free_client_info);
    // persisted registered users map (contains all users that registered since NM start)
    if (registered_users_map) hm_destroy(registered_users_map, free_client_info);
    hm_destroy(ss_map, free_ss_info);
    hm_destroy(file_map, free_file_info);
    close(server_sock);
    return 0;
}


// --- Command Handler Implementations ---

void send_response(int sock, ErrorCode code, const char* message) {
    char response[MAX_MSG_LEN];
    snprintf(response, sizeof(response), "%s %d %s\n", (code == ERR_NONE ? RESP_SUCCESS : RESP_FAILURE), code, message);
    send(sock, response, strlen(response), 0);
    printf("LOG: Sent response to client %d: %s\n", sock, response);
}

void handle_client_register(int sock, const char* buffer, char* current_user) {
    char command[32];
    sscanf(buffer, "%s %s", command, current_user); // current_user is passed by reference

    // Create an entry for the currently online client (this one may be removed on disconnect)
    ClientInfo *new_client = malloc(sizeof(ClientInfo));
    if (!new_client) {
        perror("Failed to allocate ClientInfo");
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Failed to register client.");
        return;
    }
    strcpy(new_client->username, current_user);
    hm_put(client_map, current_user, new_client);

    // Ensure a persistent registration record exists (separate allocation)
    // This map stores all users registered since the Name Server started.
    if (!hm_get(registered_users_map, current_user)) {
        ClientInfo *reg_client = malloc(sizeof(ClientInfo));
        if (reg_client) {
            strcpy(reg_client->username, current_user);
            hm_put(registered_users_map, current_user, reg_client);
        } else {
            // Non-fatal: continue even if persistent registration failed
            perror("Warning: failed to allocate registered user record");
        }
    }

    printf("INFO: Client '%s' registered (socket %d).\n", current_user, sock);
    send_response(sock, ERR_NONE, "Client registered successfully.");
}

void handle_ss_register(int sock, const char* buffer) {
    char command[32], ip[INET_ADDRSTRLEN], ss_key[256];
    int port;
    sscanf(buffer, "%s %s %d", command, ip, &port);

    snprintf(ss_key, sizeof(ss_key), "%s:%d", ip, port);

    // Check if SS already registered (e.g., reconnect)
    StorageServerInfo *existing_ss = (StorageServerInfo*)hm_get(ss_map, ss_key);
    if (existing_ss) {
        printf("INFO: Storage Server %s re-registered. Updating socket FD to %d.\n", ss_key, sock);
        existing_ss->nm_socket_fd = sock; // Update the socket FD
        send_response(sock, ERR_NONE, "Storage Server re-registered successfully.");
    } else {
        StorageServerInfo *new_ss = malloc(sizeof(StorageServerInfo));
        if (!new_ss) {
            perror("Failed to allocate StorageServerInfo");
            send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Failed to register SS.");
            return;
        }
        strcpy(new_ss->ip_addr, ip);
        new_ss->client_port = port;
        new_ss->nm_socket_fd = sock; // This is the socket for NM-SS communication
        
        hm_put(ss_map, ss_key, new_ss);

        pthread_mutex_lock(&ss_list_lock);
        if (ss_count < 100) { // Simple fixed-size list for SS
            ss_list[ss_count++] = new_ss;
            printf("INFO: Storage Server %s registered (socket %d). Total SS: %d.\n", ss_key, sock, ss_count);
            send_response(sock, ERR_NONE, "Storage Server registered successfully.");
        } else {
            printf("WARN: Max storage servers reached. %s not added to round-robin list.\n", ss_key);
            // Note: It's still in the hash map, but won't be picked for new files.
            // A more robust implementation might reject the registration entirely.
            send_response(sock, ERR_SS_UNAVAILABLE, "Max storage servers reached for round-robin.");
        }
        pthread_mutex_unlock(&ss_list_lock);
    }
    // The function's only job is to register the SS.
    // The thread that called this function will now terminate.
    // Communication will be handled by client threads as needed.
}


void handle_create(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN];
    sscanf(buffer, "%*s %s", filename);

    if (hm_get(file_map, filename)) {
        send_response(sock, ERR_FILE_EXISTS, "File already exists.");
        return;
    }

    // Check if file is in a folder - if so, use the same SS as the folder
    StorageServerInfo* target_ss = get_storage_server_for_path(filename);
    
    if (!target_ss) {
        // No parent folder found, use round-robin to select SS
        pthread_mutex_lock(&ss_list_lock);
        if (ss_count == 0) {
            pthread_mutex_unlock(&ss_list_lock);
            send_response(sock, ERR_SS_UNAVAILABLE, "No storage servers available.");
            return;
        }
        target_ss = ss_list[next_ss_idx];
        next_ss_idx = (next_ss_idx + 1) % ss_count;
        pthread_mutex_unlock(&ss_list_lock);
    }

    char req_msg[MAX_MSG_LEN];
    snprintf(req_msg, sizeof(req_msg), "%s %s", REQ_CREATE, filename);
    
    // Send request to SS and wait for its response
    if (send(target_ss->nm_socket_fd, req_msg, strlen(req_msg), 0) < 0) {
        perror("Send REQ_CREATE to SS failed");
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Failed to communicate with storage server.");
        return;
    }
    
    char ss_resp[MAX_MSG_LEN];
    int read_size = recv(target_ss->nm_socket_fd, ss_resp, sizeof(ss_resp) - 1, 0);
    if (read_size > 0) {
        ss_resp[read_size] = '\0';
        char ss_resp_cmd[32];
        sscanf(ss_resp, "%s", ss_resp_cmd);

        if (strcmp(ss_resp_cmd, RESP_SUCCESS) == 0) {
            FileInfo* new_file = malloc(sizeof(FileInfo));
            if (!new_file) {
                perror("Failed to allocate FileInfo");
                send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Failed to create file metadata.");
                return;
            }
            strcpy(new_file->filename, filename);
            strcpy(new_file->owner, user);
            snprintf(new_file->ss_key, sizeof(new_file->ss_key), "%s:%d", target_ss->ip_addr, target_ss->client_port);
            new_file->created_at = time(NULL);
            new_file->modified_at = new_file->created_at;
            new_file->last_accessed_at = new_file->created_at;
            strcpy(new_file->last_accessed_by, user);
            new_file->size = 0;
            new_file->word_count = 0;
            new_file->sentence_count = 0;
            new_file->acl_count = 0;
            new_file->request_count = 0;
            new_file->checkpoint_count = 0;
            
            hm_put(file_map, filename, new_file);
            send_response(sock, ERR_NONE, "File created successfully.");
            printf("INFO: File '%s' created by '%s' on SS %s.\n", filename, user, new_file->ss_key);
        } else {
            send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Storage server failed to create file.");
            printf("ERROR: SS %s:%d responded with: %s\n", target_ss->ip_addr, target_ss->client_port, ss_resp);
        }
    } else {
        perror("recv from SS for REQ_CREATE failed");
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "No response from storage server for create request.");
    }
}

void handle_delete(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN];
    sscanf(buffer, "%*s %s", filename);

    FileInfo* file = get_file_with_cache(filename);
    if (!file) {
        send_response(sock, ERR_FILE_NOT_FOUND, "File not found.");
        return;
    }
    if (strcmp(file->owner, user) != 0) {
        send_response(sock, ERR_ACCESS_DENIED, "Access denied. Only the owner can delete.");
        return;
    }

    StorageServerInfo* target_ss = hm_get(ss_map, file->ss_key);
    if (!target_ss) {
         send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Internal error. Storage server for file not found.");
         return;
    }

    char req_msg[MAX_MSG_LEN];
    snprintf(req_msg, sizeof(req_msg), "%s %s", REQ_DELETE, filename);
    
    if (send(target_ss->nm_socket_fd, req_msg, strlen(req_msg), 0) < 0) {
        perror("Send REQ_DELETE to SS failed");
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Failed to communicate with storage server.");
        return;
    }

    char ss_resp[MAX_MSG_LEN];
    int read_size = recv(target_ss->nm_socket_fd, ss_resp, sizeof(ss_resp) - 1, 0);
    if (read_size > 0) {
        ss_resp[read_size] = '\0';
        char ss_resp_cmd[32];
        sscanf(ss_resp, "%s", ss_resp_cmd);

        if (strcmp(ss_resp_cmd, RESP_SUCCESS) == 0) {
            cache_invalidate(filename);  // Invalidate cache entry
            hm_remove(file_map, filename);
            free_file_info(file); // Free the FileInfo struct
            send_response(sock, ERR_NONE, "File deleted successfully!");
            printf("INFO: File '%s' deleted by '%s'.\n", filename, user);
        } else {
            send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Storage server failed to delete file.");
            printf("ERROR: SS %s responded with: %s\n", file->ss_key, ss_resp);
        }
    } else {
        perror("recv from SS for REQ_DELETE failed");
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "No response from storage server for delete request.");
    }
}

void handle_view(int sock, const char* buffer, const char* user) {
    // Check for flags - handle both separate (-a -l) and combined (-al, -la) formats
    int show_all = (strstr(buffer, "-a") != NULL || strstr(buffer, "a") != NULL);
    int show_details = (strstr(buffer, "-l") != NULL || strstr(buffer, "l") != NULL);
    
    // More robust flag checking: look for 'a' and 'l' characters after a dash
    const char* flag_pos = strchr(buffer, '-');
    if (flag_pos) {
        flag_pos++; // Move past the dash
        while (*flag_pos && !isspace(*flag_pos)) {
            if (*flag_pos == 'a') show_all = 1;
            if (*flag_pos == 'l') show_details = 1;
            flag_pos++;
        }
    }
    
    char response[MAX_MSG_LEN * 2] = "";  // Increased buffer size
    char temp_line[MAX_MSG_LEN]; // Temporary buffer for each line

    if (show_details) {
        // Table header with proper formatting
        snprintf(temp_line, sizeof(temp_line), "---------------------------------------------------------\n");
        strcat(response, temp_line);
        snprintf(temp_line, sizeof(temp_line), "|  %-16s | %-5s | %-5s | %-16s | %-5s |\n",
                 "Filename", "Words", "Chars", "Last Access Time", "Owner");
        strcat(response, temp_line);
        snprintf(temp_line, sizeof(temp_line), "|------------|-------|-------|------------------|-------|\n");
        strcat(response, temp_line);
    }

    pthread_mutex_lock(&file_map->lock);
    for (int i = 0; i < HASH_MAP_SIZE; i++) {
        Node* current = file_map->buckets[i];
        while(current) {
            FileInfo* file = (FileInfo*)current->value;
            if (show_all || get_permission(file, user) >= PERM_READ) {
                // Update metadata if showing details
                if (show_details) {
                    update_file_metadata(file);
                }
                
                if (show_details) {
                    char last_access_time_str[32];
                    format_time_offset(file->last_accessed_at, "%Y-%m-%d %H:%M", last_access_time_str, sizeof(last_access_time_str));
                    snprintf(temp_line, sizeof(temp_line), "| %-16s | %-5d | %-5ld | %-16s | %-5s |\n",
                             file->filename, file->word_count, file->size, last_access_time_str, file->owner);
                } else {
                    snprintf(temp_line, sizeof(temp_line), "--> %s\n", file->filename);
                }
                strcat(response, temp_line);
            }
            current = current->next;
        }
    }
    pthread_mutex_unlock(&file_map->lock);

    if (show_details) {
        snprintf(temp_line, sizeof(temp_line), "---------------------------------------------------------\n");
        strcat(response, temp_line);
    }

    if (strlen(response) == 0 || (show_details && strlen(response) < 200)) { // No files found or accessible
        send_response(sock, ERR_NONE, "No files found or accessible.");
    } else {
        send_response(sock, ERR_NONE, response);
    }
}

void handle_info(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN];
    sscanf(buffer, "%*s %s", filename);

    FileInfo* file = get_file_with_cache(filename);
    if (!file) {
        send_response(sock, ERR_FILE_NOT_FOUND, "File not found.");
        return;
    }
    if (get_permission(file, user) < PERM_READ) {
        send_response(sock, ERR_ACCESS_DENIED, "Access denied.");
        return;
    }

    // Update file metadata before displaying
    update_file_metadata(file);

    char response[MAX_MSG_LEN];
    char created_time[32], modified_time[32], last_accessed_time[32];
    format_time_offset(file->created_at, "%Y-%m-%d %H:%M:%S", created_time, sizeof(created_time));
    format_time_offset(file->modified_at, "%Y-%m-%d %H:%M:%S", modified_time, sizeof(modified_time));
    format_time_offset(file->last_accessed_at, "%Y-%m-%d %H:%M:%S", last_accessed_time, sizeof(last_accessed_time));

    snprintf(response, sizeof(response),
        "\n--> File: %s\n--> Owner: %s\n--> Created: %s\n--> Last Modified: %s\n--> Size: %ld bytes\n--> Access: ",
        file->filename, file->owner, created_time, modified_time, file->size);

    // Build access list
    char owner_perm[MAX_USERNAME_LEN + 10];
    snprintf(owner_perm, sizeof(owner_perm), "%s (RW)", file->owner);
    strcat(response, owner_perm);
    
    for (int i = 0; i < file->acl_count; i++) {
        char perm_str[MAX_USERNAME_LEN + 10];
        snprintf(perm_str, sizeof(perm_str), ", %s (%s)", file->acl[i].username, 
                 file->acl[i].permission == PERM_WRITE ? "RW" : "R");
        strcat(response, perm_str);
    }
    
    // Add last accessed information
    char last_accessed_line[MAX_MSG_LEN];
    snprintf(last_accessed_line, sizeof(last_accessed_line), "\n--> Last Accessed: %s by %s", 
             last_accessed_time, file->last_accessed_by);
    strcat(response, last_accessed_line);
    
    send_response(sock, ERR_NONE, response);

    // // Update last accessed time and user
    // file->last_accessed_at = time(NULL);
    // strncpy(file->last_accessed_by, user, MAX_USERNAME_LEN - 1);
    // file->last_accessed_by[MAX_USERNAME_LEN - 1] = '\0';
}

void handle_access(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN], target_user[MAX_USERNAME_LEN], flag[4];
    int is_add = (strncmp(buffer, CMD_ADDACCESS, strlen(CMD_ADDACCESS)) == 0);
    
    if (is_add) {
        // ADDACCESS -R <filename> <username> or ADDACCESS -W <filename> <username>
        if (sscanf(buffer, "%*s %3s %s %s", flag, filename, target_user) != 3) {
            send_response(sock, ERR_INVALID_ARGS, "Usage: ADDACCESS -R|-W <filename> <username>");
            return;
        }
    } else { // REMACCESS
        // REMACCESS <filename> <username>
        if (sscanf(buffer, "%*s %s %s", filename, target_user) != 2) {
            send_response(sock, ERR_INVALID_ARGS, "Usage: REMACCESS <filename> <username>");
            return;
        }
    }

    FileInfo* file = get_file_with_cache(filename);
    if (!file) {
        send_response(sock, ERR_FILE_NOT_FOUND, "File not found.");
        return;
    }
    if (strcmp(file->owner, user) != 0) {
        send_response(sock, ERR_ACCESS_DENIED, "Access denied. You are not the owner.");
        return;
    }
    if (strcmp(file->owner, target_user) == 0) {
        send_response(sock, ERR_INVALID_ARGS, "Owner's permissions cannot be changed/removed.");
        return;
    }
    if (!hm_get(client_map, target_user)) {
        send_response(sock, ERR_USER_NOT_FOUND, "Target user does not exist in the system.");
        return;
    }

    pthread_mutex_lock(&file_map->lock); // Lock file map for modification

    int found_idx = -1;
    for (int i = 0; i < file->acl_count; i++) {
        if (strcmp(file->acl[i].username, target_user) == 0) {
            found_idx = i;
            break;
        }
    }

    if (is_add) {
        AccessPermission perm = (strcmp(flag, "-W") == 0) ? PERM_WRITE : PERM_READ;
        if (found_idx != -1) { // User already in ACL, update permission
            file->acl[found_idx].permission = perm;
            send_response(sock, ERR_NONE, "Access updated successfully.");
        } else if (file->acl_count < MAX_ACL_ENTRIES) { // Add new user to ACL
            strcpy(file->acl[file->acl_count].username, target_user);
            file->acl[file->acl_count].permission = perm;
            file->acl_count++;
            send_response(sock, ERR_NONE, "Access granted successfully.");
        } else {
            send_response(sock, ERR_ACL_FULL, "Access control list is full for this file.");
        }
    } else { // REMACCESS
        if (found_idx != -1) {
            // Remove by shifting the rest of the list down
            for (int i = found_idx; i < file->acl_count - 1; i++) {
                file->acl[i] = file->acl[i+1];
            }
            file->acl_count--;
            send_response(sock, ERR_NONE, "Access removed successfully.");
        } else {
            send_response(sock, ERR_INVALID_ARGS, "User not found in access list for this file.");
        }
    }
    
    pthread_mutex_unlock(&file_map->lock);
}

void handle_read(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN];
    sscanf(buffer, "%*s %s", filename);

    FileInfo* file = get_file_with_cache(filename);
    if (!file) {
        send_response(sock, ERR_FILE_NOT_FOUND, "File not found.");
        return;
    }
    if (get_permission(file, user) < PERM_READ) {
        send_response(sock, ERR_ACCESS_DENIED, "Access denied.");
        return;
    }

    StorageServerInfo* target_ss = hm_get(ss_map, file->ss_key);
    if (!target_ss) {
        send_response(sock, ERR_SS_UNAVAILABLE, "Storage server for file is offline.");
        return;
    }

    // Update file metadata
    update_file_metadata(file);
    // file->modified_at = time(NULL);

    // NM sends the SS connection info to the client
    char response_msg[MAX_MSG_LEN];
    snprintf(response_msg, sizeof(response_msg), "%s %s %d %s", RESP_SUCCESS, RESP_SS_CONN_INFO, target_ss->client_port, target_ss->ip_addr);
    send(sock, response_msg, strlen(response_msg), 0);
    printf("INFO: Sent SS connection info to client for READ '%s': %s:%d\n", filename, target_ss->ip_addr, target_ss->client_port);

    // Update last accessed time and user
    file->last_accessed_at = time(NULL);
    strncpy(file->last_accessed_by, user, MAX_USERNAME_LEN - 1);
    file->last_accessed_by[MAX_USERNAME_LEN - 1] = '\0';
}

void handle_write(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN];
    // The client will send the WRITE command to the NM, but the actual content
    // and sentence/word indices will be handled directly with the SS.
    // So, NM just needs to validate permissions and provide SS info.
    sscanf(buffer, "%*s %s", filename);

    FileInfo* file = get_file_with_cache(filename);
    if (!file) {
        send_response(sock, ERR_FILE_NOT_FOUND, "File not found.");
        return;
    }
    if (get_permission(file, user) < PERM_WRITE) {
        send_response(sock, ERR_ACCESS_DENIED, "Access denied. Write permission required.");
        return;
    }

    StorageServerInfo* target_ss = hm_get(ss_map, file->ss_key);
    if (!target_ss) {
        send_response(sock, ERR_SS_UNAVAILABLE, "Storage server for file is offline.");
        return;
    }

    // NM sends the SS connection info to the client
    char response_msg[MAX_MSG_LEN];
    snprintf(response_msg, sizeof(response_msg), "%s %s %d %s", RESP_SUCCESS, RESP_SS_CONN_INFO, target_ss->client_port, target_ss->ip_addr);
    send(sock, response_msg, strlen(response_msg), 0);
    printf("INFO: Sent SS connection info to client for WRITE '%s': %s:%d\n", filename, target_ss->ip_addr, target_ss->client_port);

    file->modified_at = time(NULL);

    // Update last accessed time and user 
    file->last_accessed_at = time(NULL);
    strncpy(file->last_accessed_by, user, MAX_USERNAME_LEN - 1);
    file->last_accessed_by[MAX_USERNAME_LEN - 1] = '\0';
}

void handle_list_users(int sock) {
    char response[MAX_MSG_LEN] = "";
    // Iterate the persistent registered users map (includes online and offline users)
    pthread_mutex_lock(&registered_users_map->lock);
    for (int i = 0; i < HASH_MAP_SIZE; i++) {
        Node* current = registered_users_map->buckets[i];
        while(current) {
            ClientInfo* client = (ClientInfo*)current->value;
            strcat(response, client->username);
            strcat(response, "\n");
            current = current->next;
        }
    }
    pthread_mutex_unlock(&registered_users_map->lock);

    if (strlen(response) == 0) {
        send_response(sock, ERR_NONE, "No users currently registered.");
    } else {
        send_response(sock, ERR_NONE, response);
    }
}

// --- Utility Functions ---
// Format a time_t with a +5.5 hour offset and write it using fmt (strftime format).
// This ensures displayed times are 5 hours 30 minutes ahead of stored timestamps.
void format_time_offset(time_t t, const char* fmt, char* buf, size_t bufsize) {
    if (!buf || bufsize == 0) return;
    // 5.5 hours = 5*3600 + 30*60 = 19800 seconds
    const time_t OFFSET_SEC = 5 * 3600 + 30 * 60;
    time_t adjusted = t + OFFSET_SEC;
    struct tm tm_buf;
    // Use thread-safe localtime_r
    if (localtime_r(&adjusted, &tm_buf) == NULL) {
        buf[0] = '\0';
        return;
    }
    strftime(buf, bufsize, fmt, &tm_buf);
}

// Helper function to get storage server for a path (based on folder hierarchy)
StorageServerInfo* get_storage_server_for_path(const char* path) {
    // Check if path contains a folder
    char path_copy[MAX_PATH_LEN];
    strncpy(path_copy, path, MAX_PATH_LEN - 1);
    path_copy[MAX_PATH_LEN - 1] = '\0';
    
    printf("DEBUG: get_storage_server_for_path('%s')\n", path);
    
    // Try to find which SS owns this path by checking parent folders
    char* slash = strrchr(path_copy, '/');
    while (slash) {
        *slash = '\0';  // Truncate to parent folder
        
        printf("DEBUG: Checking parent folder '%s'\n", path_copy);
        
        // Check if this folder exists in folder_map
        StorageServerInfo* ss = (StorageServerInfo*)hm_get(folder_map, path_copy);
        if (ss) {
            printf("DEBUG: Found SS %s:%d for folder '%s'\n", ss->ip_addr, ss->client_port, path_copy);
            return ss;  // Found the SS that owns this folder hierarchy
        }
        
        // Also check if there's a file at this path (maybe it's a file's folder)
        FileInfo* file = (FileInfo*)hm_get(file_map, path_copy);
        if (file) {
            printf("DEBUG: Found file at '%s', using its SS\n", path_copy);
            return hm_get(ss_map, file->ss_key);
        }
        
        slash = strrchr(path_copy, '/');
    }
    
    printf("DEBUG: No parent folder found, will use round-robin\n");
    // No parent folder found - return NULL (will use round-robin)
    return NULL;
}
 
// Helper function to get file with caching
FileInfo* get_file_with_cache(const char* filename) {
    // Try cache first
    FileInfo* cached = cache_get(filename);
    if (cached) {
        return cached;  // Cache hit
    }
    
    // Cache miss - get from hashmap
    FileInfo* file = hm_get(file_map, filename);
    if (file) {
        cache_put(filename, file);  // Add to cache for future lookups
    }
    return file;
}

// Helper function to update file metadata from storage server
void update_file_metadata(FileInfo* file) {
    if (!file) return;
    
    StorageServerInfo* target_ss = hm_get(ss_map, file->ss_key);
    if (!target_ss) return;
    
    char req_msg[MAX_MSG_LEN];
    snprintf(req_msg, sizeof(req_msg), "%s %s", REQ_GET_CONTENT, file->filename);
    if (send(target_ss->nm_socket_fd, req_msg, strlen(req_msg), 0) > 0) {
        char ss_resp[MAX_MSG_LEN * 2];
        int read_size = recv(target_ss->nm_socket_fd, ss_resp, sizeof(ss_resp) - 1, 0);
        if (read_size > 0) {
            ss_resp[read_size] = '\0';
            if (strncmp(ss_resp, "SUCCESS", 7) == 0) {
                char* content = ss_resp + 8; // Skip "SUCCESS\n"
                file->size = strlen(content);
                
                // Count words and sentences
                int words = 0, sentences = 0;
                int in_word = 0;
                for (char* p = content; *p; p++) {
                    if (*p == ' ' || *p == '\t' || *p == '\n') {
                        in_word = 0;
                    } else {
                        if (!in_word) words++;
                        in_word = 1;
                    }
                    if (*p == '.' || *p == '!' || *p == '?') {
                        sentences++;
                    }
                }
                file->word_count = words;
                file->sentence_count = sentences;
            }
        }
    }
}

AccessPermission get_permission(FileInfo* file, const char* username) {
    if (strcmp(file->owner, username) == 0) {
        return PERM_WRITE; // Owner always has full access
    }
    for (int i = 0; i < file->acl_count; i++) {
        if (strcmp(file->acl[i].username, username) == 0) {
            return file->acl[i].permission;
        }
    }
    return PERM_NONE;
}

void handle_undo(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN];
    sscanf(buffer, "%*s %s", filename);

    FileInfo* file = get_file_with_cache(filename);
    if (!file) {
        send_response(sock, ERR_FILE_NOT_FOUND, "File not found.");
        return;
    }
    // UNDO is a modification, so it requires write permission.
    if (get_permission(file, user) < PERM_WRITE) {
        send_response(sock, ERR_ACCESS_DENIED, "Access denied. Write permission required to undo.");
        return;
    }

    StorageServerInfo* target_ss = hm_get(ss_map, file->ss_key);
    if (!target_ss) {
        send_response(sock, ERR_SS_UNAVAILABLE, "Storage server for file is offline.");
        return;
    }

    // Redirect client to the storage server, same as for READ/WRITE
    char response_msg[MAX_MSG_LEN];
    snprintf(response_msg, sizeof(response_msg), "%s %s %d %s", RESP_SUCCESS, RESP_SS_CONN_INFO, target_ss->client_port, target_ss->ip_addr);
    send(sock, response_msg, strlen(response_msg), 0);
    printf("INFO: Sent SS connection info to client for UNDO '%s': %s:%d\n", filename, target_ss->ip_addr, target_ss->client_port);

    // Update last accessed time and user
    file->last_accessed_at = time(NULL);
    strncpy(file->last_accessed_by, user, MAX_USERNAME_LEN - 1);
    file->last_accessed_by[MAX_USERNAME_LEN - 1] = '\0';
}

void handle_stream(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN];
    sscanf(buffer, "%*s %s", filename);

    FileInfo* file = get_file_with_cache(filename);
    if (!file) {
        send_response(sock, ERR_FILE_NOT_FOUND, "File not found.");
        return;
    }
    if (get_permission(file, user) < PERM_READ) {
        send_response(sock, ERR_ACCESS_DENIED, "Access denied.");
        return;
    }

    StorageServerInfo* target_ss = hm_get(ss_map, file->ss_key);
    if (!target_ss) {
        send_response(sock, ERR_SS_UNAVAILABLE, "Storage server for file is offline.");
        return;
    }

    // Redirect client to the storage server
    char response_msg[MAX_MSG_LEN];
    snprintf(response_msg, sizeof(response_msg), "%s %s %d %s", RESP_SUCCESS, RESP_SS_CONN_INFO, target_ss->client_port, target_ss->ip_addr);
    send(sock, response_msg, strlen(response_msg), 0);
    printf("INFO: Sent SS connection info to client for STREAM '%s': %s:%d\n", filename, target_ss->ip_addr, target_ss->client_port);

    // Update last accessed time and user
    file->last_accessed_at = time(NULL);
    strncpy(file->last_accessed_by, user, MAX_USERNAME_LEN - 1);
    file->last_accessed_by[MAX_USERNAME_LEN - 1] = '\0';
}

void handle_exec(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN];
    sscanf(buffer, "%*s %s", filename);

    FileInfo* file = get_file_with_cache(filename);
    if (!file) {
        send_response(sock, ERR_FILE_NOT_FOUND, "File not found.");
        return;
    }
    if (get_permission(file, user) < PERM_READ) {
        send_response(sock, ERR_ACCESS_DENIED, "Access denied. Read permission required to execute.");
        return;
    }

    StorageServerInfo* target_ss = hm_get(ss_map, file->ss_key);
    if (!target_ss) {
        send_response(sock, ERR_SS_UNAVAILABLE, "Storage server for file is offline.");
        return;
    }

    // --- Step 1: Request file content from the Storage Server ---
    char req_msg[MAX_MSG_LEN];
    snprintf(req_msg, sizeof(req_msg), "%s %s", REQ_GET_CONTENT, filename);
    if (send(target_ss->nm_socket_fd, req_msg, strlen(req_msg), 0) < 0) {
        perror("Send REQ_GET_CONTENT to SS failed");
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Failed to communicate with storage server.");
        return;
    }

    char ss_resp[MAX_MSG_LEN * 2];
    int read_size = recv(target_ss->nm_socket_fd, ss_resp, sizeof(ss_resp) - 1, 0);
    if (read_size <= 0) {
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "No response from storage server for content request.");
        return;
    }
    ss_resp[read_size] = '\0';

    // --- Step 2: Parse the response and execute ---
    char status[32];
    sscanf(ss_resp, "%s", status);

    if (strcmp(status, RESP_SUCCESS) != 0) {
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Storage server failed to retrieve file content.");
        return;
    }

    // The content is after the "SUCCESS\n" line
    char* file_content = strchr(ss_resp, '\n');
    if (!file_content || *(++file_content) == '\0') {
        send_response(sock, ERR_NONE, "File is empty, nothing to execute.");
        return;
    }

    // --- Step 3: Execute the content using popen ---
    FILE* pipe = popen(file_content, "r");
    if (!pipe) {
        perror("popen failed");
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Failed to execute command on server.");
        return;
    }

    char exec_output[MAX_MSG_LEN * 4]; // Use a large buffer for the output
    exec_output[0] = '\0';
    char line_buffer[1024];
    while (fgets(line_buffer, sizeof(line_buffer), pipe) != NULL) {
        strncat(exec_output, line_buffer, sizeof(exec_output) - strlen(exec_output) - 1);
    }
    pclose(pipe);

    // --- Step 4: Send the captured output to the client ---
    send_response(sock, ERR_NONE, exec_output);

    // Update last accessed metadata
    file->last_accessed_at = time(NULL);
    strncpy(file->last_accessed_by, user, MAX_USERNAME_LEN - 1);
    file->last_accessed_by[MAX_USERNAME_LEN - 1] = '\0';
}

// --- Folder Operation Handlers ---

void handle_create_folder(int sock, const char* buffer, const char* user) {
    char foldername[MAX_PATH_LEN];
    if (sscanf(buffer, "%*s %s", foldername) != 1) {
        send_response(sock, ERR_INVALID_ARGS, "Usage: CREATEFOLDER <foldername>");
        return;
    }

    // Validate path
    if (!is_valid_path(foldername)) {
        send_response(sock, ERR_INVALID_PATH, "Invalid folder path. No '..' or absolute paths allowed.");
        return;
    }

    // Normalize folder path
    char normalized_folder[MAX_PATH_LEN];
    normalize_path(foldername, normalized_folder);

    // Check if folder already exists in folder_map
    if (hm_get(folder_map, normalized_folder)) {
        send_response(sock, ERR_FOLDER_EXISTS, "Folder already exists.");
        return;
    }

    // Check if a file with this exact name exists
    if (hm_get(file_map, normalized_folder)) {
        send_response(sock, ERR_FOLDER_EXISTS, "A file with this name already exists.");
        return;
    }

    // Check if folder is in a parent folder - if so, use the same SS as parent
    StorageServerInfo* target_ss = get_storage_server_for_path(normalized_folder);
    
    if (!target_ss) {
        // No parent folder found, use round-robin to select SS
        pthread_mutex_lock(&ss_list_lock);
        if (ss_count == 0) {
            pthread_mutex_unlock(&ss_list_lock);
            send_response(sock, ERR_SS_UNAVAILABLE, "No storage servers available.");
            return;
        }
        target_ss = ss_list[next_ss_idx];
        next_ss_idx = (next_ss_idx + 1) % ss_count;
        pthread_mutex_unlock(&ss_list_lock);
    }

    // Send folder creation request to SS
    char req_msg[MAX_MSG_LEN];
    snprintf(req_msg, sizeof(req_msg), "%s %s", REQ_CREATE_FOLDER, foldername);
    if (send(target_ss->nm_socket_fd, req_msg, strlen(req_msg), 0) < 0) {
        perror("Send folder creation request to SS failed");
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Failed to communicate with storage server.");
        return;
    }

    // Wait for SS confirmation
    char ss_resp[MAX_MSG_LEN];
    int read_size = recv(target_ss->nm_socket_fd, ss_resp, sizeof(ss_resp) - 1, 0);
    if (read_size <= 0) {
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "No response from storage server.");
        return;
    }
    ss_resp[read_size] = '\0';

    char ss_resp_cmd[32];
    sscanf(ss_resp, "%s", ss_resp_cmd);

    if (strcmp(ss_resp_cmd, RESP_SUCCESS) == 0) {
        // Track the folder in folder_map
        hm_put(folder_map, normalized_folder, target_ss);
        
        send_response(sock, ERR_NONE, "Folder created successfully!");
        printf("INFO: Folder '%s' created by '%s' on SS %s:%d.\n", 
               normalized_folder, user, target_ss->ip_addr, target_ss->client_port);
    } else {
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Storage server failed to create folder.");
        printf("WARN: SS failed to create folder '%s'.\n", normalized_folder);
    }
}

void handle_move(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN], foldername[MAX_PATH_LEN];
    if (sscanf(buffer, "%*s %s %s", filename, foldername) != 2) {
        send_response(sock, ERR_INVALID_ARGS, "Usage: MOVE <filename> <foldername>");
        return;
    }

    // Validate folder path
    if (!is_valid_path(foldername)) {
        send_response(sock, ERR_INVALID_PATH, "Invalid folder path.");
        return;
    }

    // Normalize folder path
    char normalized_folder[MAX_PATH_LEN];
    normalize_path(foldername, normalized_folder);

    // Check if destination folder exists
    if (!hm_get(folder_map, normalized_folder)) {
        // Also check if there are any files in this folder (folder might exist implicitly)
        int folder_has_files = 0;
        pthread_mutex_lock(&file_map->lock);
        for (int i = 0; i < HASH_MAP_SIZE && !folder_has_files; i++) {
            Node* current = file_map->buckets[i];
            while (current) {
                FileInfo* f = (FileInfo*)current->value;
                int folder_len = strlen(normalized_folder);
                if (strncmp(f->filename, normalized_folder, folder_len) == 0 && 
                    f->filename[folder_len] == '/') {
                    folder_has_files = 1;
                    break;
                }
                current = current->next;
            }
        }
        pthread_mutex_unlock(&file_map->lock);
        
        if (!folder_has_files) {
            send_response(sock, ERR_FOLDER_NOT_FOUND, "Destination folder does not exist. Create it with CREATEFOLDER first.");
            return;
        }
    }

    // Get the file
    FileInfo* file = get_file_with_cache(filename);
    if (!file) {
        send_response(sock, ERR_FILE_NOT_FOUND, "File not found.");
        return;
    }

    // Check permissions (need write access to move)
    if (get_permission(file, user) < PERM_WRITE) {
        send_response(sock, ERR_ACCESS_DENIED, "Access denied. Write permission required to move file.");
        return;
    }

    // Construct new filename
    char new_filename[MAX_PATH_LEN];
    char basename[MAX_PATH_LEN];
    get_basename(filename, basename);
    join_paths(normalized_folder, basename, new_filename);

    // Check if destination already exists
    if (hm_get(file_map, new_filename)) {
        send_response(sock, ERR_FILE_EXISTS, "A file already exists at the destination.");
        return;
    }

    // Get source storage server
    StorageServerInfo* source_ss = hm_get(ss_map, file->ss_key);
    if (!source_ss) {
        send_response(sock, ERR_SS_UNAVAILABLE, "Storage server for file is offline.");
        return;
    }

    // Get destination storage server (which SS owns the destination folder)
    StorageServerInfo* dest_ss = get_storage_server_for_path(new_filename);
    if (!dest_ss) {
        dest_ss = (StorageServerInfo*)hm_get(folder_map, normalized_folder);
    }
    
    if (!dest_ss) {
        send_response(sock, ERR_FOLDER_NOT_FOUND, "Destination folder does not exist. Create it with CREATEFOLDER first.");
        return;
    }

    printf("DEBUG: Moving '%s' from SS %s:%d to folder on SS %s:%d\n",
           filename, source_ss->ip_addr, source_ss->client_port,
           dest_ss->ip_addr, dest_ss->client_port);

    // Check if this is a cross-SS move
    if (strcmp(source_ss->ip_addr, dest_ss->ip_addr) != 0 || 
        source_ss->client_port != dest_ss->client_port) {
        printf("INFO: Cross-SS move detected. Will copy file content.\n");
        
        // Step 1: Get file content from source SS
        char get_content_req[MAX_MSG_LEN];
        snprintf(get_content_req, sizeof(get_content_req), "%s %s", REQ_GET_CONTENT, filename);
        
        if (send(source_ss->nm_socket_fd, get_content_req, strlen(get_content_req), 0) < 0) {
            send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Failed to read file from source SS.");
            return;
        }
        
        char content_resp[MAX_MSG_LEN * 4];
        int content_size = recv(source_ss->nm_socket_fd, content_resp, sizeof(content_resp) - 1, 0);
        if (content_size <= 0) {
            send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Failed to retrieve file content from source SS.");
            return;
        }
        content_resp[content_size] = '\0';
        
        // Check if retrieval was successful
        if (strncmp(content_resp, "SUCCESS", 7) != 0) {
            send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Source SS failed to read file.");
            return;
        }
        
        // Extract content (after "SUCCESS\n")
        char* file_content = strchr(content_resp, '\n');
        if (!file_content) {
            send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Invalid response from source SS.");
            return;
        }
        file_content++; // Skip the newline
        
        size_t content_length = strlen(file_content);
        printf("DEBUG: Retrieved %zu bytes of content from source SS\n", content_length);
        
        // Step 2: Create file on destination SS with content
        char create_req[MAX_MSG_LEN * 2];
        int req_len = snprintf(create_req, sizeof(create_req), "%s %s\n%s", 
                               REQ_CREATE_WITH_CONTENT, new_filename, file_content);
        
        if (send(dest_ss->nm_socket_fd, create_req, req_len, 0) < 0) {
            send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Failed to create file on destination SS.");
            return;
        }
        
        char create_resp[MAX_MSG_LEN];
        int create_size = recv(dest_ss->nm_socket_fd, create_resp, sizeof(create_resp) - 1, 0);
        if (create_size <= 0 || strncmp(create_resp, "SUCCESS", 7) != 0) {
            send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Destination SS failed to create file with content.");
            printf("WARN: Dest SS response: %.*s\n", create_size, create_resp);
            return;
        }
        
        printf("DEBUG: Successfully created file on destination SS with content\n");
        
        // Step 2.5: Migrate all checkpoints if any exist
        if (file->checkpoint_count > 0) {
            printf("INFO: Migrating %d checkpoint(s) to destination SS\n", file->checkpoint_count);
            
            for (int i = 0; i < file->checkpoint_count; i++) {
                const char* tag = file->checkpoints[i].tag;
                printf("DEBUG: Migrating checkpoint '%s'...\n", tag);
                
                // Get checkpoint content from source SS
                char get_cp_req[MAX_MSG_LEN];
                snprintf(get_cp_req, sizeof(get_cp_req), "%s %s %s", 
                        REQ_GET_CHECKPOINT, filename, tag);
                
                printf("DEBUG: Sending REQ_GET_CHECKPOINT to source SS...\n");
                if (send(source_ss->nm_socket_fd, get_cp_req, strlen(get_cp_req), 0) < 0) {
                    printf("WARN: Failed to request checkpoint '%s' from source SS\n", tag);
                    continue;
                }
                
                printf("DEBUG: Waiting for checkpoint response from source SS...\n");
                char cp_resp[MAX_MSG_LEN * 4];
                int cp_size = recv(source_ss->nm_socket_fd, cp_resp, sizeof(cp_resp) - 1, 0);
                printf("DEBUG: Received %d bytes from source SS\n", cp_size);
                
                if (cp_size <= 0 || strncmp(cp_resp, "SUCCESS", 7) != 0) {
                    printf("WARN: Failed to retrieve checkpoint '%s' from source SS (size=%d)\n", tag, cp_size);
                    if (cp_size > 0) {
                        cp_resp[cp_size] = '\0';
                        printf("WARN: Response was: %s\n", cp_resp);
                    }
                    continue;
                }
                cp_resp[cp_size] = '\0';
                printf("DEBUG: Checkpoint response: %.*s\n", (cp_size > 50 ? 50 : cp_size), cp_resp);
                
                // Extract checkpoint content (after "SUCCESS\n")
                char* cp_content = strchr(cp_resp, '\n');
                if (!cp_content) {
                    printf("WARN: Invalid checkpoint response format\n");
                    continue;
                }
                cp_content++; // Skip the newline
                size_t cp_content_len = strlen(cp_content);
                
                // Create checkpoint on destination SS
                // Format: REQ_CREATE_CHECKPOINT_WITH_CONTENT <filename> <tag>\n<content>
                char create_cp_req[MAX_MSG_LEN * 4];
                int cp_req_len = snprintf(create_cp_req, sizeof(create_cp_req), 
                                         "%s %s %s\n%s", 
                                         REQ_CREATE_CHECKPOINT_WITH_CONTENT, 
                                         new_filename, tag, cp_content);
                
                printf("DEBUG: Sending checkpoint to dest SS (req_len=%d)...\n", cp_req_len);
                // Send command and content together
                if (send(dest_ss->nm_socket_fd, create_cp_req, cp_req_len, 0) < 0) {
                    printf("WARN: Failed to send checkpoint create request to dest SS\n");
                    continue;
                }
                
                printf("DEBUG: Waiting for response from dest SS...\n");
                char create_cp_resp[MAX_MSG_LEN];
                int create_cp_size = recv(dest_ss->nm_socket_fd, create_cp_resp, 
                                         sizeof(create_cp_resp) - 1, 0);
                printf("DEBUG: Received %d bytes from dest SS\n", create_cp_size);
                
                if (create_cp_size <= 0 || strncmp(create_cp_resp, "SUCCESS", 7) != 0) {
                    printf("WARN: Failed to create checkpoint '%s' on dest SS (size=%d)\n", tag, create_cp_size);
                    if (create_cp_size > 0) {
                        create_cp_resp[create_cp_size] = '\0';
                        printf("WARN: Response was: %s\n", create_cp_resp);
                    }
                    continue;
                }
                
                printf("DEBUG: Successfully migrated checkpoint '%s'\n", tag);
                
                // Delete checkpoint from source SS
                char delete_cp_req[MAX_MSG_LEN];
                snprintf(delete_cp_req, sizeof(delete_cp_req), "%s %s %s", 
                        REQ_DELETE_CHECKPOINT, filename, tag);
                
                if (send(source_ss->nm_socket_fd, delete_cp_req, strlen(delete_cp_req), 0) >= 0) {
                    char delete_cp_resp[MAX_MSG_LEN];
                    recv(source_ss->nm_socket_fd, delete_cp_resp, sizeof(delete_cp_resp) - 1, 0);
                }
            }
            
            printf("INFO: Checkpoint migration completed\n");
        }
        
        // Step 3: Delete file from source SS
        char delete_req[MAX_MSG_LEN];
        snprintf(delete_req, sizeof(delete_req), "%s %s", REQ_DELETE, filename);
        
        printf("DEBUG: Sending DELETE request to source SS for '%s'\n", filename);
        if (send(source_ss->nm_socket_fd, delete_req, strlen(delete_req), 0) < 0) {
            printf("WARN: Failed to send DELETE request to source SS\n");
        } else {
            printf("DEBUG: Waiting for DELETE response from source SS...\n");
            char delete_resp[MAX_MSG_LEN];
            int del_size = recv(source_ss->nm_socket_fd, delete_resp, sizeof(delete_resp) - 1, 0);
            if (del_size > 0) {
                delete_resp[del_size] = '\0';
                printf("DEBUG: DELETE response: %s\n", delete_resp);
            } else {
                printf("WARN: No response from source SS for DELETE (size=%d)\n", del_size);
            }
        }
        
        // Update metadata
        cache_invalidate(filename);
        hm_remove(file_map, filename);
        strncpy(file->filename, new_filename, MAX_PATH_LEN - 1);
        file->filename[MAX_PATH_LEN - 1] = '\0';
        
        // Update SS key to point to destination SS
        snprintf(file->ss_key, sizeof(file->ss_key), "%s:%d", dest_ss->ip_addr, dest_ss->client_port);
        
        hm_put(file_map, new_filename, file);
        cache_put(new_filename, file);
        
        send_response(sock, ERR_NONE, "File moved successfully across storage servers with content preserved!");
        printf("INFO: Cross-SS move completed: '%s' -> '%s' from SS %s:%d to SS %s:%d\n", 
               filename, new_filename,
               source_ss->ip_addr, source_ss->client_port,
               dest_ss->ip_addr, dest_ss->client_port);
        return;
    }

    // Same-SS move: just rename
    char req_msg[MAX_MSG_LEN];
    snprintf(req_msg, sizeof(req_msg), "%s %s %s", REQ_MOVE, filename, new_filename);
    if (send(source_ss->nm_socket_fd, req_msg, strlen(req_msg), 0) < 0) {
        perror("Send move request to SS failed");
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Failed to communicate with storage server.");
        return;
    }

    // Wait for SS confirmation
    char ss_resp[MAX_MSG_LEN];
    int read_size = recv(source_ss->nm_socket_fd, ss_resp, sizeof(ss_resp) - 1, 0);
    if (read_size <= 0) {
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "No response from storage server.");
        return;
    }
    ss_resp[read_size] = '\0';

    char ss_resp_cmd[32];
    sscanf(ss_resp, "%s", ss_resp_cmd);

    if (strcmp(ss_resp_cmd, RESP_SUCCESS) == 0) {
        // Update file info in hash map
        cache_invalidate(filename);  // Invalidate old cache entry
        hm_remove(file_map, filename);
        strncpy(file->filename, new_filename, MAX_PATH_LEN - 1);
        file->filename[MAX_PATH_LEN - 1] = '\0';
        hm_put(file_map, new_filename, file);
        cache_put(new_filename, file);  // Add to cache with new name

        send_response(sock, ERR_NONE, "File moved successfully!");
        printf("INFO: File '%s' moved to '%s' by '%s'.\n", filename, new_filename, user);
    } else {
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Storage server failed to move file.");
        printf("WARN: SS failed to move file '%s' to '%s'.\n", filename, new_filename);
    }
}

void handle_view_folder(int sock, const char* buffer, const char* user) {
    char foldername[MAX_PATH_LEN];
    if (sscanf(buffer, "%*s %s", foldername) != 1) {
        send_response(sock, ERR_INVALID_ARGS, "Usage: VIEWFOLDER <foldername>");
        return;
    }

    // Validate path
    if (!is_valid_path(foldername)) {
        send_response(sock, ERR_INVALID_PATH, "Invalid folder path.");
        return;
    }

    // Normalize folder path
    char normalized_folder[MAX_PATH_LEN];
    normalize_path(foldername, normalized_folder);

    // Check if ANY files exist with this folder prefix OR if it's an explicitly created folder
    int folder_exists = 0;
    int file_count = 0;
    int subfolder_count = 0;
    char file_list[MAX_MSG_LEN * 2] = "";
    char subfolder_list[MAX_MSG_LEN * 2] = "";
    
    // Track unique subfolders
    char subfolders[100][MAX_PATH_LEN];
    int subfolder_idx = 0;
    
    // Check if folder was explicitly created
    if (hm_get(folder_map, normalized_folder)) {
        folder_exists = 1;
    }
    
    pthread_mutex_lock(&file_map->lock);
    for (int i = 0; i < HASH_MAP_SIZE; i++) {
        Node* current = file_map->buckets[i];
        while (current) {
            FileInfo* file = (FileInfo*)current->value;
            
            // Check if file is in this folder or its subfolders
            int folder_len = strlen(normalized_folder);
            if (strncmp(file->filename, normalized_folder, folder_len) == 0 && 
                file->filename[folder_len] == '/') {
                folder_exists = 1;  // Folder exists if files are in it
                
                // Get the rest of the path after the folder
                const char* rest = file->filename + folder_len + 1;
                char* slash_pos = strchr(rest, '/');
                
                if (slash_pos == NULL) {
                    // File directly in this folder
                    if (get_permission(file, user) >= PERM_READ) {
                        char file_line[512];
                        snprintf(file_line, sizeof(file_line), "  📄 %s (owner: %s)\n", rest, file->owner);
                        if (strlen(file_list) + strlen(file_line) < sizeof(file_list) - 100) {
                            strcat(file_list, file_line);
                            file_count++;
                        }
                    }
                } else {
                    // File in a subfolder - extract subfolder name
                    char subfolder_name[MAX_PATH_LEN];
                    int subfolder_len = slash_pos - rest;
                    strncpy(subfolder_name, rest, subfolder_len);
                    subfolder_name[subfolder_len] = '\0';
                    
                    // Check if we've already listed this subfolder
                    int already_listed = 0;
                    for (int j = 0; j < subfolder_idx; j++) {
                        if (strcmp(subfolders[j], subfolder_name) == 0) {
                            already_listed = 1;
                            break;
                        }
                    }
                    
                    if (!already_listed && subfolder_idx < 100) {
                        strcpy(subfolders[subfolder_idx++], subfolder_name);
                        char folder_line[1024];
                        snprintf(folder_line, sizeof(folder_line), "  📁 %s/\n", subfolder_name);
                        if (strlen(subfolder_list) + strlen(folder_line) < sizeof(subfolder_list) - 100) {
                            strcat(subfolder_list, folder_line);
                            subfolder_count++;
                        }
                    }
                }
            }
            current = current->next;
        }
    }
    pthread_mutex_unlock(&file_map->lock);

    // Also check for explicitly created empty subfolders
    pthread_mutex_lock(&folder_map->lock);
    for (int i = 0; i < HASH_MAP_SIZE; i++) {
        Node* current = folder_map->buckets[i];
        while (current) {
            char* folder_path = current->key;
            
            // Check if this folder is a direct child of normalized_folder
            int folder_len = strlen(normalized_folder);
            if (strncmp(folder_path, normalized_folder, folder_len) == 0 && 
                folder_path[folder_len] == '/') {
                
                const char* rest = folder_path + folder_len + 1;
                if (strchr(rest, '/') == NULL) {
                    // Direct child folder
                    int already_listed = 0;
                    for (int j = 0; j < subfolder_idx; j++) {
                        if (strcmp(subfolders[j], rest) == 0) {
                            already_listed = 1;
                            break;
                        }
                    }
                    
                    if (!already_listed && subfolder_idx < 100) {
                        strcpy(subfolders[subfolder_idx++], rest);
                        char folder_line[1024];
                        snprintf(folder_line, sizeof(folder_line), "  📁 %s/\n", rest);
                        if (strlen(subfolder_list) + strlen(folder_line) < sizeof(subfolder_list) - 100) {
                            strcat(subfolder_list, folder_line);
                            subfolder_count++;
                        }
                    }
                }
            }
            current = current->next;
        }
    }
    pthread_mutex_unlock(&folder_map->lock);

    // If folder doesn't exist (not created and no files in it)
    if (!folder_exists) {
        send_response(sock, ERR_FOLDER_NOT_FOUND, "Folder does not exist. Create it with CREATEFOLDER first.");
        return;
    }

    // Build final response
    char final_response[MAX_MSG_LEN * 4];
    snprintf(final_response, sizeof(final_response), 
             "Contents of folder '%s':\n-------------------------------------------\n",
             normalized_folder);
    
    // Show subfolders first
    if (subfolder_count > 0) {
        strcat(final_response, subfolder_list);
    }
    
    // Then show files
    if (file_count > 0) {
        strcat(final_response, file_list);
    }
    
    if (file_count == 0 && subfolder_count == 0) {
        strcat(final_response, "  (empty)\n");
    }
    
    strcat(final_response, "-------------------------------------------\n");
    
    char count_msg[128];
    snprintf(count_msg, sizeof(count_msg), "Total: %d folder(s), %d file(s)\n", subfolder_count, file_count);
    strcat(final_response, count_msg);

    send_response(sock, ERR_NONE, final_response);
    printf("INFO: User '%s' viewed folder '%s' (%d folders, %d files).\n", 
           user, normalized_folder, subfolder_count, file_count);
}

// --- Access Request Handlers ---

void handle_request_access(int sock, const char* buffer, const char* user) {
    char flag[16], filename[MAX_PATH_LEN];
    if (sscanf(buffer, "%*s %s %s", flag, filename) != 2) {
        send_response(sock, ERR_INVALID_ARGS, "Usage: REQUESTACCESS -R|-W <filename>");
        return;
    }

    // Parse permission flag
    AccessPermission requested_perm;
    if (strcmp(flag, "-R") == 0) {
        requested_perm = PERM_READ;
    } else if (strcmp(flag, "-W") == 0) {
        requested_perm = PERM_WRITE;
    } else {
        send_response(sock, ERR_INVALID_ARGS, "Invalid flag. Use -R for read or -W for write.");
        return;
    }

    // Get the file
    FileInfo* file = get_file_with_cache(filename);
    if (!file) {
        send_response(sock, ERR_FILE_NOT_FOUND, "File not found.");
        return;
    }

    // Check if user is the owner
    if (strcmp(file->owner, user) == 0) {
        send_response(sock, ERR_INVALID_ARGS, "You already own this file.");
        return;
    }

    // Check if user already has access
    if (get_permission(file, user) >= requested_perm) {
        send_response(sock, ERR_INVALID_ARGS, "You already have this level of access.");
        return;
    }

    // Check if there's already a pending request from this user
    for (int i = 0; i < file->request_count; i++) {
        if (strcmp(file->pending_requests[i].username, user) == 0) {
            send_response(sock, ERR_INVALID_ARGS, "You already have a pending request for this file.");
            return;
        }
    }

    // Add request
    if (file->request_count >= MAX_ACCESS_REQUESTS) {
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Too many pending requests for this file.");
        return;
    }

    AccessRequest* req = &file->pending_requests[file->request_count++];
    strncpy(req->username, user, MAX_USERNAME_LEN - 1);
    req->username[MAX_USERNAME_LEN - 1] = '\0';
    req->requested_permission = requested_perm;
    req->request_time = time(NULL);

    send_response(sock, ERR_NONE, "Access request submitted. Waiting for owner approval.");
    printf("INFO: User '%s' requested %s access to '%s' (owner: %s).\n", 
           user, requested_perm == PERM_READ ? "READ" : "WRITE", filename, file->owner);
}

void handle_view_requests(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN];
    if (sscanf(buffer, "%*s %s", filename) != 1) {
        send_response(sock, ERR_INVALID_ARGS, "Usage: VIEWREQUESTS <filename>");
        return;
    }

    // Get the file
    FileInfo* file = get_file_with_cache(filename);
    if (!file) {
        send_response(sock, ERR_FILE_NOT_FOUND, "File not found.");
        return;
    }

    // Check if user is the owner
    if (strcmp(file->owner, user) != 0) {
        send_response(sock, ERR_ACCESS_DENIED, "Only the file owner can view access requests.");
        return;
    }

    // Build response
    char response[MAX_MSG_LEN * 2];
    snprintf(response, sizeof(response), "Pending access requests for '%s':\n", filename);
    strcat(response, "-------------------------------------------\n");

    if (file->request_count == 0) {
        strcat(response, "  (no pending requests)\n");
    } else {
        for (int i = 0; i < file->request_count; i++) {
            AccessRequest* req = &file->pending_requests[i];
            char line[512];
            char time_buf[64];
            struct tm* tm_info = localtime(&req->request_time);
            strftime(time_buf, sizeof(time_buf), "%Y-%m-%d %H:%M:%S", tm_info);
            
            snprintf(line, sizeof(line), "  %d. User: %s, Permission: %s, Time: %s\n",
                     i + 1, req->username,
                     req->requested_permission == PERM_READ ? "READ" : "WRITE",
                     time_buf);
            strcat(response, line);
        }
    }
    
    strcat(response, "-------------------------------------------\n");
    snprintf(response + strlen(response), sizeof(response) - strlen(response), 
             "Total: %d request(s)\n", file->request_count);

    send_response(sock, ERR_NONE, response);
    printf("INFO: Owner '%s' viewed requests for '%s' (%d pending).\n", 
           user, filename, file->request_count);
}

void handle_approve_request(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN], target_user[MAX_USERNAME_LEN];
    if (sscanf(buffer, "%*s %s %s", filename, target_user) != 2) {
        send_response(sock, ERR_INVALID_ARGS, "Usage: APPROVEREQUEST <filename> <username>");
        return;
    }

    // Get the file
    FileInfo* file = get_file_with_cache(filename);
    if (!file) {
        send_response(sock, ERR_FILE_NOT_FOUND, "File not found.");
        return;
    }

    // Check if user is the owner
    if (strcmp(file->owner, user) != 0) {
        send_response(sock, ERR_ACCESS_DENIED, "Only the file owner can approve requests.");
        return;
    }

    // Find the request
    int request_idx = -1;
    for (int i = 0; i < file->request_count; i++) {
        if (strcmp(file->pending_requests[i].username, target_user) == 0) {
            request_idx = i;
            break;
        }
    }

    if (request_idx == -1) {
        send_response(sock, ERR_INVALID_ARGS, "No pending request from this user.");
        return;
    }

    // Get the requested permission
    AccessPermission perm = file->pending_requests[request_idx].requested_permission;

    // Add to ACL
    if (file->acl_count >= MAX_ACL_ENTRIES) {
        send_response(sock, ERR_ACL_FULL, "Access control list is full.");
        return;
    }

    AccessControlEntry* entry = &file->acl[file->acl_count++];
    strncpy(entry->username, target_user, MAX_USERNAME_LEN - 1);
    entry->username[MAX_USERNAME_LEN - 1] = '\0';
    entry->permission = perm;

    // Remove request from pending list
    for (int i = request_idx; i < file->request_count - 1; i++) {
        file->pending_requests[i] = file->pending_requests[i + 1];
    }
    file->request_count--;

    char msg[512];
    snprintf(msg, sizeof(msg), "Access request approved. User '%s' now has %s access.",
             target_user, perm == PERM_READ ? "READ" : "WRITE");
    send_response(sock, ERR_NONE, msg);
    printf("INFO: Owner '%s' approved %s access for '%s' to '%s'.\n", 
           user, perm == PERM_READ ? "READ" : "WRITE", target_user, filename);
}

void handle_deny_request(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN], target_user[MAX_USERNAME_LEN];
    if (sscanf(buffer, "%*s %s %s", filename, target_user) != 2) {
        send_response(sock, ERR_INVALID_ARGS, "Usage: DENYREQUEST <filename> <username>");
        return;
    }

    // Get the file
    FileInfo* file = get_file_with_cache(filename);
    if (!file) {
        send_response(sock, ERR_FILE_NOT_FOUND, "File not found.");
        return;
    }

    // Check if user is the owner
    if (strcmp(file->owner, user) != 0) {
        send_response(sock, ERR_ACCESS_DENIED, "Only the file owner can deny requests.");
        return;
    }

    // Find the request
    int request_idx = -1;
    for (int i = 0; i < file->request_count; i++) {
        if (strcmp(file->pending_requests[i].username, target_user) == 0) {
            request_idx = i;
            break;
        }
    }

    if (request_idx == -1) {
        send_response(sock, ERR_INVALID_ARGS, "No pending request from this user.");
        return;
    }

    // Remove request from pending list
    for (int i = request_idx; i < file->request_count - 1; i++) {
        file->pending_requests[i] = file->pending_requests[i + 1];
    }
    file->request_count--;

    char msg[512];
    snprintf(msg, sizeof(msg), "Access request from '%s' denied and removed.", target_user);
    send_response(sock, ERR_NONE, msg);
    printf("INFO: Owner '%s' denied access request from '%s' for '%s'.\n", 
           user, target_user, filename);
}

// --- Checkpoint Handlers ---

void handle_checkpoint(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN], tag[MAX_CHECKPOINT_TAG_LEN];
    if (sscanf(buffer, "%*s %s %s", filename, tag) != 2) {
        send_response(sock, ERR_INVALID_ARGS, "Usage: CHECKPOINT <filename> <tag>");
        return;
    }

    FileInfo* file = get_file_with_cache(filename);
    if (!file) {
        send_response(sock, ERR_FILE_NOT_FOUND, "File not found.");
        return;
    }

    // Only owner or users with write permission can create checkpoints
    if (get_permission(file, user) < PERM_WRITE) {
        send_response(sock, ERR_ACCESS_DENIED, "Write permission required to create checkpoints.");
        return;
    }

    // Check if checkpoint limit reached
    if (file->checkpoint_count >= MAX_CHECKPOINTS) {
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Maximum checkpoint limit reached. Delete old checkpoints first.");
        return;
    }

    // Check if tag already exists
    for (int i = 0; i < file->checkpoint_count; i++) {
        if (strcmp(file->checkpoints[i].tag, tag) == 0) {
            send_response(sock, ERR_FILE_EXISTS, "Checkpoint with this tag already exists.");
            return;
        }
    }

    // Get storage server
    StorageServerInfo* target_ss = hm_get(ss_map, file->ss_key);
    if (!target_ss) {
        send_response(sock, ERR_SS_UNAVAILABLE, "Storage server for file is offline.");
        return;
    }

    // Send checkpoint request to SS
    char req_msg[MAX_MSG_LEN];
    snprintf(req_msg, sizeof(req_msg), "%s %s %s", REQ_CHECKPOINT, filename, tag);
    if (send(target_ss->nm_socket_fd, req_msg, strlen(req_msg), 0) < 0) {
        perror("Send checkpoint request to SS failed");
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Failed to communicate with storage server.");
        return;
    }

    // Wait for SS confirmation
    char ss_resp[MAX_MSG_LEN];
    int read_size = recv(target_ss->nm_socket_fd, ss_resp, sizeof(ss_resp) - 1, 0);
    if (read_size <= 0) {
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "No response from storage server.");
        return;
    }
    ss_resp[read_size] = '\0';

    char ss_resp_cmd[32];
    sscanf(ss_resp, "%s", ss_resp_cmd);

    if (strcmp(ss_resp_cmd, RESP_SUCCESS) == 0) {
        // Add checkpoint to metadata
        strncpy(file->checkpoints[file->checkpoint_count].tag, tag, MAX_CHECKPOINT_TAG_LEN - 1);
        file->checkpoints[file->checkpoint_count].tag[MAX_CHECKPOINT_TAG_LEN - 1] = '\0';
        file->checkpoints[file->checkpoint_count].created_at = time(NULL);
        strncpy(file->checkpoints[file->checkpoint_count].created_by, user, MAX_USERNAME_LEN - 1);
        file->checkpoints[file->checkpoint_count].created_by[MAX_USERNAME_LEN - 1] = '\0';
        file->checkpoint_count++;

        send_response(sock, ERR_NONE, "Checkpoint created successfully!");
        printf("INFO: Checkpoint '%s' created for file '%s' by '%s'.\n", tag, filename, user);
    } else {
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Storage server failed to create checkpoint.");
        printf("WARN: SS failed to create checkpoint '%s' for '%s'.\n", tag, filename);
    }
}

void handle_view_checkpoint(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN], tag[MAX_CHECKPOINT_TAG_LEN];
    if (sscanf(buffer, "%*s %s %s", filename, tag) != 2) {
        send_response(sock, ERR_INVALID_ARGS, "Usage: VIEWCHECKPOINT <filename> <tag>");
        return;
    }

    FileInfo* file = get_file_with_cache(filename);
    if (!file) {
        send_response(sock, ERR_FILE_NOT_FOUND, "File not found.");
        return;
    }

    // Check read permission
    if (get_permission(file, user) < PERM_READ) {
        send_response(sock, ERR_ACCESS_DENIED, "Read permission required to view checkpoints.");
        return;
    }

    // Check if checkpoint exists
    int checkpoint_exists = 0;
    for (int i = 0; i < file->checkpoint_count; i++) {
        if (strcmp(file->checkpoints[i].tag, tag) == 0) {
            checkpoint_exists = 1;
            break;
        }
    }

    if (!checkpoint_exists) {
        send_response(sock, ERR_FILE_NOT_FOUND, "Checkpoint with this tag not found.");
        return;
    }

    // Get storage server
    StorageServerInfo* target_ss = hm_get(ss_map, file->ss_key);
    if (!target_ss) {
        send_response(sock, ERR_SS_UNAVAILABLE, "Storage server for file is offline.");
        return;
    }

    // Send view checkpoint request to SS
    char req_msg[MAX_MSG_LEN];
    snprintf(req_msg, sizeof(req_msg), "%s %s %s", REQ_VIEWCHECKPOINT, filename, tag);
    if (send(target_ss->nm_socket_fd, req_msg, strlen(req_msg), 0) < 0) {
        perror("Send view checkpoint request to SS failed");
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Failed to communicate with storage server.");
        return;
    }

    // Wait for SS response with content
    char ss_resp[MAX_MSG_LEN * 2];
    int read_size = recv(target_ss->nm_socket_fd, ss_resp, sizeof(ss_resp) - 1, 0);
    if (read_size <= 0) {
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "No response from storage server.");
        return;
    }
    ss_resp[read_size] = '\0';

    // Forward the response to client (includes SUCCESS header and content)
    send(sock, ss_resp, strlen(ss_resp), 0);
    printf("INFO: User '%s' viewed checkpoint '%s' of file '%s'.\n", user, tag, filename);
}

void handle_revert(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN], tag[MAX_CHECKPOINT_TAG_LEN];
    if (sscanf(buffer, "%*s %s %s", filename, tag) != 2) {
        send_response(sock, ERR_INVALID_ARGS, "Usage: REVERT <filename> <tag>");
        return;
    }

    FileInfo* file = get_file_with_cache(filename);
    if (!file) {
        send_response(sock, ERR_FILE_NOT_FOUND, "File not found.");
        return;
    }

    // Need write permission to revert
    if (get_permission(file, user) < PERM_WRITE) {
        send_response(sock, ERR_ACCESS_DENIED, "Write permission required to revert file.");
        return;
    }

    // Check if checkpoint exists
    int checkpoint_exists = 0;
    for (int i = 0; i < file->checkpoint_count; i++) {
        if (strcmp(file->checkpoints[i].tag, tag) == 0) {
            checkpoint_exists = 1;
            break;
        }
    }

    if (!checkpoint_exists) {
        send_response(sock, ERR_FILE_NOT_FOUND, "Checkpoint with this tag not found.");
        return;
    }

    // Get storage server
    StorageServerInfo* target_ss = hm_get(ss_map, file->ss_key);
    if (!target_ss) {
        send_response(sock, ERR_SS_UNAVAILABLE, "Storage server for file is offline.");
        return;
    }

    // Send revert request to SS
    char req_msg[MAX_MSG_LEN];
    snprintf(req_msg, sizeof(req_msg), "%s %s %s", REQ_REVERT, filename, tag);
    if (send(target_ss->nm_socket_fd, req_msg, strlen(req_msg), 0) < 0) {
        perror("Send revert request to SS failed");
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Failed to communicate with storage server.");
        return;
    }

    // Wait for SS confirmation
    char ss_resp[MAX_MSG_LEN];
    int read_size = recv(target_ss->nm_socket_fd, ss_resp, sizeof(ss_resp) - 1, 0);
    if (read_size <= 0) {
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "No response from storage server.");
        return;
    }
    ss_resp[read_size] = '\0';

    char ss_resp_cmd[32];
    sscanf(ss_resp, "%s", ss_resp_cmd);

    if (strcmp(ss_resp_cmd, RESP_SUCCESS) == 0) {
        file->modified_at = time(NULL);
        cache_invalidate(filename);  // Invalidate cache since content changed
        
        send_response(sock, ERR_NONE, "File reverted to checkpoint successfully!");
        printf("INFO: File '%s' reverted to checkpoint '%s' by '%s'.\n", filename, tag, user);
    } else {
        send_response(sock, ERR_INTERNAL_SERVER_ERROR, "Storage server failed to revert file.");
        printf("WARN: SS failed to revert file '%s' to checkpoint '%s'.\n", filename, tag);
    }
}

void handle_list_checkpoints(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN];
    if (sscanf(buffer, "%*s %s", filename) != 1) {
        send_response(sock, ERR_INVALID_ARGS, "Usage: LISTCHECKPOINTS <filename>");
        return;
    }

    FileInfo* file = get_file_with_cache(filename);
    if (!file) {
        send_response(sock, ERR_FILE_NOT_FOUND, "File not found.");
        return;
    }

    // Check read permission
    if (get_permission(file, user) < PERM_READ) {
        send_response(sock, ERR_ACCESS_DENIED, "Read permission required to list checkpoints.");
        return;
    }

    // Build checkpoint list
    char response[MAX_MSG_LEN * 2];
    snprintf(response, sizeof(response), "Checkpoints for '%s':\n", filename);
    strcat(response, "-------------------------------------------\n");

    if (file->checkpoint_count == 0) {
        strcat(response, "  (no checkpoints)\n");
    } else {
        for (int i = 0; i < file->checkpoint_count; i++) {
            char checkpoint_line[512];
            char time_str[64];
            strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S", 
                    localtime(&file->checkpoints[i].created_at));
            
            snprintf(checkpoint_line, sizeof(checkpoint_line), 
                    "  [%d] %s (created by %s on %s)\n",
                    i + 1, file->checkpoints[i].tag, 
                    file->checkpoints[i].created_by, time_str);
            
            if (strlen(response) + strlen(checkpoint_line) < sizeof(response) - 100) {
                strcat(response, checkpoint_line);
            }
        }
    }
    
    strcat(response, "-------------------------------------------\n");
    char count_msg[64];
    snprintf(count_msg, sizeof(count_msg), "Total: %d checkpoint(s)\n", file->checkpoint_count);
    strcat(response, count_msg);

    send_response(sock, ERR_NONE, response);
    printf("INFO: User '%s' listed checkpoints for file '%s'.\n", user, filename);
}
//############## LLM Generated Code #######