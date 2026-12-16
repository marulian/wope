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
    if (!links.includes('./sandbox/') || !links.includes('./battle_city/')) {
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
        await verifyWasmApp(browser, opts.url, 'battle_city/', ['ArrowUp', 'Space']);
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
