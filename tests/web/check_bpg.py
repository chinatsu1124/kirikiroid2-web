"""Test BPG via the actual Web engine using the pinned decoder's example images."""
from pathlib import Path
from urllib.parse import urlsplit

from playwright.sync_api import sync_playwright
from krz.fixture import build_archive

STARTUP = br"""
var result = "";
try {
    var h = Bitmap.loadHeader("bg.png");
    var a = Bitmap.loadHeader("face.tlg");
    result += h.width + "," + h.height + "," + h.bpp + ";";
    result += a.width + "," + a.height + "," + a.bpp + ";";
    var bg = new Bitmap("bg.png");
    var face = new Bitmap("face.tlg");
    result += bg.getPixel(0,0) + "," + bg.getMaskPixel(0,0) + ";";
    result += face.getMaskPixel(0,0) + "," + face.getMaskPixel(75,75) + ";";
    var masked = new Bitmap("masked.bpg");
    result += masked.getMaskPixel(0,0) + "," + masked.getMaskPixel(128,128) + ";";
    try { bg.load("bad.jpg"); } catch(e) { result += "rejected"; }
} catch(e) { result += "error=" + e.message; }
System.inform("BPG_RESULT=" + result);
"""


def main():
    build = Path('out/web/release')
    examples = build / '_deps/web_bpg-src/html'
    photo = (examples / 'lena512color.bpg').read_bytes()
    clock = (examples / 'clock.bpg').read_bytes()
    xp3 = build_archive({'startup.tjs': STARTUP, 'bg.png': photo, 'face.tlg': clock,
                         'masked.bpg': photo, 'masked_m.bpg': photo, 'bad.jpg': photo[:16]})

    def serve(route):
        url = urlsplit(route.request.url)
        headers = {'Cross-Origin-Opener-Policy': 'same-origin',
                   'Cross-Origin-Embedder-Policy': 'require-corp'}
        if url.hostname == 'localhost' and url.path == '/data.xp3':
            route.fulfill(body=xp3, headers=headers)
        elif url.hostname == 'localhost' and url.path in (
                '/index.html', '/index.js', '/index.wasm', '/vlfs.js', '/assets.zip'):
            route.fulfill(path=build / url.path[1:], headers=headers)
        else:
            route.abort()

    with sync_playwright() as pw:
        browser = pw.chromium.launch(args=['--enable-unsafe-swiftshader'])
        try:
            page = browser.new_page(service_workers='block')
            page.route('**/*', serve)
            errors = []
            page.on('pageerror', lambda error: errors.append(str(error)))
            with page.expect_console_message(predicate=lambda m: 'BPG_RESULT=' in m.text,
                                             timeout=30000) as message:
                page.goto('http://localhost/index.html?xp3=/data.xp3', wait_until='commit')
            result = message.value.text.split('BPG_RESULT=')[-1].strip()
            # Reference RGB (232, 140, 119) in the Web bitmap's little-endian
            # RGBA layout. Check two mask rows to catch missing row commits.
            expected = f'512,512,24;150,150,32;{0x778ce8},255;0,255;157,167;rejected'
            if errors or result != expected:
                raise AssertionError((result, errors))
            print('BPG OK')
        finally:
            browser.close()


if __name__ == '__main__':
    main()
