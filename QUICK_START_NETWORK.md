# Quick Start - Network Deployment

## 🚀 Quick Commands

### Find Your IP:
```bash
hostname -I | awk '{print $1}'
```

### Start Components:

#### 1️⃣ Name Server (Machine A):
```bash
./name_server/name_server
```

#### 2️⃣ Storage Server (Machine B):
```bash
# Replace <NM_IP> with Name Server's IP
./storage_server/storage_server 9090 ss_storage_9090 <NM_IP>
./storage_server/storage_server 9091 ss_storage_9091 <NM_IP>
```

#### 3️⃣ Client (Machine C):
```bash
# Replace <NM_IP> with Name Server's IP
./client/client <NM_IP>
```

---

## 📋 Examples

### Same Machine (Testing):
```bash
# Terminal 1
./name_server/name_server

# Terminal 2
./storage_server/storage_server 9090 ss_storage_9090

# Terminal 3
./storage_server/storage_server 9091 ss_storage_9091

# Terminal 4
./client/client
```

### Different Machines:
```bash
# Machine A (192.168.1.100) - Name Server
./name_server/name_server

# Machine B (192.168.1.101) - Storage Servers
./storage_server/storage_server 9090 ss_storage_9090 192.168.1.100
./storage_server/storage_server 9091 ss_storage_9091 192.168.1.100

# Machine C (192.168.1.102) - Client
./client/client 192.168.1.100
```

---

## ✅ Testing Connection

```bash
# Test if Name Server is reachable
nc -zv <NM_IP> 8080

# OR
telnet <NM_IP> 8080
```

---

## 🔥 Firewall Quick Fix

```bash
# Linux
sudo ufw allow 8080,9090,9091/tcp

# Check if ports are listening
netstat -tuln | grep -E '8080|9090|9091'
```

---

## 🐛 Troubleshooting

| Problem | Solution |
|---------|----------|
| Connection refused | Check firewall, verify IP addresses |
| SS won't register | Verify Name Server is running first |
| Client hangs | Check Name Server logs, restart NM |
| Auto-detect IP wrong | Explicitly specify SS IP: `./storage_server/storage_server 9090 dir NM_IP SS_IP` |

---

## 📝 What's New

✅ Storage Server now accepts Name Server IP as argument  
✅ Client accepts Name Server IP as argument  
✅ Auto-detection of Storage Server IP (can be overridden)  
✅ Name Server already binds to all interfaces (0.0.0.0)  

---

For detailed instructions, see `NETWORK_SETUP.md`
