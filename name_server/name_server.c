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
#include "../common/common.h"
#include "ns_utils.h"

// --- Global Data Stores ---
HashMap *client_map;
HashMap *ss_map;
HashMap *file_map;

// For Round-Robin SS selection
StorageServerInfo* ss_list[100]; // Static array for simplicity
int ss_count = 0;
int next_ss_idx = 0;
pthread_mutex_t ss_list_lock = PTHREAD_MUTEX_INITIALIZER;

// --- Helper Function Prototypes ---
void free_client_info(void* data) { if(data) free(data); }
void free_ss_info(void* data) { if(data) free(data); }
void free_file_info(void* data); // Definition is in ns_utils.c
AccessPermission get_permission(FileInfo* file, const char* username);
void handle_create(int sock, const char* buffer, const char* user);
void handle_delete(int sock, const char* buffer, const char* user);
void handle_view(int sock, const char* buffer, const char* user);
void handle_info(int sock, const char* buffer, const char* user);
void handle_access(int sock, const char* buffer, const char* user);

// --- Main Connection Handler ---
void *handle_connection(void *socket_desc) {
    int sock = *(int*)socket_desc;
    char buffer[MAX_MSG_LEN];
    char current_user[MAX_USERNAME_LEN] = {0};
    int read_size;

    // Handle initial registration
    if ((read_size = recv(sock, buffer, MAX_MSG_LEN, 0)) > 0) {
        buffer[read_size] = '\0';
        char command[32];
        sscanf(buffer, "%s", command);

        if (strcmp(command, CMD_CLIENT_REGISTER) == 0) {
            sscanf(buffer, "%*s %s", current_user);
            ClientInfo *new_client = malloc(sizeof(ClientInfo));
            strcpy(new_client->username, current_user);
            hm_put(client_map, current_user, new_client);
            printf("INFO: Client '%s' registered.\n", current_user);
        } else if (strcmp(command, CMD_SS_REGISTER) == 0) {
            char ip[INET_ADDRSTRLEN];
            int port;
            sscanf(buffer, "%*s %s %d", ip, &port);

            StorageServerInfo *new_ss = malloc(sizeof(StorageServerInfo));
            strcpy(new_ss->ip_addr, ip);
            new_ss->client_port = port;
            new_ss->socket_fd = sock;
            
            char ss_key[256];
            snprintf(ss_key, sizeof(ss_key), "%s:%d", ip, port);
            hm_put(ss_map, ss_key, new_ss);

            pthread_mutex_lock(&ss_list_lock);
            if (ss_count < 100) ss_list[ss_count++] = new_ss;
            pthread_mutex_unlock(&ss_list_lock);

            printf("INFO: Storage Server %s registered.\n", ss_key);
            // This thread now becomes the dedicated listener for this SS
            // We don't free the socket descriptor, just the pointer to it.
            free(socket_desc);
            return 0; // End thread, socket is kept alive by SS logic
        } else {
             printf("WARN: Unrecognized registration. Closing.\n");
             close(sock);
             free(socket_desc);
             return 0;
        }
    }

    // Loop to handle further commands from a registered client
    while ((read_size = recv(sock, buffer, MAX_MSG_LEN, 0)) > 0) {
        buffer[read_size] = '\0';
        char command[32];
        sscanf(buffer, "%s", command);
        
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
        }
        // LIST command from Phase 1 can be added here if desired
    }
    
    // Cleanup on client disconnection
    if (read_size == 0) {
        printf("INFO: Client '%s' disconnected.\n", current_user);
        void* val = hm_get(client_map, current_user);
        hm_remove(client_map, current_user);
        free_client_info(val);
    } else if (read_size == -1) {
        perror("recv failed");
    }

    free(socket_desc);
    close(sock);
    return 0;
}

// --- Main Function ---
int main() {
    // Initialization... (same as Phase 1, but add file_map)
    client_map = hm_create();
    ss_map = hm_create();
    file_map = hm_create();
    // ... rest of main is identical to Phase 1
    int server_sock, new_sock;
    struct sockaddr_in server_addr;
    socklen_t client_len = sizeof(struct sockaddr_in);

    server_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (server_sock == -1) { perror("Could not create socket"); return 1; }
    printf("Name Server socket created.\n");

    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(NM_PORT);

    if (bind(server_sock, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        perror("Bind failed"); close(server_sock); return 1;
    }
    printf("Bind successful on port %d.\n", NM_PORT);

    listen(server_sock, 10);
    printf("Name Server waiting for incoming connections...\n");

    while ((new_sock = accept(server_sock, NULL, NULL))) {
        printf("Connection accepted...\n");
        pthread_t conn_thread;
        int *new_sock_ptr = malloc(sizeof(int));
        *new_sock_ptr = new_sock;
        if (pthread_create(&conn_thread, NULL, handle_connection, (void*) new_sock_ptr) < 0) {
            perror("Could not create thread");
            free(new_sock_ptr); close(new_sock);
        }
    }
    // ... cleanup ...
    hm_destroy(client_map, free_client_info);
    hm_destroy(ss_map, free_ss_info);
    hm_destroy(file_map, free_file_info);
    close(server_sock);
    return 0;
}


// --- Command Handler Implementations ---

void handle_create(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN];
    sscanf(buffer, "%*s %s", filename);

    if (hm_get(file_map, filename)) {
        send(sock, "FAILURE: File already exists.", 28, 0);
        return;
    }

    pthread_mutex_lock(&ss_list_lock);
    if (ss_count == 0) {
        pthread_mutex_unlock(&ss_list_lock);
        send(sock, "FAILURE: No storage servers available.", 38, 0);
        return;
    }
    StorageServerInfo* target_ss = ss_list[next_ss_idx];
    next_ss_idx = (next_ss_idx + 1) % ss_count;
    pthread_mutex_unlock(&ss_list_lock);

    char req_msg[MAX_MSG_LEN];
    snprintf(req_msg, sizeof(req_msg), "%s %s", REQ_CREATE, filename);
    send(target_ss->socket_fd, req_msg, strlen(req_msg), 0);
    
    char ss_resp[MAX_MSG_LEN];
    if (recv(target_ss->socket_fd, ss_resp, sizeof(ss_resp), 0) > 0 && strncmp(ss_resp, RESP_SUCCESS, 7) == 0) {
        FileInfo* new_file = malloc(sizeof(FileInfo));
        strcpy(new_file->filename, filename);
        strcpy(new_file->owner, user);
        snprintf(new_file->ss_key, sizeof(new_file->ss_key), "%s:%d", target_ss->ip_addr, target_ss->client_port);
        new_file->created_at = time(NULL);
        new_file->modified_at = time(NULL);
        new_file->size = 0;
        new_file->acl_count = 0;
        
        hm_put(file_map, filename, new_file);
        send(sock, "SUCCESS: File created.", 22, 0);
        printf("INFO: File '%s' created by '%s' on SS %s.\n", filename, user, new_file->ss_key);
    } else {
        send(sock, "FAILURE: Storage server could not create file.", 46, 0);
    }
}

void handle_delete(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN];
    sscanf(buffer, "%*s %s", filename);

    FileInfo* file = hm_get(file_map, filename);
    if (!file) {
        send(sock, "FAILURE: File not found.", 24, 0);
        return;
    }
    if (strcmp(file->owner, user) != 0) {
        send(sock, "FAILURE: Access denied. Only the owner can delete.", 49, 0);
        return;
    }

    StorageServerInfo* target_ss = hm_get(ss_map, file->ss_key);
    if (!target_ss) {
         send(sock, "FAILURE: Internal error. Storage server not found.", 50, 0);
         return;
    }

    char req_msg[MAX_MSG_LEN];
    snprintf(req_msg, sizeof(req_msg), "%s %s", REQ_DELETE, filename);
    send(target_ss->socket_fd, req_msg, strlen(req_msg), 0);

    char ss_resp[MAX_MSG_LEN];
    if (recv(target_ss->socket_fd, ss_resp, sizeof(ss_resp), 0) > 0 && strncmp(ss_resp, RESP_SUCCESS, 7) == 0) {
        hm_remove(file_map, filename);
        free_file_info(file);
        send(sock, "SUCCESS: File deleted.", 22, 0);
        printf("INFO: File '%s' deleted by '%s'.\n", filename, user);
    } else {
        send(sock, "FAILURE: Storage server could not delete file.", 46, 0);
    }
}

void handle_view(int sock, const char* buffer, const char* user) {
    int show_all = (strstr(buffer, "-a") != NULL);
    int show_details = (strstr(buffer, "-l") != NULL);
    
    char response[MAX_MSG_LEN] = "";
    if (show_details) {
        strcat(response, "Filename              | Owner                 | Size\n");
        strcat(response, "----------------------+-----------------------+----------\n");
    }

    pthread_mutex_lock(&file_map->lock);
    for (int i = 0; i < HASH_MAP_SIZE; i++) {
        Node* current = file_map->buckets[i];
        while(current) {
            FileInfo* file = (FileInfo*)current->value;
            if (show_all || get_permission(file, user) >= PERM_READ) {
                char line[256];
                if (show_details) {
                    snprintf(line, sizeof(line), "%-21s | %-21s | %ld bytes\n", file->filename, file->owner, file->size);
                } else {
                    snprintf(line, sizeof(line), "%s\n", file->filename);
                }
                strcat(response, line);
            }
            current = current->next;
        }
    }
    pthread_mutex_unlock(&file_map->lock);

    send(sock, response, strlen(response), 0);
}

void handle_info(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN];
    sscanf(buffer, "%*s %s", filename);

    FileInfo* file = hm_get(file_map, filename);
    if (!file || get_permission(file, user) < PERM_READ) {
        send(sock, "FAILURE: File not found or access denied.", 42, 0);
        return;
    }

    char response[MAX_MSG_LEN];
    char created_time[20], modified_time[20];
    strftime(created_time, sizeof(created_time), "%Y-%m-%d %H:%M:%S", localtime(&file->created_at));
    strftime(modified_time, sizeof(modified_time), "%Y-%m-%d %H:%M:%S", localtime(&file->modified_at));
    
    snprintf(response, sizeof(response),
        "File: %s\nOwner: %s\nSize: %ld bytes\nCreated: %s\nModified: %s\n",
        file->filename, file->owner, file->size, created_time, modified_time);

    char access_list[1024] = "Access: ";
    char owner_perm[MAX_USERNAME_LEN + 6];
    snprintf(owner_perm, sizeof(owner_perm), "%s (RW), ", file->owner);
    strcat(access_list, owner_perm);
    for (int i = 0; i < file->acl_count; i++) {
        char perm_str[MAX_USERNAME_LEN + 6];
        snprintf(perm_str, sizeof(perm_str), "%s (%s), ", file->acl[i].username, file->acl[i].permission == PERM_WRITE ? "RW" : "R");
        strcat(access_list, perm_str);
    }
    // Remove trailing comma and space
    if (strlen(access_list) > 8) access_list[strlen(access_list) - 2] = '\0';
    
    strcat(response, access_list);
    send(sock, response, strlen(response), 0);
}

void handle_access(int sock, const char* buffer, const char* user) {
    char command[32], filename[MAX_PATH_LEN], target_user[MAX_USERNAME_LEN], flag[4];
    int is_add = (strncmp(buffer, CMD_ADDACCESS, strlen(CMD_ADDACCESS)) == 0);
    
    if (is_add) {
        sscanf(buffer, "%*s %s %s %s", flag, filename, target_user);
    } else { // REMACCESS
        sscanf(buffer, "%*s %s %s", filename, target_user);
    }

    FileInfo* file = hm_get(file_map, filename);
    if (!file || strcmp(file->owner, user) != 0) {
        send(sock, "FAILURE: File not found or you are not the owner.", 50, 0);
        return;
    }
    if (!hm_get(client_map, target_user)) {
        send(sock, "FAILURE: Target user does not exist.", 35, 0);
        return;
    }

    // Lock file map for modification
    pthread_mutex_lock(&file_map->lock);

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
        } else if (file->acl_count < MAX_ACL_ENTRIES) { // Add new user to ACL
            strcpy(file->acl[file->acl_count].username, target_user);
            file->acl[file->acl_count].permission = perm;
            file->acl_count++;
        } else {
            send(sock, "FAILURE: Access control list is full.", 38, 0);
            pthread_mutex_unlock(&file_map->lock);
            return;
        }
        send(sock, "SUCCESS: Access granted.", 24, 0);
    } else { // REMACCESS
        if (found_idx != -1) {
            // Remove by shifting the rest of the list down
            for (int i = found_idx; i < file->acl_count - 1; i++) {
                file->acl[i] = file->acl[i+1];
            }
            file->acl_count--;
            send(sock, "SUCCESS: Access removed.", 24, 0);
        } else {
            send(sock, "FAILURE: User not in access list.", 34, 0);
        }
    }
    
    pthread_mutex_unlock(&file_map->lock);
}

// --- Utility Functions ---

AccessPermission get_permission(FileInfo* file, const char* username) {
    if (strcmp(file->owner, username) == 0) {
        return PERM_WRITE;
    }
    for (int i = 0; i < file->acl_count; i++) {
        if (strcmp(file->acl[i].username, username) == 0) {
            return file->acl[i].permission;
        }
    }
    return PERM_NONE;
}