// File: docs++/client/client.c
//############## LLM Generated Code #######
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include "../common/common.h"
#include "client_utils.h"

int main(int argc, char *argv[]) {
    int nm_sock;
    struct sockaddr_in nm_addr;
    char username[MAX_USERNAME_LEN];
    char message[MAX_MSG_LEN];
    char user_input[MAX_MSG_LEN];
    char server_reply[MAX_MSG_LEN];
    char nm_ip[INET_ADDRSTRLEN];

    // Parse command-line arguments
    if (argc > 2) {
        fprintf(stderr, "Usage: %s [nm_ip]\n", argv[0]);
        fprintf(stderr, "  [nm_ip] : Name Server IP (default: 127.0.0.1)\n");
        fprintf(stderr, "Example: %s\n", argv[0]);
        fprintf(stderr, "Example: %s 192.168.1.100\n", argv[0]);
        return 1;
    }

    // Name Server IP (default to localhost)
    if (argc == 2) {
        strncpy(nm_ip, argv[1], INET_ADDRSTRLEN - 1);
        nm_ip[INET_ADDRSTRLEN - 1] = '\0';
    } else {
        strcpy(nm_ip, "127.0.0.1");
    }

    printf("Connecting to Name Server at %s:%d\n", nm_ip, NM_PORT);

    printf("Enter your username: ");
    fgets(username, MAX_USERNAME_LEN, stdin);
    username[strcspn(username, "\n")] = 0;

    nm_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (nm_sock == -1) {
        perror("Could not create socket"); return 1;
    }

    nm_addr.sin_family = AF_INET;
    nm_addr.sin_port = htons(NM_PORT);
    if(inet_pton(AF_INET, nm_ip, &nm_addr.sin_addr) <= 0) {
        perror("Invalid address"); close(nm_sock); return 1;
    }

    if (connect(nm_sock, (struct sockaddr *)&nm_addr, sizeof(nm_addr)) < 0) {
        perror("Connect to Name Server failed"); close(nm_sock); return 1;
    }
    printf("Connected to Name Server as '%s'.\n", username);

    // --- Register with Name Server ---
    snprintf(message, sizeof(message), "%s %s", CMD_CLIENT_REGISTER, username);
    if (send(nm_sock, message, strlen(message), 0) < 0) {
        perror("Send registration failed"); close(nm_sock); return 1;
    }
    // Wait for registration confirmation
    int read_size = recv(nm_sock, server_reply, sizeof(server_reply) - 1, 0);
    if (read_size > 0) {
        server_reply[read_size] = '\0';
        printf("Name Server: %s\n", server_reply);
    }

    printf("\nYou can now enter commands. Type 'exit' to quit.\n");
    printf("Examples:\n");
    printf("  VIEW [-a] [-l]\n");
    printf("  CREATE <filename>\n");
    printf("  READ <filename>\n");
    printf("  WRITE <filename> <sentence_number>\n");
    printf("  INFO <filename>\n");
    printf("  EXEC <filename>\n");
    printf("  LIST\n");
    printf("  CREATEFOLDER <foldername>\n");
    printf("  MOVE <filename> <foldername>\n");
    printf("  VIEWFOLDER <foldername>\n");
    printf("  REQUESTACCESS -R|-W <filename>\n");
    printf("  VIEWREQUESTS <filename>\n");
    printf("  APPROVEREQUEST <filename> <username>\n");
    printf("  DENYREQUEST <filename> <username>\n");
    printf("  CHECKPOINT <filename> <tag>\n");
    printf("  VIEWCHECKPOINT <filename> <tag>\n");
    printf("  REVERT <filename> <tag>\n");
    printf("  LISTCHECKPOINTS <filename>\n\n");

    while (1) {
        printf("> ");
        if (fgets(user_input, sizeof(user_input), stdin) == NULL) {
            break; // EOF
        }
        user_input[strcspn(user_input, "\n")] = 0;

        if (strcmp(user_input, "exit") == 0) {
            break;
        }
        
        if(strlen(user_input) == 0) continue; // Ignore empty input

        // Send the command to the Name Server
        if (send(nm_sock, user_input, strlen(user_input), 0) < 0) {
            perror("Send to NM failed");
            break;
        }

        // --- Receive and Process Reply from Name Server ---
        read_size = recv(nm_sock, server_reply, sizeof(server_reply) - 1, 0);
        if (read_size > 0) {
            server_reply[read_size] = '\0';

            // Parse the response from the Name Server
            char status[32], response_type[32];
            // int error_code, ss_port;
            // char ss_ip[INET_ADDRSTRLEN];
            // char response_message[MAX_MSG_LEN];
            int ss_port;
            char ss_ip[INET_ADDRSTRLEN];

            // Check for SUCCESS/FAILURE header
            sscanf(server_reply, "%s", status);

            if (strcmp(status, RESP_SUCCESS) == 0) {
                // Check if the response contains SS connection info
                sscanf(server_reply, "%*s %s", response_type);
                if (strcmp(response_type, RESP_SS_CONN_INFO) == 0) {
                    // Format: SUCCESS SS_CONN_INFO <port> <ip>
                    sscanf(server_reply, "%*s %*s %d %s", &ss_port, ss_ip);

                    char command_type[32];
                    sscanf(user_input, "%s", command_type);

                    if (strcmp(command_type, "READ") == 0) {
                        char filename[MAX_PATH_LEN];
                        sscanf(user_input, "%*s %s", filename);
                        handle_read_from_ss(filename, ss_ip, ss_port);
                    } else if (strcmp(command_type, "WRITE") == 0) {
                        char filename[MAX_PATH_LEN];
                        sscanf(user_input, "%*s %s", filename);
                        handle_write_to_ss(filename, user_input, ss_ip, ss_port);
                    }
                    else if (strcmp(command_type, "UNDO") == 0) {
                        char filename[MAX_PATH_LEN];
                        sscanf(user_input, "%*s %s", filename);
                        handle_undo_on_ss(filename, ss_ip, ss_port);
                    }
                    else if (strcmp(command_type, "STREAM") == 0) {
                        char filename[MAX_PATH_LEN];
                        sscanf(user_input, "%*s %s", filename);
                        handle_stream_from_ss(filename, ss_ip, ss_port);
                    }
                    
                } else {
                    // It's a simple success message, print it
                    // Format: SUCCESS <error_code> <message>
                    printf("Server Response:\n---\n%s\n---\n", server_reply);
                }
            } else { // It's a FAILURE or other direct message
                printf("Server Response:\n---\n%s\n---\n", server_reply);
            }

        } else if (read_size == 0) {
            printf("Name Server closed the connection.\n");
            break;
        } else {
            perror("recv from NM failed");
            break;
        }
    }

    printf("Disconnecting from Name Server.\n");
    close(nm_sock);
    return 0;
}
//############## LLM Generated Code #######