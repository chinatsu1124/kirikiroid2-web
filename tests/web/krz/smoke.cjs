// Serve fixture.py's output with coi-server.py --xp3. Requires Chrome and playwright-core.
const assert = require('node:assert/strict');
const { chromium } = require('playwright-core');

async function run(browser, compat, diag) {
    const url = new URL(process.argv[2] || 'http://localhost:8080/?xp3=/data.xp3');
    if (compat) url.searchParams.set('krzCompat', '1');
    if (diag) url.searchParams.set('krzDiag', '1');
    const page = await browser.newPage({ serviceWorkers: 'block' });
    try {
        const output = page.waitForEvent('console', {
            predicate: msg => msg.text().includes('canLink=') && !msg.text().includes('[krkr-startup]')
        });
        const [message] = await Promise.all([output, page.goto(url.href)]);
        const lines = message.text().trim().split(/\r?\n/);
        const expected = compat ? [
            'canLink=Object', 'fstat=Object', 'json=Object', 'registered=1', 'unknown=0',
            'unchanged=1', 'size=8', 'utf=日本語', 'sjis=日本語',
            'in=1:1:0:present', 'in=1:1:0:present', 'roundtrip=1:0:null:3.5:日',
            'extended=3', 'storage=42', 'utf8=42', 'saved=日', 'invalid=rejected'
        ] : ['canLink=undefined', 'fstat=undefined', 'json=undefined'];
        assert.deepEqual(lines.slice(1), expected);
        if (diag) await page.waitForFunction(() => globalThis.krkrStartupDiagnostics?.phase === 'end');
        const preflight = await page.evaluate(() => globalThis.krkrPreflight);
        assert.ok(preflight.entry.endsWith('.xp3'));
        assert.equal(preflight.xp3Count, 1);
        assert.equal(preflight.registryChecked, true);
        assert.deepEqual(preflight.checks, []);
        const report = await page.evaluate(() => globalThis.krkrStartupDiagnostics);
        if (diag) {
            assert.equal(report.krzCompat, compat);
            assert.deepEqual(report.preflight, preflight);
            assert.deepEqual(report.entryIndex, {
                entries: 5, tjs: 4, ks: 0, startup: true, initialize: false
            });
            assert.equal(report.reportedFailure, undefined);
            assert.ok(report.events.some(e => e.kind === 'tjs-text' && e.detail.endsWith('startup.tjs')));
            assert.equal(report.events.some(e => e.kind === 'tjs-bytecode' &&
                e.detail === 'membership.bin'), compat);
            for (const [kind, detail] of [['missing-storage', 'missing-smoke.tjs'],
                ['missing-plugin', 'missing-smoke.dll'], ['missing-member', 'missingSmoke']]) {
                assert.ok(report.events.some(e => e.kind === kind && e.detail === detail), kind);
            }
        } else assert.equal(report, undefined);
        console.log('PASS', url.href);
    } finally {
        await page.close();
    }
}

(async () => {
    const browser = await chromium.launch({ channel: 'chrome', args: ['--enable-gpu'] });
    try {
        for (const compat of [false, true])
            for (const diag of [false, true]) await run(browser, compat, diag);
    } finally {
        await browser.close();
    }
})().catch(e => { console.error(e); process.exitCode = 1; });
