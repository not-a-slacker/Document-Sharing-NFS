// File: docs++/common/common.h
//############## LLM Generated Code #######
#ifndef COMMON_H
#define COMMON_H

#include <time.h>
#include <netinet/in.h> // For INET_ADDRSTRLEN
#include <pthread.h>    // For mutexes in file content

// --- Network Configuration ---
#define NM_IP "127.0.0.1"
#define NM_PORT 8080
#define SS_CLIENT_BASE_PORT 9000 // Base port for SS client connections

// --- Buffer Sizes ---
#define MAX_MSG_LEN 4096
#define MAX_PATH_LEN 1024
#define MAX_USERNAME_LEN 256
#define MAX_ACL_ENTRIES 50 // Max users with special permissions per file
#define MAX_WORD_LEN 256   // Max length of a single word

// --- Permissions ---
typedef enum {
    PERM_NONE = 0,
    PERM_READ = 1,
    PERM_WRITE = 2 // Write implies Read
} AccessPermission;

// --- Data Structures for File Content (NEW) ---

// A node representing a single word
typedef struct WordNode {
    char word[MAX_WORD_LEN];
    int trailing_spaces; // Number of spaces after this word (default 1)
    int is_newline; // Flag: 1 if this is a newline node ("\n"), 0 otherwise
    struct WordNode *next;
} WordNode;

// A node representing a single sentence
typedef struct SentenceNode {
    WordNode *head_word;
    WordNode *tail_word; // To make appending words efficient
    int word_count;
    pthread_mutex_t lock; // For sentence-level locking during WRITE
    struct SentenceNode *next;
} SentenceNode;

// Represents the entire content of a file as a linked list of sentences
typedef struct FileContent {
    SentenceNode *head_sentence;
    SentenceNode *tail_sentence; // To make appending sentences efficient
    int sentence_count;
    int word_count;      // NEW: Total words in the file
    long size;           // NEW: Total characters in the file
    pthread_mutex_t content_lock; // For operations affecting the whole file content structure
} FileContent;


// --- Data Structures (Existing, potentially updated) ---

// An entry in the Access Control List
typedef struct {
    char username[MAX_USERNAME_LEN];
    AccessPermission permission;
} AccessControlEntry;

// An access request from a user
#define MAX_ACCESS_REQUESTS 50
typedef struct {
    char username[MAX_USERNAME_LEN];
    AccessPermission requested_permission;
    time_t request_time;
} AccessRequest;

// A checkpoint for file versioning
#define MAX_CHECKPOINTS 20
#define MAX_CHECKPOINT_TAG_LEN 64
typedef struct {
    char tag[MAX_CHECKPOINT_TAG_LEN];
    time_t created_at;
    char created_by[MAX_USERNAME_LEN];
} CheckpointInfo;

// Metadata for a single file, stored on the Name Server
typedef struct {
    char filename[MAX_PATH_LEN];
    char owner[MAX_USERNAME_LEN];
    char ss_key[256]; // Key to find the SS in the ss_map (e.g., "127.0.0.1:9090")
    long size; // Total characters
    int word_count; // Total words
    int sentence_count; // Total sentences
    time_t created_at;
    time_t modified_at;
    time_t last_accessed_at; // NEW: For INFO -l
    char last_accessed_by[MAX_USERNAME_LEN]; // NEW: For INFO -l
    AccessControlEntry acl[MAX_ACL_ENTRIES];
    int acl_count;
    AccessRequest pending_requests[MAX_ACCESS_REQUESTS];
    int request_count;
    CheckpointInfo checkpoints[MAX_CHECKPOINTS];
    int checkpoint_count;
    // No FileContent here, as NM only stores metadata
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
    int nm_socket_fd; // Socket for talking to the Name Server (renamed from socket_fd for clarity)
    // NEW: Add a list of files it currently holds (filenames only)
    // This could be a simple array of strings or another hash map
    // For now, let's assume the SS just tells the NM what it has on registration
    // and NM maintains the source of truth for file-to-SS mapping.
    // If SS fails and reconnects, it would re-register its files.
} StorageServerInfo;

// --- Communication Protocol Definitions ---

// Client -> Name Server Commands
#define CMD_CLIENT_REGISTER "CL_REG" // CLIENT_REGISTER <username>
#define CMD_CREATE "CREATE"     // CREATE <filename>
#define CMD_DELETE "DELETE"     // DELETE <filename>
#define CMD_VIEW "VIEW"         // VIEW [-a] [-l]
#define CMD_INFO "INFO"         // INFO <filename>
#define CMD_READ "READ"         // READ <filename>
#define CMD_WRITE "WRITE"       // WRITE <filename> <sentence_number> <word_index> <content>
#define CMD_UNDO "UNDO"         // UNDO <filename>
#define CMD_STREAM "STREAM"     // STREAM <filename>
#define CMD_LIST "LIST"         // LIST
#define CMD_ADDACCESS "ADDACCESS" // ADDACCESS -R|-W <filename> <username>
#define CMD_REMACCESS "REMACCESS" // REMACCESS <filename> <username>
#define CMD_EXEC "EXEC"         // EXEC <filename>
#define CMD_CREATEFOLDER "CREATEFOLDER" // CREATEFOLDER <foldername>
#define CMD_MOVE "MOVE"         // MOVE <filename> <foldername>
#define CMD_VIEWFOLDER "VIEWFOLDER" // VIEWFOLDER <foldername>
#define CMD_REQUESTACCESS "REQUESTACCESS" // REQUESTACCESS -R|-W <filename>
#define CMD_VIEWREQUESTS "VIEWREQUESTS" // VIEWREQUESTS <filename>
#define CMD_APPROVEREQUEST "APPROVEREQUEST" // APPROVEREQUEST <filename> <username>
#define CMD_DENYREQUEST "DENYREQUEST" // DENYREQUEST <filename> <username>
#define CMD_CHECKPOINT "CHECKPOINT" // CHECKPOINT <filename> <tag>
#define CMD_VIEWCHECKPOINT "VIEWCHECKPOINT" // VIEWCHECKPOINT <filename> <tag>
#define CMD_REVERT "REVERT" // REVERT <filename> <tag>
#define CMD_LISTCHECKPOINTS "LISTCHECKPOINTS" // LISTCHECKPOINTS <filename>

// Storage Server -> Name Server Commands
#define CMD_SS_REGISTER "SS_REG" // SS_REGISTER <ip> <client_port> <file1> <file2> ...

// Name Server -> Storage Server Commands
#define REQ_CREATE "REQ_CREATE" // REQ_CREATE <filename>
#define REQ_CREATE_WITH_CONTENT "REQ_CREATE_WITH_CONTENT" // REQ_CREATE_WITH_CONTENT <filename>\n<content>
#define REQ_DELETE "REQ_DELETE" // REQ_DELETE <filename>
#define REQ_GET_CONTENT "REQ_GET_CONTENT" 
#define REQ_CREATE_FOLDER "REQ_CREATE_FOLDER" // REQ_CREATE_FOLDER <foldername>
#define REQ_MOVE "REQ_MOVE" // REQ_MOVE <filename> <foldername>
#define REQ_CHECKPOINT "REQ_CHECKPOINT" // REQ_CHECKPOINT <filename> <tag>
#define REQ_VIEWCHECKPOINT "REQ_VIEWCHECKPOINT" // REQ_VIEWCHECKPOINT <filename> <tag>
#define REQ_REVERT "REQ_REVERT" // REQ_REVERT <filename> <tag>
#define REQ_LISTCHECKPOINTS "REQ_LISTCHECKPOINTS" // REQ_LISTCHECKPOINTS <filename>
#define REQ_GET_CHECKPOINT "REQ_GET_CHECKPOINT" // REQ_GET_CHECKPOINT <filename> <tag> - Get checkpoint content
#define REQ_CREATE_CHECKPOINT_WITH_CONTENT "REQ_CREATE_CHECKPOINT_WITH_CONTENT" // REQ_CREATE_CHECKPOINT_WITH_CONTENT <filename> <tag>\n<content>
#define REQ_DELETE_CHECKPOINT "REQ_DELETE_CHECKPOINT" // REQ_DELETE_CHECKPOINT <filename> <tag>
#define REQ_READ_SS_INFO "REQ_READ_SS_INFO" // NM asks SS for its IP/Port to pass to client for READ/WRITE/STREAM
#define REQ_READ_FILE_CONTENT "REQ_READ_FILE_CONTENT" // NM asks SS for file content (e.g., for EXEC)
#define REQ_WRITE_FILE_CONTENT "REQ_WRITE_FILE_CONTENT" // NM asks SS to write (or rather, client will directly)

// Name Server -> Client Responses for direct SS connection
#define RESP_SS_CONN_INFO "SS_CONN_INFO" // SS_CONN_INFO <ip> <port>

// Generic Responses
#define RESP_SUCCESS "SUCCESS"
#define RESP_FAILURE "FAILURE"
#define RESP_ACK "ACK" // General acknowledgement

// --- Error Codes (NEW - as per assignment) ---
typedef enum {
    ERR_NONE = 0,
    ERR_FILE_NOT_FOUND,
    ERR_ACCESS_DENIED,
    ERR_FILE_EXISTS,
    ERR_SS_UNAVAILABLE,
    ERR_INVALID_COMMAND,
    ERR_INVALID_ARGS,
    ERR_SENTENCE_LOCKED,
    ERR_SENTENCE_INDEX_OUT_OF_RANGE,
    ERR_WORD_INDEX_OUT_OF_RANGE,
    ERR_INTERNAL_SERVER_ERROR,
    ERR_ACL_FULL,
    ERR_USER_NOT_FOUND,
    ERR_FOLDER_NOT_FOUND,
    ERR_FOLDER_EXISTS,
    ERR_INVALID_PATH,
    // Add more as needed
} ErrorCode;

// Function to get string representation of error code
const char* get_error_message(ErrorCode code);


#endif // COMMON_H
//############## LLM Generated Code #######