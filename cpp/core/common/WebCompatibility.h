#pragma once

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/threading.h>

// Read once on the browser thread before the VM and its workers start.
// Do not infer the runtime from a file extension or advertise the KRZ VM.
namespace WebCompatibility {
inline bool krz = false;
inline bool diagnostics = false;

inline void begin() {
    const auto flags = EM_ASM_INT({
        const params = new URLSearchParams(location.search);
        const compat = params.get('krzCompat') === '1';
        const diag = params.get('krzDiag') === '1';
        if (diag) {
            globalThis.krkrStartupDiagnostics = ({
                krzCompat: compat, phase: 'init', events: [], dropped: 0,
                preflight: globalThis.krkrPreflight || null
            });
        }
        return (compat ? 1 : 0) | (diag ? 2 : 0);
    });
    krz = flags & 1;
    diagnostics = flags & 2;
}

// Record observed failures, including exceptions later handled by TJS.
// Keep the first events and the final outcome, never file contents.
inline void record(const char *kind, const char16_t *detail = nullptr) {
    if(!diagnostics || !emscripten_is_main_runtime_thread()) return;
    EM_ASM({
        const report = globalThis.krkrStartupDiagnostics;
        if (!report || report.phase === 'end' || report.phase === 'failed' || report.phase === 'aborted') return;
        const kind = UTF8ToString($0);
        let detail = '';
        if ($1) {
            const start = $1 >>> 1;
            for (let i = start; i < start + 384 && HEAPU16[i]; ++i)
                detail += String.fromCharCode(HEAPU16[i]);
        }
        // A game can display a failure and return normally. Keep that
        // observation separate from the VM phase, even if the log is full.
        if (kind === 'dialog' && detail.trimStart().toLowerCase().startsWith('startup failed:'))
            report.reportedFailure = detail;
        if (kind === 'phase') report.phase = detail;
        const entries = report.events;
        if (entries.length >= 128 && kind !== 'phase' && kind !== 'exception') {
            report.dropped++;
            return;
        }
        const last = entries[entries.length - 1];
        if (last && last.phase === report.phase && last.kind === kind && last.detail === detail) {
            last.count++;
            return;
        }
        const entry = ({phase: report.phase, kind, detail, count: 1});
        entries.push(entry);
        console.info('[krkr-startup] ' + JSON.stringify(entry));
    }, kind, detail);
}

// Always-on lifecycle signal for the hosting page: "started", "dialog",
// "failed" and "exit". The page owns the wording and the recovery actions.
inline void notify(const char *state, const char16_t *detail = nullptr, int code = 0) {
    if(!emscripten_is_main_runtime_thread()) return;
    EM_ASM({
        let message = '';
        if ($1) {
            const start = $1 >>> 1;
            for (let i = start; i < start + 2000 && HEAPU16[i]; ++i)
                message += String.fromCharCode(HEAPU16[i]);
        }
        try {
            globalThis.dispatchEvent(new CustomEvent('krkr-state', ({
                detail: ({ state: UTF8ToString($0), message, code: $2 })
            })));
        } catch (error) { console.error('[krkr-state]', error); }
    }, state, detail, code);
}
}
#endif
