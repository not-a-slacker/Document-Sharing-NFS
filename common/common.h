// File: docs++/common/common.h

#ifndef COMMON_H
#define COMMON_H

#include <time.h>
#include <netinet/in.h> // For INET_ADDRSTRLEN

// --- Network Configuration ---
#define NM_IP "127.0.0.1"
#define NM_PORT 8080

// --- Buffer Sizes ---
#define MAX_MSG_LEN 4096
#define MAX_PATH_LEN 1024
#define MAX_USERNAME_LEN 256
#define MAX_ACL_ENTRIES 50 // Max users with special permissions per file

// --- Permissions ---
typedef enum {
    PERM_NONE = 0,
    PERM_READ = 1,
    PERM_WRITE = 2 // Write implies Read
} AccessPermission;

// --- Data Structures ---

// An entry in the Access Control List
typedef struct {
    char username[MAX_USERNAME_LEN];
    AccessPermission permission;
} AccessControlEntry;

// Metadata for a single file, stored on the Name Server
typedef struct {
    char filename[MAX_PATH_LEN];
    char owner[MAX_USERNAME_LEN];
    char ss_key[256]; // Key to find the SS in the ss_map (e.g., "127.0.0.1:9090")
    long size;
    time_t created_at;
    time_t modified_at;
    AccessControlEntry acl[MAX_ACL_ENTRIES];
    int acl_count;
} FileInfo;

// Information about a connected client
typedef struct {
    char username[MAX_USERNAME_LEN];
    // ... other info if needed
} ClientInfo;

// Information about a registered storage server
typedef struct {
    char ip_addr[INET_ADDRSTRLEN];
    int client_port;  // Port for talking to clients
    int socket_fd;    // Socket for talking to the Name Server
} StorageServerInfo;

// --- Communication Protocol Definitions (Phase 2) ---

// Client -> Name Server Commands
#define CMD_CLIENT_REGISTER "CL_REG" // CLIENT_REGISTER <username>
#define CMD_CREATE "CREATE"     // CREATE <filename>
#define CMD_DELETE "DELETE"     // DELETE <filename>
#define CMD_VIEW "VIEW"         // VIEW [-a] [-l]
#define CMD_INFO "INFO"         // INFO <filename>
#define CMD_ADDACCESS "ADDACCESS" // ADDACCESS -R|-W <filename> <username>
#define CMD_REMACCESS "REMACCESS" // REMACCESS <filename> <username>
#define CMD_LIST "LIST"

#define CMD_SS_REGISTER "SS_REG" // SS_REGISTER <ip> <client_port>

// Name Server -> Storage Server Commands

#define REQ_CREATE "REQ_CREATE" // REQ_CREATE <filename>
#define REQ_DELETE "REQ_DELETE" // REQ_DELETE <filename>


// Generic Responses
#define RESP_SUCCESS "SUCCESS"
#define RESP_FAILURE "FAILURE"

#endif // COMMON_H