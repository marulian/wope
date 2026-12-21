# WOPE Room Signaling & Relay Server

Lightweight zero-dependency Node.js rendezvous, WebRTC signaling, and datagram relay for 2–8 player online rooms (both native UDP and browser WebSocket/WebRTC).

## Run Locally

```bash
node tools/signaling_server/server.mjs
```

Environment variables:
- `UDP_PORT` (default `7777`) — UDP rendezvous & `WRLY` relay socket (native desktop)
- `PORT` or `HTTP_PORT` (default `7778`) — HTTP `/health` endpoint (with CORS) & RFC 6455 WebSocket signaling + binary `WRLY` relay endpoint (browser)

## WebSocket Protocol

- **Join room**: `{ "type": "join", "room": "ABCD", "peerId": 12345 }`
  - Server replies `{ "type": "joined", "room": "ABCD", "peerId": 12345, "hostPeerId": 12345, "peers": [12345] }`
  - Server notifies peers with `{ "type": "peer-joined", "room": "ABCD", "peerId": ..., "hostPeerId": ... }`
- **WebRTC signal**: `{ "type": "signal", "to": 67890, "data": { ... } }`
  - Server relays `{ "type": "signal", "from": 12345, "data": { ... } }`
- **Leave room**: `{ "type": "leave" }`
- **Binary relay (`WRLY`)**: `['W','R','L','Y', fromPeer(u32LE), toPeer(u32LE), payload...]`
  - `toPeer = 0xFFFFFFFF` broadcasts to all other peers in the room; otherwise unicasts to `toPeer`.
  - Used automatically as a fallback by `web/net-transport.js` when direct WebRTC P2P is blocked by strict NAT.
