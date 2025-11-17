# File: docs++/Makefile

CC = gcc
CFLAGS = -Wall -g
LDFLAGS = -pthread

# Name Server files
NM_SRC = name_server/name_server.c name_server/ns_utils.c common/common_utils.c
NM_EXEC = name_server/name_server

# Storage Server files
SS_SRC = storage_server/storage_server.c storage_server/ss_utils.c common/common_utils.c name_server/ns_utils.c
SS_EXEC = storage_server/storage_server

# Client files
CLIENT_SRC = client/client.c client/client_utils.c
CLIENT_EXEC = client/client

all: $(NM_EXEC) $(SS_EXEC) $(CLIENT_EXEC)

$(NM_EXEC): $(NM_SRC)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

$(SS_EXEC): $(SS_SRC)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

$(CLIENT_EXEC): $(CLIENT_SRC)
	$(CC) $(CFLAGS) -o $@ $^

clean:
	rm -f $(NM_EXEC) $(SS_EXEC) $(CLIENT_EXEC)
	rm -f name_server/*.o storage_server/*.o client/*.o

.PHONY: all clean