"""Build a disposable uncompressed XP3 for coi-server.py --xp3."""
from pathlib import Path
from struct import pack
import sys
import zlib


def chunk(tag, data):
    return tag + pack("<Q", len(data)) + data


def build():
    return build_archive({
        "startup.tjs": Path(__file__).with_name("startup.tjs").read_bytes(),
        "membership.tjs": Path(__file__).with_name("membership.tjs").read_bytes(),
        "fixture.json": b'{"n":42}',
        "utf.tjs": '"日本語"'.encode(),
        "sjis.tjs": '"日本語"'.encode("cp932"),
    })


def build_archive(files):
    content = bytearray()
    index = bytearray()
    for name, data in files.items():
        n = len(data)
        info = pack("<IQQH", 0, n, n, len(name)) + name.encode("utf-16le")
        segment = pack("<IQQQ", 0, 19 + len(content), n, n)
        index += chunk(b"File", chunk(b"info", info) + chunk(b"segm", segment)
                       + chunk(b"adlr", pack("<I", zlib.adler32(data))))
        content += data
    return (b"XP3\r\n \n\x1a\x8bg\x01" + pack("<Q", 19 + len(content))
            + content + pack("<BQ", 0, len(index)) + index)


if __name__ == "__main__":
    with open(sys.argv[1], "xb") as output:
        output.write(build())
