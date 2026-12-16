# WOPE Room Signaling & UDP Relay Server

Lightweight zero-dependency Node.js rendezvous & datagram relay for 4–8 player online rooms.

## Run Locally

```bash
node tools/signaling_server/server.mjs
```

Environment variables:
- `UDP_PORT` (default `7777`) — UDP rendezvous & relay socket
- `HTTP_PORT` (default `7778`) — `/health` JSON status endpoint
