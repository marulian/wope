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

  function publishTouchStick(active, x, y, mode) {
    window.__wopeTouchStick = {
      active: Boolean(active),
      x: Number.isFinite(x) ? x : 0,
      y: Number.isFinite(y) ? y : 0,
      mode: mode || '8way'
    };
  }

  function buildAnalogStick(mode, keys) {
    var stickMode = mode || '8way';
    var zone = document.createElement('div');
    zone.className = 'wope-dpad wope-stick';
    zone.setAttribute('role', 'group');
    zone.setAttribute('aria-label', 'Relative analog stick');

    var base = document.createElement('div');
    base.className = 'wope-stick-base';
    zone.appendChild(base);

    var pips = {};
    var pipDefs = [
      { dir: 'up', code: 'ArrowUp' },
      { dir: 'down', code: 'ArrowDown' },
      { dir: 'left', code: 'ArrowLeft' },
      { dir: 'right', code: 'ArrowRight' }
    ];
    pipDefs.forEach(function (def) {
      var pip = document.createElement('div');
      pip.className = 'wope-stick-pip';
      pip.setAttribute('data-dir', def.dir);
      base.appendChild(pip);
      pips[def.code] = pip;
    });

    var stem = document.createElement('div');
    stem.className = 'wope-stick-stem';
    base.appendChild(stem);

    var knob = document.createElement('div');
    knob.className = 'wope-stick-knob';
    base.appendChild(knob);

    var activePointerId = null;
    var originX = 0;
    var originY = 0;
    var maxRadius = 46;
    var deadzone = 8;
    var activeDirs = [];
    var stickVec = { active: false, x: 0, y: 0 };

    publishTouchStick(false, 0, 0, stickMode);

    function refreshPipVisuals() {
      Object.keys(pips).forEach(function (code) {
        pips[code].classList.toggle('active', activeDirs.indexOf(code) !== -1);
      });
    }

    function setVisualTransforms(baseX, baseY, knobX, knobY) {
      base.style.transform = 'translate3d(' + baseX.toFixed(1) + 'px, ' + baseY.toFixed(1) + 'px, 0)';
      knob.style.transform = 'translate3d(' + knobX.toFixed(1) + 'px, ' + knobY.toFixed(1) + 'px, 0)';
      var len = Math.hypot(knobX, knobY);
      if (len > 1) {
        var angleDeg = Math.atan2(knobY, knobX) * (180 / Math.PI);
        stem.style.width = len.toFixed(1) + 'px';
        stem.style.transform = 'translateY(-50%) rotate(' + angleDeg.toFixed(1) + 'deg)';
        stem.style.opacity = '1';
      } else {
        stem.style.width = '0px';
        stem.style.opacity = '0';
      }
    }

    function applyDirs(pointerId, nextDirs) {
      var sourceId = 'dpad:' + pointerId;
      var changed = false;

      activeDirs.forEach(function (code) {
        if (nextDirs.indexOf(code) === -1) {
          keys.releaseKey(code, sourceId);
          changed = true;
        }
      });

      nextDirs.forEach(function (code) {
        if (activeDirs.indexOf(code) === -1) {
          keys.pressKey(code, sourceId);
          changed = true;
        }
      });

      activeDirs = nextDirs;
      if (changed) {
        refreshPipVisuals();
      }
      return changed;
    }

    function updateFromPointer(clientX, clientY) {
      var dx = clientX - originX;
      var dy = clientY - originY;
      var dist = Math.hypot(dx, dy);

      var knobX = dx;
      var knobY = dy;
      if (dist > maxRadius && dist > 0) {
        var clampScale = maxRadius / dist;
        knobX = dx * clampScale;
        knobY = dy * clampScale;
      }

      var rect = zone.getBoundingClientRect();
      var restCx = rect.left + rect.width * 0.5;
      var restCy = rect.top + rect.height * 0.5;
      var maxBaseShiftX = Math.max(12, rect.width * 0.42);
      var maxBaseShiftY = Math.max(12, rect.height * 0.42);
      var baseX = Math.max(-maxBaseShiftX, Math.min(maxBaseShiftX, originX - restCx));
      var baseY = Math.max(-maxBaseShiftY, Math.min(maxBaseShiftY, originY - restCy));
      setVisualTransforms(baseX, baseY, knobX, knobY);

      var nextDirs = [];
      var nx = 0;
      var ny = 0;

      if (dist >= deadzone && dist > 0) {
        var t = Math.min(1, (dist - deadzone) / Math.max(1, maxRadius - deadzone));
        var mag = 0.25 + 0.75 * t;
        var ux = dx / dist;
        var uy = dy / dist;

        if (stickMode === '4way') {
          if (Math.abs(dx) >= Math.abs(dy)) {
            nextDirs.push(dx < 0 ? 'ArrowLeft' : 'ArrowRight');
            nx = (dx < 0 ? -1 : 1) * mag;
          } else {
            nextDirs.push(dy < 0 ? 'ArrowUp' : 'ArrowDown');
            ny = (dy < 0 ? -1 : 1) * mag;
          }
        } else {
          nx = ux * mag;
          ny = uy * mag;
          if (Math.abs(dx) > dist * 0.35) {
            nextDirs.push(dx < 0 ? 'ArrowLeft' : 'ArrowRight');
          }
          if (Math.abs(dy) > dist * 0.35) {
            nextDirs.push(dy < 0 ? 'ArrowUp' : 'ArrowDown');
          }
        }
      }

      stickVec = { active: true, x: nx, y: ny };
      publishTouchStick(true, nx, ny, stickMode);
      applyDirs(activePointerId, nextDirs);
    }

    function resetStick() {
      var prevPointerId = activePointerId;
      activePointerId = null;
      if (prevPointerId !== null) {
        applyDirs(prevPointerId, []);
      } else if (activeDirs.length > 0) {
        activeDirs = [];
        refreshPipVisuals();
      }
      stickVec = { active: false, x: 0, y: 0 };
      publishTouchStick(false, 0, 0, stickMode);
      zone.classList.remove('active');
      setVisualTransforms(0, 0, 0, 0);
    }

    zone.addEventListener('pointerdown', function (e) {
      e.preventDefault();
      if (activePointerId !== null) {
        return;
      }
      if (zone.setPointerCapture) {
        try {
          zone.setPointerCapture(e.pointerId);
        } catch (_) {}
      }

      var rect = zone.getBoundingClientRect();
      var minDim = Math.min(rect.width || 132, rect.height || 132);
      maxRadius = Math.max(32, Math.min(54, minDim * 0.36));
      deadzone = Math.max(6, maxRadius * 0.17);

      activePointerId = e.pointerId;
      originX = e.clientX;
      originY = e.clientY;
      zone.classList.add('active');
      triggerHaptic();
      updateFromPointer(e.clientX, e.clientY);
    });

    zone.addEventListener('pointermove', function (e) {
      if (e.pointerId !== activePointerId) {
        return;
      }
      e.preventDefault();
      updateFromPointer(e.clientX, e.clientY);
    });

    function endStickPointer(e) {
      if (e.pointerId !== activePointerId) {
        return;
      }
      resetStick();
    }

    zone.addEventListener('pointerup', endStickPointer);
    zone.addEventListener('pointercancel', endStickPointer);
    zone.addEventListener('lostpointercapture', endStickPointer);
    zone.addEventListener('contextmenu', function (e) {
      e.preventDefault();
    });

    window.addEventListener('blur', resetStick);
    document.addEventListener('visibilitychange', function () {
      if (document.hidden) {
        resetStick();
      }
    });

    return {
      element: zone,
      reset: resetStick,
      getStick: function () {
        return { active: stickVec.active, x: stickVec.x, y: stickVec.y };
      }
    };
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

    var stick = buildAnalogStick(config.dpadMode || '8way', keys);
    deck.appendChild(stick.element);

    var cluster = document.createElement('div');
    cluster.className = 'wope-action-cluster';

    if (config.secondaryButton) {
      cluster.appendChild(buildActionButton(config.secondaryButton, 'wope-btn-secondary', 'btn-b', keys));
    }
    if (config.primaryButton) {
      cluster.appendChild(buildActionButton(config.primaryButton, 'wope-btn-primary', 'btn-a', keys));
    }

    deck.appendChild(cluster);
    return {
      element: deck,
      stick: stick
    };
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
    document.body.appendChild(controls.element);

    function releaseAll() {
      controls.stick.reset();
      keys.releaseAll();
    }

    function setEnabled(enabled) {
      document.body.classList.toggle('mobile-mode', Boolean(enabled));
      if (!enabled) {
        releaseAll();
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
      releaseAll: releaseAll,
      getStick: controls.stick.getStick
    };
  }

  window.WopeMobileControls = {
    detectMobileDevice: detectMobileDevice,
    init: init
  };
})();
