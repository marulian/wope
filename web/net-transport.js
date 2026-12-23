/**
 * WOPE Browser Hybrid Rollback Transport Bridge (window.WopeNet)
 *
 * Supports three modes behind the exact interface expected by engine/src/net/web_transport.cpp:
 *  - 'tab': BroadcastChannel multi-tab local room (zero network, ideal for local testing & CI)
 *  - 'p2p': Serverless WebRTC DataChannel invite/answer codes & links (GitHub Pages friendly)
 *  - 'ws' : WebSocket signaling + automatic WebRTC mesh + binary WRLY WS relay fallback
 */
(function () {
  'use strict';

  const BROADCAST_PEER = 0xffffffff;
  const MAX_RX_QUEUE = 512;
  const DC_FRAME_MAGIC = 0xd0;
  const PING_MAGIC = 0xfe;
  const PONG_MAGIC = 0xff;
  const DEFAULT_ICE_SERVERS = [
    { urls: 'stun:stun.l.google.com:19302' },
    { urls: 'stun:stun.cloudflare.com:3478' },
  ];
  function getIceServers() {
    if (typeof window !== 'undefined' && Array.isArray(window.WOPE_ICE_SERVERS) && window.WOPE_ICE_SERVERS.length > 0) {
      return window.WOPE_ICE_SERVERS;
    }
    try {
      if (typeof window !== 'undefined' && window.location && window.location.search) {
        const raw = new URLSearchParams(window.location.search).get('ice');
        if (raw) {
          const parsed = JSON.parse(fromBase64Url(raw));
          if (Array.isArray(parsed) && parsed.length > 0) {
            return parsed;
          }
        }
      }
    } catch {
      // Fall back to default public STUN servers on malformed ?ice=.
    }
    return DEFAULT_ICE_SERVERS;
  }
  const ROOM_ALPHABET = 'ABCDEFGHJKLMNPQRSTUVWXYZ23456789';

  function genPeerId() {
    if (typeof crypto !== 'undefined' && typeof crypto.getRandomValues === 'function') {
      const arr = new Uint32Array(1);
      crypto.getRandomValues(arr);
      return (arr[0] % 0x7ffffffd) + 1;
    }
    return Math.floor(Math.random() * 0x7ffffffd) + 1;
  }

  function sanitizeRoomCode(raw) {
    return String(raw || '')
      .toUpperCase()
      .replace(/[^A-Z0-9]/g, '')
      .slice(0, 4);
  }

  function randomRoomCode() {
    let out = '';
    for (let i = 0; i < 4; i++) {
      out += ROOM_ALPHABET[Math.floor(Math.random() * ROOM_ALPHABET.length)];
    }
    return out;
  }

  function toBase64Url(str) {
    const bytes = new TextEncoder().encode(str);
    let bin = '';
    for (let i = 0; i < bytes.length; i++) {
      bin += String.fromCharCode(bytes[i]);
    }
    return btoa(bin).replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/g, '');
  }

  function fromBase64Url(b64u) {
    const clean = String(b64u || '').trim().replace(/-/g, '+').replace(/_/g, '/');
    const pad = clean.length % 4 === 0 ? '' : '='.repeat(4 - (clean.length % 4));
    const bin = atob(clean + pad);
    const bytes = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) {
      bytes[i] = bin.charCodeAt(i);
    }
    return new TextDecoder().decode(bytes);
  }

  function encodeDcFrame(fromPeer, toPeer, payload) {
    const frame = new Uint8Array(9 + payload.length);
    const dv = new DataView(frame.buffer);
    frame[0] = DC_FRAME_MAGIC;
    dv.setUint32(1, fromPeer >>> 0, true);
    dv.setUint32(5, toPeer >>> 0, true);
    frame.set(payload, 9);
    return frame;
  }

  function decodeDcFrame(rawBuf) {
    const u8 = rawBuf instanceof Uint8Array ? rawBuf : new Uint8Array(rawBuf);
    if (u8.length < 9 || u8[0] !== DC_FRAME_MAGIC) return null;
    const dv = new DataView(u8.buffer, u8.byteOffset, u8.byteLength);
    return {
      fromPeer: dv.getUint32(1, true) >>> 0,
      toPeer: dv.getUint32(5, true) >>> 0,
      payload: u8.subarray(9),
    };
  }

  function encodeWrlyFrame(fromPeer, toPeer, payload) {
    const frame = new Uint8Array(12 + payload.length);
    const dv = new DataView(frame.buffer);
    frame[0] = 0x57; // W
    frame[1] = 0x52; // R
    frame[2] = 0x4c; // L
    frame[3] = 0x59; // Y
    dv.setUint32(4, fromPeer >>> 0, true);
    dv.setUint32(8, toPeer >>> 0, true);
    frame.set(payload, 12);
    return frame;
  }

  function decodeWrlyFrame(rawBuf) {
    const u8 = rawBuf instanceof Uint8Array ? rawBuf : new Uint8Array(rawBuf);
    if (
      u8.length < 12 ||
      u8[0] !== 0x57 ||
      u8[1] !== 0x52 ||
      u8[2] !== 0x4c ||
      u8[3] !== 0x59
    ) {
      return null;
    }
    const dv = new DataView(u8.buffer, u8.byteOffset, u8.byteLength);
    return {
      fromPeer: dv.getUint32(4, true) >>> 0,
      toPeer: dv.getUint32(8, true) >>> 0,
      payload: u8.subarray(12),
    };
  }

  function waitForIceComplete(pc, timeoutMs = 3500) {
    if (pc.iceGatheringState === 'complete') {
      return Promise.resolve();
    }
    return new Promise((resolve) => {
      let done = false;
      const finish = () => {
        if (done) return;
        done = true;
        pc.removeEventListener('icegatheringstatechange', onChange);
        clearTimeout(timer);
        resolve();
      };
      const onChange = () => {
        if (pc.iceGatheringState === 'complete') finish();
      };
      const timer = setTimeout(finish, timeoutMs);
      pc.addEventListener('icegatheringstatechange', onChange);
    });
  }

  function normalizeWsUrl(rawUrl) {
    let url = String(rawUrl || '').trim();
    if (!url) return '';
    if (url.startsWith('http://')) {
      url = 'ws://' + url.slice('http://'.length);
    } else if (url.startsWith('https://')) {
      url = 'wss://' + url.slice('https://'.length);
    } else if (!url.startsWith('ws://') && !url.startsWith('wss://')) {
      url = 'wss://' + url;
    }
    return url;
  }

  const net = {
    localPeerId: genPeerId(),
    rxQueue: [],
    cmdQueue: [],
    peerRtts: new Map(),
    lastStatus: null,
    mode: 'idle',
    roomCode: '',
    hostPeerId: 0,
    isHost: false,
    connectedPeers: new Set(),
    transportDetail: 'Offline',
    lastError: '',

    _bc: null,
    _tabHelloTimer: null,
    _tabJoinSent: false,
    _ws: null,
    _wsPeers: new Set(),
    _peerConns: new Map(),
    _dataChannels: new Map(),
    _pendingP2P: null,
    _pingTimer: null,
    _sawActiveSession: false,
    _statusListeners: new Set(),
    _eventListeners: new Set(),

    onStatus(fn) {
      this._statusListeners.add(fn);
      return () => this._statusListeners.delete(fn);
    },

    onEvent(fn) {
      this._eventListeners.add(fn);
      return () => this._eventListeners.delete(fn);
    },

    _emitEvent(ev) {
      for (const fn of this._eventListeners) {
        try {
          fn(ev);
        } catch {
          // Listener error must not disrupt transport.
        }
      }
    },

    _setError(msg) {
      this.lastError = String(msg || '');
      this._emitEvent({ type: 'error', message: this.lastError });
    },

    _pushCmd(cmd, hostPeer, roomCode, argU32, argBool) {
      const line = `${cmd}|${this.localPeerId >>> 0}|${(hostPeer || 0) >>> 0}|${
        roomCode || ''
      }|${(argU32 || 0) >>> 0}|${argBool ? 1 : 0}`;
      this.cmdQueue.push(line);
    },

    onWasmStatus(jsonString) {
      try {
        this.lastStatus = JSON.parse(jsonString);
      } catch {
        return;
      }
      if (this.lastStatus && this.lastStatus.sessionState >= 1) {
        this._sawActiveSession = true;
      } else if (
        this._sawActiveSession &&
        this.lastStatus &&
        this.lastStatus.sessionState === 0 &&
        this.mode !== 'idle' &&
        this.cmdQueue.length === 0
      ) {
        this._cleanupTransport();
        this._emitEvent({ type: 'state', mode: 'idle', detail: 'Offline' });
      }
      for (const fn of this._statusListeners) {
        try {
          fn(this.lastStatus);
        } catch {
          // Ignore UI listener faults.
        }
      }
    },

    getPeerRtt(peer) {
      return this.peerRtts.get(peer >>> 0) || 0;
    },

    setReady(ready) {
      this._pushCmd('READY', 0, this.roomCode, 0, Boolean(ready));
    },

    selectStage(stageId) {
      this._pushCmd('STAGE', 0, this.roomCode, stageId >>> 0, false);
    },

    selectCircuit(circuitId) {
      this.selectStage(circuitId);
    },

    returnToLobby() {
      this._pushCmd('REMATCH', 0, this.roomCode, 0, false);
    },

    startMatch() {
      this._pushCmd('START', 0, this.roomCode, 0, false);
    },

    leave() {
      this.leaveRoom(true);
    },

    randomRoomCode,

    _startPingLoop() {
      if (this._pingTimer) clearInterval(this._pingTimer);
      this._pingTimer = setInterval(() => {
        if (this.mode === 'idle') return;
        const nowMs = Math.floor(performance.now()) >>> 0;
        const ping = new Uint8Array(5);
        ping[0] = PING_MAGIC;
        new DataView(ping.buffer).setUint32(1, nowMs, true);
        for (const peerId of this.connectedPeers) {
          if (peerId && peerId !== this.localPeerId) {
            this._sendRaw(peerId, ping);
          }
        }
      }, 1500);
    },

    _handleIncomingBytes(fromPeer, payload) {
      const sender = fromPeer >>> 0;
      if (!sender || sender === this.localPeerId) return;
      const bytes = payload instanceof Uint8Array ? payload : new Uint8Array(payload);

      if (bytes.length === 5 && bytes[0] === PING_MAGIC) {
        const pong = new Uint8Array(5);
        pong[0] = PONG_MAGIC;
        pong.set(bytes.subarray(1, 5), 1);
        this._sendRaw(sender, pong);
        return;
      }
      if (bytes.length === 5 && bytes[0] === PONG_MAGIC) {
        const sent = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength).getUint32(
          1,
          true,
        );
        const now = Math.floor(performance.now()) >>> 0;
        const sample = (now - sent) >>> 0;
        if (sample < 10000) {
          const prev = this.peerRtts.get(sender);
          const next = prev === undefined ? sample : Math.round(prev * 0.7 + sample * 0.3);
          this.peerRtts.set(sender, Math.max(0, next));
        }
        return;
      }

      if (this.rxQueue.length >= MAX_RX_QUEUE) {
        this.rxQueue.shift();
      }
      this.rxQueue.push({ fromPeer: sender, bytes: new Uint8Array(bytes) });
    },

    _sendRaw(toPeer, bytes) {
      const target = toPeer >>> 0;
      if (this.mode === 'tab') {
        if (!this._bc) return false;
        const copy = new Uint8Array(bytes);
        this._bc.postMessage({
          kind: 'pkt',
          from: this.localPeerId,
          to: target,
          bytes: copy.buffer,
        });
        return true;
      }

      if (this.mode === 'p2p') {
        const framed = encodeDcFrame(this.localPeerId, target, bytes);
        if (target === BROADCAST_PEER) {
          let sent = false;
          for (const dc of this._dataChannels.values()) {
            if (dc.readyState === 'open') {
              try {
                dc.send(framed);
                sent = true;
              } catch {
                // Ignore closed channel races.
              }
            }
          }
          return sent;
        }
        const direct = this._dataChannels.get(target);
        if (direct && direct.readyState === 'open') {
          try {
            direct.send(framed);
            return true;
          } catch {
            return false;
          }
        }
        // Star relay fallback through host DataChannel for >2 serverless peers.
        if (!this.isHost && this.hostPeerId) {
          const hostDc = this._dataChannels.get(this.hostPeerId);
          if (hostDc && hostDc.readyState === 'open') {
            try {
              hostDc.send(framed);
              return true;
            } catch {
              return false;
            }
          }
        }
        return false;
      }

      if (this.mode === 'ws') {
        if (target === BROADCAST_PEER) {
          let sentAny = false;
          const dcFrame = encodeDcFrame(this.localPeerId, BROADCAST_PEER, bytes);
          const unreached = [];
          for (const peerId of this._wsPeers) {
            if (peerId === this.localPeerId) continue;
            const dc = this._dataChannels.get(peerId);
            if (dc && dc.readyState === 'open') {
              try {
                dc.send(dcFrame);
                sentAny = true;
                continue;
              } catch {
                // Fall back to WS relay below.
              }
            }
            unreached.push(peerId);
          }
          if (unreached.length > 0 && this._ws && this._ws.readyState === WebSocket.OPEN) {
            if (unreached.length === this._wsPeers.size) {
              this._ws.send(encodeWrlyFrame(this.localPeerId, BROADCAST_PEER, bytes));
              return true;
            }
            for (const peerId of unreached) {
              this._ws.send(encodeWrlyFrame(this.localPeerId, peerId, bytes));
              sentAny = true;
            }
          }
          return sentAny;
        }

        const direct = this._dataChannels.get(target);
        if (direct && direct.readyState === 'open') {
          try {
            direct.send(encodeDcFrame(this.localPeerId, target, bytes));
            return true;
          } catch {
            // Fall through to WS relay.
          }
        }
        if (this._ws && this._ws.readyState === WebSocket.OPEN) {
          this._ws.send(encodeWrlyFrame(this.localPeerId, target, bytes));
          return true;
        }
        return false;
      }

      return false;
    },

    sendPacket(toPeer, payload) {
      const bytes = payload instanceof Uint8Array ? payload : new Uint8Array(payload);
      return this._sendRaw(toPeer, bytes);
    },

    _cleanupTransport() {
      if (this._pingTimer) {
        clearInterval(this._pingTimer);
        this._pingTimer = null;
      }
      if (this._tabHelloTimer) {
        clearInterval(this._tabHelloTimer);
        this._tabHelloTimer = null;
      }
      if (this._bc) {
        try {
          this._bc.postMessage({ kind: 'bye', from: this.localPeerId });
          this._bc.close();
        } catch {
          // Ignore close errors.
        }
        this._bc = null;
      }
      if (this._ws) {
        try {
          if (this._ws.readyState === WebSocket.OPEN) {
            this._ws.send(JSON.stringify({ type: 'leave' }));
          }
          this._ws.close();
        } catch {
          // Ignore close errors.
        }
        this._ws = null;
      }
      for (const dc of this._dataChannels.values()) {
        try {
          dc.close();
        } catch {
          // Ignore close errors.
        }
      }
      this._dataChannels.clear();
      for (const pc of this._peerConns.values()) {
        try {
          pc.close();
        } catch {
          // Ignore close errors.
        }
      }
      this._peerConns.clear();
      if (this._pendingP2P && this._pendingP2P.pc) {
        try {
          this._pendingP2P.pc.close();
        } catch {
          // Ignore close errors.
        }
      }
      this._pendingP2P = null;
      this._wsPeers.clear();
      this.connectedPeers.clear();
      this.peerRtts.clear();
      this.rxQueue.length = 0;
      this._tabJoinSent = false;
      this._sawActiveSession = false;
      this.mode = 'idle';
      this.isHost = false;
      this.hostPeerId = 0;
      this.roomCode = '';
      this.transportDetail = 'Offline';
    },

    leaveRoom(sendCmd = true) {
      const wasActive = this.mode !== 'idle';
      this._cleanupTransport();
      if (sendCmd && wasActive) {
        this._pushCmd('LEAVE', 0, '', 0, false);
      }
      this._emitEvent({ type: 'state', mode: 'idle', detail: 'Offline' });
    },

    // -----------------------------------------------------------------------
    // Mode A: BroadcastChannel Multi-Tab Local Room
    // -----------------------------------------------------------------------
    _openTabChannel(roomCode) {
      if (typeof BroadcastChannel === 'undefined') {
        this._setError('BroadcastChannel is not supported in this browser.');
        return false;
      }
      const rawPath =
        typeof window !== 'undefined' && window.location && window.location.pathname
          ? window.location.pathname
          : '';
      const appPrefix =
        rawPath
          .replace(/\/index\.html$/i, '')
          .replace(/^\/+|\/+$/g, '')
          .toLowerCase()
          .replace(/[^a-z0-9]+/g, '-') || 'app';
      const ch = new BroadcastChannel(`wope-${appPrefix}-room-${roomCode}`);
      ch.onmessage = (ev) => {
        const msg = ev.data;
        if (!msg || typeof msg !== 'object') return;
        const from = Number(msg.from) >>> 0;
        if (!from || from === this.localPeerId) return;

        if (msg.kind === 'hello') {
          this.connectedPeers.add(from);
          if (this.isHost) {
            ch.postMessage({
              kind: 'host',
              from: this.localPeerId,
              room: this.roomCode,
            });
          }
          return;
        }
        if (msg.kind === 'host') {
          this.connectedPeers.add(from);
          if (!this.isHost && !this._tabJoinSent) {
            this._tabJoinSent = true;
            this.hostPeerId = from;
            if (this._tabHelloTimer) {
              clearInterval(this._tabHelloTimer);
              this._tabHelloTimer = null;
            }
            this._pushCmd('JOIN', from, this.roomCode, 0, false);
            this.transportDetail = `Multi-Tab connected (${this.roomCode})`;
            this._emitEvent({ type: 'state', mode: 'tab', detail: this.transportDetail });
          }
          return;
        }
        if (msg.kind === 'bye') {
          this.connectedPeers.delete(from);
          this.peerRtts.delete(from);
          return;
        }
        if (msg.kind === 'pkt') {
          const to = Number(msg.to) >>> 0;
          if (to === this.localPeerId || to === BROADCAST_PEER) {
            this.connectedPeers.add(from);
            this._handleIncomingBytes(from, msg.bytes);
          }
        }
      };
      this._bc = ch;
      return true;
    },

    hostTab(rawRoom) {
      const code = sanitizeRoomCode(rawRoom) || randomRoomCode();
      this._cleanupTransport();
      this.mode = 'tab';
      this.roomCode = code;
      this.isHost = true;
      this.hostPeerId = this.localPeerId;
      this.lastError = '';
      if (!this._openTabChannel(code)) {
        this._cleanupTransport();
        return null;
      }
      this.transportDetail = `Multi-Tab host (${code})`;
      this._pushCmd('HOST', 0, code, 0, false);
      this._startPingLoop();
      this._emitEvent({ type: 'state', mode: 'tab', roomCode: code, detail: this.transportDetail });
      return code;
    },

    joinTab(rawRoom) {
      const code = sanitizeRoomCode(rawRoom);
      if (code.length !== 4) {
        this._setError('Enter a 4-character room code.');
        return false;
      }
      this._cleanupTransport();
      this.mode = 'tab';
      this.roomCode = code;
      this.isHost = false;
      this.hostPeerId = 0;
      this.lastError = '';
      if (!this._openTabChannel(code)) {
        this._cleanupTransport();
        return false;
      }
      this.transportDetail = `Searching Multi-Tab room (${code})...`;
      let attempts = 0;
      const sendHello = () => {
        if (!this._bc || this._tabJoinSent) return;
        this._bc.postMessage({ kind: 'hello', from: this.localPeerId });
        attempts++;
        if (attempts >= 40 && this._tabHelloTimer) {
          clearInterval(this._tabHelloTimer);
          this._tabHelloTimer = null;
          if (!this._tabJoinSent) {
            this._setError(`No host tab found for room ${code}.`);
          }
        }
      };
      sendHello();
      this._tabHelloTimer = setInterval(sendHello, 250);
      this._startPingLoop();
      this._emitEvent({ type: 'state', mode: 'tab', roomCode: code, detail: this.transportDetail });
      return true;
    },

    // -----------------------------------------------------------------------
    // Mode B: Serverless WebRTC P2P Invite Codes/Links (GitHub Pages)
    // -----------------------------------------------------------------------
    _wireDataChannel(dc, peerIdRef, onOpenCb) {
      dc.binaryType = 'arraybuffer';
      dc.onopen = () => {
        const peerId = peerIdRef();
        if (peerId) {
          this._dataChannels.set(peerId, dc);
          this.connectedPeers.add(peerId);
        }
        this._emitEvent({ type: 'dc-open', peerId });
        if (onOpenCb) onOpenCb(peerId);
      };
      dc.onclose = () => {
        const peerId = peerIdRef();
        if (peerId && this._dataChannels.get(peerId) === dc) {
          this._dataChannels.delete(peerId);
          this.connectedPeers.delete(peerId);
          this.peerRtts.delete(peerId);
        }
      };
      dc.onmessage = (ev) => {
        const frame = decodeDcFrame(ev.data);
        if (!frame) return;
        if (frame.toPeer === this.localPeerId || frame.toPeer === BROADCAST_PEER) {
          this.connectedPeers.add(frame.fromPeer);
          this._handleIncomingBytes(frame.fromPeer, frame.payload);
        }
        // Star relay forwarding on host for >2 players in serverless P2P mode.
        if (this.mode === 'p2p' && this.isHost && frame.toPeer !== this.localPeerId) {
          const raw = new Uint8Array(ev.data);
          if (frame.toPeer === BROADCAST_PEER) {
            for (const [id, otherDc] of this._dataChannels.entries()) {
              if (id !== frame.fromPeer && otherDc.readyState === 'open') {
                try {
                  otherDc.send(raw);
                } catch {
                  // Ignore send error on closing channel.
                }
              }
            }
          } else {
            const targetDc = this._dataChannels.get(frame.toPeer);
            if (targetDc && targetDc.readyState === 'open') {
              try {
                targetDc.send(raw);
              } catch {
                // Ignore send error on closing channel.
              }
            }
          }
        }
      };
    },

    async createP2PInvite(rawRoom) {
      if (typeof RTCPeerConnection === 'undefined') {
        this._setError('WebRTC is not supported in this browser.');
        return null;
      }
      const code = sanitizeRoomCode(rawRoom) || this.roomCode || randomRoomCode();
      const alreadyHostingSame = this.mode === 'p2p' && this.isHost && this.roomCode === code;
      if (!alreadyHostingSame) {
        this._cleanupTransport();
        this.mode = 'p2p';
        this.roomCode = code;
        this.isHost = true;
        this.hostPeerId = this.localPeerId;
        this.lastError = '';
        this._pushCmd('HOST', 0, code, 0, false);
        this._startPingLoop();
      } else if (this._pendingP2P && this._pendingP2P.pc) {
        try {
          this._pendingP2P.pc.close();
        } catch {
          // Ignore stale pending PC close errors.
        }
      }

      const pc = new RTCPeerConnection({ iceServers: getIceServers() });
      const pending = { pc, dc: null, peerId: 0 };
      this._pendingP2P = pending;
      const dc = pc.createDataChannel('wope-game', { ordered: false, maxRetransmits: 0 });
      pending.dc = dc;
      this._wireDataChannel(dc, () => pending.peerId, (peerId) => {
        this.transportDetail = `WebRTC P2P connected (${this.connectedPeers.size} peer${
          this.connectedPeers.size === 1 ? '' : 's'
        })`;
        this._emitEvent({ type: 'state', mode: 'p2p', peerId, detail: this.transportDetail });
      });

      const offer = await pc.createOffer();
      await pc.setLocalDescription(offer);
      await waitForIceComplete(pc);
      const localSdp = pc.localDescription ? pc.localDescription.sdp : offer.sdp;
      const inviteCode = toBase64Url(
        JSON.stringify({ v: 1, r: code, h: this.localPeerId, s: localSdp }),
      );
      this.transportDetail = `P2P host (${code}) waiting for answer`;
      this._emitEvent({
        type: 'invite-ready',
        roomCode: code,
        inviteCode,
        detail: this.transportDetail,
      });
      return { roomCode: code, inviteCode };
    },

    async applyP2PAnswer(answerCode) {
      if (!this._pendingP2P || !this._pendingP2P.pc) {
        this._setError('Create a P2P invite code first.');
        return false;
      }
      let data;
      try {
        data = JSON.parse(fromBase64Url(answerCode));
      } catch {
        this._setError('Invalid P2P answer code.');
        return false;
      }
      if (!data || !data.s || !data.p) {
        this._setError('Malformed P2P answer payload.');
        return false;
      }
      const peerId = Number(data.p) >>> 0;
      const pending = this._pendingP2P;
      pending.peerId = peerId;
      this._peerConns.set(peerId, pending.pc);
      if (pending.dc && pending.dc.readyState === 'open') {
        this._dataChannels.set(peerId, pending.dc);
        this.connectedPeers.add(peerId);
      }
      this._pendingP2P = null;
      await pending.pc.setRemoteDescription({ type: 'answer', sdp: String(data.s) });
      this.transportDetail = `Connecting WebRTC peer ${peerId}...`;
      this._emitEvent({ type: 'state', mode: 'p2p', detail: this.transportDetail });
      return true;
    },

    async acceptP2PInvite(inviteCode) {
      if (typeof RTCPeerConnection === 'undefined') {
        this._setError('WebRTC is not supported in this browser.');
        return null;
      }
      let data;
      try {
        data = JSON.parse(fromBase64Url(inviteCode));
      } catch {
        this._setError('Invalid P2P invite code.');
        return null;
      }
      const code = sanitizeRoomCode(data && data.r);
      const hostPeer = Number(data && data.h) >>> 0;
      if (code.length !== 4 || !hostPeer || !data.s) {
        this._setError('Malformed P2P invite payload.');
        return null;
      }

      this._cleanupTransport();
      this.mode = 'p2p';
      this.roomCode = code;
      this.isHost = false;
      this.hostPeerId = hostPeer;
      this.lastError = '';
      this._startPingLoop();

      const pc = new RTCPeerConnection({ iceServers: getIceServers() });
      this._peerConns.set(hostPeer, pc);
      let joinSent = false;
      pc.ondatachannel = (ev) => {
        const dc = ev.channel;
        this._wireDataChannel(dc, () => hostPeer, () => {
          if (!joinSent) {
            joinSent = true;
            this._pushCmd('JOIN', hostPeer, code, 0, false);
          }
          this.transportDetail = `WebRTC P2P connected (${code})`;
          this._emitEvent({ type: 'state', mode: 'p2p', detail: this.transportDetail });
        });
      };

      await pc.setRemoteDescription({ type: 'offer', sdp: String(data.s) });
      const answer = await pc.createAnswer();
      await pc.setLocalDescription(answer);
      await waitForIceComplete(pc);
      const answerSdp = pc.localDescription ? pc.localDescription.sdp : answer.sdp;
      const answerCode = toBase64Url(
        JSON.stringify({ v: 1, r: code, p: this.localPeerId, s: answerSdp }),
      );
      this.transportDetail = `Send answer code back to host (${code})`;
      this._emitEvent({
        type: 'answer-ready',
        roomCode: code,
        answerCode,
        detail: this.transportDetail,
      });
      return { roomCode: code, answerCode };
    },

    // -----------------------------------------------------------------------
    // Mode C: WebSocket Signaling + WebRTC Mesh + Binary WRLY Relay Fallback
    // -----------------------------------------------------------------------
    _ensureMeshPc(remotePeer, shouldOffer) {
      const id = remotePeer >>> 0;
      if (!id || id === this.localPeerId) return null;
      const existing = this._peerConns.get(id);
      if (existing) return existing;
      if (typeof RTCPeerConnection === 'undefined') return null;

      const pc = new RTCPeerConnection({ iceServers: getIceServers() });
      this._peerConns.set(id, pc);

      pc.onicecandidate = (ev) => {
        if (ev.candidate && this._ws && this._ws.readyState === WebSocket.OPEN) {
          this._ws.send(
            JSON.stringify({
              type: 'signal',
              to: id,
              data: { candidate: ev.candidate },
            }),
          );
        }
      };

      const onDcOpen = () => {
        this.transportDetail = `WS+WebRTC mesh (${this.roomCode}, ${this._dataChannels.size} P2P)`;
        this._emitEvent({ type: 'state', mode: 'ws', detail: this.transportDetail });
      };

      pc.ondatachannel = (ev) => {
        this._wireDataChannel(ev.channel, () => id, onDcOpen);
      };

      if (shouldOffer) {
        const dc = pc.createDataChannel('wope-game', { ordered: false, maxRetransmits: 0 });
        this._wireDataChannel(dc, () => id, onDcOpen);
        pc.createOffer()
          .then((offer) => pc.setLocalDescription(offer))
          .then(() => {
            if (this._ws && this._ws.readyState === WebSocket.OPEN && pc.localDescription) {
              this._ws.send(
                JSON.stringify({
                  type: 'signal',
                  to: id,
                  data: { sdp: pc.localDescription },
                }),
              );
            }
          })
          .catch(() => {
            // WS binary WRLY relay remains active as seamless fallback.
          });
      }

      return pc;
    },

    connectWsRoom(serverUrl, rawRoom, role) {
      const wsUrl = normalizeWsUrl(serverUrl);
      const code = sanitizeRoomCode(rawRoom) || (role === 'host' ? randomRoomCode() : '');
      if (!wsUrl) {
        this._setError('Enter a signaling server WebSocket URL (wss://...).');
        return false;
      }
      if (code.length !== 4) {
        this._setError('Enter a 4-character room code.');
        return false;
      }

      this._cleanupTransport();
      this.mode = 'ws';
      this.roomCode = code;
      this.lastError = '';
      this.transportDetail = `Connecting to ${wsUrl}...`;
      this._startPingLoop();

      let ws;
      try {
        ws = new WebSocket(wsUrl);
      } catch (err) {
        this._setError(`Invalid WebSocket URL: ${err && err.message ? err.message : wsUrl}`);
        this._cleanupTransport();
        return false;
      }
      ws.binaryType = 'arraybuffer';
      this._ws = ws;

      let joinCmdSent = false;
      ws.onopen = () => {
        this.transportDetail = `Connected to server, joining ${code}...`;
        ws.send(JSON.stringify({ type: 'join', room: code, peerId: this.localPeerId }));
      };

      ws.onmessage = async (ev) => {
        if (ev.data instanceof ArrayBuffer) {
          const wrly = decodeWrlyFrame(ev.data);
          if (wrly && (wrly.toPeer === this.localPeerId || wrly.toPeer === BROADCAST_PEER)) {
            this.connectedPeers.add(wrly.fromPeer);
            this._handleIncomingBytes(wrly.fromPeer, wrly.payload);
          }
          return;
        }
        let msg;
        try {
          msg = JSON.parse(String(ev.data));
        } catch {
          return;
        }
        if (!msg || typeof msg.type !== 'string') return;

        if (msg.type === 'error') {
          this._setError(`Server error: ${msg.reason || 'unknown'}`);
          return;
        }

        if (msg.type === 'joined') {
          this.hostPeerId = Number(msg.hostPeerId) >>> 0;
          this.isHost = this.hostPeerId === this.localPeerId;
          const peers = Array.isArray(msg.peers) ? msg.peers : [];
          for (const rawId of peers) {
            const p = Number(rawId) >>> 0;
            if (p && p !== this.localPeerId) {
              this._wsPeers.add(p);
              this.connectedPeers.add(p);
              this._ensureMeshPc(p, this.localPeerId < p);
            }
          }
          if (!joinCmdSent) {
            joinCmdSent = true;
            if (this.isHost || role === 'host') {
              this.isHost = true;
              this.hostPeerId = this.localPeerId;
              this._pushCmd('HOST', 0, code, 0, false);
            } else {
              this._pushCmd('JOIN', this.hostPeerId, code, 0, false);
            }
          }
          this.transportDetail = `Room ${code} (${this._wsPeers.size + 1} online, WS relay ready)`;
          this._emitEvent({ type: 'state', mode: 'ws', roomCode: code, detail: this.transportDetail });
          return;
        }

        if (msg.type === 'peer-joined') {
          const p = Number(msg.peerId) >>> 0;
          if (msg.hostPeerId) {
            this.hostPeerId = Number(msg.hostPeerId) >>> 0;
            this.isHost = this.hostPeerId === this.localPeerId;
          }
          if (p && p !== this.localPeerId) {
            this._wsPeers.add(p);
            this.connectedPeers.add(p);
            this._ensureMeshPc(p, this.localPeerId < p);
          }
          this.transportDetail = `Room ${code} (${this._wsPeers.size + 1} online)`;
          this._emitEvent({ type: 'state', mode: 'ws', detail: this.transportDetail });
          return;
        }

        if (msg.type === 'peer-left') {
          const p = Number(msg.peerId) >>> 0;
          if (msg.hostPeerId) {
            this.hostPeerId = Number(msg.hostPeerId) >>> 0;
            this.isHost = this.hostPeerId === this.localPeerId;
          }
          this._wsPeers.delete(p);
          this.connectedPeers.delete(p);
          this.peerRtts.delete(p);
          const dc = this._dataChannels.get(p);
          if (dc) {
            try {
              dc.close();
            } catch {
              // Ignore.
            }
            this._dataChannels.delete(p);
          }
          const pc = this._peerConns.get(p);
          if (pc) {
            try {
              pc.close();
            } catch {
              // Ignore.
            }
            this._peerConns.delete(p);
          }
          this.transportDetail = `Room ${code} (${this._wsPeers.size + 1} online)`;
          this._emitEvent({ type: 'state', mode: 'ws', detail: this.transportDetail });
          return;
        }

        if (msg.type === 'signal') {
          const from = Number(msg.from) >>> 0;
          const data = msg.data || {};
          if (!from || from === this.localPeerId) return;
          const pc = this._ensureMeshPc(from, false);
          if (!pc) return;
          try {
            if (data.sdp) {
              await pc.setRemoteDescription(data.sdp);
              if (data.sdp.type === 'offer') {
                const answer = await pc.createAnswer();
                await pc.setLocalDescription(answer);
                if (this._ws && this._ws.readyState === WebSocket.OPEN && pc.localDescription) {
                  this._ws.send(
                    JSON.stringify({
                      type: 'signal',
                      to: from,
                      data: { sdp: pc.localDescription },
                    }),
                  );
                }
              }
            } else if (data.candidate) {
              await pc.addIceCandidate(data.candidate);
            }
          } catch {
            // Keep WS binary relay fallback running on WebRTC negotiation failure.
          }
        }
      };

      ws.onerror = () => {
        this._setError('WebSocket connection failed.');
      };

      ws.onclose = () => {
        if (this._ws === ws) {
          this.transportDetail = 'Signaling socket closed';
          this._emitEvent({ type: 'state', mode: this.mode, detail: this.transportDetail });
        }
      };

      this._emitEvent({ type: 'state', mode: 'ws', roomCode: code, detail: this.transportDetail });
      return true;
    },
  };

  window.WopeNet = net;
})();
