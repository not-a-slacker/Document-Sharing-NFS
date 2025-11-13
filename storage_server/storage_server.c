#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <sys/stat.h> // For mkdir
#include "../common/common.h"

#define SS_IP "127.0.0.1"
#define SS_CLIENT_PORT 9090
#define STORAGE_DIR "ss_storage_9090" // Unique directory for this SS

void listen_for_nm_commands(int nm_sock) {
    char buffer[MAX_MSG_LEN];
    int read_size;

    printf("Now listening for commands from the Name Server...\n");

    while ((read_size = recv(nm_sock, buffer, sizeof(buffer), 0)) > 0) {
        buffer[read_size] = '\0';
        char command[32], filename[MAX_PATH_LEN];
        sscanf(buffer, "%s %s", command, filename);

        char filepath[MAX_PATH_LEN + 100];
        snprintf(filepath, sizeof(filepath), "%s/%s", STORAGE_DIR, filename);

        if (strcmp(command, REQ_CREATE) == 0) {
            FILE* fp = fopen(filepath, "w");
            if (fp) {
                fclose(fp);
                send(nm_sock, RESP_SUCCESS, strlen(RESP_SUCCESS), 0);
                printf("CMD: Created file '%s'\n", filename);
            } else {
                send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                printf("CMD: FAILED to create file '%s'\n", filename);
            }
        } else if (strcmp(command, REQ_DELETE) == 0) {
            if (remove(filepath) == 0) {
                send(nm_sock, RESP_SUCCESS, strlen(RESP_SUCCESS), 0);
                printf("CMD: Deleted file '%s'\n", filename);
            } else {
                send(nm_sock, RESP_FAILURE, strlen(RESP_FAILURE), 0);
                printf("CMD: FAILED to delete file '%s'\n", filename);
            }
        }
    }

    if (read_size == 0) {
        printf("Name Server disconnected.\n");
    } else if (read_size == -1) {
        perror("recv from NM failed");
    }
    close(nm_sock);
}


int main() {
    int nm_sock;
    struct sockaddr_in nm_addr;
    char message[MAX_MSG_LEN];
    
    // Create storage directory if it doesn't exist
    mkdir(STORAGE_DIR, 0777);

    printf("Storage Server starting...\n");

    nm_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (nm_sock == -1) { perror("Could not create socket"); return 1; }

    nm_addr.sin_family = AF_INET;
    nm_addr.sin_port = htons(NM_PORT);
    if(inet_pton(AF_INET, NM_IP, &nm_addr.sin_addr) <= 0) {
        perror("Invalid address"); close(nm_sock); return 1;
    }

    if (connect(nm_sock, (struct sockaddr *)&nm_addr, sizeof(nm_addr)) < 0) {
        perror("Connect to Name Server failed"); close(nm_sock); return 1;
    }
    printf("Connected to Name Server.\n");

    snprintf(message, sizeof(message), "%s %s %d", CMD_SS_REGISTER, SS_IP, SS_CLIENT_PORT);
    if (send(nm_sock, message, strlen(message), 0) < 0) {
        perror("Send registration failed");
        close(nm_sock);
        return 1;
    }
    printf("Registration message sent.\n");

    // After registering, this SS is now dedicated to listening for commands from the NM
    listen_for_nm_commands(nm_sock);

    printf("Storage Server shutting down.\n");
    return 0;
}