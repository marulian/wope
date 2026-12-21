/**
 * Shared floating Online Rollback Multiplayer drawer for WOPE web builds.
 * Pairs with window.WopeNet (web/net-transport.js) and wope::net::OnlineController.
 */
(function () {
  'use strict';

  function escapeHtml(text) {
    return String(text || '')
      .replace(/&/g, '&amp;')
      .replace(/</g, '&lt;')
      .replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;');
  }

  function init(opts) {
    const net = window.WopeNet;
    if (!net) return;
    if (document.getElementById('mp-drawer')) return;

    const cfg = Object.assign(
      {
        canvas: document.getElementById('canvas'),
        title: 'ROLLBACK MULTIPLAYER',
        toggleLabel: 'Online MP',
        stageLabel: 'Stage',
        stages: [{ id: 0, label: 'Stage 1' }],
        maxPlayers: 4,
        emptySlotLabel: 'AI BOT',
      },
      opts || {},
    );

    const canvasEl = cfg.canvas;
    const stageOptionsHtml = cfg.stages
      .map((s) => `<option value="${s.id >>> 0}">${escapeHtml(s.label)}</option>`)
      .join('');

    const toggleBtn = document.createElement('button');
    toggleBtn.id = 'mp-toggle';
    toggleBtn.type = 'button';
    toggleBtn.setAttribute('aria-expanded', 'false');
    toggleBtn.setAttribute('aria-controls', 'mp-drawer');
    toggleBtn.innerHTML = `<span id="mp-dot"></span><span id="mp-toggle-label">${escapeHtml(
      cfg.toggleLabel,
    )}</span>`;

    const drawer = document.createElement('aside');
    drawer.id = 'mp-drawer';
    drawer.setAttribute('aria-label', cfg.title);
    drawer.innerHTML = `
      <div class="mp-header">
        <span class="mp-title">${escapeHtml(cfg.title)}</span>
        <button id="mp-close" class="mp-close" type="button" aria-label="Close">&times;</button>
      </div>

      <div class="mp-tabs">
        <button id="mp-tab-btn-p2p" class="mp-tab-btn active" type="button">P2P Invite</button>
        <button id="mp-tab-btn-ws" class="mp-tab-btn" type="button">Room Server</button>
        <button id="mp-tab-btn-tab" class="mp-tab-btn" type="button">Multi-Tab</button>
      </div>

      <div id="mp-detail">Offline &middot; Single Player</div>
      <div id="mp-error"></div>

      <section id="mp-pane-p2p" class="mp-pane active">
        <div class="mp-label">Host (serverless WebRTC P2P)</div>
        <div class="mp-row">
          <input id="mp-p2p-room" maxlength="4" placeholder="ROOM" aria-label="P2P Room Code">
          <button id="mp-p2p-create" class="mp-btn primary" type="button">Create Invite</button>
        </div>
        <textarea id="mp-p2p-invite-out" readonly placeholder="Invite code appears here..."></textarea>
        <div class="mp-row">
          <button id="mp-p2p-copy-link" class="mp-btn" type="button">Copy Invite Link</button>
        </div>
        <div class="mp-label">Host: paste guest answer</div>
        <textarea id="mp-p2p-answer-in" placeholder="Paste guest answer code here..."></textarea>
        <button id="mp-p2p-apply" class="mp-btn" type="button">Apply Answer</button>

        <div class="mp-label" style="margin-top:4px;">Guest: paste invite code</div>
        <textarea id="mp-p2p-invite-in" placeholder="Paste host invite code here..."></textarea>
        <div class="mp-row">
          <button id="mp-p2p-accept" class="mp-btn primary" type="button">Accept Invite</button>
          <button id="mp-p2p-copy-answer" class="mp-btn" type="button">Copy Answer</button>
        </div>
        <textarea id="mp-p2p-answer-out" readonly placeholder="Send this answer code back to host..."></textarea>
      </section>

      <section id="mp-pane-ws" class="mp-pane">
        <div class="mp-label">Signaling Server (ws:// or wss://)</div>
        <input id="mp-ws-url" placeholder="wss://your-signaling-server.example.com" aria-label="Signaling URL">
        <div class="mp-label">Room Code (4 chars)</div>
        <div class="mp-row">
          <input id="mp-ws-room" maxlength="4" placeholder="ABCD" aria-label="Server Room Code">
          <button id="mp-ws-copy" class="mp-btn" type="button">Copy Link</button>
        </div>
        <div class="mp-row">
          <button id="mp-ws-host" class="mp-btn primary" type="button">Host Room</button>
          <button id="mp-ws-join" class="mp-btn" type="button">Join Room</button>
        </div>
      </section>

      <section id="mp-pane-tab" class="mp-pane">
        <div class="mp-label">Local Multi-Tab Room (same browser)</div>
        <div class="mp-row">
          <input id="mp-tab-room" maxlength="4" placeholder="TEST" aria-label="Multi-Tab Room Code">
          <button id="mp-tab-open-p2" class="mp-btn" type="button">Open P2 Tab</button>
        </div>
        <div class="mp-row">
          <button id="mp-tab-host" class="mp-btn primary" type="button">Host Tab</button>
          <button id="mp-tab-join" class="mp-btn" type="button">Join Tab</button>
        </div>
      </section>

      <section id="mp-lobby">
        <div class="mp-row">
          <span class="mp-label" style="white-space:nowrap;">${escapeHtml(cfg.stageLabel)}</span>
          <select id="mp-circuit" disabled>${stageOptionsHtml}</select>
        </div>
        <div id="mp-roster"></div>
        <div class="mp-row">
          <button id="mp-ready-btn" class="mp-btn" type="button" disabled>Ready</button>
          <button id="mp-start-btn" class="mp-btn primary" type="button" disabled>Start</button>
          <button id="mp-rematch-btn" class="mp-btn" type="button" style="display:none;" disabled>Rematch</button>
          <button id="mp-leave-btn" class="mp-btn" type="button" disabled>Leave</button>
        </div>
        <div id="mp-telemetry">RTT --ms &middot; Tick 0 &middot; RB 0 &middot; Desync 0</div>
      </section>
    `;

    document.body.appendChild(toggleBtn);
    document.body.appendChild(drawer);

    const toggleDot = document.getElementById('mp-dot');
    const toggleLabel = document.getElementById('mp-toggle-label');
    const closeBtn = document.getElementById('mp-close');
    const detailEl = document.getElementById('mp-detail');
    const errorEl = document.getElementById('mp-error');
    const stageSel = document.getElementById('mp-circuit');
    const rosterEl = document.getElementById('mp-roster');
    const readyBtn = document.getElementById('mp-ready-btn');
    const startBtn = document.getElementById('mp-start-btn');
    const rematchBtn = document.getElementById('mp-rematch-btn');
    const leaveBtn = document.getElementById('mp-leave-btn');
    const telemetryEl = document.getElementById('mp-telemetry');

    const defaultRoom = net.randomRoomCode();
    const p2pRoomIn = document.getElementById('mp-p2p-room');
    const p2pInviteOut = document.getElementById('mp-p2p-invite-out');
    const p2pAnswerIn = document.getElementById('mp-p2p-answer-in');
    const p2pInviteIn = document.getElementById('mp-p2p-invite-in');
    const p2pAnswerOut = document.getElementById('mp-p2p-answer-out');
    const wsUrlIn = document.getElementById('mp-ws-url');
    const wsRoomIn = document.getElementById('mp-ws-room');
    const tabRoomIn = document.getElementById('mp-tab-room');
    p2pRoomIn.value = defaultRoom;
    wsRoomIn.value = defaultRoom;
    tabRoomIn.value = 'TEST';

    function setOpen(open) {
      drawer.classList.toggle('open', open);
      toggleBtn.setAttribute('aria-expanded', open ? 'true' : 'false');
      if (!open && canvasEl) canvasEl.focus();
    }

    function selectTab(name) {
      ['p2p', 'ws', 'tab'].forEach((t) => {
        document.getElementById(`mp-tab-btn-${t}`).classList.toggle('active', t === name);
        document.getElementById(`mp-pane-${t}`).classList.toggle('active', t === name);
      });
    }

    function showError(msg) {
      if (!msg) {
        errorEl.textContent = '';
        errorEl.classList.remove('visible');
      } else {
        errorEl.textContent = msg;
        errorEl.classList.add('visible');
      }
    }

    function copyText(text, btn) {
      if (!text) return;
      const orig = btn.textContent;
      if (navigator.clipboard && navigator.clipboard.writeText) {
        navigator.clipboard
          .writeText(text)
          .then(() => {
            btn.textContent = 'Copied!';
            setTimeout(() => {
              btn.textContent = orig;
            }, 1200);
          })
          .catch(() => {});
      }
    }

    toggleBtn.addEventListener('click', () => setOpen(!drawer.classList.contains('open')));
    closeBtn.addEventListener('click', () => setOpen(false));

    document.getElementById('mp-tab-btn-p2p').addEventListener('click', () => selectTab('p2p'));
    document.getElementById('mp-tab-btn-ws').addEventListener('click', () => selectTab('ws'));
    document.getElementById('mp-tab-btn-tab').addEventListener('click', () => selectTab('tab'));

    document.getElementById('mp-p2p-create').addEventListener('click', async () => {
      showError('');
      try {
        const res = await net.createP2PInvite(p2pRoomIn.value);
        if (res) {
          p2pRoomIn.value = res.roomCode;
          p2pInviteOut.value = res.inviteCode;
        }
      } catch (err) {
        showError(err && err.message ? err.message : 'Failed to create invite.');
      }
    });

    document.getElementById('mp-p2p-copy-link').addEventListener('click', function () {
      const code = p2pInviteOut.value.trim();
      if (!code) return;
      const url = `${window.location.origin}${window.location.pathname}#invite=${encodeURIComponent(code)}`;
      copyText(url, this);
    });

    document.getElementById('mp-p2p-apply').addEventListener('click', async () => {
      showError('');
      try {
        await net.applyP2PAnswer(p2pAnswerIn.value.trim());
      } catch (err) {
        showError(err && err.message ? err.message : 'Failed to apply answer.');
      }
    });

    document.getElementById('mp-p2p-accept').addEventListener('click', async () => {
      showError('');
      try {
        const res = await net.acceptP2PInvite(p2pInviteIn.value.trim());
        if (res) {
          p2pAnswerOut.value = res.answerCode;
        }
      } catch (err) {
        showError(err && err.message ? err.message : 'Failed to accept invite.');
      }
    });

    document.getElementById('mp-p2p-copy-answer').addEventListener('click', function () {
      copyText(p2pAnswerOut.value.trim(), this);
    });

    document.getElementById('mp-ws-host').addEventListener('click', () => {
      showError('');
      net.connectWsRoom(wsUrlIn.value, wsRoomIn.value, 'host');
    });

    document.getElementById('mp-ws-join').addEventListener('click', () => {
      showError('');
      net.connectWsRoom(wsUrlIn.value, wsRoomIn.value, 'join');
    });

    document.getElementById('mp-ws-copy').addEventListener('click', function () {
      const room = wsRoomIn.value.trim().toUpperCase();
      const sig = wsUrlIn.value.trim();
      if (!room || !sig) return;
      const url = `${window.location.origin}${window.location.pathname}?room=${encodeURIComponent(
        room,
      )}&signal=${encodeURIComponent(sig)}`;
      copyText(url, this);
    });

    document.getElementById('mp-tab-host').addEventListener('click', () => {
      showError('');
      const code = net.hostTab(tabRoomIn.value);
      if (code) tabRoomIn.value = code;
    });

    document.getElementById('mp-tab-join').addEventListener('click', () => {
      showError('');
      net.joinTab(tabRoomIn.value);
    });

    document.getElementById('mp-tab-open-p2').addEventListener('click', () => {
      const code = (tabRoomIn.value || 'TEST').trim().toUpperCase().slice(0, 4);
      tabRoomIn.value = code;
      const url = `${window.location.origin}${window.location.pathname}?mode=tab&room=${encodeURIComponent(
        code,
      )}&autojoin=1`;
      window.open(url, '_blank', 'noopener');
    });

    stageSel.addEventListener('change', () => {
      const nextId = Number(stageSel.value) || 0;
      if (typeof net.selectStage === 'function') {
        net.selectStage(nextId);
      } else {
        net.selectCircuit(nextId);
      }
    });

    let localReady = false;
    readyBtn.addEventListener('click', () => {
      localReady = !localReady;
      net.setReady(localReady);
    });

    startBtn.addEventListener('click', () => {
      net.startMatch();
      if (canvasEl) canvasEl.focus();
    });

    rematchBtn.addEventListener('click', () => {
      if (typeof net.returnToLobby === 'function') {
        net.returnToLobby();
      }
    });

    leaveBtn.addEventListener('click', () => {
      showError('');
      localReady = false;
      net.leave();
    });

    net.onEvent((ev) => {
      if (ev.type === 'error') {
        showError(ev.message);
      } else if (ev.detail) {
        detailEl.textContent = ev.detail;
      }
    });

    net.onStatus((st) => {
      const active = st.sessionState >= 1 && st.sessionState <= 4;
      const inGame = st.sessionState === 4;
      const isLobby = st.sessionState === 3;
      const dcMask = st.disconnectedMask || 0;

      toggleDot.classList.toggle('live', inGame || isLobby);
      toggleDot.classList.toggle('busy', st.sessionState === 1 || st.sessionState === 2);
      toggleLabel.textContent = active && st.roomCode ? `MP: ${st.roomCode}` : cfg.toggleLabel;

      stageSel.disabled = !(isLobby && st.isHost);
      const syncedStage = st.stageId !== undefined ? st.stageId : st.circuitId || 0;
      if (document.activeElement !== stageSel) {
        stageSel.value = String(syncedStage);
      }

      readyBtn.disabled = !isLobby;
      startBtn.style.display = inGame && st.isHost ? 'none' : '';
      startBtn.disabled = !(isLobby && st.isHost && st.occupiedCount >= 1);
      rematchBtn.style.display = inGame && st.isHost ? '' : 'none';
      rematchBtn.disabled = !(inGame && st.isHost);
      leaveBtn.disabled = !(active || net.mode !== 'idle');

      const myMember = (st.members || [])[st.localSlot || 0];
      if (myMember && myMember.occupied) {
        localReady = Boolean(myMember.ready);
      } else {
        localReady = false;
      }
      readyBtn.textContent = localReady ? 'Unready' : 'Ready';
      readyBtn.classList.toggle('ready', localReady);

      let html = '';
      const members = Array.isArray(st.members) ? st.members : [];
      const maxSlots = Math.max(1, cfg.maxPlayers || 4);
      for (let i = 0; i < maxSlots; i++) {
        const m = members[i] || { occupied: false, ready: false, isHost: false };
        const isYou = active && m.occupied && i === st.localSlot;
        const isDc = inGame && m.occupied && (dcMask & (1 << i)) !== 0;
        const cls = isYou ? 'mp-slot you' : 'mp-slot';
        let name = m.occupied ? (isYou ? 'YOU' : 'PLAYER') : cfg.emptySlotLabel;
        if (m.isHost) name += ' (HOST)';
        let badge;
        if (isDc) {
          badge = '<span class="mp-badge-dc">AI / DC</span>';
        } else if (m.occupied) {
          badge = m.ready
            ? '<span class="mp-badge-ready">READY</span>'
            : '<span class="mp-badge-wait">WAIT</span>';
        } else {
          badge = '<span class="mp-badge-open">OPEN</span>';
        }
        html += `<div class="${cls}"><span>P${i + 1} ${escapeHtml(name)}</span>${badge}</div>`;
      }
      rosterEl.innerHTML = html;

      const rttText = active && st.occupiedCount > 1 ? `${st.rttMs}ms` : '--ms';
      telemetryEl.textContent = `RTT ${rttText} · Tick ${st.currentTick || 0} · RB ${
        st.rollbackCount || 0
      } · Desync ${st.desyncCount || 0}`;
    });

    const hash = window.location.hash || '';
    const params = new URLSearchParams(window.location.search || '');
    if (hash.indexOf('#invite=') === 0) {
      p2pInviteIn.value = decodeURIComponent(hash.slice('#invite='.length));
      selectTab('p2p');
      setOpen(true);
    } else if (params.get('mode') === 'tab') {
      const tRoom = (params.get('room') || 'TEST').toUpperCase().slice(0, 4);
      tabRoomIn.value = tRoom;
      selectTab('tab');
      setOpen(true);
      if (params.get('autojoin') === '1') {
        net.joinTab(tRoom);
      }
    } else if (params.get('room') && params.get('signal')) {
      const sRoom = params.get('room').toUpperCase().slice(0, 4);
      const sUrl = params.get('signal');
      wsRoomIn.value = sRoom;
      wsUrlIn.value = sUrl;
      selectTab('ws');
      setOpen(true);
      if (params.get('autojoin') === '1') {
        net.connectWsRoom(sUrl, sRoom, 'join');
      }
    }
  }

  window.WopeMpDrawer = { init };
})();
