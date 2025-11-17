[![Review Assignment Due Date](https://classroom.github.com/assets/deadline-readme-button-22041afd0340ce965d47ae6ef1cefeee28c7c493a6346c4f15d667ab976d596c.svg)](https://classroom.github.com/a/0ek2UV58)

# Network File System (NFS) Implementation

## Table of Contents
1. [System Architecture](#system-architecture)
2. [Data Structures](#data-structures)
3. [Core Components](#core-components)
4. [Implementation Details](#implementation-details)
5. [Communication Protocol](#communication-protocol)
6. [Key Features](#key-features)
7. [Build and Run](#build-and-run)

---

## System Architecture

This Network File System consists of three main components:

```
┌─────────────┐         ┌──────────────┐         ┌─────────────────┐
│   Client    │◄───────►│ Name Server  │◄───────►│Storage Server(s)│
│  (User)     │         │   (NM)       │         │     (SS)        │
└─────────────┘         └──────────────┘         └─────────────────┘
     │                         │                         │
     │                    ┌────▼────┐              ┌────▼────┐
     │                    │File Map │              │File     │
     │                    │SS Map   │              │Cache    │
     │                    │Client   │              │(In-Mem) │
     │                    │Map      │              └─────────┘
     │                    └─────────┘
     │
     └──────► Direct Connection for READ/WRITE/STREAM
```

### Component Responsibilities

1. **Name Server (NM)**:
   - Central coordinator
   - Maintains file metadata (ownership, permissions, location)
   - Routes client requests to appropriate storage servers
   - Handles access control and authentication

2. **Storage Server (SS)**:
   - Physical file storage
   - In-memory file cache for performance
   - Handles READ, WRITE, UNDO, STREAM operations
   - Manages sentence-level locking

3. **Client**:
   - User interface
   - Communicates with NM for file discovery
   - Establishes direct connection with SS for data operations

---

## Data Structures

### 1. File Content Representation

The core innovation of this system is representing files as **linked lists of sentences**, where each sentence is a **linked list of words**.

```c
// A single word node
typedef struct WordNode {
    char word[MAX_WORD_LEN];      // The actual word content
    struct WordNode *next;         // Pointer to next word
} WordNode;

// A sentence node with word-level granularity
typedef struct SentenceNode {
    WordNode *head_word;           // First word in sentence
    WordNode *tail_word;           // Last word (for O(1) append)
    int word_count;                // Number of words
    pthread_mutex_t lock;          // For sentence-level locking during WRITE
    struct SentenceNode *next;     // Next sentence
} SentenceNode;

// Complete file content
typedef struct FileContent {
    SentenceNode *head_sentence;   // First sentence
    SentenceNode *tail_sentence;   // Last sentence (for O(1) append)
    int sentence_count;            // Total sentences
    int word_count;                // Total words in file
    long size;                     // Total characters
    pthread_mutex_t content_lock;  // For file-level operations
} FileContent;
```

**Why this structure?**
- Enables **sentence-level locking** for concurrent writes
- Allows **word-level editing** without string manipulation
- Efficient **insertion/deletion** at any position
- Natural representation for the assignment requirements

### 2. In-Memory File Storage (Storage Server)

```c
typedef struct {
    FileContent* content;          // Current file state
    FileContent* undo_backup;      // Previous state for UNDO (1-level)
} InMemFile;
```

Each file in the storage server has:
- **Current content**: Active version being read/written
- **Undo backup**: Copy of state before last WRITE operation

### 3. File Metadata (Name Server)

```c
typedef struct {
    char filename[MAX_PATH_LEN];
    char owner[MAX_USERNAME_LEN];
    char ss_key[256];              // IP:Port of storage server
    long size;                     // File size in bytes
    int word_count;                // Total words
    int sentence_count;            // Total sentences
    time_t created_at;
    time_t modified_at;
    time_t last_accessed_at;
    char last_accessed_by[MAX_USERNAME_LEN];
    AccessControlEntry acl[MAX_ACL_ENTRIES];  // Access control list
    int acl_count;
} FileInfo;
```

### 4. Access Control

```c
typedef enum {
    PERM_NONE = 0,
    PERM_READ = 1,
    PERM_WRITE = 2  // Write implies Read
} AccessPermission;

typedef struct {
    char username[MAX_USERNAME_LEN];
    AccessPermission permission;
} AccessControlEntry;
```

### 5. HashMap for Efficient Lookups

```c
typedef struct Node {
    char *key;
    void *value;
    struct Node *next;
} Node;

typedef struct {
    Node *buckets[HASH_MAP_SIZE];
    pthread_mutex_t lock;
} HashMap;
```

**Three hashmaps in Name Server**:
- `file_map`: filename → FileInfo
- `ss_map`: "ip:port" → StorageServerInfo  
- `client_map`: username → ClientInfo

**One hashmap in Storage Server**:
- `file_cache`: filename → InMemFile

---

## Core Components

### 1. File Parsing: String to Linked List

**Challenge**: Convert raw text into sentence/word structure.

**Solution**: Two-phase parsing

```c
FileContent* parse_string_to_file_content(const char* raw_content) {
    FileContent* file_content = create_file_content();
    char* content_copy = strdup(raw_content);
    
    SentenceNode* current_sentence = create_sentence_node();
    
    // Tokenize by whitespace to get words
    char* word_token = strtok_r(content_copy, " \n\t", &word_saveptr);
    
    while (word_token != NULL) {
        add_word_to_sentence(current_sentence, word_token);
        
        // Check if word ends with sentence delimiter
        char last_char = word_token[strlen(word_token) - 1];
        if (is_sentence_delimiter(last_char)) {  // . ! ?
            add_sentence_to_file(file_content, current_sentence);
            current_sentence = create_sentence_node();
        }
        word_token = strtok_r(NULL, " \n\t", &word_saveptr);
    }
    
    // Handle remaining content
    if (current_sentence->head_word != NULL) {
        add_sentence_to_file(file_content, current_sentence);
    }
    
    free(content_copy);
    return file_content;
}
```

**Example**:
```
Input: "Hello world. How are you?"

Parsed Structure:
Sentence 1: ["Hello", "world."]
Sentence 2: ["How", "are", "you?"]
```

### 2. File Serialization: Linked List to String

```c
char* file_content_to_string(FileContent* file_content) {
    // Calculate total length needed
    size_t total_len = 0;
    SentenceNode* current_sentence = file_content->head_sentence;
    while (current_sentence) {
        WordNode* current_word = current_sentence->head_word;
        while (current_word) {
            total_len += strlen(current_word->word);
            if (current_word->next) total_len++;  // Space between words
            current_word = current_word->next;
        }
        if (current_sentence->next) total_len++;  // Space between sentences
        current_sentence = current_sentence->next;
    }
    
    // Allocate and build string
    char* result = (char*)malloc(total_len + 1);
    result[0] = '\0';
    
    current_sentence = file_content->head_sentence;
    while (current_sentence) {
        char* sentence_str = sentence_to_string(current_sentence);
        strcat(result, sentence_str);
        free(sentence_str);
        
        if (current_sentence->next) {
            strcat(result, " ");  // Add space between sentences
        }
        current_sentence = current_sentence->next;
    }
    return result;
}
```

### 3. WRITE Operation: The Complex Case

**Challenge**: Handle insertions that interact with sentence delimiters correctly.

**Problem Example**:
```
File content: "hi my name is namo."
User command: WRITE filename 0
              5 op        (insert "op" at position 5)
              
Expected: "hi my name is namo op."
Wrong:    "hi my name is namo. op"  (space after delimiter)
```

**Solution**: Smart delimiter handling + Copy-on-Write Strategy

#### Part A: Concurrent Read-Write Resolution

**Assignment Requirement**: 
> "For resolving concurrent read-write issues, you may write to a temporary swap file initially, and move the contents to the final file once all updates are complete."

**Our Approach: Copy-on-Write (COW)**

Instead of writing to a temporary file on disk, we use an **in-memory copy-on-write** strategy:

1. **Create Working Copy**: When a WRITE starts, clone the entire file content
2. **Modify Working Copy**: All edits happen on this copy
3. **Readers See Original**: Other clients reading the file see the unchanged original
4. **Atomic Swap**: Only when ETIRW is received, atomically replace original with working copy
5. **Persist to Disk**: Save to disk with atomic rename (.tmp → final)

```c
void handle_client_write(int client_sock, const char* filename, 
                        int sentence_num, int nm_sock) {
    InMemFile* file = (InMemFile*)hm_get(file_cache, filename);
    
    // Get target sentence from ORIGINAL content
    SentenceNode* target_sentence = get_sentence_at_index(file->content, sentence_num);
    
    // Try to acquire lock (non-blocking)
    int lock_result = pthread_mutex_trylock(&target_sentence->lock);
    if (lock_result != 0) {
        send(client_sock, "FAILURE Sentence is currently locked.\n", 40, 0);
        return;
    }
    
    // *** CRITICAL: Create working copy ***
    // Readers will continue to see file->content (original)
    // Writer will modify working_copy
    FileContent* working_copy = clone_file_content(file->content);
    
    // Get the sentence from working copy to modify
    SentenceNode* working_sentence = get_sentence_at_index(working_copy, sentence_num);
    
    send(client_sock, "SUCCESS Sentence locked. Ready for word updates.\n", 50, 0);
    
    // Interactive editing loop
    while (1) {
        recv(client_sock, buffer, sizeof(buffer) - 1, 0);
        
        if (strcmp(buffer, "ETIRW") == 0) {
            break; // Done editing
        }
        
        // Parse: "<word_index> <content>"
        sscanf(buffer, "%d %[^\n]", &word_index, word_content);
        
        // Modify WORKING_SENTENCE (not the original)
        insert_word_into_sentence(working_sentence, word_index, word_content);
        
        send(client_sock, "ACK\n", 4, 0);
    }
    
    // *** ATOMIC SWAP ***
    // This is the ONLY point where readers might be affected
    FileContent* old_content = file->content;
    file->content = working_copy;  // Atomic pointer swap
    
    // Unlock the sentence in OLD content
    pthread_mutex_unlock(&target_sentence->lock);
    
    // Free old content
    free_file_content(old_content);
    
    // Persist to disk atomically
    save_file_to_disk(filepath, file);  // Uses .tmp then rename
}
```

**Why This Works**:

1. **Isolation**: Writer works on separate copy, readers unaffected
2. **Atomicity**: Pointer swap is atomic at machine level
3. **No Disk I/O During Edit**: Fast, happens entirely in memory
4. **Atomic Disk Persistence**: Write to .tmp, then rename (atomic operation in POSIX)
5. **Lock Only One Sentence**: Other sentences can be edited concurrently

**Timeline Example**:
```
Time  | Writer (Client A)           | Reader (Client B)
------|-----------------------------|---------------------------------
T0    | WRITE file 0               | 
T1    | Working copy created       | READ file → sees ORIGINAL
T2    | Modifying working copy     | READ file → sees ORIGINAL
T3    | Still modifying...         | READ file → sees ORIGINAL
T4    | ETIRW received             | 
T5    | Atomic swap happens        | 
T6    | Lock released              | READ file → sees NEW version
```

#### Part B: Delimiter Handling

```c
void handle_client_write(int client_sock, const char* filename, 
                        int sentence_num, int nm_sock) {
    // ... file loading and sentence locking ...
    
    int new_delimiters_added = 0;
    
    while (1) {  // Loop until ETIRW
        // Receive: "<word_index> <content>"
        recv(client_sock, buffer, sizeof(buffer) - 1, 0);
        
        if (strcmp(buffer, "ETIRW") == 0) break;
        
        sscanf(buffer, "%d %[^\n]", &word_index, word_content);
        
        // KEY INSIGHT: If inserting after a word with delimiter,
        // temporarily remove delimiter, insert words, then restore
        
        char saved_delimiter = '\0';
        WordNode* delimiter_word = NULL;
        
        if (word_index == target_sentence->word_count) {
            WordNode* last_word = get_word_at_index(target_sentence, 
                                    target_sentence->word_count - 1);
            if (last_word) {
                char last_char = last_word->word[strlen(last_word->word) - 1];
                if (is_sentence_delimiter(last_char)) {
                    // Save and remove delimiter
                    saved_delimiter = last_char;
                    delimiter_word = last_word;
                    last_word->word[strlen(last_word->word) - 1] = '\0';
                }
            }
        }
        
        // Insert words
        char* new_word = strtok_r(word_content, " ", &saveptr);
        WordNode* last_inserted_word = NULL;
        while (new_word != NULL) {
            if (is_sentence_delimiter(new_word[strlen(new_word)-1])) {
                new_delimiters_added = 1;
            }
            insert_word_into_sentence(target_sentence, word_index, new_word);
            last_inserted_word = get_word_at_index(target_sentence, word_index);
            word_index++;
            new_word = strtok_r(NULL, " ", &saveptr);
        }
        
        // Restore delimiter to last inserted word
        if (saved_delimiter && !new_delimiters_added && last_inserted_word) {
            size_t len = strlen(last_inserted_word->word);
            last_inserted_word->word[len] = saved_delimiter;
            last_inserted_word->word[len + 1] = '\0';
        }
        
        send(client_sock, "ACK\n", 4, 0);
    }
    
    // Only re-parse if new delimiters were added
    if (new_delimiters_added) {
        char* modified_sentence_str = sentence_to_string(target_sentence);
        FileContent* reparsed_content = 
            parse_string_to_file_content(modified_sentence_str);
        
        // Replace old sentence with new parsed sentence(s)
        SentenceNode* original_node = 
            unlink_sentence_from_file(file->content, sentence_num);
        
        // Insert all new sentences
        int insert_index = sentence_num;
        SentenceNode* sentence_to_insert = reparsed_content->head_sentence;
        while (sentence_to_insert) {
            SentenceNode* next = sentence_to_insert->next;
            sentence_to_insert->next = NULL;
            insert_sentence_into_file(file->content, insert_index, 
                                     sentence_to_insert);
            insert_index++;
            sentence_to_insert = next;
        }
        
        free(original_node);
    }
    
    pthread_mutex_unlock(&target_sentence->lock);
    save_file_to_disk(filepath, file);
}
```

**Key Points**:
1. Detect if inserting after a word with delimiter
2. Temporarily remove delimiter to allow clean insertion
3. Attach delimiter to last inserted word
4. Only re-parse if user added NEW delimiters
5. Re-parsing splits one sentence into multiple if needed

### 4. UNDO Operation: Single-Level Backup

```c
void handle_client_write(...) {
    // BEFORE any modification
    if (file->undo_backup) {
        free_file_content(file->undo_backup);
    }
    file->undo_backup = clone_file_content(file->content);
    
    // ... perform write operations ...
}

void handle_client_undo(int client_sock, const char* filename) {
    InMemFile* file = (InMemFile*)hm_get(file_cache, filename);
    
    if (!file->undo_backup) {
        send(client_sock, "FAILURE No previous change to undo.\n", 37, 0);
        return;
    }
    
    // Swap current and backup
    FileContent* temp = file->content;
    file->content = file->undo_backup;
    file->undo_backup = temp;
    
    save_file_to_disk(filepath, file);
    send(client_sock, "SUCCESS Undo successful.\n", 25, 0);
}
```

**Why it works**:
- Backup created at start of every WRITE
- Swap operation is O(1)
- Only one level needed per assignment spec
- File-specific, not user-specific

### 5. Concurrent Access: Sentence-Level Locking

**Challenge**: Multiple users editing same file simultaneously.

**Solution**: Lock only the sentence being edited.

```c
// In handle_client_write:
SentenceNode* target_sentence = get_sentence_at_index(file->content, sentence_num);

pthread_mutex_lock(&target_sentence->lock);  // Lock THIS sentence only

// User can now edit this sentence
// Other users can edit OTHER sentences concurrently

// ... perform word updates ...

pthread_mutex_unlock(&target_sentence->lock);
```

**Benefits**:
- Multiple users can edit different sentences of same file
- Readers can always read (no locks needed for READ)
- Fine-grained locking improves concurrency

### 6. File Metadata Updates

**Challenge**: Name Server needs to know file stats (word count, size) but doesn't store file content.

**Solution**: Query Storage Server on demand.

```c
void update_file_metadata(FileInfo* file) {
    StorageServerInfo* target_ss = hm_get(ss_map, file->ss_key);
    
    // Request file content from storage server
    char req_msg[MAX_MSG_LEN];
    snprintf(req_msg, sizeof(req_msg), "%s %s", REQ_GET_CONTENT, 
             file->filename);
    send(target_ss->nm_socket_fd, req_msg, strlen(req_msg), 0);
    
    // Receive content
    char ss_resp[MAX_MSG_LEN * 2];
    int read_size = recv(target_ss->nm_socket_fd, ss_resp, 
                         sizeof(ss_resp) - 1, 0);
    
    if (strncmp(ss_resp, "SUCCESS", 7) == 0) {
        char* content = ss_resp + 8;  // Skip "SUCCESS\n"
        
        // Update metadata
        file->size = strlen(content);
        
        // Count words
        int words = 0, in_word = 0;
        for (char* p = content; *p; p++) {
            if (isspace(*p)) {
                in_word = 0;
            } else {
                if (!in_word) words++;
                in_word = 1;
            }
        }
        file->word_count = words;
        
        // Count sentences (delimiters)
        int sentences = 0;
        for (char* p = content; *p; p++) {
            if (*p == '.' || *p == '!' || *p == '?') {
                sentences++;
            }
        }
        file->sentence_count = sentences;
    }
}
```

**Called before**:
- `VIEW -l` (to show accurate stats)
- `INFO` (to show file details)
- `READ` (to update last modified time)

---

## Communication Protocol

### 1. Client Registration

```
Client → NM: "CL_REG username"
NM → Client: "SUCCESS 0 Welcome, username"
```

### 2. File Creation

```
Client → NM: "CREATE filename"
NM → SS: "REQ_CREATE filename"
SS → NM: "SUCCESS"
NM → Client: "SUCCESS 0 File created successfully."
```

### 3. READ Operation (Two-Phase)

**Phase 1: NM provides SS connection info**
```
Client → NM: "READ filename"
NM → Client: "SUCCESS SS_CONN_INFO 9090 127.0.0.1"
```

**Phase 2: Direct client-SS communication**
```
Client → SS: "READ filename"
SS → Client: "SUCCESS\n<file content>"
```

### 4. WRITE Operation (Three-Phase)

**Phase 1: Get SS info**
```
Client → NM: "WRITE filename sentence_num"
NM → Client: "SUCCESS SS_CONN_INFO 9090 127.0.0.1"
```

**Phase 2: Lock sentence**
```
Client → SS: "WRITE filename sentence_num"
SS → Client: "SUCCESS Sentence locked. Ready for word updates."
```

**Phase 3: Interactive editing**
```
Client → SS: "5 hello world"
SS → Client: "ACK"
Client → SS: "7 foo bar"
SS → Client: "ACK"
Client → SS: "ETIRW"
SS → Client: "SUCCESS Write complete and saved."
```

### 5. VIEW with Flags

```
Client → NM: "VIEW -al"
NM: (updates metadata for all files)
NM → Client: "SUCCESS 0 <formatted table>"
```

---

## Key Features

### 1. Efficient Search (HashMap)

**O(1) average-case lookup** instead of O(n) linear search.

```c
unsigned int hash(const char *key) {
    unsigned long int value = 0;
    for (int i = 0; i < strlen(key); i++) {
        value = value * 37 + key[i];
    }
    return value % HASH_MAP_SIZE;
}

void* hm_get(HashMap *map, const char *key) {
    unsigned int index = hash(key);
    pthread_mutex_lock(&map->lock);
    
    Node *current = map->buckets[index];
    while (current) {
        if (strcmp(current->key, key) == 0) {
            pthread_mutex_unlock(&map->lock);
            return current->value;
        }
        current = current->next;
    }
    
    pthread_mutex_unlock(&map->lock);
    return NULL;
}
```

### 2. LRU Cache for Search Results

**Requirement**: "Caching should be implemented for recent searches to expedite subsequent requests for the same data."

**Implementation**: 50-entry LRU (Least Recently Used) cache at Name Server level.

**Data Structure**:
```c
#define CACHE_SIZE 50

typedef struct CacheEntry {
    char key[MAX_PATH_LEN];           // Filename being searched
    FileInfo* cached_file;            // Pointer to FileInfo (not owned by cache)
    time_t last_access;               // Timestamp for LRU eviction
    int valid;                        // 1 if entry is valid, 0 if empty
} CacheEntry;

CacheEntry search_cache[CACHE_SIZE];
pthread_mutex_t cache_lock = PTHREAD_MUTEX_INITIALIZER;
```

**Cache Operations**:

1. **Cache Lookup** - O(CACHE_SIZE) linear search:
```c
FileInfo* cache_get(const char* filename) {
    pthread_mutex_lock(&cache_lock);
    
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (search_cache[i].valid && 
            strcmp(search_cache[i].key, filename) == 0) {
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
```

2. **Cache Insertion** - LRU eviction:
```c
void cache_put(const char* filename, FileInfo* file) {
    pthread_mutex_lock(&cache_lock);
    
    // Check if already in cache (update existing)
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (search_cache[i].valid && 
            strcmp(search_cache[i].key, filename) == 0) {
            search_cache[i].cached_file = file;
            search_cache[i].last_access = time(NULL);
            pthread_mutex_unlock(&cache_lock);
            return;
        }
    }
    
    // Find empty slot or LRU victim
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
            lru_idx = i;  // This is the LRU victim
        }
    }
    
    // Insert into cache (possibly evicting LRU entry)
    strncpy(search_cache[lru_idx].key, filename, MAX_PATH_LEN - 1);
    search_cache[lru_idx].cached_file = file;
    search_cache[lru_idx].last_access = time(NULL);
    search_cache[lru_idx].valid = 1;
    
    pthread_mutex_unlock(&cache_lock);
}
```

3. **Cache Invalidation** - Called on file deletion:
```c
void cache_invalidate(const char* filename) {
    pthread_mutex_lock(&cache_lock);
    
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (search_cache[i].valid && 
            strcmp(search_cache[i].key, filename) == 0) {
            search_cache[i].valid = 0;
            search_cache[i].cached_file = NULL;
            printf("CACHE INVALIDATE: '%s'\n", filename);
            pthread_mutex_unlock(&cache_lock);
            return;
        }
    }
    
    pthread_mutex_unlock(&cache_lock);
}
```

**Integration with File Lookups**:

All file search operations now go through the cache:
```c
FileInfo* get_file_with_cache(const char* filename) {
    // Try cache first
    FileInfo* cached = cache_get(filename);
    if (cached) {
        return cached;  // Cache hit!
    }
    
    // Cache miss - look up in hashmap
    FileInfo* file = hm_get(file_map, filename);
    if (file) {
        cache_put(filename, file);  // Populate cache
    }
    return file;
}

// Used in all handlers:
void handle_info(int sock, const char* buffer, const char* user) {
    char filename[MAX_PATH_LEN];
    sscanf(buffer, "%*s %s", filename);
    
    FileInfo* file = get_file_with_cache(filename);  // Cache-aware lookup
    if (!file) {
        send_response(sock, ERR_FILE_NOT_FOUND, "File not found.");
        return;
    }
    // ... rest of handler
}
```

**Performance Impact**:

- **Cache Hit**: O(CACHE_SIZE) = O(50) linear search (very fast for small cache)
- **Cache Miss**: O(CACHE_SIZE) + O(1) hashmap lookup (still fast)
- **Typical Workload**: Repeated searches for the same files (e.g., `INFO`, `READ`, `WRITE` on same file) benefit from instant cache hits

**Thread Safety**:
- All cache operations protected by `cache_lock` mutex
- No race conditions between concurrent file lookups
- Cache entries store pointers to FileInfo (owned by `file_map`), not copies

**Cache Invalidation Points**:
- File deletion: `handle_delete()` calls `cache_invalidate(filename)`
- File modification: Not invalidated (FileInfo metadata updated in place via pointer)

### 3. Data Persistence

**Challenge**: Keep files across SS restarts.

**Solution**: 
- Files stored on disk in `ss_storage_9090/` directory
- Loaded into memory cache on SS startup
- Saved to disk after every WRITE/UNDO

```c
void ss_init(const char* storage_dir) {
    file_cache = hm_create();
    DIR *d = opendir(storage_dir);
    
    while ((dir = readdir(d)) != NULL) {
        if (dir->d_type == DT_REG) {  // Regular file
            char filepath[MAX_PATH_LEN];
            snprintf(filepath, sizeof(filepath), "%s/%s", 
                     storage_dir, dir->d_name);
            
            InMemFile* file_data = load_file_from_disk(filepath);
            hm_put(file_cache, dir->d_name, file_data);
        }
    }
    closedir(d);
}
```

### 4. Access Control

```c
AccessPermission get_permission(FileInfo* file, const char* username) {
    // Owner always has RW
    if (strcmp(file->owner, username) == 0) {
        return PERM_WRITE;
    }
    
    // Check ACL
    for (int i = 0; i < file->acl_count; i++) {
        if (strcmp(file->acl[i].username, username) == 0) {
            return file->acl[i].permission;
        }
    }
    
    return PERM_NONE;
}
```

**Usage in all commands**:
```c
if (get_permission(file, user) < PERM_READ) {
    send_response(sock, ERR_ACCESS_DENIED, "Access denied.");
    return;
}
```

### 5. Error Handling

**Comprehensive error codes**:
```c
typedef enum {
    ERR_NONE = 0,
    ERR_FILE_NOT_FOUND,
    ERR_ACCESS_DENIED,
    ERR_FILE_EXISTS,
    ERR_SS_UNAVAILABLE,
    ERR_INVALID_COMMAND,
    ERR_SENTENCE_LOCKED,
    ERR_SENTENCE_INDEX_OUT_OF_RANGE,
    ERR_WORD_INDEX_OUT_OF_RANGE,
    // ...
} ErrorCode;
```

**Consistent response format**:
```c
void send_response(int sock, ErrorCode code, const char* message) {
    char response[MAX_MSG_LEN];
    snprintf(response, sizeof(response), "%s %d %s", 
             code == ERR_NONE ? RESP_SUCCESS : RESP_FAILURE,
             code, message);
    send(sock, response, strlen(response), 0);
}
```

### 5. Logging

**Name Server logs**:
```c
printf("INFO: File '%s' created by '%s' on SS %s.\n", 
       filename, user, ss_key);
printf("INFO: Sent SS connection info to client for READ '%s': %s:%d\n", 
       filename, ip, port);
```

**Storage Server logs**:
```c
printf("CMD: Created file '%s'\n", filename);
printf("LOG: Sent content of '%s' to client socket %d.\n", 
       filename, client_sock);
```

### 6. File Deletion Protection

**Challenge**: Prevent file deletion while someone is editing it.

**Solution**: Check all sentence locks before allowing deletion.

```c
// In ss_utils.c
int is_file_locked(const char* filename) {
    InMemFile* file = (InMemFile*)hm_get(file_cache, filename);
    if (!file) return 0;

    SentenceNode* current_sentence = file->content->head_sentence;
    while (current_sentence) {
        // Try to lock (non-blocking)
        int lock_result = pthread_mutex_trylock(&current_sentence->lock);
        
        if (lock_result != 0) {
            // This sentence is locked - someone is editing
            return 1;
        } else {
            // We got the lock, unlock immediately
            pthread_mutex_unlock(&current_sentence->lock);
        }
        
        current_sentence = current_sentence->next;
    }
    
    return 0; // No sentences locked
}

// In storage_server.c - REQ_DELETE handling
if (strcmp(command, REQ_DELETE) == 0) {
    // Check if file is being edited
    if (is_file_locked(filename)) {
        send(nm_sock, "FAILURE File is currently being edited. Cannot delete.", 55, 0);
        printf("CMD: FAILED to delete file '%s' - file is locked\n", filename);
    }
    else if (remove(filepath) == 0) {
        // Remove from cache
        void *val = hm_get(file_cache, filename);
        hm_remove(file_cache, filename);
        free_in_mem_file(val);
        
        send(nm_sock, RESP_SUCCESS, strlen(RESP_SUCCESS), 0);
        printf("CMD: Deleted file '%s'\n", filename);
    }
    else {
        send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
    }
}
```

**How it works**:
1. Before deletion, iterate through all sentences
2. Try to acquire lock on each sentence (non-blocking)
3. If ANY sentence lock fails, abort deletion
4. If all locks succeed, immediately release them and proceed with deletion

**Example Scenario**:
```
Client A: WRITE file.txt 0
          (editing in progress...)

Client B: DELETE file.txt
          → ERROR: "File is currently being edited. Cannot delete."

Client A: ETIRW
          (editing complete, lock released)

Client B: DELETE file.txt
          → SUCCESS: File deleted
```

### 7. STREAM Operation

**Challenge**: Send file word-by-word with delays.

**Solution**: Simple but effective

```c
void handle_client_stream(int client_sock, const char* filename) {
    InMemFile* file = (InMemFile*)hm_get(file_cache, filename);
    
    SentenceNode* current_sentence = file->content->head_sentence;
    while (current_sentence) {
        WordNode* current_word = current_sentence->head_word;
        while (current_word) {
            char word_buffer[MAX_WORD_LEN + 2];
            snprintf(word_buffer, sizeof(word_buffer), "%s ", 
                     current_word->word);
            
            if (send(client_sock, word_buffer, strlen(word_buffer), 0) < 0) {
                return;  // Client disconnected
            }
            
            usleep(100000);  // 0.1 second delay
            current_word = current_word->next;
        }
        current_sentence = current_sentence->next;
    }
}
```

---

## Build and Run

### Compilation
```bash
make clean
make
```

This compiles:
- `name_server/name_server`
- `storage_server/storage_server`
- `client/client`

### Running the System

**Terminal 1: Start Name Server**
```bash
./name_server/name_server
```

**Terminal 2: Start Storage Server**
```bash
./storage_server/storage_server
```

**Terminal 3+: Start Client(s)**
```bash
./client/client
Enter your username: alice
```

### Example Session

```bash
> CREATE test.txt
SUCCESS

> WRITE test.txt 0
write> 0 Hello world.
write> ETIRW
SUCCESS

> READ test.txt
Hello world.

> WRITE test.txt 0
write> 2 beautiful
write> ETIRW
SUCCESS

> READ test.txt
Hello beautiful world.

> UNDO test.txt
SUCCESS

> READ test.txt
Hello world.

> VIEW -l
---------------------------------------------------------
|  Filename  | Words | Chars | Last Access Time | Owner |
|------------|-------|-------|------------------|-------|
| test.txt   |   2   |   12  | 2025-11-16 14:30 | alice |
---------------------------------------------------------

> INFO test.txt
--> File: test.txt
--> Owner: alice
--> Created: 2025-11-16 14:25:00
--> Last Modified: 2025-11-16 14:30:00
--> Size: 12 bytes
--> Access: alice (RW)
--> Last Accessed: 2025-11-16 14:30:00 by alice
```

---

## Technical Highlights

### 1. Thread Safety
- All hashmaps have mutex locks
- Each sentence has its own lock
- File-level content lock for structural changes

### 2. Memory Management
- Proper malloc/free for all dynamic allocations
- Deep copy for UNDO feature (clone_file_content)
- Cleanup functions for all data structures

### 3. Scalability
- Round-robin SS assignment for load balancing
- HashMap for O(1) file lookup
- Direct client-SS connection (NM not bottleneck)

### 4. Robustness
- Validation at every step
- Graceful error handling
- Atomic file writes (write to .tmp, then rename)

---

## Project Structure

```
course-project-zombieprocess/
├── Makefile
├── README.md
├── client/
│   ├── client.c              # Main client program
│   ├── client_utils.c        # READ, WRITE, STREAM handlers
│   └── client_utils.h
├── common/
│   ├── common.h              # Shared data structures & protocol
│   ├── common_utils.c        # File parsing, serialization
│   └── common_utils.h
├── name_server/
│   ├── name_server.c         # Main NM logic, command handlers
│   ├── ns_utils.c            # HashMap implementation
│   └── ns_utils.h
├── storage_server/
│   ├── storage_server.c      # Main SS logic, threading
│   ├── ss_utils.c            # File I/O, WRITE/UNDO/STREAM
│   └── ss_utils.h
└── ss_storage_9090/          # Persistent file storage
    ├── file1.txt
    ├── file2.txt
    └── ...
```

---

## Conclusion

This implementation demonstrates:
- **Sophisticated data structures** (linked lists for files)
- **Concurrent programming** (sentence-level locking)
- **Network programming** (client-server architecture)
- **System design** (separation of concerns, clean interfaces)
- **Real-world considerations** (persistence, error handling, access control)

The system successfully meets all assignment requirements while maintaining clean, maintainable code.
