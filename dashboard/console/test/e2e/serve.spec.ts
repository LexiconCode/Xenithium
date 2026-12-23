import { expect, go, test } from './helpers.ts';

test('shows each number with its floor or base', async ({ page }) => {
  await go(page, '#/serve');
  await expect(
    page.getByRole('button', { name: /Decode step, 11\.4 milliseconds, 1\.28 times the floor/ }),
  ).toBeVisible();
  const main = page.locator('main');
  await expect(main).toContainText('1.28 × floor (8.9 ms) · usual band');
  await expect(main).toContainText('MTP depth 3, accepted 1.31 drafts');
  await expect(main).toContainText('9 of 16 streams busy, 0 waiting');
  await expect(main).toContainText('319,812 of 524,288 tok');
  await expect(main).toContainText('0.86 s');
  await expect(main).toContainText('parked prefix 73,392');
  await expect(main).toContainText('prefill 45%');
  await expect(main).toContainText('up 3 h 12 min');
});

test('the step tile opens where the time goes', async ({ page }) => {
  await go(page, '#/serve');
  await page.getByRole('button', { name: /^Decode step, / }).click();
  await expect(page.getByRole('heading', { name: "Where the loop's time goes" })).toBeVisible();
  await expect(page.locator('main')).toContainText('decode 72');
});

test('charts have a table view', async ({ page }) => {
  await go(page, '#/serve');
  await page.getByRole('button', { name: 'All streams, tok/s as a table' }).click();
  await expect(page.getByRole('columnheader', { name: 'tok/s', exact: true })).toBeVisible();
});

test('restart asks first, drains, loads and serves again', async ({ page }) => {
  await go(page, '#/serve');
  await page.getByRole('button', { name: 'Restart' }).click();
  const dialog = page.getByRole('dialog');
  await expect(dialog).toContainText('9 running replies');
  await dialog.getByRole('button', { name: 'Restart' }).click();
  const badge = page.getByRole('status', { name: /^Server:/ });
  await expect(badge).toContainText('Restarting…');
  await expect(page.getByText(/Loading weights, [\d.]+ of 41\.2 GB/)).toBeVisible();
  await expect(badge).toContainText('Serving', { timeout: 10_000 });
  await expect(page.locator('main')).toContainText('1,690 tok/s');
});

test('switch model serves the picked model next', async ({ page }) => {
  await go(page, '#/serve');
  await page.getByRole('button', { name: 'Switch model' }).click();
  const dialog = page.getByRole('dialog');
  await expect(dialog).toContainText('9 running replies');
  // Only what the engine can serve, without the model that runs.
  await expect(dialog.getByRole('radio')).toHaveCount(1);
  await expect(dialog.getByRole('radio', { name: /qwen38-27b-swift15/ })).toBeChecked();
  await dialog.getByRole('button', { name: 'Switch', exact: true }).click();
  const badge = page.getByRole('status', { name: /^Server:/ });
  await expect(badge).toContainText('Restarting…');
  await expect(badge).toContainText('Serving', { timeout: 10_000 });
  await expect(page.locator('main')).toContainText(/qwen38-27b-swift15\S* on /);
});

test('stop asks first, and the stopped screen offers Launch', async ({ page }) => {
  await go(page, '#/serve');
  await page.getByRole('button', { name: 'Stop', exact: true }).click();
  await page.getByRole('dialog').getByRole('button', { name: 'Stop' }).click();
  await expect(page.getByRole('status', { name: 'Server: Stopped' })).toBeVisible();
  await expect(page.getByRole('heading', { name: 'The server is stopped' })).toBeVisible();
  await page.getByRole('button', { name: 'Launch' }).first().click();
  await expect(page.getByRole('status', { name: 'Server: Serving' })).toBeVisible({ timeout: 10_000 });
});

test.describe('loading', () => {
  test.use({ scenario: 'loading' });
  test('shows progress, the time left and Cancel', async ({ page }) => {
    await go(page, '#/serve');
    await expect(page.locator('main')).toContainText('Loading weights, 8.2 of 14.2 GB · about 40 s left');
    await expect(page.locator('main')).toContainText('the last load took 71 s');
    await page.getByRole('button', { name: 'Cancel' }).click();
    await expect(page.getByRole('status', { name: 'Server: Stopped' })).toBeVisible();
  });
});

test.describe('card timeout', () => {
  test.use({ scenario: 'card-timeout' });
  test('says what happened once, assertively, with the log line under Details', async ({ page }) => {
    await go(page, '#/serve');
    const alert = page.getByRole('alert');
    await expect(alert).toHaveCount(1);
    await expect(alert).toContainText('Card 1 did not answer within 1 s. Serving stopped.');
    await alert.getByText('Details').click();
    await expect(alert).toContainText('no ack after 1000 ms');
  });
});

test.describe('an engine without a floor', () => {
  test.use({ scenario: 'no-floor' });
  test('hides the floor instead of showing 0', async ({ page }) => {
    await go(page, '#/serve');
    await expect(page.locator('main')).toContainText('floor not measured by this engine');
    await expect(page.locator('main')).not.toContainText('× floor');
  });
});

test.describe('an engine without the additional fields', () => {
  test.use({ scenario: 'minimal' });
  test('leaves out what it does not know', async ({ page }) => {
    await go(page, '#/serve');
    await expect(page.getByRole('columnheader', { name: 'State' })).toBeVisible();
    await expect(page.getByRole('columnheader', { name: 'Client' })).toHaveCount(0);
    await expect(page.locator('main')).not.toContainText('parked prefix');
    await expect(page.locator('main')).not.toContainText('queue limit');
    await expect(page.locator('main')).not.toContainText(/undefined|NaN|null/);
  });
});

test.describe('live', () => {
  test.use({ scenario: 'serving' });
  test('redraws with each tick, about twice a second, and glides between values', async ({ page }) => {
    const changesIn4s = () =>
      page.evaluate(
        () =>
          new Promise<number>((resolve) => {
            let n = 0;
            // Every tile: one observer call per redraw that changed any of them, not only when the first tile's
            // rounded number happens to differ.
            const o = new MutationObserver(() => n++);
            for (const tile of document.querySelectorAll('main button.tile .v'))
              o.observe(tile, { characterData: true, childList: true, subtree: true });
            setTimeout(() => resolve(n), 4000);
          }),
      );
    // Without motion a value changes once per redraw: 500 ms apart.
    await page.emulateMedia({ reducedMotion: 'reduce' });
    await go(page, '#/serve');
    await page.waitForTimeout(1500);
    const still = await changesIn4s();
    expect(still).toBeGreaterThan(2);
    expect(still).toBeLessThanOrEqual(9);
    // With motion it glides there in frames.
    await page.emulateMedia({ reducedMotion: 'no-preference' });
    await go(page, '#/serve');
    await page.waitForTimeout(1500);
    expect(await changesIn4s()).toBeGreaterThan(still);
  });
});
