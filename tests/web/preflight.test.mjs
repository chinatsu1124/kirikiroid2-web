import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import vm from 'node:vm';

function inventory(files) {
    const context = vm.createContext({ window: {}, console, Uint8Array });
    vm.runInContext(readFileSync(new URL('../../platforms/web/vlfs.js', import.meta.url), 'utf8'), context);
    const fs = context.window.VLFS;
    for (const path of files) fs.registerRemote(path, 'https://invalid.example/', 99, true);
    return fs; // No fetch or FileReader in this context.
}

test('preflight scopes metadata and compares module names without opening files', () => {
    const fs = inventory(['/游戏/DATA.xp3', '/游戏/Patch.xp3', '/游戏/data.xp3.sig',
        '/游戏/Win.exe', '/游戏/PluGin/JSON.DLL', '/游戏/System/A.TPM',
        '/游戏/Steam_api64.dll', '/游戏/backup/other.dll', '/other/foo.tpm']);
    const r = fs.preflight('游戏\\data.xp3');
    assert.equal(r.entry, '/游戏/DATA.xp3');
    assert.equal(r.xp3Count, 2);
    assert.equal(r.signatureCount, 1);
    assert.equal(r.modules.length, 3);
    assert.equal(r.registryChecked, false);
    assert.ok(r.modules.every(m => m.registered === null));
    fs.checkModules(r, ['json.dll']);
    assert.equal(r.registryChecked, true);
    assert.deepEqual([...r.checks], ['verify-tpm-support', 'verify-native-environment',
        'verify-plugin-usage']);
    assert.equal(r.modules.find(m => m.registered).name, 'json.dll');
    assert.equal(r.modules.find(m => m.autoload).name, 'a.tpm');
    assert.deepEqual([...r.signals].sort(), ['native-autoload', 'signature-files',
        'steam-components', 'windows-executable']);
    assert.equal(fs._fds.size, 0);
    assert.equal(fs._blockCache.size, 0);
});

test('loose scripts and XP3-only projects remain unclassified', () => {
    const fs = inventory(['/data.xp3', '/loose/Startup.tjs', '/loose/system/Initialize.tjs']);
    assert.deepEqual([...fs.preflight('/loose').scripts], ['startup.tjs', 'system/initialize.tjs']);
    assert.equal(fs.preflight('/data.xp3').signals.length, 0);
    assert.ok(fs.preflight('/missing.xp3').signals.includes('entry-not-indexed'));
    fs.registerRemote('/empty.xp3', 'https://invalid.example/', 0, true);
    assert.ok(fs.preflight('/empty.xp3').signals.includes('empty-entry'));
});

test('limits detail while still reporting later native autoload signals', () => {
    const fs = inventory(Array.from({length: 130}, (_, i) => '/' + i + '.dll').concat('/late.tpm'));
    const r = fs.preflight('/');
    assert.equal(r.modules.length, 128);
    assert.equal(r.omitted, 3);
    assert.ok(r.signals.includes('inventory-truncated'));
    assert.ok(r.signals.includes('native-autoload'));
});
