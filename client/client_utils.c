// File: docs++/client/client_utils.c

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include "../common/common.h"
#include "client_utils.h"

void handle_read_from_ss(const char* filename, const char* ss_ip, int ss_port) {
    int ss_sock;
    struct sockaddr_in ss_addr;
    char command[MAX_MSG_LEN];
    char server_reply[MAX_MSG_LEN];

    // --- Connect to Storage Server ---
    ss_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (ss_sock == -1) {
        perror("Could not create SS socket");
        return;
    }

    ss_addr.sin_family = AF_INET;
    ss_addr.sin_port = htons(ss_port);
    if(inet_pton(AF_INET, ss_ip, &ss_addr.sin_addr) <= 0) {
        perror("Invalid SS address");
        close(ss_sock);
        return;
    }

    if (connect(ss_sock, (struct sockaddr *)&ss_addr, sizeof(ss_addr)) < 0) {
        perror("Connect to Storage Server failed");
        close(ss_sock);
        return;
    }
    printf("--- Connected to Storage Server for READ ---\n");

    // --- Send READ command to SS ---
    snprintf(command, sizeof(command), "READ %s", filename);
    if (send(ss_sock, command, strlen(command), 0) < 0) {
        perror("Send READ to SS failed");
        close(ss_sock);
        return;
    }

    // --- Receive and print the reply from the SS ---
    int read_size;
    // Clear buffer before receiving
    memset(server_reply, 0, sizeof(server_reply));
    
    // The SS will send a header ("SUCCESS" or "FAILURE") followed by the content.
    // A robust client would parse this, but for now we'll print everything.
    while ((read_size = recv(ss_sock, server_reply, sizeof(server_reply) - 1, 0)) > 0) {
        server_reply[read_size] = '\0';
        printf("%s", server_reply); // Use printf without extra newlines
        // Clear buffer for next recv chunk
        memset(server_reply, 0, sizeof(server_reply));
    }
    printf("\n--- End of file content ---\n");


    if (read_size == 0) {
        printf("--- Storage Server closed the connection ---\n");
    } else if (read_size < 0) {
        perror("recv from SS failed");
    }

    close(ss_sock);
}


void handle_write_to_ss(const char* filename, const char* user_input, const char* ss_ip, int ss_port) {
    int sentence_num;
    // Parse sentence number from user_input: "WRITE <filename> <sentence_num>"
    if (sscanf(user_input, "%*s %*s %d", &sentence_num) != 1) {
        printf("Invalid WRITE command format. Usage: WRITE <filename> <sentence_number>\n");
        return;
    }

    int ss_sock;
    struct sockaddr_in ss_addr;
    char command[MAX_MSG_LEN];
    char server_reply[MAX_MSG_LEN];

    // --- Connect to Storage Server ---
    ss_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (ss_sock == -1) {
        perror("Could not create SS socket");
        return;
    }

    ss_addr.sin_family = AF_INET;
    ss_addr.sin_port = htons(ss_port);
    if(inet_pton(AF_INET, ss_ip, &ss_addr.sin_addr) <= 0) {
        perror("Invalid SS address");
        close(ss_sock);
        return;
    }

    if (connect(ss_sock, (struct sockaddr *)&ss_addr, sizeof(ss_addr)) < 0) {
        perror("Connect to Storage Server failed");
        close(ss_sock);
        return;
    }
    printf("--- Connected to Storage Server for WRITE ---\n");

    // --- Send initial WRITE command with sentence number to SS ---
    snprintf(command, sizeof(command), "WRITE %s %d", filename, sentence_num);

     printf("[CLIENT DEBUG] Sending initial command: '%s'\n", command); // <-- ADD
    if (send(ss_sock, command, strlen(command), 0) < 0) {
        perror("Send WRITE to SS failed");
        close(ss_sock);
        return;
    }

    // --- Wait for sentence lock confirmation from SS ---
    printf("[CLIENT DEBUG] Waiting for lock confirmation...\n"); // <-- ADD
    int read_size = recv(ss_sock, server_reply, sizeof(server_reply) - 1, 0);
    printf("[CLIENT DEBUG] Received lock confirmation.\n"); // <-- ADD
    if (read_size <= 0) {
        printf("Failed to get lock confirmation from SS.\n");
        close(ss_sock);
        return;
    }
    server_reply[read_size] = '\0';
server_reply[strcspn(server_reply, "\n")] = 0; // Trim the newline
printf("SS Response: %s\n", server_reply);

    if (strncmp(server_reply, "SUCCESS", 7) != 0) {
        printf("Could not acquire sentence lock. Aborting WRITE.\n");
        close(ss_sock);
        return;
    }

    // --- Enter interactive WRITE mode ---
    printf("Enter word updates (<word_index> <content>) or 'ETIRW' to finish:\n");
    char write_input[MAX_MSG_LEN];
    while (1) {
        printf("write> ");
        if (fgets(write_input, sizeof(write_input), stdin) == NULL) {
            break; // EOF
        }
        write_input[strcspn(write_input, "\n")] = 0; // Remove newline

        if (strlen(write_input) == 0) continue;

        // Send the input to the SS
         printf("[CLIENT DEBUG] Sending update: '%s'\n", write_input); // <-- ADD
        if (send(ss_sock, write_input, strlen(write_input), 0) < 0) {
            perror("Send word update to SS failed");
            break;
        }

        if (strcmp(write_input, "ETIRW") == 0) {
            break; // Exit loop
        }



        // Wait for ACK from SS for the word update
       printf("[CLIENT DEBUG] Waiting for ACK...\n"); // <-- ADD
        read_size = recv(ss_sock, server_reply, sizeof(server_reply) - 1, 0);
        printf("[CLIENT DEBUG] Received ACK.\n"); // <-- ADD
        if (read_size > 0) {
            server_reply[read_size] = '\0';
server_reply[strcspn(server_reply, "\n")] = 0; // Trim the newline
// Optionally print ACK or handle errors from SS
if (strncmp(server_reply, "FAILURE", 7) == 0) {
    printf("SS Error: %s\n", server_reply);
}
        } else {
            printf("Connection to SS lost during write.\n");
            break;
        }
    }

    // --- Get final confirmation from SS ---
    printf("[CLIENT DEBUG] Waiting for final confirmation...\n"); // <-- ADD
    read_size = recv(ss_sock, server_reply, sizeof(server_reply) - 1, 0);
    printf("[CLIENT DEBUG] Received final confirmation.\n"); // <-- ADD

    if (read_size > 0) {
        server_reply[read_size] = '\0';
server_reply[strcspn(server_reply, "\n")] = 0; // Trim the newline
printf("Final SS Response: %s\n", server_reply);
    } else {
        printf("Did not receive final confirmation from SS.\n");
    }

    printf("--- Disconnected from Storage Server ---\n");
    close(ss_sock);
}