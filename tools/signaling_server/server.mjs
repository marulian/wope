import crypto from 'node:crypto';
import dgram from 'node:dgram';
import http from 'node:http';

const UDP_PORT = Number.parseInt(process.env.UDP_PORT || '7777', 10);
const HTTP_PORT = Number.parseInt(process.env.PORT || process.env.HTTP_PORT || '7778', 10);
const WS_MAGIC_GUID = '258EAFA5-E914-47DA-95CA-C5AB0DC85B11';
const MAX_ROOM_PEERS = 8;
const MAX_WS_FRAME_BYTES = 1024 * 1024;
const BROADCAST_PEER_ID = 0xffffffff;

// ---------------------------------------------------------------------------
// UDP Rendezvous & Binary Relay (Native Desktop)
// ---------------------------------------------------------------------------

/** @type {Map<string, Map<string, { address: string, port: number, peerId: string, lastSeen: number }>>} */
const rooms = new Map();
/** @type {Map<string, { roomCode: string, peerId: string }>} */
const endpointToRoom = new Map();

const udp = dgram.createSocket('udp4');

function endpointKey(rinfo) {
  return `${rinfo.address}:${rinfo.port}`;
}

function removeClient(key) {
  const membership = endpointToRoom.get(key);
  if (!membership) return;
  endpointToRoom.delete(key);
  const room = rooms.get(membership.roomCode);
  if (!room) return;
  room.delete(key);
  if (room.size === 0) {
    rooms.delete(membership.roomCode);
  }
}

udp.on('error', (err) => {
  console.error('WOPE UDP error:', err);
});

udp.on('message', (msg, rinfo) => {
  const key = endpointKey(rinfo);

  // Fast-path binary WRLY relay envelope: ['W','R','L','Y', fromPeer(u32LE), toPeer(u32LE), payload...]
  if (msg.length >= 12 && msg[0] === 0x57 && msg[1] === 0x52 && msg[2] === 0x4c && msg[3] === 0x59) {
    const membership = endpointToRoom.get(key);
    if (!membership) return;
    const room = rooms.get(membership.roomCode);
    if (!room) return;

    const self = room.get(key);
    if (self) self.lastSeen = Date.now();

    const targetPeer = msg.readUInt32LE(8);
    if (targetPeer !== BROADCAST_PEER_ID) {
      for (const [memberKey, member] of room.entries()) {
        if (memberKey !== key && Number(member.peerId) === targetPeer) {
          udp.send(msg, member.port, member.address);
          return;
        }
      }
    }
    for (const [memberKey, member] of room.entries()) {
      if (memberKey !== key) {
        udp.send(msg, member.port, member.address);
      }
    }
    return;
  }

  const text = msg.toString('utf8');

  if (text.startsWith('JOIN ')) {
    const parts = text.trim().split(/\s+/);
    const roomCode = (parts[1] || '').toUpperCase().slice(0, 4);
    const peerId = parts[2] || key;
    if (roomCode.length !== 4) {
      udp.send(Buffer.from('ERR INVALID_CODE'), rinfo.port, rinfo.address);
      return;
    }

    removeClient(key);
    let room = rooms.get(roomCode);
    if (!room) {
      room = new Map();
      rooms.set(roomCode, room);
    }
    if (room.size >= MAX_ROOM_PEERS) {
      udp.send(Buffer.from('ERR ROOM_FULL'), rinfo.port, rinfo.address);
      return;
    }

    room.set(key, { address: rinfo.address, port: rinfo.port, peerId, lastSeen: Date.now() });
    endpointToRoom.set(key, { roomCode, peerId });

    const roster = [...room.values()]
      .map((m) => `${m.peerId}@${m.address}:${m.port}`)
      .join(',');
    for (const member of room.values()) {
      udp.send(Buffer.from(`ROOM ${roomCode} ${roster}`), member.port, member.address);
    }
    return;
  }

  if (text.startsWith('LEAVE')) {
    removeClient(key);
    return;
  }

  // Forward binary WOPE datagrams to all other peers in the same room.
  const membership = endpointToRoom.get(key);
  if (!membership) return;
  const room = rooms.get(membership.roomCode);
  if (!room) return;

  const self = room.get(key);
  if (self) self.lastSeen = Date.now();

  for (const [memberKey, member] of room.entries()) {
    if (memberKey !== key) {
      udp.send(msg, member.port, member.address);
    }
  }
});

// ---------------------------------------------------------------------------
// Zero-Dependency RFC 6455 WebSocket Signaling & Binary WRLY Relay (Browser)
// ---------------------------------------------------------------------------

/** @typedef {{ socket: import('node:net').Socket, roomCode: string | null, peerId: number, lastSeen: number, closed: boolean }} WsClient */
/** @type {Map<string, { hostPeerId: number, peers: Map<number, WsClient> }>} */
const wsRooms = new Map();
/** @type {Set<WsClient>} */
const wsClients = new Set();

function encodeWsFrame(opcode, payload) {
  const data = Buffer.isBuffer(payload) ? payload : Buffer.from(payload);
  const len = data.length;
  let header;
  if (len < 126) {
    header = Buffer.allocUnsafe(2);
    header[0] = 0x80 | (opcode & 0x0f);
    header[1] = len;
  } else if (len <= 0xffff) {
    header = Buffer.allocUnsafe(4);
    header[0] = 0x80 | (opcode & 0x0f);
    header[1] = 126;
    header.writeUInt16BE(len, 2);
  } else {
    header = Buffer.allocUnsafe(10);
    header[0] = 0x80 | (opcode & 0x0f);
    header[1] = 127;
    header.writeBigUInt64BE(BigInt(len), 2);
  }
  return Buffer.concat([header, data]);
}

function sendWsText(client, obj) {
  if (client.closed || client.socket.destroyed) return;
  try {
    client.socket.write(encodeWsFrame(0x1, Buffer.from(JSON.stringify(obj), 'utf8')));
  } catch {
    closeWsClient(client);
  }
}

function sendWsBinary(client, buf) {
  if (client.closed || client.socket.destroyed) return;
  try {
    client.socket.write(encodeWsFrame(0x2, buf));
  } catch {
    closeWsClient(client);
  }
}

function sanitizeRoomCode(raw) {
  return String(raw || '')
    .toUpperCase()
    .replace(/[^A-Z0-9]/g, '')
    .slice(0, 4);
}

function leaveWsRoom(client) {
  const roomCode = client.roomCode;
  if (!roomCode) return;
  client.roomCode = null;
  const room = wsRooms.get(roomCode);
  if (!room) return;
  room.peers.delete(client.peerId);
  if (room.peers.size === 0) {
    wsRooms.delete(roomCode);
    return;
  }
  if (room.hostPeerId === client.peerId) {
    const nextHost = room.peers.keys().next().value;
    room.hostPeerId = nextHost ?? 0;
  }
  for (const member of room.peers.values()) {
    sendWsText(member, {
      type: 'peer-left',
      room: roomCode,
      peerId: client.peerId,
      hostPeerId: room.hostPeerId,
    });
  }
}

function closeWsClient(client) {
  if (client.closed) return;
  client.closed = true;
  leaveWsRoom(client);
  wsClients.delete(client);
  if (!client.socket.destroyed) {
    client.socket.destroy();
  }
}

function handleWsText(client, text) {
  client.lastSeen = Date.now();
  let msg;
  try {
    msg = JSON.parse(text);
  } catch {
    sendWsText(client, { type: 'error', reason: 'invalid_json' });
    return;
  }
  if (!msg || typeof msg.type !== 'string') return;

  if (msg.type === 'ping') {
    sendWsText(client, { type: 'pong', t: msg.t ?? Date.now() });
    return;
  }

  if (msg.type === 'leave') {
    leaveWsRoom(client);
    return;
  }

  if (msg.type === 'join') {
    const roomCode = sanitizeRoomCode(msg.room);
    const peerId = Number(msg.peerId) >>> 0;
    if (roomCode.length !== 4 || peerId === 0 || peerId === BROADCAST_PEER_ID) {
      sendWsText(client, { type: 'error', reason: 'invalid_join' });
      return;
    }

    leaveWsRoom(client);
    let room = wsRooms.get(roomCode);
    if (!room) {
      room = { hostPeerId: peerId, peers: new Map() };
      wsRooms.set(roomCode, room);
    }
    if (room.peers.size >= MAX_ROOM_PEERS && !room.peers.has(peerId)) {
      sendWsText(client, { type: 'error', reason: 'room_full' });
      return;
    }

    // Evict stale duplicate connection sharing the same peerId.
    const existing = room.peers.get(peerId);
    if (existing && existing !== client) {
      closeWsClient(existing);
    }

    client.peerId = peerId;
    client.roomCode = roomCode;
    room.peers.set(peerId, client);

    const peerIds = [...room.peers.keys()];
    sendWsText(client, {
      type: 'joined',
      room: roomCode,
      peerId,
      hostPeerId: room.hostPeerId,
      peers: peerIds,
    });
    for (const [id, member] of room.peers.entries()) {
      if (id !== peerId) {
        sendWsText(member, {
          type: 'peer-joined',
          room: roomCode,
          peerId,
          hostPeerId: room.hostPeerId,
        });
      }
    }
    return;
  }

  if (msg.type === 'signal') {
    if (!client.roomCode) return;
    const room = wsRooms.get(client.roomCode);
    if (!room) return;
    const toPeer = Number(msg.to) >>> 0;
    const target = room.peers.get(toPeer);
    if (!target || target === client) return;
    sendWsText(target, {
      type: 'signal',
      from: client.peerId,
      data: msg.data,
    });
  }
}

function handleWsBinary(client, buf) {
  client.lastSeen = Date.now();
  if (!client.roomCode || buf.length < 12) return;
  if (buf[0] !== 0x57 || buf[1] !== 0x52 || buf[2] !== 0x4c || buf[3] !== 0x59) return;
  const room = wsRooms.get(client.roomCode);
  if (!room) return;

  // Stamp sender peer ID to prevent spoofing.
  const out = Buffer.from(buf);
  out.writeUInt32LE(client.peerId >>> 0, 4);
  const toPeer = out.readUInt32LE(8);
  if (toPeer === BROADCAST_PEER_ID) {
    for (const [id, member] of room.peers.entries()) {
      if (id !== client.peerId) {
        sendWsBinary(member, out);
      }
    }
    return;
  }
  const target = room.peers.get(toPeer);
  if (target && target !== client) {
    sendWsBinary(target, out);
  }
}

function attachWebSocket(socket, head) {
  socket.setNoDelay(true);
  /** @type {WsClient} */
  const client = {
    socket,
    roomCode: null,
    peerId: 0,
    lastSeen: Date.now(),
    closed: false,
  };
  wsClients.add(client);

  let rxBuf = head && head.length > 0 ? Buffer.from(head) : Buffer.alloc(0);
  let fragOpcode = 0;
  /** @type {Buffer[]} */
  let fragChunks = [];

  function processBuffer() {
    while (rxBuf.length >= 2) {
      const b0 = rxBuf[0];
      const b1 = rxBuf[1];
      const fin = (b0 & 0x80) !== 0;
      const opcode = b0 & 0x0f;
      const masked = (b1 & 0x80) !== 0;
      let payloadLen = b1 & 0x7f;
      let offset = 2;

      if (payloadLen === 126) {
        if (rxBuf.length < 4) return;
        payloadLen = rxBuf.readUInt16BE(2);
        offset = 4;
      } else if (payloadLen === 127) {
        if (rxBuf.length < 10) return;
        const bigLen = rxBuf.readBigUInt64BE(2);
        if (bigLen > BigInt(MAX_WS_FRAME_BYTES)) {
          closeWsClient(client);
          return;
        }
        payloadLen = Number(bigLen);
        offset = 10;
      }

      if (payloadLen > MAX_WS_FRAME_BYTES) {
        closeWsClient(client);
        return;
      }

      let maskOffset = 0;
      if (masked) {
        if (rxBuf.length < offset + 4) return;
        maskOffset = offset;
        offset += 4;
      }

      if (rxBuf.length < offset + payloadLen) return;

      const payload = Buffer.allocUnsafe(payloadLen);
      rxBuf.copy(payload, 0, offset, offset + payloadLen);
      if (masked) {
        const m0 = rxBuf[maskOffset];
        const m1 = rxBuf[maskOffset + 1];
        const m2 = rxBuf[maskOffset + 2];
        const m3 = rxBuf[maskOffset + 3];
        for (let i = 0; i < payloadLen; i++) {
          const m = (i & 3) === 0 ? m0 : (i & 3) === 1 ? m1 : (i & 3) === 2 ? m2 : m3;
          payload[i] ^= m;
        }
      }
      rxBuf = rxBuf.subarray(offset + payloadLen);

      if (opcode === 0x8) {
        if (!client.socket.destroyed) {
          client.socket.write(encodeWsFrame(0x8, Buffer.alloc(0)));
          client.socket.end();
        }
        closeWsClient(client);
        return;
      }
      if (opcode === 0x9) {
        if (!client.socket.destroyed) {
          client.socket.write(encodeWsFrame(0xa, payload));
        }
        continue;
      }
      if (opcode === 0xa) {
        client.lastSeen = Date.now();
        continue;
      }

      if (opcode === 0x1 || opcode === 0x2) {
        if (fin) {
          if (opcode === 0x1) {
            handleWsText(client, payload.toString('utf8'));
          } else {
            handleWsBinary(client, payload);
          }
        } else {
          fragOpcode = opcode;
          fragChunks = [payload];
        }
      } else if (opcode === 0x0 && fragOpcode !== 0) {
        fragChunks.push(payload);
        if (fin) {
          const merged = Buffer.concat(fragChunks);
          const doneOpcode = fragOpcode;
          fragOpcode = 0;
          fragChunks = [];
          if (doneOpcode === 0x1) {
            handleWsText(client, merged.toString('utf8'));
          } else {
            handleWsBinary(client, merged);
          }
        }
      }
    }
  }

  socket.on('data', (chunk) => {
    rxBuf = rxBuf.length === 0 ? chunk : Buffer.concat([rxBuf, chunk]);
    processBuffer();
  });
  socket.on('end', () => closeWsClient(client));
  socket.on('close', () => closeWsClient(client));
  socket.on('error', () => closeWsClient(client));

  if (rxBuf.length > 0) {
    processBuffer();
  }
}

// Evict stale UDP & WS clients every 15 seconds.
setInterval(() => {
  const udpCutoff = Date.now() - 30000;
  for (const [key, membership] of [...endpointToRoom.entries()]) {
    const room = rooms.get(membership.roomCode);
    const member = room?.get(key);
    if (!member || member.lastSeen < udpCutoff) {
      removeClient(key);
    }
  }
  const wsCutoff = Date.now() - 60000;
  for (const client of [...wsClients]) {
    if (client.lastSeen < wsCutoff) {
      closeWsClient(client);
    }
  }
}, 15000).unref();

const healthServer = http.createServer((req, res) => {
  const path = (req.url || '').split('?')[0];
  if (req.method === 'OPTIONS') {
    res.writeHead(204, {
      'Access-Control-Allow-Origin': '*',
      'Access-Control-Allow-Methods': 'GET, OPTIONS',
      'Access-Control-Allow-Headers': 'Content-Type',
    });
    res.end();
    return;
  }
  if (path === '/health') {
    res.writeHead(200, {
      'Content-Type': 'application/json',
      'Access-Control-Allow-Origin': '*',
    });
    res.end(
      JSON.stringify({
        ok: true,
        udpRooms: rooms.size,
        udpPeers: endpointToRoom.size,
        wsRooms: wsRooms.size,
        wsPeers: wsClients.size,
      }),
    );
    return;
  }
  res.writeHead(404, { 'Access-Control-Allow-Origin': '*' });
  res.end('Not Found');
});

healthServer.on('upgrade', (req, socket, head) => {
  const upgrade = String(req.headers.upgrade || '').toLowerCase();
  const key = req.headers['sec-websocket-key'];
  if (upgrade !== 'websocket' || typeof key !== 'string' || key.length === 0) {
    socket.write('HTTP/1.1 400 Bad Request\r\n\r\n');
    socket.destroy();
    return;
  }
  const accept = crypto
    .createHash('sha1')
    .update(key + WS_MAGIC_GUID)
    .digest('base64');
  socket.write(
    [
      'HTTP/1.1 101 Switching Protocols',
      'Upgrade: websocket',
      'Connection: Upgrade',
      `Sec-WebSocket-Accept: ${accept}`,
      '\r\n',
    ].join('\r\n'),
  );
  attachWebSocket(socket, head);
});

healthServer.on('error', (err) => {
  console.error('WOPE HTTP/WS error:', err);
});

udp.bind(UDP_PORT, () => {
  console.log(`WOPE UDP signaling/relay listening on :${UDP_PORT}`);
});

healthServer.listen(HTTP_PORT, () => {
  console.log(`WOPE HTTP/WS signaling listening on http://0.0.0.0:${HTTP_PORT} (/health + ws://)`);
});
