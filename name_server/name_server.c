// File: docs++/name_server/name_server.c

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

    pthread_mutex_lock(&ss_list_lock);
    if (ss_count == 0) {
        pthread_mutex_unlock(&ss_list_lock);
        send_response(sock, ERR_SS_UNAVAILABLE, "No storage servers available.");
        return;
    }
    StorageServerInfo* target_ss = ss_list[next_ss_idx];
    next_ss_idx = (next_ss_idx + 1) % ss_count;
    pthread_mutex_unlock(&ss_list_lock);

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