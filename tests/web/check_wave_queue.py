"""Exercise the KR2 Web sound dispatcher with the SDK's real pthread queues.

Requires the engine's emsdk, Python Playwright and Chromium. No game or audio files are needed.
"""
import argparse
from pathlib import Path
import subprocess
import tempfile

HARNESS = r"""
#include <atomic>
#include <cstdlib>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <emscripten.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>

DISPATCHER

std::mutex buffers;
std::atomic<bool> scheduling{false};
std::atomic<bool> serviced{false};

int main() {
    std::thread([] {
        std::lock_guard<std::mutex> lock(buffers);
        TVPDispatchWaveSoundMain([] {
            if (!emscripten_is_main_runtime_thread()) std::abort();
            scheduling = true;
            std::lock_guard<std::mutex> lock(buffers);
            if (!serviced) std::abort();
            EM_ASM({ console.log("wave queue OK"); });
        });
        // The mixer needs a synchronous runtime call before it can release
        // the lock. Make sure the main thread is inside the callback first.
        while (!scheduling) std::this_thread::yield();
        if (!emscripten_proxy_sync(emscripten_proxy_get_system_queue(),
                                   emscripten_main_runtime_thread_id(),
                                   [](void *) { serviced = true; }, nullptr))
            std::abort();
    }).detach();
    emscripten_exit_with_live_runtime();
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('wave_impl', type=Path, help='engine cpp/core/sound/win32/WaveImpl.cpp')
    args = parser.parse_args()
    source = args.wave_impl.read_text(encoding='utf-8')
    start = source.index('void TVPRunWaveSoundMainContinuation(')
    end = source.index('void TVPReleaseWaveSoundOwnerOnMain(', start)
    with tempfile.TemporaryDirectory() as folder:
        code = Path(folder) / 'check.cpp'
        code.write_text(HARNESS.replace('DISPATCHER', source[start:end]), encoding='utf-8')
        subprocess.run(['em++', 'check.cpp', '-O2', '-pthread', '-sPTHREAD_POOL_SIZE=1',
                        '-sEXIT_RUNTIME=0', '-sENVIRONMENT=web,worker', '-o', 'check.js'],
                       cwd=folder, check=True)
        from playwright.sync_api import sync_playwright
        from playwright.sync_api import TimeoutError as PlaywrightTimeout

        def serve(route):
            name = route.request.url.rsplit('/', 1)[-1]
            headers = {'Cross-Origin-Opener-Policy': 'same-origin',
                       'Cross-Origin-Embedder-Policy': 'require-corp'}
            if name == 'index.html':
                route.fulfill(body='<script src="check.js"></script>',
                              content_type='text/html', headers=headers)
            elif name in ('check.js', 'check.wasm'):
                route.fulfill(path=Path(folder) / name, headers=headers)
            else:
                route.abort()

        with sync_playwright() as pw:
            browser = pw.chromium.launch()
            page = browser.new_page()
            page.route('**/*', serve)
            page.on('pageerror', lambda error: print(error))
            try:
                with page.expect_console_message(
                        predicate=lambda m: m.text == 'wave queue OK', timeout=6000):
                    page.goto('http://localhost/index.html', wait_until='commit')
            except PlaywrightTimeout:
                raise SystemExit('Timed out waiting for the mixer and the main thread')
            finally:
                browser.close()
            print('wave queue OK')


if __name__ == '__main__':
    main()
