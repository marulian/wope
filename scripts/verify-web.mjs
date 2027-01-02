import { chromium } from 'playwright';

function parseArgs(argv) {
  const opts = {
    url: '',
    retries: 1,
    retryDelayMs: 2000,
  };
  for (const arg of argv) {
    if (arg.startsWith('--url=')) {
      opts.url = arg.slice('--url='.length);
    } else if (arg.startsWith('--retries=')) {
      opts.retries = Math.max(1, Number.parseInt(arg.slice('--retries='.length), 10) || 1);
    } else if (arg.startsWith('--retry-delay-ms=')) {
      opts.retryDelayMs = Math.max(100, Number.parseInt(arg.slice('--retry-delay-ms='.length), 10) || 2000);
    }
  }
  if (!opts.url) {
    throw new Error('Missing required --url=<base_url> argument');
  }
  if (!opts.url.endsWith('/')) {
    opts.url += '/';
  }
  return opts;
}

function sleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

async function verifyLauncher(browser, baseUrl) {
  const context = await browser.newContext({ viewport: { width: 1280, height: 800 } });
  const page = await context.newPage();
  const errors = [];
  page.on('pageerror', (err) => errors.push(`pageerror: ${err.message}`));
  page.on('console', (msg) => {
    if (msg.type() === 'error') {
      errors.push(`console.error: ${msg.text()}`);
    }
  });

  try {
    const response = await page.goto(baseUrl, { waitUntil: 'domcontentloaded', timeout: 20000 });
    if (!response || response.status() !== 200) {
      throw new Error(`Expected HTTP 200 for ${baseUrl}, got ${response ? response.status() : 'null'}`);
    }

    const links = await page.locator('a[href]').evaluateAll((els) => els.map((a) => a.getAttribute('href')));
    if (!links.includes('./sandbox/') || !links.includes('./tank_u/') || !links.includes('./tank_u_3d/') || !links.includes('./metal_gear_gb/') || !links.includes('./f1_racer/') || !links.includes('./f1_racer_3d/') || !links.includes('./crimson_survivor/') || !links.includes('./florida_phone_call/')) {
      throw new Error(`Launcher missing expected app links; found: ${JSON.stringify(links)}`);
    }

    if (errors.length > 0) {
      throw new Error(errors.join('\n'));
    }
    console.log(`[PASS] Launcher (${baseUrl})`);
  } finally {
    await context.close();
  }
}

async function verifyWasmApp(browser, baseUrl, route, keysToPress) {
  const targetUrl = new URL(route, baseUrl).toString();
  const context = await browser.newContext({ viewport: { width: 1280, height: 800 } });
  const page = await context.newPage();
  const errors = [];
  page.on('pageerror', (err) => errors.push(`pageerror: ${err.message}`));
  page.on('console', (msg) => {
    if (msg.type() === 'error') {
      errors.push(`console.error: ${msg.text()}`);
    }
  });

  try {
    const response = await page.goto(targetUrl, { waitUntil: 'domcontentloaded', timeout: 20000 });
    if (!response || response.status() !== 200) {
      throw new Error(`Expected HTTP 200 for ${targetUrl}, got ${response ? response.status() : 'null'}`);
    }

    await page.waitForSelector('#status.hidden', { state: 'attached', timeout: 25000 });

    const canvasDims = await page.locator('#canvas').evaluate((el) => {
      const rect = el.getBoundingClientRect();
      return {
        width: el.width,
        height: el.height,
        cssWidth: Math.round(rect.width),
        cssHeight: Math.round(rect.height),
      };
    });
    if (canvasDims.width < 200 || canvasDims.height < 200 ||
        canvasDims.cssWidth < 200 || canvasDims.cssHeight < 200) {
      throw new Error(`Canvas is too small: ${JSON.stringify(canvasDims)}`);
    }

    const touchVisibleOnDesktop = await page.locator('#touch-controls').isVisible();
    if (touchVisibleOnDesktop) {
      throw new Error('#touch-controls should be hidden on desktop');
    }

    await page.click('#canvas');
    for (const key of keysToPress) {
      await page.keyboard.down(key);
      await sleep(150);
      await page.keyboard.up(key);
    }
    await sleep(500);

    if (errors.length > 0) {
      throw new Error(errors.join('\n'));
    }
    console.log(`[PASS] ${route} (${targetUrl}) canvas=${canvasDims.width}x${canvasDims.height}`);
  } finally {
    await context.close();
  }
}

async function verifyMobileLauncher(browser, baseUrl) {
  const context = await browser.newContext({
    viewport: { width: 390, height: 844 },
    hasTouch: true,
    isMobile: true,
  });
  const page = await context.newPage();
  const errors = [];
  page.on('pageerror', (err) => errors.push(`pageerror: ${err.message}`));
  page.on('console', (msg) => {
    if (msg.type() === 'error') {
      errors.push(`console.error: ${msg.text()}`);
    }
  });

  try {
    const response = await page.goto(baseUrl, { waitUntil: 'domcontentloaded', timeout: 20000 });
    if (!response || response.status() !== 200) {
      throw new Error(`Expected HTTP 200 for mobile launcher ${baseUrl}, got ${response ? response.status() : 'null'}`);
    }

    const links = await page.locator('a[href]').evaluateAll((els) => els.map((a) => a.getAttribute('href')));
    if (!links.includes('./sandbox/') || !links.includes('./tank_u/') || !links.includes('./tank_u_3d/') || !links.includes('./metal_gear_gb/') || !links.includes('./f1_racer/') || !links.includes('./crimson_survivor/') || !links.includes('./florida_phone_call/')) {
      throw new Error(`Mobile launcher missing expected app links; found: ${JSON.stringify(links)}`);
    }

    const overflow = await page.evaluate(() => ({
      scrollWidth: document.documentElement.scrollWidth,
      innerWidth: window.innerWidth,
    }));
    if (overflow.scrollWidth > overflow.innerWidth + 1) {
      throw new Error(`Mobile launcher horizontal overflow: ${JSON.stringify(overflow)}`);
    }

    if (errors.length > 0) {
      throw new Error(errors.join('\n'));
    }
    console.log(`[PASS] Mobile Launcher (${baseUrl})`);
  } finally {
    await context.close();
  }
}

async function verifyMobileWasmApp(browser, baseUrl, route, viewport, label) {
  const targetUrl = new URL(route, baseUrl).toString();
  const context = await browser.newContext({
    viewport,
    hasTouch: true,
    isMobile: true,
  });
  const page = await context.newPage();
  const errors = [];
  page.on('pageerror', (err) => errors.push(`pageerror: ${err.message}`));
  page.on('console', (msg) => {
    if (msg.type() === 'error') {
      errors.push(`console.error: ${msg.text()}`);
    }
  });

  try {
    const response = await page.goto(targetUrl, { waitUntil: 'domcontentloaded', timeout: 20000 });
    if (!response || response.status() !== 200) {
      throw new Error(`Expected HTTP 200 for mobile ${targetUrl}, got ${response ? response.status() : 'null'}`);
    }

    await page.waitForSelector('#status.hidden', { state: 'attached', timeout: 25000 });

    const layout = await page.evaluate(() => {
      const mobileMode = document.body.classList.contains('mobile-mode');
      const controls = document.getElementById('touch-controls');
      const dpad = document.querySelector('.wope-dpad');
      const primaryBtn = document.querySelector('.wope-btn-primary');
      const canvas = document.getElementById('canvas');
      const controlsRect = controls ? controls.getBoundingClientRect() : null;
      const dpadRect = dpad ? dpad.getBoundingClientRect() : null;
      const btnRect = primaryBtn ? primaryBtn.getBoundingClientRect() : null;
      const canvasRect = canvas ? canvas.getBoundingClientRect() : null;
      const controlsStyle = controls ? getComputedStyle(controls) : null;
      return {
        mobileMode,
        controlsDisplay: controlsStyle ? controlsStyle.display : 'missing',
        controlsVisible: Boolean(controlsRect && controlsRect.width > 0 && controlsRect.height > 0) ||
          Boolean(dpadRect && dpadRect.width > 0 && dpadRect.height > 0 && btnRect && btnRect.width > 0 && btnRect.height > 0),
        dpadRect: dpadRect ? { x: dpadRect.x, y: dpadRect.y, width: dpadRect.width, height: dpadRect.height } : null,
        btnRect: btnRect ? { x: btnRect.x, y: btnRect.y, width: btnRect.width, height: btnRect.height } : null,
        canvasRect: canvasRect ? {
          left: canvasRect.left,
          top: canvasRect.top,
          right: canvasRect.right,
          bottom: canvasRect.bottom,
          width: canvasRect.width,
          height: canvasRect.height,
        } : null,
        canvasBuffer: canvas ? { width: canvas.width, height: canvas.height } : null,
        scrollWidth: document.documentElement.scrollWidth,
        scrollHeight: document.documentElement.scrollHeight,
        innerWidth: window.innerWidth,
        innerHeight: window.innerHeight,
      };
    });

    if (!layout.mobileMode) {
      throw new Error(`Expected body.mobile-mode on ${label} ${route}`);
    }
    if (layout.controlsDisplay === 'none' || !layout.controlsVisible) {
      throw new Error(`Expected visible #touch-controls on ${label} ${route}; got ${JSON.stringify(layout)}`);
    }
    if (!layout.canvasRect || layout.canvasRect.width < 150 || layout.canvasRect.height < 150 ||
        !layout.canvasBuffer || layout.canvasBuffer.width < 150 || layout.canvasBuffer.height < 150) {
      throw new Error(`Mobile canvas too small on ${label} ${route}: ${JSON.stringify({ rect: layout.canvasRect, buffer: layout.canvasBuffer })}`);
    }
    if (layout.canvasRect.right > layout.innerWidth + 1 || layout.canvasRect.bottom > layout.innerHeight + 1) {
      throw new Error(`Mobile canvas exceeds viewport on ${label} ${route}: ${JSON.stringify(layout)}`);
    }
    if (layout.scrollWidth > layout.innerWidth + 1) {
      throw new Error(`Mobile horizontal overflow on ${label} ${route}: ${JSON.stringify(layout)}`);
    }

    await page.locator('.wope-dpad').tap({ position: { x: layout.dpadRect.width * 0.8, y: layout.dpadRect.height * 0.5 } });
    await page.locator('.wope-btn-primary').tap();
    await sleep(200);

    if (errors.length > 0) {
      throw new Error(errors.join('\n'));
    }
    console.log(`[PASS] Mobile ${label} ${route} (${viewport.width}x${viewport.height})`);
  } finally {
    await context.close();
  }
}

async function verifyF1MultiplayerTabs(browser, baseUrl) {
  const targetUrl = new URL('f1_racer/', baseUrl).toString();
  const context = await browser.newContext({ viewport: { width: 1280, height: 800 } });
  const page1 = await context.newPage();
  const page2 = await context.newPage();
  const errors = [];
  for (const [label, p] of [['tab1', page1], ['tab2', page2]]) {
    p.on('pageerror', (err) => errors.push(`${label} pageerror: ${err.message}`));
    p.on('console', (msg) => {
      if (msg.type() === 'error') {
        errors.push(`${label} console.error: ${msg.text()}`);
      }
    });
  }

  try {
    await Promise.all([
      page1.goto(targetUrl, { waitUntil: 'domcontentloaded', timeout: 20000 }),
      page2.goto(targetUrl, { waitUntil: 'domcontentloaded', timeout: 20000 }),
    ]);
    await Promise.all([
      page1.waitForSelector('#status.hidden', { state: 'attached', timeout: 25000 }),
      page2.waitForSelector('#status.hidden', { state: 'attached', timeout: 25000 }),
    ]);

    await page1.click('#mp-toggle');
    await page1.click('#mp-tab-btn-tab');
    await page1.fill('#mp-tab-room', 'TEST');
    await page1.click('#mp-tab-host');

    await page2.click('#mp-toggle');
    await page2.click('#mp-tab-btn-tab');
    await page2.fill('#mp-tab-room', 'TEST');
    await page2.click('#mp-tab-join');

    const lobbyPred = () =>
      window.WopeNet &&
      window.WopeNet.lastStatus &&
      window.WopeNet.lastStatus.sessionState === 3 &&
      window.WopeNet.lastStatus.occupiedCount === 2;
    await Promise.all([
      page1.waitForFunction(lobbyPred, { timeout: 20000 }),
      page2.waitForFunction(lobbyPred, { timeout: 20000 }),
    ]);

    // Verify live lobby stage sync from host -> guest.
    await page1.selectOption('#mp-circuit', '1');
    await page2.waitForFunction(
      () => window.WopeNet && window.WopeNet.lastStatus && window.WopeNet.lastStatus.stageId === 1,
      { timeout: 10000 },
    );

    await page1.click('#mp-ready-btn');
    await page2.click('#mp-ready-btn');
    await page1.waitForFunction(
      () => window.WopeNet && window.WopeNet.lastStatus && window.WopeNet.lastStatus.allReady === true,
      { timeout: 10000 },
    );

    await page1.click('#mp-start-btn');

    await Promise.all([page1.click('#mp-close'), page2.click('#mp-close')]);
    await Promise.all([page1.click('#canvas'), page2.click('#canvas')]);

    await page1.keyboard.down('ArrowUp');
    await page1.keyboard.down('ArrowRight');
    await page2.keyboard.down('KeyW');
    await page2.keyboard.down('KeyA');

    const racePred = () =>
      window.WopeNet &&
      window.WopeNet.lastStatus &&
      window.WopeNet.lastStatus.sessionState === 4 &&
      window.WopeNet.lastStatus.currentTick >= 35;
    await Promise.all([
      page1.waitForFunction(racePred, { timeout: 25000 }),
      page2.waitForFunction(racePred, { timeout: 25000 }),
    ]);

    await page1.keyboard.up('ArrowUp');
    await page1.keyboard.up('ArrowRight');
    await page2.keyboard.up('KeyW');
    await page2.keyboard.up('KeyA');

    const [st1, st2] = await Promise.all([
      page1.evaluate(() => window.WopeNet.lastStatus),
      page2.evaluate(() => window.WopeNet.lastStatus),
    ]);
    for (const [label, st] of [['tab1', st1], ['tab2', st2]]) {
      if (!st || st.occupiedCount !== 2 || st.currentTick < 35 || st.desyncCount !== 0) {
        throw new Error(`F1 MP ${label} bad status: ${JSON.stringify(st)}`);
      }
    }

    // Verify host Rematch returns both peers cleanly to Lobby.
    await page1.click('#mp-toggle');
    await page1.click('#mp-rematch-btn');
    const rematchPred = () =>
      window.WopeNet &&
      window.WopeNet.lastStatus &&
      window.WopeNet.lastStatus.sessionState === 3;
    await Promise.all([
      page1.waitForFunction(rematchPred, { timeout: 15000 }),
      page2.waitForFunction(rematchPred, { timeout: 15000 }),
    ]);

    if (errors.length > 0) {
      throw new Error(errors.join('\n'));
    }
    console.log(
      `[PASS] F1 Rollback Multiplayer 2-Tab (ticks=${st1.currentTick}/${st2.currentTick}, rb=${st1.rollbackCount}/${st2.rollbackCount}, stageSync+rematch ok)`,
    );
  } finally {
    await context.close();
  }
}

async function verifyTankUMultiplayerTabs(browser, baseUrl) {
  const targetUrl = new URL('tank_u/', baseUrl).toString();
  const context = await browser.newContext({ viewport: { width: 1280, height: 800 } });
  const page1 = await context.newPage();
  const page2 = await context.newPage();
  const errors = [];
  for (const [label, p] of [['tu-tab1', page1], ['tu-tab2', page2]]) {
    p.on('pageerror', (err) => errors.push(`${label} pageerror: ${err.message}`));
    p.on('console', (msg) => {
      if (msg.type() === 'error') {
        errors.push(`${label} console.error: ${msg.text()}`);
      }
    });
  }

  try {
    await Promise.all([
      page1.goto(targetUrl, { waitUntil: 'domcontentloaded', timeout: 20000 }),
      page2.goto(targetUrl, { waitUntil: 'domcontentloaded', timeout: 20000 }),
    ]);
    await Promise.all([
      page1.waitForSelector('#status.hidden', { state: 'attached', timeout: 25000 }),
      page2.waitForSelector('#status.hidden', { state: 'attached', timeout: 25000 }),
    ]);

    await page1.click('#mp-toggle');
    await page1.click('#mp-tab-btn-tab');
    await page1.fill('#mp-tab-room', 'TEST');
    await page1.click('#mp-tab-host');

    await page2.click('#mp-toggle');
    await page2.click('#mp-tab-btn-tab');
    await page2.fill('#mp-tab-room', 'TEST');
    await page2.click('#mp-tab-join');

    const lobbyPred = () =>
      window.WopeNet &&
      window.WopeNet.lastStatus &&
      window.WopeNet.lastStatus.sessionState === 3 &&
      window.WopeNet.lastStatus.occupiedCount === 2;
    await Promise.all([
      page1.waitForFunction(lobbyPred, { timeout: 20000 }),
      page2.waitForFunction(lobbyPred, { timeout: 20000 }),
    ]);

    // Verify live lobby stage sync from host -> guest.
    await page1.selectOption('#mp-circuit', '1');
    await page2.waitForFunction(
      () => window.WopeNet && window.WopeNet.lastStatus && window.WopeNet.lastStatus.stageId === 1,
      { timeout: 10000 },
    );

    await page1.click('#mp-ready-btn');
    await page2.click('#mp-ready-btn');
    await page1.waitForFunction(
      () => window.WopeNet && window.WopeNet.lastStatus && window.WopeNet.lastStatus.allReady === true,
      { timeout: 10000 },
    );

    await page1.click('#mp-start-btn');

    await Promise.all([page1.click('#mp-close'), page2.click('#mp-close')]);
    await Promise.all([page1.click('#canvas'), page2.click('#canvas')]);

    await page1.keyboard.down('ArrowUp');
    await page1.keyboard.down('Space');
    await page2.keyboard.down('KeyW');
    await page2.keyboard.down('KeyZ');

    const playPred = () =>
      window.WopeNet &&
      window.WopeNet.lastStatus &&
      window.WopeNet.lastStatus.sessionState === 4 &&
      window.WopeNet.lastStatus.phase === 1 &&
      window.WopeNet.lastStatus.currentTick >= 150;
    await Promise.all([
      page1.waitForFunction(playPred, { timeout: 35000 }),
      page2.waitForFunction(playPred, { timeout: 35000 }),
    ]);

    await page1.keyboard.up('ArrowUp');
    await page1.keyboard.up('Space');
    await page2.keyboard.up('KeyW');
    await page2.keyboard.up('KeyZ');

    const [st1, st2] = await Promise.all([
      page1.evaluate(() => window.WopeNet.lastStatus),
      page2.evaluate(() => window.WopeNet.lastStatus),
    ]);
    for (const [label, st] of [['tu-tab1', st1], ['tu-tab2', st2]]) {
      if (!st || st.phase !== 1 || st.occupiedCount !== 2 || st.currentTick < 150 ||
          st.desyncCount !== 0) {
        throw new Error(`Tank U MP ${label} bad status: ${JSON.stringify(st)}`);
      }
    }

    // Verify host Rematch returns both peers cleanly to Lobby.
    await page1.click('#mp-toggle');
    await page1.click('#mp-rematch-btn');
    const rematchPred = () =>
      window.WopeNet &&
      window.WopeNet.lastStatus &&
      window.WopeNet.lastStatus.sessionState === 3;
    await Promise.all([
      page1.waitForFunction(rematchPred, { timeout: 15000 }),
      page2.waitForFunction(rematchPred, { timeout: 15000 }),
    ]);

    if (errors.length > 0) {
      throw new Error(errors.join('\n'));
    }
    console.log(
      `[PASS] Tank U Rollback Multiplayer 2-Tab (ticks=${st1.currentTick}/${st2.currentTick}, rb=${st1.rollbackCount}/${st2.rollbackCount}, stageSync+rematch ok)`,
    );
  } finally {
    await context.close();
  }
}

async function main() {
  const opts = parseArgs(process.argv.slice(2));
  const browser = await chromium.launch({
    headless: true,
    args: [
      '--use-gl=angle',
      '--use-angle=swiftshader',
      '--enable-webgl',
      '--ignore-gpu-blocklist',
    ],
  });

  try {
    let lastErr = null;
    for (let attempt = 1; attempt <= opts.retries; ++attempt) {
      try {
        console.log(`Verifying WOPE web deployment at ${opts.url} (attempt ${attempt}/${opts.retries})...`);
        await verifyLauncher(browser, opts.url);
        await verifyWasmApp(browser, opts.url, 'sandbox/', ['ArrowRight', 'KeyB']);
        await verifyWasmApp(browser, opts.url, 'tank_u/', ['ArrowUp', 'Space']);
        await verifyWasmApp(browser, opts.url, 'tank_u_3d/', ['ArrowUp', 'Space', 'KeyC', 'Digit2']);
        await verifyWasmApp(browser, opts.url, 'metal_gear_gb/', ['ArrowRight', 'KeyC', 'Space']);
        await verifyWasmApp(browser, opts.url, 'f1_racer/', ['Space', 'ArrowRight', 'KeyM']);
        await verifyWasmApp(browser, opts.url, 'f1_racer_3d/', ['Space', 'ArrowRight', 'KeyF', 'KeyM']);
        await verifyWasmApp(browser, opts.url, 'crimson_survivor/', ['Enter', 'ArrowRight', 'Space']);
        await verifyWasmApp(browser, opts.url, 'florida_phone_call/', ['Enter', 'Enter', 'ArrowRight', 'Space']);
        await verifyTankUMultiplayerTabs(browser, opts.url);
        await verifyF1MultiplayerTabs(browser, opts.url);
        await verifyMobileLauncher(browser, opts.url);
        await verifyMobileWasmApp(browser, opts.url, 'sandbox/', { width: 390, height: 844 }, 'portrait');
        await verifyMobileWasmApp(browser, opts.url, 'sandbox/', { width: 844, height: 390 }, 'landscape');
        await verifyMobileWasmApp(browser, opts.url, 'tank_u/', { width: 390, height: 844 }, 'portrait');
        await verifyMobileWasmApp(browser, opts.url, 'tank_u/', { width: 844, height: 390 }, 'landscape');
        await verifyMobileWasmApp(browser, opts.url, 'tank_u_3d/', { width: 390, height: 844 }, 'portrait');
        await verifyMobileWasmApp(browser, opts.url, 'tank_u_3d/', { width: 844, height: 390 }, 'landscape');
        await verifyMobileWasmApp(browser, opts.url, 'metal_gear_gb/', { width: 390, height: 844 }, 'portrait');
        await verifyMobileWasmApp(browser, opts.url, 'metal_gear_gb/', { width: 844, height: 390 }, 'landscape');
        await verifyMobileWasmApp(browser, opts.url, 'f1_racer/', { width: 390, height: 844 }, 'portrait');
        await verifyMobileWasmApp(browser, opts.url, 'f1_racer/', { width: 844, height: 390 }, 'landscape');
        await verifyMobileWasmApp(browser, opts.url, 'f1_racer_3d/', { width: 390, height: 844 }, 'portrait');
        await verifyMobileWasmApp(browser, opts.url, 'f1_racer_3d/', { width: 844, height: 390 }, 'landscape');
        await verifyMobileWasmApp(browser, opts.url, 'crimson_survivor/', { width: 390, height: 844 }, 'portrait');
        await verifyMobileWasmApp(browser, opts.url, 'crimson_survivor/', { width: 844, height: 390 }, 'landscape');
        await verifyMobileWasmApp(browser, opts.url, 'florida_phone_call/', { width: 390, height: 844 }, 'portrait');
        await verifyMobileWasmApp(browser, opts.url, 'florida_phone_call/', { width: 844, height: 390 }, 'landscape');
        console.log('All web verification checks passed!');
        return;
      } catch (err) {
        lastErr = err;
        console.warn(`Attempt ${attempt} failed: ${err.message}`);
        if (attempt < opts.retries) {
          await sleep(opts.retryDelayMs);
        }
      }
    }
    throw lastErr;
  } finally {
    await browser.close();
  }
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});
