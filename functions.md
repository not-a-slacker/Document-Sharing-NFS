not-a-slacker: given code is for a network file system. 
I will provide you with the code files and the requirements for the project,I want you to provide me with a markdown file which specifies the functions in different files,description of what these functions do,what major data structures are used in the network file system,what they represent
Requirements : 
"""
The system is composed of the following core components:

User Clients:
Represent the users interacting with the system.
Provide the interface for performing operations on files (create, view, read, write, delete, etc.).
Multiple clients may run concurrently, and all must be able to interact with the system simultaneously.
Name Server:
Acts as the central coordinator of the system.
Handles all communication between clients and storage servers.
Maintains the mapping between file names and their storage locations.
Ensures efficient and correct access to files across the system.
Storage Servers:
Responsible for storing and retrieving file data.
Ensure durability, persistence, and efficient access to files.
Support concurrent access by multiple clients, including both reads and writes.
At any point, there would be a single instance of the Name Server running, to which multiple instances of Storage Servers and User Clients can connect. The User Clients and Storage Servers can disconnect and reconnect at any time, and the system should handle these events gracefully.

The event of Name Server failure is out of scope for this project. That is, if the Name Server goes down, the entire system is considered down and must be restarted.

The File
Files are the fundamental units of data in the system, each uniquely identified by a name. Files are restricted to text data only. Every file consists of multiple sentences, and each sentence is made up of words. A sentence is defined as a sequence of words ending with a period (.), exclamation mark (!), or question mark (?). Words within a sentence are separated by spaces. This segmentation needs to be handled by the system, the user should be able to access the file as a whole. For completeness and in interest of no ambiguity, a word is defined as a sequence of ASCII characters without spaces.

There is no imposed limit on file size or the total number of files, so the system must efficiently handle both small and large documents (which can variably grow after creation also).

Files support concurrent access for both reading and writing. However, when a user edits a sentence, that sentence is locked for editing by others until the operation is complete. This allows multiple users to view or edit the file simultaneously, but prevents simultaneous edits to the same sentence.

[150] User Functionalities
The users (clients) must be able to perform the following operations:

[10] View files: User can view all files they have access to. They can view all files on the system, irrespective of the access using “-a” flag. “-l” flag should list files along with details like word count, character count, last access, owner, etc. Note, a combination of flags can be used lke “-al”, which should list all the files with details.
VIEW  # Lists all files user has access to
VIEW -a # Lists all files on the system
VIEW -l # Lists all user-access files with details
VIEW -al # Lists all system files with details
[10] Read a File: Users can retrieve the contents of files stored within the system. This fundamental operation grants users access to the information they seek.
READ <filename> # Prints the content of the complete file
[10] Create a File: Users can create new files, allowing them to store and manage their data effectively.
CREATE <filename> # Creates an empty file with name <filename>
[30] Write to a File: Users can update the content of the file at a word level. This operation allows users to modify and append data to existing files.
WRITE <filename> <sentence_number>  # Locks the sentence for other users (if no file write access, should return appropriate here)
<word_index> <content> # Updates the sentence at <word_index> with <content>
.
.
.
<word_index> <content> # User can update the sentence multiple times
ETIRW # Relieves the sentence lock, allowing other users to finally write
Few important points to note here:

After each WRITE completion, the sentence index update. So, care must be taken for ensuring concurrent WRITEs are handled correctly.
The content may contain characters like period (.), exclamation mark (!), or question mark (?). The system should be able to recognise these sentence delimiters and create seperate sentences accordingly. (Please refer to examples given below, for more clarity).
Yes, every period (or question / exclamation mark) is a sentence delimiter, even if it is in the middle of a word like “e.g.” or “Umm… ackchually!”
Hint: For resolving concurrent read-write issues, you may write to a temporary swap file initially, and move the contents to the final file once all updates are complete. You may also consider using locks, semaphores, some algorithmic approach, etc.

[15] Undo Change: Users can rever the last changes made to a file.
UNDO <filename> # Reverts the last change made to the file
Note: The undo-es are file specific, and not user specific. So, if user A makes a change, and user B wants to undo it, user B can also do it. The undo history is maintained by the storage server.

[10] Get Additional Information: Users can access a wealth of supplementary information about specific files. This includes details such as file size, access rights, timestamps, and other metadata, providing users with comprehensive insights into the files they interact with.
INFO <filename> # Display details in any convenient format, just that all above-mentioned details should be there
[10] Delete a File: Owners should be able to remove files from the system when they are no longer needed, contributing to efficient space management. All data like user access should be accordingly updated to reflect this change.
DELETE <filename> # Deletes the file <filename>
[15] Stream Content: The client establishes direct connection with the Storage Server and fetches & displays the content word-by-word with a delay of 0.1 seconds between each word. This simulates a streaming effect, allowing users to experience the content in a dynamic manner.
STREAM <filename> # Streams the content of the file word by word with a delay of 0.1 seconds
Note: If the storage server goes down mid-streaming, an appropriate error message should be displayed to the user.

[10] List Users: Users can view a list of all users registered in the system.
LIST # Lists all users in the system
[15] Access: The creator (owner) of the file can provide access to other users. The owner can provide read or write access. The owner can also remove access from other users. The owner always has both read and write access.
ADDACCESS -R <filename> <username>  # Adds read access to the user
ADDACCESS -W <filename> <username>  # Adds write (and read) access to the user
REMACCESS <filename> <username>  # Removes all access
[15] Executable File: Users (with read access) can “execute” the file. Execute, here, means executing the file content as shell commands. The output of the command should be displayed to the user.
EXEC <filename> # Executes the file content as shell commands
Note: The execution must happen on the name server; and the outputs as is should be piped to the client interface

[40] System Requirements
The system must support the following requirements:

[10] Data Persistence: All files and their associated metadata (like access control lists) must be stored persistently. This ensures that data remains intact and accessible even after Storage Servers restart or fail.

[5] Access Control: The system must enforce access control policies, ensuring that only authorized users can read or write to files based on the permissions set by the file owner.

[5] Logging: Implement a logging mechanism where the NM and SS records every request, acknowledgment and response. Additionally, the NM should display (print in terminal) relevant messages indicating the status and outcome of each operation. This bookkeeping ensures traceability and aids in debugging and system monitoring. Each entry should include relevant information such as timestamps, IP, port, usernames and other important operation details crucial for diagnosing and troubleshooting issues.

[5] Error Handling: The system must provide clear and informative error messages for all sorts of expected / unexpected failures, including interactions between clients, Name Server (NM), and Storage Servers (SS). Define a comprehensive set of error codes to cover scenarios such as unauthorized access, file not found, resource contention (e.g., file locked for writing) and system failures. These error codes should be universal throughout the system.

[15] Efficient Search: The Name Server should implement efficient search algorithms to quickly locate files based on their names or other metadata, minimizing latency in file access operations. Furthermore, caching should be implemented for recent searches to expedite subsequent requests for the same data.

Note: An approach faster than O(N) time complexity is expected here. Efficient data structures like Tries, Hashmaps, etc. can be used.

[10] Specifications
1. Initialisation
Name Server (NM): The first step is to initialize the Naming Server, which serves as the central coordination point in the NFS. It is responsible for managing the essential information about file locations and content.
Note: The IP address and port of the Naming Server can be assumed to be known publicly so that it can be provided to Clients and Storage servers while registering.

Storage Server (SS): Each Storage Server is responsible for physically storing the files and interacting with the Naming Server.Upon initialization, the SS sends vital details about its existence to the Naming Server. This information includes: IP address, port for NM connection, port for client connection and a list of files on it.

Client: Clients on initialisation should ask the user for their username (for file accesses) and pass this information along with its IP, NM port and SS port to the Name Server.

2. Name Server
Storing Storage Server data: One of the fundamental functions of the NM is to serve as the central repository for critical information provided by Storage Servers (SS) upon connection. This information is maintained by NM, to later direct data requests to appropriate storage server. As mentioned in specification 2, these lookups need to be efficient.
Client task feedback: Upon completion of tasks initiated by clients, the NM plays a pivotal role in providing timely and relevant feedback to the requesting clients. This is really important in real-systems where client response latency is pivotal.
3. Storage Servers
The Storage Servers are equipped with the following functionalities:

Adding new storage servers: New Storage Servers (i.e., which begin running after the initial initialisation phase) have the capability to dynamically add their entries to the NM at any point during execution. This flexibility ensures that the system can adapt to changes and scaling requirements seamlessly. The initialisation process at the storage server side follows the same protocol as described in Specification 1.
Commands Issued by NM: The Name Server can issue specific commands to the Storage Servers, such as creating, editing or deleting files. The Storage Servers are responsible for executing these commands as directed by the NM.
Client Interactions: Some operations require the client to establish direct connection with the storage server. The storage server is expected to facilitate these interactions as needed.
4. Client
Whenever a client boots up, it asks the user for their username. This username is then used for all file access control operations. The system should ensure that users can only perform actions on files they have permissions for, based on their username. This username is relayed to the NM, which stores it along with the client information until the client disconnects.

Clients initiate communication with the NM to interact with the system. Here’s how this interaction unfolds:

Any file access request from the client is first sent to the NM, which locates the corresponding Storage Server hosting that file (one of many), using its locally stored information.
Depending on the type of operation requested by the client, the NM may either handle the request as a middleman or facilitate direct communication between the client and the appropriate Storage Server. The operations can be broadly categorized as follows:
Reading, Writing, Streaming : The NM identifies the correct Storage Server and returns the precise IP address and client port for that SS to the client. Subsequently, the client directly communicates with the designated SS. This direct communication is established, and the client continuously receives information packets from the SS until a predefined “STOP” packet is sent or a specified condition for task completion is met. The “STOP” packet serves as a signal to conclude the operation.
Listing files, Basic Info and Access Control : The NM handles these requests directly. It processes the client’s request and retrieves the necessary information from its local storage. Once the information is gathered, the NM sends it back to the client, providing the requested details without involving any Storage Server.
Creating and Deleting Files : The NM determines the appropriate SS and forwards the request to the appropriate SS for execution. The SS processes the request and performs the specified action, such as creating / deleting the file. After successful execution, the SS sends an acknowledgment (ACK) to the NM to confirm task completion. The NM, in turn, conveys this information back to the client, providing feedback on the task’s status.
Execute : The NM requests for information from SS, but the main processing and communication is handled by the NM directly. The NM executes the commands contained within the file and captures the output. This output is then relayed back to the client, providing them with the results of the executed commands.
Examples
Note: There is no specification on the exact format of the commands. The commands mentioned in the examples are indicative. You may choose to implement them in any format you like, as long as the functionality remains the same.

Example 1: View File
Client: VIEW  # Lists files accessible to the user
--> wowee.txt
--> nuh_uh.txt

Client: VIEW -a  # Lists all files on the system
--> wowee.txt
--> nuh_uh.txt
--> grades.txt

Client: VIEW -l  # Lists files accessible to the user with details
---------------------------------------------------------
|  Filename  | Words | Chars | Last Access Time | Owner |
|------------|-------|-------|------------------|-------|
| wowee.txt  |   69  |  420  | 2025-10-10 14:32 | user1 |
| nuh_uh.txt |   37  |  123  | 2025-10-10 14:32 | user1 |
---------------------------------------------------------

Client: VIEW -al
---------------------------------------------------------
|  Filename  | Words | Chars | Last Access Time | Owner |
|------------|-------|-------|------------------|-------|
| wowee.txt  |   69  |  420  | 2025-10-10 14:32 | user1 |
| nuh_uh.txt |   37  |  123  | 2025-10-10 14:32 | user1 |
| grades.txt |   51  |  273  | 2025-10-10 14:32 | kaevi |
---------------------------------------------------------
Example 2: Read File
Client: READ wowee.txt  # Displays the content of the file
OSN assignments are so fun!

I love doing them.          Wish we had more of them.
Example 3: Create File
Client: CREATE mouse.txt  # Creates an empty file named mouse.txt
File Created Successfully!

Client: VIEW
--> wowee.txt
--> nuh_uh.txt
--> mouse.txt
Note: NS dynamically adds the new file to the list of available files and updates backup SSs. If the file already exists, NS responds with an appropriate error.

Example 4: Write to a File
Client: WRITE mouse.txt 0 # Adding to the start of file
Client: 1 Im just a mouse.
Client: ETIRW
Write Successful!

Client: READ mouse.txt
Im just a mouse.

Client: WRITE mouse.txt 1  # In essence, appending to the file
Client: 1 I dont like PNS
Client: ETIRW
Write Successful!

Client: READ mouse.txt
Im just a mouse. I dont like PNS

Client WRITE mouse.txt 2  # Caveat, note the lack of delimiter after last sentence. There are only 2 sentences.
ERROR: Sentence index out of range.  # Similarly for word indexes (negative or > number of words + 1, should results in errors)

Client: WRITE mouse.txt 1  # Inserting into the second sentence
Client: 3 T-T
Client: ETIRW
Write Successful!

Client: READ mouse.txt
Im just a mouse. I dont like T-T PNS

Client: WRITE mouse.txt 0  # Inserting multiple times into a sentence
Client: 4 deeply mistaken hollow lil gei-fwen # New sentence : Im just a deeply mistaken hollow lil gei-fwen pocket-sized mouse.
Client: 6 pocket-sized  # New sentence : Im just a deeply mistaken hollow pocket-sized lil gei-fwen mouse.
Client: ETIRW
Write Successful!

Client: READ mouse.txt
Im just a deeply mistaken hollow pocket-sized lil gei-fwen mouse. I dont like T-T PNS

Client: WRITE mouse.txt 1  # Inserting a sentence delimiter
Client: 5 and AAD. aaaah # New sentences : [I dont like T-T PNS and AAD.]* [aaaah]. Currently active status remains with the index at index 1
Client: 0 But,  # New sentence : [But, I dont like T-T PNS and AAD.]* [aaaah].
Client: ETIRW
Write Successful!

Client: READ mouse.txt
Im just a deeply mistaken hollow pocket-sized lil gei-fwen mouse. But, I dont like T-T PNS and AAD. aaaah.
The multiples writes within a single WRITE call, are all considered a single operation. Note this while implementing features like UNDO

Proper error handling should cover:

Attempting to write without access
Attempting to write a locked sentence
Invalid indices
Updates are applied in order received, so later updates operate on the already modified sentence.
Example 5: Undo Change
Client: READ nuh uh.txt
rm -rf /  # Oops!

Client: WRITE nuh_uh.txt 0
Client: 0 sudo
Client: ETIRW
Write Successful!

Client: READ nuh_uh.txt
sudo rm -rf /

Client: UNDO nuh_uh.txt
Undo Successful!

Client: READ nuh_uh.txt
rm -rf /
Note:

Only one undo operation for a file needs to be supported. Multiple undos are beyond the scope of this project.
Undo operates at the Storage Server level and only reverts the most recent change.
If the current user is user1 and the most recent modification to the file was made by user2, then an UNDO command issued by user1 should revert user2’s last change.
Example 6: Get Additional Information
Client: INFO nuh_uh.txt
--> File: feedback.txt
--> Owner: user1
--> Created: 2025-10-10 14:21
--> Last Modified: 2025-10-10 14:32
--> Size: 52 bytes
--> Access: user1 (RW)
--> Last Accessed: 2025-10-10 14:32 by user1
Example 7: Delete a File
Client: VIEW
--> wowee.txt
--> nuh_uh.txt
--> mouse.txt

Client: DELETE mouse.txt
File 'mouse.txt' deleted successfully!

Client: VIEW
--> wowee.txt
--> nuh_uh.txt
Example 8: Stream File
Same as READ, but the client receives the file content word-by-word (from the storage server) with a delay of 0.1 seconds between each word.

Example 9: List Users
Client: LIST
--> user1
--> user2
--> kaevi
Example 10: Access Control
Client: INFO nuh_uh.txt
--> File: feedback.txt
--> Owner: user1
--> Created: 2025-10-10 14:21
--> Last Modified: 2025-10-10 14:32
--> Size: 52 bytes
--> Access: user1 (RW)
--> Last Accessed: 2025-10-10 14:32 by user1

Client: ADDACCESS -R nuh_uh.txt user2
Access granted successfully!

Client: INFO nuh_uh.txt
--> File: feedback.txt
--> Owner: user1
--> Created: 2025-10-10 14:21
--> Last Modified: 2025-10-10 14:32
--> Size: 52 bytes
--> Access: user1 (RW), user2 (R)
--> Last Accessed: 2025-10-10 14:32 by user1

Client: ADDACCESS -W nuh_uh.txt user2
Access granted successfully!

--> File: feedback.txt
--> Owner: user1
--> Created: 2025-10-10 14:21
--> Last Modified: 2025-10-10 14:32
--> Size: 52 bytes
--> Access: user1 (RW), user2 (RW)
--> Last Accessed: 2025-10-10 14:32 by user1

Client: REMACCESS nuh_uh.txt user2
Access removed successfully!

Client: INFO nuh_uh.txt
--> File: feedback.txt
--> Owner: user1
--> Created: 2025-10-10 14:21
--> Last Modified: 2025-10-10 14:32
--> Size: 52 bytes
--> Access: user1 (RW)
--> Last Accessed: 2025-10-10 14:32 by user1
Example 11: Execute File
Suppose the content of LMAAO.txt is as follows:

echo "Running diagnostics..."
ls
echo "Done!"
Client: EXEC LMAAO.txt
Running siagnostics...
--> LMAAO.txt
--> RotT.txt
--> AUG.txt
Done!
"""


GitHub Copilot: # Network File System - Function Documentation

## Overview
This document provides a comprehensive guide to the functions, data structures, and architecture of the Network File System (NFS) implementation composed of three main components: Name Server, Storage Servers, and User Clients.

---

## Table of Contents
1. Major Data Structures
2. Name Server Functions
3. Storage Server Functions
4. Client Functions
5. Common Utility Functions

---

## Major Data Structures

### Core File Content Structures

#### `WordNode`
```c
typedef struct WordNode {
    char word[MAX_WORD_LEN];      // Single word (max 256 chars)
    struct WordNode *next;         // Link to next word in sentence
} WordNode;
```
**Purpose**: Represents a single word within a sentence. Words are stored as a linked list within each sentence to support efficient insertion and deletion operations.

#### `SentenceNode`
```c
typedef struct SentenceNode {
    WordNode *head_word;           // Pointer to first word
    WordNode *tail_word;           // Pointer to last word (for efficiency)
    int word_count;                // Total words in sentence
    pthread_mutex_t lock;          // Sentence-level lock for concurrent writes
    struct SentenceNode *next;     // Link to next sentence in file
} SentenceNode;
```
**Purpose**: Represents a single sentence (text ending with `.`, `!`, or `?`). Each sentence maintains its own mutex lock to prevent concurrent modifications to the same sentence while allowing parallel edits to different sentences.

#### `FileContent`
```c
typedef struct FileContent {
    SentenceNode *head_sentence;      // Pointer to first sentence
    SentenceNode *tail_sentence;      // Pointer to last sentence
    int sentence_count;               // Total sentences in file
    int word_count;                   // Total words across all sentences
    long size;                        // Total character count
    pthread_mutex_t content_lock;     // File-level lock for structural changes
} FileContent;
```
**Purpose**: Complete representation of a file's content as a hierarchical linked list of sentences containing words. Supports efficient traversal and modification at both sentence and word levels.

### Metadata and System Structures

#### `FileInfo`
```c
typedef struct {
    char filename[MAX_PATH_LEN];
    char owner[MAX_USERNAME_LEN];
    char ss_key[256];                    // Storage Server identifier
    long size;                           // Total bytes
    int word_count;
    int sentence_count;
    time_t created_at;
    time_t modified_at;
    time_t last_accessed_at;
    char last_accessed_by[MAX_USERNAME_LEN];
    AccessControlEntry acl[MAX_ACL_ENTRIES];  // Permission list
    int acl_count;
} FileInfo;
```
**Purpose**: Metadata maintained by the Name Server for each file. Tracks ownership, location, timestamps, and access permissions.

#### `ClientInfo`
```c
typedef struct {
    char username[MAX_USERNAME_LEN];
} ClientInfo;
```
**Purpose**: Minimal information stored for registered clients on the Name Server. Used for access control and user listing.

#### `StorageServerInfo`
```c
typedef struct {
    char ip_addr[INET_ADDRSTRLEN];
    int client_port;                   // Port for client connections
    int nm_socket_fd;                  // Socket for NM-SS communication
} StorageServerInfo;
```
**Purpose**: Information about a Storage Server maintained by the Name Server, enabling efficient routing of requests to appropriate storage locations.

#### `InMemFile`
```c
typedef struct {
    FileContent* content;              // Current file content
    FileContent* undo_backup;          // Previous version for UNDO
} InMemFile;
```
**Purpose**: Wrapper used by Storage Servers to maintain both active content and a single-level backup for UNDO operations.

#### `HashMap`
```c
typedef struct {
    Node *buckets[HASH_MAP_SIZE];      // Array of hash buckets
    pthread_mutex_t lock;              // Thread-safe hash table operations
} HashMap;
```
**Purpose**: Generic hash table implementation using separate chaining. Used to store clients, storage servers, and files with O(1) average lookup time.

#### `CacheEntry` (Search Result Cache)
```c
typedef struct CacheEntry {
    char key[MAX_PATH_LEN];
    FileInfo* cached_file;
    time_t last_access;
    int valid;
} CacheEntry;
```
**Purpose**: LRU cache entries maintained by Name Server for frequently searched file metadata, reducing lookup latency.

#### `AccessPermission`
```c
typedef enum {
    PERM_NONE = 0,      // No access
    PERM_READ = 1,      // Read-only
    PERM_WRITE = 2      // Read and write
} AccessPermission;
```

#### `AccessControlEntry`
```c
typedef struct {
    char username[MAX_USERNAME_LEN];
    AccessPermission permission;
} AccessControlEntry;
```
**Purpose**: Single entry in a file's Access Control List, mapping a user to their permission level.

---

## Name Server Functions

**File**: name_server.c

### Connection Management

#### `void *handle_connection(void *socket_desc)`
- **Parameters**: Socket descriptor cast as void pointer
- **Returns**: NULL (thread function)
- **Purpose**: Main thread handler for each client connection. Manages registration, command parsing, and dispatching to appropriate command handlers.
- **Key Operations**:
  - Receives initial registration command
  - Enters command processing loop
  - Routes commands to specific handlers
  - Cleans up on disconnection

#### `void handle_client_register(int sock, const char* buffer, char* current_user)`
- **Parameters**: 
  - `sock`: Client socket descriptor
  - `buffer`: Registration message ("CL_REG username")
  - `current_user`: Output parameter for registered username
- **Purpose**: Processes client registration and stores client info in the `client_map`
- **Side Effects**: Updates `client_map` hash table

#### `void handle_ss_register(int sock, const char* buffer)`
- **Parameters**: 
  - `sock`: Storage Server socket descriptor
  - `buffer`: Registration message ("SS_REG ip port")
- **Purpose**: Registers new Storage Server and adds to round-robin scheduling list
- **Side Effects**: 
  - Updates `ss_map` hash table
  - Adds to `ss_list` for load balancing
  - Increments `ss_count`

### File Operations

#### `void handle_create(int sock, const char* buffer, const char* user)`
- **Parameters**: 
  - `sock`: Client socket
  - `buffer`: Command ("CREATE filename")
  - `user`: Username of requesting client
- **Purpose**: Creates new empty file on a Storage Server using round-robin selection
- **Protocol**:
  1. Selects next Storage Server in round-robin fashion
  2. Sends `REQ_CREATE` command to SS
  3. Awaits confirmation from SS
  4. Updates `file_map` with new FileInfo on success

#### `void handle_delete(int sock, const char* buffer, const char* user)`
- **Parameters**: 
  - `sock`: Client socket
  - `buffer`: Command ("DELETE filename")
  - `user`: Requesting username
- **Purpose**: Deletes file with ownership verification
- **Validations**:
  - Checks file existence via cache
  - Verifies user is file owner
  - Confirms SS is available
- **Side Effects**: 
  - Removes from `file_map`
  - Invalidates cache entry
  - Sends deletion request to SS

#### `void handle_view(int sock, const char* buffer, const char* user)`
- **Parameters**: 
  - `sock`: Client socket
  - `buffer`: Command with flags ("VIEW [-a] [-l]")
  - `user`: Requesting username
- **Purpose**: Lists accessible files with optional flags
- **Flags**:
  - `-a`: Show all files (ignores permissions)
  - `-l`: Long format with metadata
- **Output Format**: 
  - Simple list or formatted table with filename, word count, char count, last access, owner

#### `void handle_info(int sock, const char* buffer, const char* user)`
- **Parameters**: 
  - `sock`: Client socket
  - `buffer`: Command ("INFO filename")
  - `user`: Requesting username
- **Purpose**: Displays comprehensive file metadata
- **Output Includes**:
  - Filename, owner, creation time, modification time
  - Size, access control list
  - Last accessed information

#### `void handle_read(int sock, const char* buffer, const char* user)`
- **Parameters**: 
  - `sock`: Client socket
  - `buffer`: Command ("READ filename")
  - `user`: Requesting username
- **Purpose**: Provides Storage Server connection info for direct client-SS communication
- **Output**: `SUCCESS SS_CONN_INFO port ip` (redirects to Storage Server)
- **Validations**: Verifies read permission and SS availability

#### `void handle_write(int sock, const char* buffer, const char* user)`
- **Parameters**: 
  - `sock`: Client socket
  - `buffer`: Command ("WRITE filename sentence_num")
  - `user`: Requesting username
- **Purpose**: Validates write access and provides SS connection info
- **Output**: `SUCCESS SS_CONN_INFO port ip`
- **Validations**: 
  - Checks write permission
  - Verifies SS is online
  - Updates modification timestamp

#### `void handle_stream(int sock, const char* buffer, const char* user)`
- **Parameters**: 
  - `sock`: Client socket
  - `buffer`: Command ("STREAM filename")
  - `user`: Requesting username
- **Purpose**: Redirects to Storage Server for word-by-word streaming
- **Output**: `SUCCESS SS_CONN_INFO port ip`

#### `void handle_undo(int sock, const char* buffer, const char* user)`
- **Parameters**: 
  - `sock`: Client socket
  - `buffer`: Command ("UNDO filename")
  - `user`: Requesting username
- **Purpose**: Redirects undo operation to Storage Server
- **Output**: `SUCCESS SS_CONN_INFO port ip`

#### `void handle_exec(int sock, const char* buffer, const char* user)`
- **Parameters**: 
  - `sock`: Client socket
  - `buffer`: Command ("EXEC filename")
  - `user`: Requesting username
- **Purpose**: Executes file content as shell commands on Name Server
- **Operations**:
  1. Requests file content from SS
  2. Parses content as shell command
  3. Executes using `popen()`
  4. Captures and returns output
- **Security Note**: Execution happens server-side before sending output

### Access Control

#### `void handle_access(int sock, const char* buffer, const char* user)`
- **Parameters**: 
  - `sock`: Client socket
  - `buffer`: Command ("ADDACCESS -R|-W filename username" or "REMACCESS filename username")
  - `user`: Requesting username (must be owner)
- **Purpose**: Manages file access permissions
- **Operations**:
  - `ADDACCESS -R`: Grant read permission
  - `ADDACCESS -W`: Grant read+write permission
  - `REMACCESS`: Revoke all permissions
- **Validations**:
  - Verifies user is file owner
  - Checks target user exists
  - Prevents owner permission modification

#### `void handle_list_users(int sock)`
- **Parameters**: `sock`: Client socket
- **Purpose**: Lists all currently registered users
- **Output**: User list from `client_map`

### Utility Functions

#### `AccessPermission get_permission(FileInfo* file, const char* username)`
- **Parameters**: 
  - `file`: File metadata
  - `username`: User to check permission for
- **Returns**: PERM_NONE, PERM_READ, or PERM_WRITE
- **Purpose**: Determines access level for a user on a specific file
- **Logic**:
  - Owner always gets PERM_WRITE
  - Checks ACL for other users

#### `void send_response(int sock, ErrorCode code, const char* message)`
- **Parameters**: 
  - `sock`: Client socket
  - `code`: Error code enum
  - `message`: Response message
- **Purpose**: Standardized response formatting
- **Output Format**: `SUCCESS|FAILURE error_code message`

#### `FileInfo* get_file_with_cache(const char* filename)`
- **Parameters**: `filename`: File to lookup
- **Returns**: FileInfo pointer or NULL
- **Purpose**: Retrieves file metadata with LRU cache acceleration
- **Operations**:
  1. Checks search cache first
  2. Falls back to file_map on miss
  3. Updates cache for future lookups

#### `void update_file_metadata(FileInfo* file)`
- **Parameters**: `file`: FileInfo to refresh
- **Purpose**: Updates file statistics from Storage Server
- **Operations**:
  1. Requests content from SS
  2. Recalculates word/character counts
  3. Updates file size

#### `void format_time_offset(time_t t, const char* fmt, char* buf, size_t bufsize)`
- **Parameters**: 
  - `t`: Unix timestamp
  - `fmt`: strftime format string
  - `buf`: Output buffer
  - `bufsize`: Buffer size
- **Purpose**: Formats timestamps with +5.5 hour offset for display
- **Offset**: 19800 seconds (5 hours 30 minutes)

### Cache Management

#### `void init_cache(void)`
- **Purpose**: Initializes empty LRU search result cache
- **Side Effects**: Clears all cache entries, sets valid=0

#### `FileInfo* cache_get(const char* filename)`
- **Parameters**: `filename`: Key to lookup
- **Returns**: Cached FileInfo or NULL on miss
- **Purpose**: Retrieves cached file metadata with access time update
- **Prints**: "CACHE HIT" or "CACHE MISS" debug messages

#### `void cache_put(const char* filename, FileInfo* file)`
- **Parameters**: 
  - `filename`: Cache key
  - `file`: FileInfo to cache
- **Purpose**: Stores file metadata in LRU cache
- **Eviction**: Uses least-recently-accessed entry when full (CACHE_SIZE=50)
- **Prints**: "CACHE INSERT" with eviction status

#### `void cache_invalidate(const char* filename)`
- **Parameters**: `filename`: Key to invalidate
- **Purpose**: Removes cached entry (called on file modification/deletion)
- **Side Effects**: Sets valid=0 for matching entry

### Main Server Setup

#### `int main(void)`
- **Purpose**: Initializes Name Server and starts listening for connections
- **Operations**:
  1. Creates hash maps for clients, storage servers, files
  2. Initializes search cache
  3. Binds to NM_PORT (8080)
  4. Accepts incoming connections
  5. Creates thread for each connection

---

## Storage Server Functions

**File**: storage_server.c and ss_utils.c

### Initialization and Lifecycle

#### `int main(void)`
- **Purpose**: Initializes Storage Server and establishes NM connection
- **Operations**:
  1. Creates storage directory
  2. Loads existing files from disk via `ss_init()`
  3. Connects to Name Server
  4. Sends registration message (SS_REG)
  5. Spawns two listener threads

#### `void ss_init(const char* storage_dir)`
- **Parameters**: `storage_dir`: Path to storage directory (e.g., "ss_storage_9090")
- **Purpose**: Initializes in-memory file cache and loads persisted files
- **Operations**:
  1. Opens storage directory
  2. Iterates through all regular files
  3. Calls `load_file_from_disk()` for each
  4. Populates `file_cache` hash map
- **Side Effects**: Global `file_cache` hash map is populated

### File Management

#### `InMemFile* load_file_from_disk(const char* filepath)`
- **Parameters**: `filepath`: Full path to file on disk
- **Returns**: Pointer to InMemFile structure with parsed content, or NULL on failure
- **Purpose**: Reads file from disk and parses content into linked list structure
- **Operations**:
  1. Opens and reads entire file
  2. Allocates InMemFile struct
  3. Calls `parse_string_to_file_content()` to build data structure
  4. Sets undo_backup to NULL initially
- **Error Handling**: Returns NULL if file operations fail

#### `int save_file_to_disk(const char* filepath, InMemFile* file)`
- **Parameters**: 
  - `filepath`: Destination path
  - `file`: InMemFile to persist
- **Returns**: 0 on success, -1 on failure
- **Purpose**: Serializes in-memory file content back to disk
- **Operations**:
  1. Calls `file_content_to_string()` to serialize
  2. Writes to temporary file for atomicity
  3. Renames temp file to actual file
  4. Prints confirmation log
- **Atomicity**: Two-phase write prevents corruption on crash

#### `void free_in_mem_file(void* data)`
- **Parameters**: `data`: Void pointer to InMemFile (for hash map callback)
- **Purpose**: Deallocates InMemFile and its contained structures
- **Operations**:
  1. Frees content FileContent
  2. Frees undo_backup FileContent if exists
  3. Frees InMemFile wrapper

### Name Server Communication

#### `void *listen_for_nm_commands(void *arg)`
- **Parameters**: `arg`: Pointer to NM socket fd
- **Returns**: NULL (thread function)
- **Purpose**: Listens for and processes commands from Name Server
- **Supported Commands**:
  - `REQ_CREATE`: Create new empty file
  - `REQ_DELETE`: Delete file if not locked
  - `REQ_GET_CONTENT`: Return serialized file content
- **Protocol**:
  1. Parses command from buffer
  2. Performs requested operation
  3. Sends RESP_SUCCESS or RESP_FAILURE back
  4. Continues until NM disconnects (exits program)

### Client Communication

#### `void *listen_for_clients(void *arg)`
- **Parameters**: `arg`: Unused (thread function parameter)
- **Returns**: NULL (thread function)
- **Purpose**: Accepts client connections on client port (9090)
- **Operations**:
  1. Creates server socket bound to SS_CLIENT_PORT
  2. Listens for incoming connections
  3. For each connection, disables Nagle's algorithm (TCP_NODELAY)
  4. Creates new thread via `handle_client_connection()`
  5. Detaches thread for cleanup

#### `void *handle_client_connection(void *socket_desc)`
- **Parameters**: `socket_desc`: Client socket descriptor
- **Returns**: NULL (thread function)
- **Purpose**: Routes client request to appropriate handler based on command
- **Operations**:
  1. Reads initial command from client
  2. Parses command type and parameters
  3. Dispatches to READ/WRITE/UNDO/STREAM handler
  4. Closes connection and cleans up
- **Commands Handled**: READ, WRITE, UNDO, STREAM

### Read Operations

#### `void handle_client_read(int client_sock, const char* filename)`
- **Parameters**: 
  - `client_sock`: Client connection socket
  - `filename`: File to read
- **Purpose**: Sends complete file content to client
- **Operations**:
  1. Looks up file in `file_cache`
  2. Serializes content via `file_content_to_string()`
  3. Sends "SUCCESS\n" header
  4. Sends complete content
  5. Closes connection
- **Error Response**: "FAILURE File not found on this server."

### Write Operations

#### `void handle_client_write(int client_sock, const char* filename, int sentence_num, int nm_sock)`
- **Parameters**: 
  - `client_sock`: Client connection
  - `filename`: Target file
  - `sentence_num`: Sentence index to modify
  - `nm_sock`: NM socket (for potential updates)
- **Returns**: Void (sends responses to client)
- **Purpose**: Implements collaborative sentence-level editing with locking
- **Key Features**:
  - **Sentence Locking**: Uses pthread_mutex_trylock() on target sentence
  - **Copy-on-Write**: Creates temporary working copy if sentence has content
  - **Undo Backup**: Creates backup before modifications
  - **Sentence Delimiter Handling**: Re-parses sentences when new delimiters added
  - **Atomic Swap**: Replaces original content only after all updates complete
  - **Persistence**: Saves to disk after successful write

**Protocol Flow**:
1. Creates undo backup from current state
2. Validates sentence index (creates first sentence if needed)
3. Attempts non-blocking sentence lock
4. Sends "SUCCESS" lock confirmation to client
5. Loops receiving word updates: `<index> <content>`
6. On "ETIRW": Finalizes write
7. Re-parses if new delimiters added
8. Swaps working copy (if any) with original
9. Unlocks sentence
10. Persists to disk
11. Sends final confirmation

**Word Update Logic**:
- Handles multi-word input: `1 word1 word2 word3`
- Tokenizes input and inserts at specified position
- Handles sentence delimiters within inserted content
- Adjusts indices for previous insertions in same write session
- **Trailing Space Preservation**: After `insert_word_into_sentence()`, only overrides `trailing_spaces` if next word is NOT a delimiter (preserves correct spacing logic)

**Error Conditions**:
- Lock already held: "FAILURE Sentence is currently locked"
- Invalid sentence index: "FAILURE Sentence index out of range"
- Undo backup creation failed: Internal error response

### Undo Operations

#### `void handle_client_undo(int client_sock, const char* filename)`
- **Parameters**: 
  - `client_sock`: Client connection
  - `filename`: File to undo
- **Purpose**: Reverts file to previous state (single-level undo)
- **Operations**:
  1. Retrieves file from cache
  2. Checks for existing backup
  3. Swaps current content with backup (enables redo)
  4. Saves reverted content to disk
- **Error Cases**:
  - File not found: "FAILURE File not found on this server."
  - No previous change: "FAILURE No previous change to undo for this file."
- **Post-Undo State**: Reverted content becomes new backup (allow redo)

### Stream Operations

#### `void handle_client_stream(int client_sock, const char* filename)`
- **Parameters**: 
  - `client_sock`: Client connection
  - `filename`: File to stream
- **Purpose**: Sends file content word-by-word with 100ms delay between words
- **Operations**:
  1. Traverses sentence linked list
  2. For each word: sends word + space
  3. Sleeps 100ms using `usleep(100000)`
  4. Handles client disconnection gracefully
- **Delay**: 100 milliseconds per word (0.1 seconds)
- **Connection Handling**: Stops streaming on send failure

### Locking Utility

#### `int is_file_locked(const char* filename)`
- **Parameters**: `filename`: File to check
- **Returns**: 1 if any sentence is locked, 0 otherwise
- **Purpose**: Checks if file is currently being edited (used for delete validation)
- **Algorithm**:
  1. Gets file from cache
  2. Iterates through all sentences
  3. Tries non-blocking lock on each sentence
  4. If lock fails, sentence is locked
  5. Unlocks successfully acquired locks
  6. Returns 1 if any lock attempt failed

---

## Client Functions

**File**: client.c and client_utils.c

### Main Client Loop

#### `int main(void)`
- **Purpose**: Client entry point, handles user interaction and NM communication
- **Operations**:
  1. Prompts for username
  2. Connects to Name Server
  3. Sends registration command (CL_REG username)
  4. Receives registration confirmation
  5. Enters command prompt loop
  6. Parses user input and sends to NM
  7. Handles NM responses, dispatches to SS handlers if needed
- **Command Processing**:
  - Checks response for `SS_CONN_INFO`
  - Extracts SS IP and port
  - Routes to appropriate SS handler (READ/WRITE/UNDO/STREAM)
- **Cleanup**: Closes NM socket on exit

### Storage Server Direct Communication

#### `void handle_read_from_ss(const char* filename, const char* ss_ip, int ss_port)`
- **Parameters**: 
  - `filename`: File to read
  - `ss_ip`: Storage Server IP address
  - `ss_port`: Storage Server client port
- **Purpose**: Establishes direct connection to SS and retrieves file content
- **Protocol**:
  1. Creates socket and connects to SS
  2. Sends "READ filename" command
  3. Receives response headers and content
  4. Prints content line-by-line
  5. Closes connection
- **Output**: Raw file content

#### `void handle_write_to_ss(const char* filename, const char* user_input, const char* ss_ip, int ss_port)`
- **Parameters**: 
  - `filename`: Target file
  - `user_input`: Original user command with sentence number
  - `ss_ip`: Storage Server IP
  - `ss_port`: Storage Server port
- **Purpose**: Implements interactive write session with SS
- **Protocol Flow**:
  1. Parses sentence number from user_input
  2. Connects to SS
  3. Sends initial WRITE command with sentence number
  4. Receives lock confirmation (must be SUCCESS)
  5. Enters interactive loop:
     - Prompts for word updates
     - Sends each update in format: `<index> <content>`
     - Receives ACK for each update
     - Terminates on "ETIRW"
  6. Receives final confirmation from SS
  7. Closes connection
- **Interactive Prompt**: "write> " for user input during session
- **Error Handling**: Aborts if lock acquisition fails

#### `void handle_undo_on_ss(const char* filename, const char* ss_ip, int ss_port)`
- **Parameters**: 
  - `filename`: File to undo
  - `ss_ip`: Storage Server IP
  - `ss_port`: Storage Server port
- **Purpose**: Sends UNDO command to SS and displays result
- **Operations**:
  1. Connects to SS
  2. Sends "UNDO filename" command
  3. Receives and displays response
  4. Closes connection

#### `void handle_stream_from_ss(const char* filename, const char* ss_ip, int ss_port)`
- **Parameters**: 
  - `filename`: File to stream
  - `ss_ip`: Storage Server IP
  - `ss_port`: Storage Server port
- **Purpose**: Receives file content word-by-word and displays with streaming effect
- **Operations**:
  1. Connects to SS
  2. Sends "STREAM filename" command
  3. Implements buffering to handle word assembly across packets
  4. Prints each word as received with 100ms server-side delay
  5. Handles incomplete words in buffer (partial packets)
- **Buffer Management**:
  - Accumulates incoming data in `word_buffer`
  - Processes complete words (delimited by spaces)
  - Moves remaining partial word to buffer start
- **Error Handling**: Catches connection loss and displays error

---

## Common Utility Functions

**File**: common_utils.c

### Word Node Management

#### `WordNode* create_word_node(const char* word)`
- **Parameters**: `word`: String to store
- **Returns**: Pointer to new WordNode, or NULL on allocation failure
- **Purpose**: Factory function for creating word nodes
- **Operations**:
  1. Allocates WordNode structure
  2. Copies word string (truncated to MAX_WORD_LEN)
  3. Initializes next pointer to NULL
  4. Returns allocated node

#### `void free_word_list(WordNode* head)`
- **Parameters**: `head`: First node in linked list
- **Purpose**: Deallocates entire word linked list
- **Operations**: Traverses list and frees each node

### Sentence Node Management

#### `SentenceNode* create_sentence_node(void)`
- **Returns**: Pointer to new empty SentenceNode
- **Purpose**: Creates new sentence container
- **Initialization**:
  - head_word, tail_word = NULL
  - word_count = 0
  - Initializes pthread_mutex_t lock
  - next = NULL

#### `void add_word_to_sentence(SentenceNode* sentence, const char* word)`
- **Parameters**: 
  - `sentence`: Target sentence
  - `word`: Word string to add
- **Purpose**: Appends word to end of sentence
- **Operations**:
  1. Creates new WordNode
  2. If sentence empty, sets as head
  3. Otherwise, appends to tail
  4. Updates tail pointer and word_count
- **Efficiency**: O(1) tail pointer allows efficient appending

#### `void free_sentence_list(SentenceNode* head)`
- **Parameters**: `head`: First sentence node
- **Purpose**: Deallocates sentence linked list including contained words
- **Operations**: 
  1. For each sentence: destroys mutex, frees word list, frees node

#### `WordNode* get_word_at_index(SentenceNode* sentence, int index)`
- **Parameters**: 
  - `sentence`: Target sentence
  - `index`: Word position (0-based)
- **Returns**: WordNode at index, or NULL if invalid
- **Purpose**: Retrieves word at specified position
- **Validation**: Checks 0 <= index < word_count

#### `void insert_word_into_sentence(SentenceNode* sentence, int index, const char* word)`
- **Parameters**: 
  - `sentence`: Target sentence
  - `index`: Position to insert (0 = before first word)
  - `word`: Word string to insert
- **Purpose**: Inserts word at specified position while maintaining proper spacing
- **Cases**:
  - index == 0: Insert at head
  - index == word_count: Append at tail
  - 0 < index < word_count: Insert in middle
- **Spacing Logic**:
  - **Previous word handling**: When previous word has `trailing_spaces = 0` and inserting a regular word (not delimiter), set previous word's `trailing_spaces = 1`
  - **New word spacing**: 
    - If inserting a **delimiter**: Keep default (caller sets it)
    - If **next word is delimiter**: Set new word's `trailing_spaces = 0` (no space before delimiter)
    - Otherwise: Transfer `trailing_spaces = 0` from previous word if applicable
  - **Head insertion**: If next word is delimiter, set new head's `trailing_spaces = 0`
- **Updates**: Increments word_count

#### `void delete_word_from_sentence(SentenceNode* sentence, int index)`
- **Parameters**: 
  - `sentence`: Target sentence
  - `index`: Position of word to delete
- **Purpose**: Removes word at specified position
- **Cases**: Similar to insert, handles head/tail/middle deletion
- **Updates**: Decrements word_count and frees deleted node

#### `void replace_word_in_sentence(SentenceNode* sentence, int index, const char* new_word)`
- **Parameters**: 
  - `sentence`: Target sentence
  - `index`: Position of word to replace
  - `new_word`: New word string
- **Purpose**: Changes word at position without affecting structure
- **Operation**: In-place string copy to existing WordNode

#### `char* sentence_to_string(SentenceNode* sentence)`
- **Parameters**: `sentence`: Sentence to serialize
- **Returns**: Dynamically allocated string with words separated by spaces
- **Purpose**: Converts sentence linked list to single string
- **Format**: Words joined with spaces (no sentence delimiter added)
- **Memory**: Caller must free returned string

### File Content Management

#### `FileContent* create_file_content(void)`
- **Returns**: Pointer to new empty FileContent
- **Purpose**: Initializes empty file structure
- **Initialization**:
  - head_sentence, tail_sentence = NULL
  - sentence_count, word_count = 0
  - size = 0
  - Initializes pthread_mutex_t content_lock

#### `void add_sentence_to_file(FileContent* file_content, SentenceNode* sentence)`
- **Parameters**: 
  - `file_content`: Target file
  - `sentence`: Sentence to append
- **Purpose**: Appends sentence to end of file
- **Updates**: 
  - Increments sentence_count
  - Updates word_count
  - Recalculates size
- **Efficiency**: O(1) tail pointer appending

#### `void free_file_content(FileContent* file_content)`
- **Parameters**: `file_content`: FileContent to deallocate
- **Purpose**: Deallocates entire file structure including all sentences
- **Operations**:
  1. Destroys content_lock mutex
  2. Frees sentence list via `free_sentence_list()`
  3. Frees FileContent wrapper

#### `SentenceNode* get_sentence_at_index(FileContent* file_content, int index)`
- **Parameters**: 
  - `file_content`: File to search
  - `index`: Sentence position
- **Returns**: SentenceNode at index, or NULL if invalid
- **Validation**: Checks 0 <= index < sentence_count

#### `void insert_sentence_into_file(FileContent* file_content, int index, SentenceNode* new_sentence)`
- **Parameters**: 
  - `file_content`: Target file
  - `index`: Position to insert
  - `new_sentence`: Sentence to insert
- **Purpose**: Inserts sentence at specified position
- **Cases**: Head insertion, tail insertion, middle insertion
- **Updates**: Increments sentence_count, updates word_count and size

#### `void delete_sentence_from_file(FileContent* file_content, int index)`
- **Parameters**: 
  - `file_content`: Target file
  - `index`: Position of sentence to delete
- **Purpose**: Removes sentence and frees it
- **Updates**: Decrements sentence_count and word_count

#### `SentenceNode* unlink_sentence_from_file(FileContent* file_content, int index)`
- **Parameters**: 
  - `file_content`: Target file
  - `index`: Sentence position to unlink
- **Returns**: Unlinked SentenceNode (not freed)
- **Purpose**: Removes sentence from file without deallocating
- **Use Case**: Support re-parsing with temporary detachment
- **Updates**: Decrements sentence_count and word_count

#### `char* file_content_to_string(FileContent* file_content)`
- **Parameters**: `file_content`: File to serialize
- **Returns**: Dynamically allocated string with all sentences
- **Purpose**: Converts entire file to single string
- **Format**: Sentences joined with spaces (preserves delimiters)
- **Memory**: Caller must free returned string
- **Operations**:
  1. First pass: calculates total length
  2. Allocates buffer
  3. Second pass: concatenates all sentence strings

#### `FileContent* clone_file_content(FileContent* source)`
- **Parameters**: `source`: FileContent to deep copy
- **Returns**: New independent FileContent copy, or NULL on failure
- **Purpose**: Creates backup for UNDO functionality
- **Implementation**:
  1. Serializes source to string via `file_content_to_string()`
  2. Parses string back to new FileContent via `parse_string_to_file_content()`
  3. Frees temporary string
- **Semantics**: Returns fully independent copy (no shared references)

#### `int count_words_in_file_content(FileContent* file_content)`
- **Parameters**: `file_content`: File to count
- **Returns**: Total word count across all sentences
- **Purpose**: Utility for metadata updates
- **Implementation**: Sums word_count from each sentence

#### `int count_chars_in_file_content(FileContent* file_content)`
- **Parameters**: `file_content`: File to count
- **Returns**: Total character count (words + spaces)
- **Purpose**: Calculates file size for metadata
- **Implementation**: Sums all word lengths plus inter-word spaces

### Content Parsing and Segmentation

#### `FileContent* parse_string_to_file_content(const char* raw_content)`
- **Parameters**: `raw_content`: Raw text to parse
- **Returns**: Parsed FileContent with sentences and words
- **Purpose**: Converts raw string to hierarchical linked list
- **Algorithm**:
  1. Tokenizes input by whitespace (spaces, newlines, tabs)
  2. Builds words and adds to current sentence
  3. Checks each word's last character for delimiters (`.`, `!`, `?`)
  4. On delimiter found: finishes current sentence and starts new one
  5. Handles trailing content and edge cases
- **Delimiter Handling**:
  - Recognizes delimiters within words (e.g., "e.g." creates delimiter)
  - Every `.`, `!`, `?` triggers new sentence (even multiple in sequence)
- **Edge Cases**:
  - Empty strings: Returns empty FileContent
  - No delimiters: Returns single sentence with all words
  - Trailing delimiter: Does NOT add empty sentence (fixed to prevent empty sentences)
- **Empty Sentence Prevention**: Only adds sentences with actual content (`head_word != NULL`)

#### `int is_sentence_delimiter(char c)`
- **Parameters**: `c`: Character to check
- **Returns**: 1 if character is `.`, `!`, or `?`; 0 otherwise
- **Purpose**: Helper for sentence segmentation

### Hash Map Implementation

**File**: ns_utils.c

#### `HashMap* hm_create(void)`
- **Returns**: Pointer to new empty HashMap
- **Purpose**: Initializes hash table with HASH_MAP_SIZE buckets
- **Operations**:
  1. Allocates HashMap structure
  2. Initializes all bucket pointers to NULL
  3. Creates pthread_mutex_t for thread safety
- **Bucket Count**: HASH_MAP_SIZE = 100

#### `void hm_put(HashMap *map, const char *key, void *value)`
- **Parameters**: 
  - `map`: HashMap instance
  - `key`: String key (duplicated internally)
  - `value`: Void pointer to stored data
- **Purpose**: Inserts or updates key-value pair
- **Collision Handling**: Separate chaining linked list
- **Thread Safety**: Locks entire map during insertion
- **Operations**:
  1. Computes hash via `hash()` function
  2. Traverses bucket for duplicate key
  3. If found: updates value (no free of old)
  4. If not found: creates new node at bucket head
- **Memory**: Duplicates key string; caller manages value memory

#### `void* hm_get(HashMap *map, const char *key)`
- **Parameters**: 
  - `map`: HashMap instance
  - `key`: String key to lookup
- **Returns**: Void pointer to value, or NULL if not found
- **Purpose**: Retrieves value associated with key
- **Time Complexity**: O(1) average, O(n) worst case (collision chain)
- **Thread Safety**: Locks map during search

#### `void hm_remove(HashMap *map, const char *key)`
- **Parameters**: 
  - `map`: HashMap instance
  - `key`: Key to remove
- **Purpose**: Removes entry from hash table (doesn't free value)
- **Thread Safety**: Locks map during removal
- **Memory**: Frees key string; caller responsible for value
- **Operations**:
  1. Finds node in bucket chain
  2. Unlinks node from chain
  3. Frees key string
  4. Frees node (but not value)

#### `void hm_destroy(HashMap *map, void (*free_value)(void*))`
- **Parameters**: 
  - `map`: HashMap to destroy
  - `free_value`: Callback function to free values
- **Purpose**: Deallocates entire hash table
- **Operations**:
  1. Locks map
  2. For each bucket: traverses chain and frees nodes
  3. Calls free_value callback for each value
  4. Frees key strings
  5. Destroys mutex and HashMap structure

#### `unsigned int hash(const char *key)`
- **Parameters**: `key`: String to hash
- **Returns**: Hash value modulo HASH_MAP_SIZE
- **Purpose**: Computes bucket index for key
- **Algorithm**: Polynomial rolling hash with multiplier 37
- **Formula**: `hash = (hash * 37 + c) % HASH_MAP_SIZE`

### Error Handling

#### `const char* get_error_message(ErrorCode code)`
- **Parameters**: `code`: ErrorCode enum value
- **Returns**: Human-readable error description
- **Purpose**: Provides error message for each error code
- **Codes Supported**:
  - ERR_NONE, ERR_FILE_NOT_FOUND, ERR_ACCESS_DENIED
  - ERR_FILE_EXISTS, ERR_SS_UNAVAILABLE, ERR_INVALID_COMMAND
  - ERR_INVALID_ARGS, ERR_SENTENCE_LOCKED, ERR_SENTENCE_INDEX_OUT_OF_RANGE
  - ERR_WORD_INDEX_OUT_OF_RANGE, ERR_INTERNAL_SERVER_ERROR, ERR_ACL_FULL
  - ERR_USER_NOT_FOUND, plus others

---

## Communication Protocol Summary

### Command Formats

| Command | Format | Handler | Route |
|---------|--------|---------|-------|
| CL_REG | `CL_REG username` | handle_client_register | NM |
| SS_REG | `SS_REG ip port` | handle_ss_register | NM |
| CREATE | `CREATE filename` | handle_create | NM → SS |
| DELETE | `DELETE filename` | handle_delete | NM → SS |
| VIEW | `VIEW [-a] [-l]` | handle_view | NM |
| INFO | `INFO filename` | handle_info | NM |
| READ | `READ filename` | handle_read | NM → SS |
| WRITE | `WRITE filename sentence_num` | handle_write | NM → SS |
| UNDO | `UNDO filename` | handle_undo | NM → SS |
| STREAM | `STREAM filename` | handle_stream | NM → SS |
| LIST | `LIST` | handle_list_users | NM |
| ADDACCESS | `ADDACCESS -R\|-W filename username` | handle_access | NM |
| REMACCESS | `REMACCESS filename username` | handle_access | NM |
| EXEC | `EXEC filename` | handle_exec | NM |

### Response Formats

- **Success**: `SUCCESS [error_code] [message]`
- **Failure**: `FAILURE [error_code] [message]`
- **SS Redirect**: `SUCCESS SS_CONN_INFO port ip`
- **ACK**: `ACK`

---

## Thread Architecture

```
Name Server:
├── Main Thread (accept incoming connections)
└── Connection Threads (one per client)
    ├── Connection Handler Thread
    │   └── Dispatches to command handlers

Storage Server:
├── Main Thread (initialization)
├── NM Listener Thread (listens to NM for REQ_CREATE, REQ_DELETE, REQ_GET_CONTENT)
└── Client Listener Thread (accepts client connections)
    └── Client Handler Thread (one per client)
        ├── READ Handler
        ├── WRITE Handler (locks sentence, processes updates)
        ├── UNDO Handler
        └── STREAM Handler

Client:
└── Main Thread
    ├── NM Communication (serial commands)
    └── SS Direct Connection (READ/WRITE/UNDO/STREAM only)
```

---

## Concurrency Mechanisms

| Mechanism | Used For | Location |
|-----------|----------|----------|
| `HashMap.lock` | Protecting client/SS/file maps | NM, SS |
| `SentenceNode.lock` | Sentence-level editing locks | SS |
| `FileContent.content_lock` | File-level structural changes | SS |
| `ss_list_lock` | Round-robin SS selection | NM |
| `cache_lock` | LRU search cache updates | NM |

---

## Key Design Patterns

1. **Round-Robin Load Balancing**: File creation distributed across SS using `next_ss_idx`
2. **Copy-on-Write**: WRITE creates working copy only if sentence non-empty
3. **LRU Caching**: Search results cached with automatic eviction
4. **Atomic File Updates**: Temp file write + rename for atomicity
5. **Sentence Locking**: Fine-grained locks allow parallel editing of different sentences
6. **Two-Phase Write**: Lock acquisition, then updates, then persistence
7. **Deep Cloning**: UNDO via complete FileContent clones with parse round-trip

---

This documentation provides a complete functional overview of the NFS implementation, suitable for developers, system administrators, and project evaluators.