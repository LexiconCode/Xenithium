/** Accessibility beyond one axe run per screen. What these cannot judge needs a manual review. */
import { KEYS } from '../../src/lib/features.ts';
import AxeBuilder from '@axe-core/playwright';
import type { Page } from '@playwright/test';
import { expect, go, settled, test } from './helpers.ts';

const SCREENS = [
  'serve',
  'configure',
  'presets',
  'power',
  'power/calendar?day=2026-11-18',
  'logs',
  'benchmarks',
  'lab',
  'lab/trace',
  'chat',
  'keys',
  'console',
];

async function violations(page: Page, off: string[] = []): Promise<string[]> {
  await settled(page);
  const result = await new AxeBuilder({ page })
    .withTags(['wcag2a', 'wcag2aa', 'wcag21a', 'wcag21aa', 'wcag22aa', 'best-practice'])
    .disableRules(off)
    .analyze();
  return result.violations.map((v) => `${v.id}: ${v.nodes.map((n) => n.target.join(' ')).join(' | ')}`);
}

async function sideways(page: Page): Promise<number> {
  return page.evaluate(() => document.documentElement.scrollWidth - window.innerWidth);
}

/* ---------- every state ---------- */

for (const scenario of [
  'reference',
  'stopped',
  'loading',
  'card-timeout',
  'minimal',
  'empty',
  'over-budget',
  'lan-open',
  'env-token',
])
  test.describe(`axe, ${scenario}`, () => {
    test.use({ scenario });
    test('every screen', async ({ page }) => {
      test.setTimeout(90_000);
      const found: string[] = [];
      for (const screen of SCREENS) {
        await go(page, `#/${screen}`);
        await page.waitForTimeout(500);
        for (const v of await violations(page)) found.push(`${screen}: ${v}`);
      }
      expect(found).toEqual([]);
    });
  });

test.describe('axe, signed out', () => {
  test.use({ scenario: 'locked' });
  test('the sign-in screen, also after a wrong token', async ({ page }) => {
    await go(page, '#/serve');
    expect(await violations(page)).toEqual([]);
    await page.getByLabel('Console sign-in token').fill('nope');
    await page.getByRole('button', { name: 'Sign in' }).click();
    await expect(page.getByText('That is not the console sign-in token')).toBeVisible();
    expect(await violations(page)).toEqual([]);
  });
});

/* ---------- every dialog ---------- */

const DIALOGS: [string, string, (p: Page) => Promise<unknown>][] = [
  ['alerts', '#/serve', (p) => p.getByRole('button', { name: '1 alert' }).click()],
  ['settings search', '#/serve', (p) => p.getByRole('button', { name: /Search settings/ }).click()],
  ['stop', '#/serve', (p) => p.getByRole('button', { name: 'Stop', exact: true }).click()],
  ['restart', '#/serve', (p) => p.getByRole('button', { name: 'Restart', exact: true }).click()],
  ['switch model', '#/serve', (p) => p.getByRole('button', { name: 'Switch model' }).click()],
  ['save as preset', '#/configure', (p) => p.getByRole('button', { name: 'Save as preset' }).click()],
  ['problems', '#/configure', (p) => p.locator('main').press('i')],
  [
    'unsaved changes',
    '#/configure?setting=XEN_SLOTS',
    async (p) => {
      await p.getByRole('button', { name: '8', exact: true }).click();
      await p.getByRole('button', { name: /qwen38-27b-swift15/ }).click();
    },
  ],
  [
    'tariff',
    '#/power',
    (p) => p.getByRole('button', { name: 'Currency, off-peak hours and host power' }).click(),
  ],
  ['new experiment', '#/lab', (p) => p.getByRole('button', { name: 'New experiment' }).click()],
  ['add a key', '#/keys', (p) => p.getByRole('button', { name: 'Add a key' }).click()],
  ['delete a key', '#/keys', (p) => p.getByRole('button', { name: 'Delete key webui' }).click()],
  ['ask for keys', '#/keys', (p) => p.getByRole('switch', { name: 'Ask every client for a key' }).click()],
];

for (const [name, hash, open] of DIALOGS)
  test(`the ${name} dialog: axe, focus inside, Escape, focus back`, async ({ page }) => {
    await go(page, hash);
    await page.waitForTimeout(600);
    await open(page);
    const dialog = page.getByRole('dialog').last();
    await expect(dialog).toBeVisible();
    expect(await violations(page)).toEqual([]);
    expect(await page.evaluate(() => !!document.activeElement?.closest('dialog'))).toBe(true);
    for (let i = 0; i < 30; i++) {
      await page.keyboard.press('Tab');
      // Past the last control the browser's own bar has the focus, and the page reports its body.
      const out = await page.evaluate(() => {
        const a = document.activeElement;
        return a !== document.body && !a?.closest('dialog') ? (a?.outerHTML.slice(0, 120) ?? '') : null;
      });
      expect(out).toBeNull();
    }
    for (let i = 0; i < 3 && (await page.getByRole('dialog').count()) > 0; i++) {
      await page.keyboard.press('Escape');
      await page.waitForTimeout(350);
    }
    await expect(page.getByRole('dialog')).toHaveCount(0);
    expect(await page.evaluate(() => document.activeElement !== document.body)).toBe(true);
  });

/* ---------- Benchmarks' tabs ---------- */

test("Benchmarks' Run and Presets tabs and the preset editor pass axe", async ({ page }) => {
  await go(page, '#/benchmarks?tab=run');
  await expect(page.getByRole('region', { name: 'Run a benchmark' })).toBeVisible();
  await settled(page);
  expect(await violations(page)).toEqual([]);
  await go(page, '#/benchmarks?tab=presets');
  await page.getByRole('button', { name: 'New benchmark preset' }).click();
  await expect(page.getByRole('region', { name: 'New benchmark preset' })).toBeVisible();
  await settled(page);
  expect(await violations(page)).toEqual([]);
});

/* ---------- Configure's category cards ---------- */

test('Configure with every category card open passes axe, wide and narrow, without sideways scrolling', async ({
  page,
}) => {
  await go(page, '#/configure?setting=XEN_DRAFTER_TREE');
  await page.getByRole('button', { name: 'Show', exact: true }).last().click();
  await expect(page.getByRole('group', { name: 'Adapters', exact: true })).toBeVisible();
  await page.getByRole('button', { name: 'Unfold all' }).click();
  for (const width of [1440, 800]) {
    await page.setViewportSize({ width, height: 1000 });
    expect(await violations(page)).toEqual([]);
    expect(await sideways(page)).toBeLessThanOrEqual(0);
  }
});

test('Configure with a plan the server refuses passes axe', async ({ page }) => {
  await go(page, '#/configure/qwen38-27b-swift15?setting=XEN_DRAFTER');
  await page.getByRole('button', { name: 'MTP', exact: true }).click();
  await page.getByRole('button', { name: /^Capacity and memory/ }).click();
  await page.getByRole('button', { name: /^Streams at once/ }).click();
  await expect(page.getByRole('region', { name: 'Memory plan' })).toContainText('--drafter MTP');
  expect(await violations(page)).toEqual([]);
});

/* ---------- zoom, spacing, motion, colours ---------- */

for (const [zoom, width, height] of [
  ['200%', 720, 450],
  ['400%', 320, 256],
] as const)
  test(`at ${zoom} nothing needs sideways scrolling`, async ({ page }) => {
    test.setTimeout(60_000);
    await page.setViewportSize({ width, height });
    const wide: string[] = [];
    for (const screen of SCREENS) {
      await go(page, `#/${screen}`);
      await page.waitForTimeout(400);
      const by = await sideways(page);
      if (by > 0) wide.push(`${screen}: ${by}px`);
    }
    expect(wide).toEqual([]);
  });

test('at 400% a chat can be read and written', async ({ page }) => {
  await page.setViewportSize({ width: 320, height: 480 });
  await go(page, '#/chat');
  await page.getByLabel('Message').fill('Why?');
  await page.getByRole('button', { name: 'Send' }).click();
  await expect(page.locator('article')).toContainText(/first token/);
  await expect(page.getByLabel('Message')).toBeInViewport({ ratio: 1 });
});

test('wider text spacing cuts nothing off', async ({ page }) => {
  test.setTimeout(60_000);
  const cut: string[] = [];
  for (const screen of SCREENS) {
    await go(page, `#/${screen}`);
    await page.addStyleTag({
      content:
        '* { line-height: 1.5 !important; letter-spacing: 0.12em !important; word-spacing: 0.16em !important; } p { margin-bottom: 2em !important; }',
    });
    await page.waitForTimeout(400);
    const by = await sideways(page);
    if (by > 0) cut.push(`${screen}: ${by}px sideways`);
    const found = await page.evaluate(() =>
      [...document.querySelectorAll<HTMLElement>('button, a.btn, .badge, h1, h2, th, td')]
        .filter((e) => {
          if (e.closest('.vh') || e.offsetWidth === 0) return false;
          const s = getComputedStyle(e);
          const clips = s.overflowX !== 'visible' || s.overflowY !== 'visible';
          return clips && (e.scrollWidth > e.clientWidth + 1 || e.scrollHeight > e.clientHeight + 1);
        })
        .map((e) => e.innerText.slice(0, 40)),
    );
    for (const x of found) cut.push(`${screen}: ${x}`);
  }
  expect(cut).toEqual([]);
});

test('with reduced motion nothing moves: not pages, dialogs, notices or bars', async ({ page }) => {
  await page.emulateMedia({ reducedMotion: 'reduce' });
  const moving = () =>
    page.evaluate(() =>
      document
        .getAnimations()
        .filter((a) => a.playState === 'running')
        .map((a) => (a.effect as KeyframeEffect | null)?.target?.className ?? ''),
    );
  await go(page, '#/serve');
  expect(await moving()).toEqual([]);
  const nav = page.locator('nav[aria-label="Console"]');
  for (const name of ['Configure', 'Power and cost', ...(KEYS ? ['Keys'] : []), 'Chat']) {
    await nav.getByRole('link', { name }).click();
    expect(await moving()).toEqual([]);
  }
  await page.getByRole('button', { name: '1 alert' }).click();
  expect(await moving()).toEqual([]);
  await page.keyboard.press('Escape');
  await expect(page.getByRole('dialog')).toHaveCount(0);
});

test('with motion, a page and a drawer do come in', async ({ page }) => {
  await go(page, '#/serve');
  await settled(page);
  const count = () => page.evaluate(() => document.getAnimations().length);
  await page.locator('nav[aria-label="Console"]').getByRole('link', { name: 'Logs' }).click();
  expect(await count()).toBeGreaterThan(0);
  await settled(page);
  await page.getByRole('button', { name: '1 alert' }).click();
  expect(await count()).toBeGreaterThan(0);
  await settled(page);
  // Its backdrop fades with it, and it leaves before it is gone.
  await page.keyboard.press('Escape');
  await expect(page.getByRole('dialog')).toHaveCount(0);
});

test('in forced colours every screen passes axe', async ({ page }) => {
  test.setTimeout(60_000);
  await page.emulateMedia({ forcedColors: 'active' });
  const found: string[] = [];
  for (const screen of SCREENS) {
    await go(page, `#/${screen}`);
    await page.waitForTimeout(400);
    for (const v of await violations(page, ['color-contrast'])) found.push(`${screen}: ${v}`);
  }
  expect(found).toEqual([]);

  // The system's colours, so contrast is its own. What is chosen and the data still have to show.
  await go(page, '#/configure?setting=XEN_SLOTS');
  const ground = (selector: string) =>
    page
      .locator(selector)
      .first()
      .evaluate((e) => getComputedStyle(e).backgroundColor);
  const plain = await ground('.btn[aria-pressed="false"]');
  expect(await ground('.btn[aria-pressed="true"]')).not.toBe(plain);
  expect(await ground('nav[aria-label="Console"] a[aria-current="page"]')).not.toBe(plain);
  expect(await ground('.list-row[aria-current="true"]')).not.toBe(plain);
  await page.locator('[aria-label^="VRAM of each card"] > div').nth(3).waitFor();
  const parts = await page
    .locator('[aria-label^="VRAM of each card"] > div')
    .evaluateAll((all) => new Set(all.map((e) => getComputedStyle(e).backgroundColor)).size);
  expect(parts).toBeGreaterThan(3);
});

/* ---------- keyboard ---------- */

test('Tab reaches everything, every stop shows its focus, and none is hidden behind the save bar', async ({
  page,
}) => {
  test.setTimeout(180_000);
  const bad: string[] = [];
  for (const screen of SCREENS) {
    await go(page, `#/${screen}`);
    // From the top of the page, not from where the last screen ended.
    await page.reload();
    await page.waitForTimeout(900);
    let seen = 0;
    for (let i = 0; i < 160; i++) {
      await page.keyboard.press('Tab');
      const at = await page.evaluate(() => {
        const e = document.activeElement;
        if (!(e instanceof HTMLElement || e instanceof SVGElement) || e === document.body) return null;
        const again = e.hasAttribute('data-tabbed');
        e.setAttribute('data-tabbed', '');
        const s = getComputedStyle(e);
        const box = e.getBoundingClientRect();
        const bar = document.querySelector('[aria-label="Plan and launch"]');
        const barBox = bar && !bar.contains(e) ? bar.getBoundingClientRect() : null;
        return {
          again,
          what: `${e.tagName.toLowerCase()} ${(e.getAttribute('aria-label') ?? e.textContent ?? '').trim().slice(0, 40)}`,
          outlined: s.outlineStyle !== 'none' && parseFloat(s.outlineWidth) > 0,
          hidden: barBox !== null && box.top >= barBox.top && box.bottom <= barBox.bottom + 12,
          off: box.width > 0 && (box.bottom < 0 || box.top > window.innerHeight),
        };
      });
      if (at === null || at.again) break;
      seen++;
      if (!at.outlined) bad.push(`${screen}: no focus ring on ${at.what}`);
      if (at.hidden) bad.push(`${screen}: behind the bar: ${at.what}`);
      if (at.off) bad.push(`${screen}: focused out of view: ${at.what}`);
    }
    if (seen < 12) bad.push(`${screen}: Tab reached only ${seen} controls`);
  }
  expect(bad).toEqual([]);
});

test('the pieces of a traced answer can be read by keyboard', async ({ page }) => {
  await go(page, '#/chat');
  await page.getByLabel('Show how it was generated').check();
  await page.getByLabel('Message').fill('Why?');
  await page.getByRole('button', { name: 'Send' }).click();
  await expect(page.locator('article')).toContainText(/41 of 78 words/);
  const text = page.getByRole('group', { name: /how it was generated/i });
  await text.focus();
  await page.keyboard.press('ArrowRight');
  await expect(page.locator('article')).toContainText(/· step 1: /);
  await page.keyboard.press('ArrowRight');
  await page.keyboard.press('Escape');
  await expect(page.locator('article')).not.toContainText(/· step \d+: /);
});
