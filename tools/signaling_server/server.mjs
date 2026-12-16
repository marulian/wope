import dgram from 'node:dgram';
import http from 'node:http';

const UDP_PORT = Number.parseInt(process.env.UDP_PORT || '7777', 10);
const HTTP_PORT = Number.parseInt(process.env.HTTP_PORT || '7778', 10);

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
  if (msg.length >= 12 && msg[0] === 0x57 && msg[1] === 0x52 && msg[2] === 0x4C && msg[3] === 0x59) {
    const membership = endpointToRoom.get(key);
    if (!membership) return;
    const room = rooms.get(membership.roomCode);
    if (!room) return;

    const self = room.get(key);
    if (self) self.lastSeen = Date.now();

    const targetPeer = msg.readUInt32LE(8);
    for (const [memberKey, member] of room.entries()) {
      if (memberKey !== key && Number(member.peerId) === targetPeer) {
        udp.send(msg, member.port, member.address);
        return;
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
    if (room.size >= 8) {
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

// Evict stale clients every 15 seconds.
setInterval(() => {
  const cutoff = Date.now() - 30000;
  for (const [key, membership] of [...endpointToRoom.entries()]) {
    const room = rooms.get(membership.roomCode);
    const member = room?.get(key);
    if (!member || member.lastSeen < cutoff) {
      removeClient(key);
    }
  }
}, 15000).unref();

const healthServer = http.createServer((req, res) => {
  if (req.url === '/health') {
    res.writeHead(200, { 'Content-Type': 'application/json' });
    res.end(JSON.stringify({ ok: true, rooms: rooms.size, peers: endpointToRoom.size }));
    return;
  }
  res.writeHead(404);
  res.end('Not Found');
});

healthServer.on('error', (err) => {
  console.error('WOPE HTTP error:', err);
});

udp.bind(UDP_PORT, () => {
  console.log(`WOPE UDP signaling/relay listening on :${UDP_PORT}`);
});

healthServer.listen(HTTP_PORT, () => {
  console.log(`WOPE signaling health endpoint on http://127.0.0.1:${HTTP_PORT}/health`);
});
