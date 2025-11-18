// File: docs++/client/client_utils.h
//############## LLM Generated Code #######
#ifndef CLIENT_UTILS_H
#define CLIENT_UTILS_H

// Handles the direct communication with the Storage Server for a READ operation.
// sock: The connected socket to the Name Server (for sending the initial command).
// filename: The name of the file to read.
// ss_ip: The IP address of the SS, returned by the Name Server.
// ss_port: The port of the SS, returned by the Name Server.
void handle_read_from_ss(const char* filename, const char* ss_ip, int ss_port);

// Handles the direct communication with the Storage Server for a WRITE operation.
// filename: The name of the file to write to.
// user_input: The original user command line (e.g., "WRITE file.txt 0").
// ss_ip: The IP address of the SS, returned by the Name Server.
// ss_port: The port of the SS, returned by the Name Server.
void handle_write_to_ss(const char* filename, const char* user_input, const char* ss_ip, int ss_port);

void handle_undo_on_ss(const char* filename, const char* ss_ip, int ss_port);

void handle_stream_from_ss(const char* filename, const char* ss_ip, int ss_port);

#endif // CLIENT_UTILS_H
//############## LLM Generated Code #######