// File: docs++/client/client.c

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include "../common/common.h"

int main() {
    int sock;
    struct sockaddr_in nm_addr;
    char username[MAX_USERNAME_LEN];
    char message[MAX_MSG_LEN];
    char user_input[MAX_MSG_LEN];
    char server_reply[MAX_MSG_LEN];

    printf("Enter your username: ");
    fgets(username, MAX_USERNAME_LEN, stdin);
    username[strcspn(username, "\n")] = 0;

    sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock == -1) {
        perror("Could not create socket"); return 1;
    }

    nm_addr.sin_family = AF_INET;
    nm_addr.sin_port = htons(NM_PORT);
    if(inet_pton(AF_INET, NM_IP, &nm_addr.sin_addr) <= 0) {
        perror("Invalid address"); close(sock); return 1;
    }

    if (connect(sock, (struct sockaddr *)&nm_addr, sizeof(nm_addr)) < 0) {
        perror("Connect to Name Server failed"); close(sock); return 1;
    }
    printf("Connected to Name Server as '%s'.\n", username);

    snprintf(message, sizeof(message), "%s %s", CMD_CLIENT_REGISTER, username);
    if (send(sock, message, strlen(message), 0) < 0) {
        perror("Send registration failed"); close(sock); return 1;
    }

    printf("You can now enter commands (e.g., LIST). Type 'exit' to quit.\n");
    while (1) {
        printf("> ");
        if (fgets(user_input, sizeof(user_input), stdin) == NULL) {
            break;
        }
        user_input[strcspn(user_input, "\n")] = 0;

        if (strcmp(user_input, "exit") == 0) {
            break;
        }
        
        if(strlen(user_input) == 0) continue; // Ignore empty input

        // Send the command to the Name Server
        if (send(sock, user_input, strlen(user_input), 0) < 0) {
            perror("Send failed");
            break;
        }

        // Receive and print the reply from the server
        int read_size = recv(sock, server_reply, sizeof(server_reply) - 1, 0);
        if (read_size > 0) {
            server_reply[read_size] = '\0';
            printf("Server Response:\n---\n%s---\n", server_reply);
        } else if (read_size == 0) {
            printf("Server closed the connection.\n");
            break;
        } else {
            perror("recv failed");
            break;
        }
    }

    printf("Disconnecting from Name Server.\n");
    close(sock);
    return 0;
}