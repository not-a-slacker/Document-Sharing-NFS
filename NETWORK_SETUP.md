# Network Deployment Guide

This guide explains how to run the distributed file system across multiple devices on a network.

## Architecture Overview

The system consists of three components:
1. **Name Server (NM)** - Central coordinator (runs on one machine)
2. **Storage Servers (SS)** - File storage nodes (can run on multiple machines)
3. **Clients** - User interface (can run on any machine)

## Prerequisites

1. All devices must be on the same network (LAN or VPN)
2. Firewall must allow connections on the required ports:
   - Port 8080 for Name Server
   - Ports 9090, 9091, etc. for Storage Servers
3. Note the IP addresses of all machines

## Finding Your IP Address

### Linux/Mac:
```bash
ip addr show | grep "inet " | grep -v 127.0.0.1
# OR
hostname -I
```

### Windows:
```cmd
ipconfig
```

Look for IPv4 Address (e.g., 192.168.1.100)

## Setup Instructions

### Scenario 1: All on Same Machine (Localhost Testing)

#### Terminal 1 - Name Server:
```bash
./name_server/name_server
```

#### Terminal 2 - Storage Server 1:
```bash
./storage_server/storage_server 9090 ss_storage_9090
```

#### Terminal 3 - Storage Server 2:
```bash
./storage_server/storage_server 9091 ss_storage_9091
```

#### Terminal 4 - Client:
```bash
./client/client
```

---

### Scenario 2: Name Server on Different Machine

Let's say:
- **Machine A** (192.168.1.100) - Runs Name Server
- **Machine B** (192.168.1.101) - Runs Storage Servers
- **Machine C** (192.168.1.102) - Runs Client

#### On Machine A (Name Server):
```bash
./name_server/name_server
```

#### On Machine B (Storage Server 1):
```bash
./storage_server/storage_server 9090 ss_storage_9090 192.168.1.100
```
Arguments:
- `9090` - Port for this storage server
- `ss_storage_9090` - Directory to store files
- `192.168.1.100` - Name Server IP

#### On Machine B (Storage Server 2):
```bash
./storage_server/storage_server 9091 ss_storage_9091 192.168.1.100
```

#### On Machine C (Client):
```bash
./client/client 192.168.1.100
```
Arguments:
- `192.168.1.100` - Name Server IP

---

### Scenario 3: All Components on Different Machines

Let's say:
- **Machine A** (192.168.1.100) - Name Server
- **Machine B** (192.168.1.101) - Storage Server 1
- **Machine C** (192.168.1.102) - Storage Server 2
- **Machine D** (192.168.1.103) - Client

#### On Machine A (Name Server):
```bash
./name_server/name_server
```
The Name Server automatically binds to all network interfaces (0.0.0.0:8080)

#### On Machine B (Storage Server 1):
```bash
./storage_server/storage_server 9090 ss_storage_9090 192.168.1.100 192.168.1.101
```
Arguments:
- `9090` - Port for clients
- `ss_storage_9090` - Storage directory
- `192.168.1.100` - Name Server IP
- `192.168.1.101` - This machine's IP (optional, auto-detects if omitted)

#### On Machine C (Storage Server 2):
```bash
./storage_server/storage_server 9091 ss_storage_9091 192.168.1.100 192.168.1.102
```

#### On Machine D (Client):
```bash
./client/client 192.168.1.100
```

---

## Command Syntax Summary

### Name Server:
```bash
./name_server/name_server
```
No arguments needed. Listens on port 8080 on all interfaces.

### Storage Server:
```bash
./storage_server/storage_server <port> <storage_dir> [nm_ip] [ss_ip]
```
- `<port>` - Port for clients to connect (e.g., 9090)
- `<storage_dir>` - Directory to store files (e.g., ss_storage_9090)
- `[nm_ip]` - Optional: Name Server IP (default: 127.0.0.1)
- `[ss_ip]` - Optional: This SS's IP to register (default: auto-detect)

Examples:
```bash
# Local testing
./storage_server/storage_server 9090 ss_storage_9090

# Remote Name Server
./storage_server/storage_server 9090 ss_storage_9090 192.168.1.100

# Specify both IPs explicitly
./storage_server/storage_server 9090 ss_storage_9090 192.168.1.100 192.168.1.101
```

### Client:
```bash
./client/client [nm_ip]
```
- `[nm_ip]` - Optional: Name Server IP (default: 127.0.0.1)

Examples:
```bash
# Local testing
./client/client

# Remote Name Server
./client/client 192.168.1.100
```

---

## Firewall Configuration

If you have firewall issues, allow the required ports:

### Linux (ufw):
```bash
sudo ufw allow 8080/tcp    # Name Server
sudo ufw allow 9090/tcp    # Storage Server 1
sudo ufw allow 9091/tcp    # Storage Server 2
```

### Linux (firewalld):
```bash
sudo firewall-cmd --permanent --add-port=8080/tcp
sudo firewall-cmd --permanent --add-port=9090/tcp
sudo firewall-cmd --permanent --add-port=9091/tcp
sudo firewall-cmd --reload
```

### Windows:
```powershell
netsh advfirewall firewall add rule name="Name Server" dir=in action=allow protocol=TCP localport=8080
netsh advfirewall firewall add rule name="Storage Server 1" dir=in action=allow protocol=TCP localport=9090
netsh advfirewall firewall add rule name="Storage Server 2" dir=in action=allow protocol=TCP localport=9091
```

---

## Troubleshooting

### Connection Refused
- Verify Name Server is running and listening
- Check firewall settings
- Verify IP addresses are correct
- Use `ping` to test connectivity between machines

### Storage Server Can't Register
- Check Name Server logs for connection attempts
- Verify NM IP is correct
- Check network connectivity: `telnet <nm_ip> 8080`

### Client Can't Connect
- Verify Name Server IP is correct
- Check if Name Server is accepting connections
- Try `nc -zv <nm_ip> 8080` to test port

### IP Auto-Detection Issues
If auto-detection doesn't work, explicitly provide the SS IP:
```bash
./storage_server/storage_server 9090 ss_storage_9090 <nm_ip> <this_ss_ip>
```

---

## Testing the Setup

1. Start Name Server
2. Start 2-3 Storage Servers
3. Start Client
4. In client, run:
```
CREATE test.txt
WRITE test.txt 0
  0 hello world.
  ETIRW
READ test.txt
```

You should see your file content!

---

## Port Reference

| Component | Default Port | Configurable? |
|-----------|--------------|---------------|
| Name Server | 8080 | No (hardcoded in common.h) |
| Storage Server | 9090, 9091, ... | Yes (command-line arg) |
| Client | Dynamic | N/A (uses ephemeral ports) |

---

## Security Notes

⚠️ **This is a development setup. For production:**
- Add authentication and authorization
- Encrypt network traffic (TLS/SSL)
- Validate all inputs
- Use proper access controls
- Set up VPN for cross-network communication

---

## Example: Lab Setup with 3 Machines

**Lab Setup:**
- PC1 (192.168.10.50) - Name Server
- PC2 (192.168.10.51) - Storage Servers
- PC3 (192.168.10.52) - Client

**On PC1:**
```bash
./name_server/name_server
```

**On PC2:**
```bash
# Run both storage servers
./storage_server/storage_server 9090 ss_storage_9090 192.168.10.50 &
./storage_server/storage_server 9091 ss_storage_9091 192.168.10.50 &
```

**On PC3:**
```bash
./client/client 192.168.10.50
```

---

## Checking Connections

To verify connections are established:

**On Name Server machine:**
```bash
netstat -tnp | grep 8080
```

**On Storage Server machine:**
```bash
netstat -tnp | grep 9090
```

You should see ESTABLISHED connections.

---

## Advanced: Cross-Internet Deployment

To run across the internet:
1. Use public IP addresses or domain names
2. Configure port forwarding on routers
3. Consider using VPN (recommended) or SSH tunnels
4. Update firewall rules for external access
5. Use dynamic DNS if IPs change

**Example with SSH Tunnel:**
```bash
# On client machine, create tunnel to Name Server
ssh -L 8080:localhost:8080 user@name_server_public_ip

# Then connect client to localhost
./client/client 127.0.0.1
```

---

For questions or issues, check the logs on each component and verify network connectivity between all machines.
