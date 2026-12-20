(function () {
  'use strict';

  var MIN_HOLD_MS = 50;

  var KEY_SPECS = {
    ArrowUp: { key: 'ArrowUp', code: 'ArrowUp', keyCode: 38 },
    ArrowDown: { key: 'ArrowDown', code: 'ArrowDown', keyCode: 40 },
    ArrowLeft: { key: 'ArrowLeft', code: 'ArrowLeft', keyCode: 37 },
    ArrowRight: { key: 'ArrowRight', code: 'ArrowRight', keyCode: 39 },
    Space: { key: ' ', code: 'Space', keyCode: 32 },
    Enter: { key: 'Enter', code: 'Enter', keyCode: 13 },
    KeyP: { key: 'p', code: 'KeyP', keyCode: 80 },
    KeyR: { key: 'r', code: 'KeyR', keyCode: 82 },
    KeyB: { key: 'b', code: 'KeyB', keyCode: 66 },
    Equal: { key: '=', code: 'Equal', keyCode: 187 },
    Minus: { key: '-', code: 'Minus', keyCode: 189 },
    Digit0: { key: '0', code: 'Digit0', keyCode: 48 },
    KeyC: { key: 'c', code: 'KeyC', keyCode: 67 },
    KeyE: { key: 'e', code: 'KeyE', keyCode: 69 },
    KeyQ: { key: 'q', code: 'KeyQ', keyCode: 81 },
    KeyM: { key: 'm', code: 'KeyM', keyCode: 77 },
    Tab: { key: 'Tab', code: 'Tab', keyCode: 9 },
    KeyZ: { key: 'z', code: 'KeyZ', keyCode: 90 },
    KeyX: { key: 'x', code: 'KeyX', keyCode: 88 },
    ShiftLeft: { key: 'Shift', code: 'ShiftLeft', keyCode: 16 }
  };

  function getQueryOverride() {
    try {
      var params = new URLSearchParams(window.location.search);
      var raw = params.get('touch');
      if (raw === null) {
        raw = params.get('mobile');
      }
      if (raw === '1' || raw === 'true') {
        return true;
      }
      if (raw === '0' || raw === 'false') {
        return false;
      }
    } catch (_) {
      // Ignore invalid URL search strings.
    }
    return null;
  }

  function detectMobileDevice() {
    var override = getQueryOverride();
    if (override !== null) {
      return override;
    }

    if (navigator.userAgentData && navigator.userAgentData.mobile === true) {
      return true;
    }

    if (window.matchMedia) {
      var coarse = window.matchMedia('(pointer: coarse)').matches;
      var noHover = window.matchMedia('(hover: none)').matches;
      if (coarse && noHover) {
        return true;
      }
    }

    var ua = navigator.userAgent || '';
    if (/Android|webOS|iPhone|iPad|iPod|BlackBerry|IEMobile|Opera Mini|Mobile/i.test(ua)) {
      return true;
    }

    var hasTouch = 'ontouchstart' in window || (navigator.maxTouchPoints && navigator.maxTouchPoints > 0);
    if (hasTouch && Math.min(window.innerWidth, window.innerHeight) <= 900) {
      return true;
    }

    return false;
  }

  function dispatchKeyEvent(target, type, code) {
    var spec = KEY_SPECS[code];
    if (!spec) {
      return;
    }

    var ev = new KeyboardEvent(type, {
      key: spec.key,
      code: spec.code,
      keyCode: spec.keyCode,
      which: spec.keyCode,
      location: 0,
      repeat: false,
      bubbles: true,
      cancelable: true
    });

    try {
      Object.defineProperty(ev, 'keyCode', { value: spec.keyCode });
    } catch (_) {}
    try {
      Object.defineProperty(ev, 'which', { value: spec.keyCode });
    } catch (_) {}

    (target || window).dispatchEvent(ev);
  }

  function triggerHaptic() {
    try {
      if (navigator.vibrate) {
        navigator.vibrate(10);
      }
    } catch (_) {}
  }

  function createKeyController(canvas) {
    var target = canvas || window;
    var activeSources = new Map();
    var pressedAt = new Map();
    var releaseTimers = new Map();

    function pressKey(code, sourceId) {
      if (!KEY_SPECS[code]) {
        return;
      }
      var timer = releaseTimers.get(code);
      if (timer !== undefined) {
        window.clearTimeout(timer);
        releaseTimers.delete(code);
      }

      var sources = activeSources.get(code);
      if (!sources) {
        sources = new Set();
        activeSources.set(code, sources);
      }
      var wasDown = sources.size > 0;
      sources.add(sourceId);

      if (!wasDown) {
        pressedAt.set(code, Date.now());
        dispatchKeyEvent(target, 'keydown', code);
      }
    }

    function releaseKey(code, sourceId) {
      var sources = activeSources.get(code);
      if (!sources || !sources.has(sourceId)) {
        return;
      }
      sources.delete(sourceId);

      if (sources.size > 0) {
        return;
      }

      var started = pressedAt.get(code) || 0;
      var elapsed = Date.now() - started;
      var remaining = MIN_HOLD_MS - elapsed;

      if (remaining > 0) {
        if (releaseTimers.has(code)) {
          window.clearTimeout(releaseTimers.get(code));
        }
        releaseTimers.set(code, window.setTimeout(function () {
          releaseTimers.delete(code);
          var current = activeSources.get(code);
          if (!current || current.size === 0) {
            pressedAt.delete(code);
            dispatchKeyEvent(target, 'keyup', code);
          }
        }, remaining));
      } else {
        pressedAt.delete(code);
        dispatchKeyEvent(target, 'keyup', code);
      }
    }

    function releaseAll() {
      releaseTimers.forEach(function (timer) {
        window.clearTimeout(timer);
      });
      releaseTimers.clear();

      activeSources.forEach(function (sources, code) {
        if (sources.size > 0) {
          sources.clear();
          pressedAt.delete(code);
          dispatchKeyEvent(target, 'keyup', code);
        }
      });
    }

    window.addEventListener('blur', releaseAll);
    document.addEventListener('visibilitychange', function () {
      if (document.hidden) {
        releaseAll();
      }
    });

    return {
      pressKey: pressKey,
      releaseKey: releaseKey,
      releaseAll: releaseAll
    };
  }

  function bindMomentaryButton(el, code, sourcePrefix, keys, onVisualChange) {
    var activePointers = new Set();

    function updateVisual() {
      var active = activePointers.size > 0;
      el.classList.toggle('active', active);
      if (onVisualChange) {
        onVisualChange(active);
      }
    }

    el.addEventListener('pointerdown', function (e) {
      e.preventDefault();
      if (el.setPointerCapture) {
        try {
          el.setPointerCapture(e.pointerId);
        } catch (_) {}
      }
      var sourceId = sourcePrefix + ':' + e.pointerId;
      if (!activePointers.has(e.pointerId)) {
        activePointers.add(e.pointerId);
        keys.pressKey(code, sourceId);
        triggerHaptic();
        updateVisual();
      }
    });

    function endPointer(e) {
      if (!activePointers.has(e.pointerId)) {
        return;
      }
      activePointers.delete(e.pointerId);
      keys.releaseKey(code, sourcePrefix + ':' + e.pointerId);
      updateVisual();
    }

    el.addEventListener('pointerup', endPointer);
    el.addEventListener('pointercancel', endPointer);
    el.addEventListener('lostpointercapture', endPointer);
    el.addEventListener('contextmenu', function (e) {
      e.preventDefault();
    });
  }

  function buildTopbar(config, keys) {
    var bar = document.createElement('div');
    bar.id = 'mobile-topbar';

    var back = document.createElement('a');
    back.className = 'wope-back-link';
    back.href = config.backHref || '../';
    back.textContent = '\u2190 Games';
    bar.appendChild(back);

    if (Array.isArray(config.utilityButtons) && config.utilityButtons.length > 0) {
      var utilRow = document.createElement('div');
      utilRow.className = 'wope-utility-row';

      config.utilityButtons.forEach(function (spec, index) {
        var btn = document.createElement('button');
        btn.type = 'button';
        btn.className = 'wope-util-btn';
        btn.textContent = spec.label;
        if (spec.title) {
          btn.title = spec.title;
          btn.setAttribute('aria-label', spec.title);
        }
        btn.setAttribute('data-code', spec.code);
        bindMomentaryButton(btn, spec.code, 'util-' + index, keys);
        utilRow.appendChild(btn);
      });

      bar.appendChild(utilRow);
    }

    return bar;
  }

  function buildDpad(mode, keys) {
    var dpad = document.createElement('div');
    dpad.className = 'wope-dpad';
    dpad.setAttribute('role', 'group');
    dpad.setAttribute('aria-label', 'Directional pad');

    var arms = {};
    var armDefs = [
      { dir: 'up', glyph: '\u25B2', code: 'ArrowUp' },
      { dir: 'down', glyph: '\u25BC', code: 'ArrowDown' },
      { dir: 'left', glyph: '\u25C0', code: 'ArrowLeft' },
      { dir: 'right', glyph: '\u25B6', code: 'ArrowRight' }
    ];

    armDefs.forEach(function (def) {
      var arm = document.createElement('div');
      arm.className = 'wope-dpad-arm';
      arm.setAttribute('data-dir', def.dir);
      arm.textContent = def.glyph;
      dpad.appendChild(arm);
      arms[def.code] = arm;
    });

    var hub = document.createElement('div');
    hub.className = 'wope-dpad-hub';
    dpad.appendChild(hub);

    var pointerDirs = new Map();
    var activeDirCounts = {
      ArrowUp: 0,
      ArrowDown: 0,
      ArrowLeft: 0,
      ArrowRight: 0
    };

    function refreshArmVisuals() {
      Object.keys(arms).forEach(function (code) {
        arms[code].classList.toggle('active', activeDirCounts[code] > 0);
      });
    }

    function computeDirs(clientX, clientY) {
      var rect = dpad.getBoundingClientRect();
      var cx = rect.left + rect.width * 0.5;
      var cy = rect.top + rect.height * 0.5;
      var radius = Math.min(rect.width, rect.height) * 0.5;
      var dx = clientX - cx;
      var dy = clientY - cy;
      var dist = Math.hypot(dx, dy);
      var dirs = [];

      if (radius <= 0 || dist < radius * 0.18) {
        return dirs;
      }

      if (mode === '4way') {
        if (Math.abs(dx) > Math.abs(dy)) {
          dirs.push(dx < 0 ? 'ArrowLeft' : 'ArrowRight');
        } else {
          dirs.push(dy < 0 ? 'ArrowUp' : 'ArrowDown');
        }
      } else {
        if (Math.abs(dx) > dist * 0.35) {
          dirs.push(dx < 0 ? 'ArrowLeft' : 'ArrowRight');
        }
        if (Math.abs(dy) > dist * 0.35) {
          dirs.push(dy < 0 ? 'ArrowUp' : 'ArrowDown');
        }
      }

      return dirs;
    }

    function applyPointerDirs(pointerId, nextDirs) {
      var prevDirs = pointerDirs.get(pointerId) || [];
      var sourceId = 'dpad:' + pointerId;
      var changed = false;

      prevDirs.forEach(function (code) {
        if (nextDirs.indexOf(code) === -1) {
          keys.releaseKey(code, sourceId);
          activeDirCounts[code] = Math.max(0, activeDirCounts[code] - 1);
          changed = true;
        }
      });

      nextDirs.forEach(function (code) {
        if (prevDirs.indexOf(code) === -1) {
          keys.pressKey(code, sourceId);
          activeDirCounts[code] += 1;
          changed = true;
        }
      });

      if (nextDirs.length > 0) {
        pointerDirs.set(pointerId, nextDirs);
      } else {
        pointerDirs.delete(pointerId);
      }

      if (changed) {
        refreshArmVisuals();
      }
      return changed;
    }

    dpad.addEventListener('pointerdown', function (e) {
      e.preventDefault();
      if (dpad.setPointerCapture) {
        try {
          dpad.setPointerCapture(e.pointerId);
        } catch (_) {}
      }
      var dirs = computeDirs(e.clientX, e.clientY);
      if (applyPointerDirs(e.pointerId, dirs) && dirs.length > 0) {
        triggerHaptic();
      }
    });

    dpad.addEventListener('pointermove', function (e) {
      if (!pointerDirs.has(e.pointerId)) {
        return;
      }
      e.preventDefault();
      applyPointerDirs(e.pointerId, computeDirs(e.clientX, e.clientY));
    });

    function endDpadPointer(e) {
      if (!pointerDirs.has(e.pointerId)) {
        return;
      }
      applyPointerDirs(e.pointerId, []);
    }

    dpad.addEventListener('pointerup', endDpadPointer);
    dpad.addEventListener('pointercancel', endDpadPointer);
    dpad.addEventListener('lostpointercapture', endDpadPointer);
    dpad.addEventListener('contextmenu', function (e) {
      e.preventDefault();
    });

    return dpad;
  }

  function buildActionButton(spec, className, sourcePrefix, keys) {
    var btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'wope-action-btn ' + className;
    btn.setAttribute('data-code', spec.code);
    btn.setAttribute('aria-label', spec.sublabel || spec.label);

    var label = document.createElement('span');
    label.className = 'wope-btn-label';
    label.textContent = spec.label;
    btn.appendChild(label);

    if (spec.sublabel) {
      var sub = document.createElement('span');
      sub.className = 'wope-btn-sub';
      sub.textContent = spec.sublabel;
      btn.appendChild(sub);
    }

    bindMomentaryButton(btn, spec.code, sourcePrefix, keys);
    return btn;
  }

  function buildTouchControls(config, keys) {
    var deck = document.createElement('div');
    deck.id = 'touch-controls';
    deck.setAttribute('aria-label', 'Touch controls');

    deck.appendChild(buildDpad(config.dpadMode || '8way', keys));

    var cluster = document.createElement('div');
    cluster.className = 'wope-action-cluster';

    if (config.secondaryButton) {
      cluster.appendChild(buildActionButton(config.secondaryButton, 'wope-btn-secondary', 'btn-b', keys));
    }
    if (config.primaryButton) {
      cluster.appendChild(buildActionButton(config.primaryButton, 'wope-btn-primary', 'btn-a', keys));
    }

    deck.appendChild(cluster);
    return deck;
  }

  function init(config) {
    config = config || {};
    var canvas = config.canvas || document.getElementById('canvas');
    var keys = createKeyController(canvas);

    var existingTopbar = document.getElementById('mobile-topbar');
    if (existingTopbar) {
      existingTopbar.remove();
    }
    var existingControls = document.getElementById('touch-controls');
    if (existingControls) {
      existingControls.remove();
    }

    var topbar = buildTopbar(config, keys);
    var controls = buildTouchControls(config, keys);

    document.body.insertBefore(topbar, document.body.firstChild);
    document.body.appendChild(controls);

    function setEnabled(enabled) {
      document.body.classList.toggle('mobile-mode', Boolean(enabled));
      if (!enabled) {
        keys.releaseAll();
      }
    }

    var override = getQueryOverride();
    var initial = detectMobileDevice();
    setEnabled(initial);

    if (!initial && override === null) {
      window.addEventListener('touchstart', function () {
        setEnabled(true);
      }, { passive: true, once: true });
    }

    return {
      isEnabled: function () {
        return document.body.classList.contains('mobile-mode');
      },
      setEnabled: setEnabled,
      releaseAll: keys.releaseAll
    };
  }

  window.WopeMobileControls = {
    detectMobileDevice: detectMobileDevice,
    init: init
  };
})();
