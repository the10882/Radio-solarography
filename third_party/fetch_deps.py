# -*- coding: utf-8 -*-
"""Скачивание win-64 пакетов rtl-sdr и libusb с conda-forge и распаковка
   заголовочных файлов / DLL / импорт-библиотек в third_party.
   Автор: Згода Алексей Викторович (UB3DXV)."""
import json
import os
import urllib.request

BASE = os.path.dirname(os.path.abspath(__file__))

def api(url):
    with urllib.request.urlopen(url, timeout=60) as r:
        return json.load(r)

def latest_win64(pkg):
    info = api(f"https://api.anaconda.org/package/conda-forge/{pkg}")
    ver = info["latest_version"] if "latest_version" in info else info["versions"][-1]
    d = api(f"https://api.anaconda.org/release/conda-forge/{pkg}/{ver}")
    cands = [f for f in d["distributions"] if f["attrs"].get("subdir") == "win-64"]
    cands.sort(key=lambda f: (f.get("version", ""), f["attrs"]["build_number"]))
    return cands[-1]

def download_and_extract(dist, want_prefixes):
    url = "https:" + dist["download_url"] if dist["download_url"].startswith("//") else dist["download_url"]
    print("download:", url)
    urllib.request.urlretrieve(url, os.path.join(BASE, dist["basename"].replace("/", "_")))
    # .conda = zip c tar.zst внутри
    import zipfile, io, tarfile
    try:
        import zstandard
    except ImportError:
        zstandard = None
    zp = os.path.join(BASE, dist["basename"].replace("/", "_"))
    with zipfile.ZipFile(zp) as z:
        inner = [n for n in z.namelist() if n.endswith(".tar.zst")][0]
        raw = z.read(inner)
    if zstandard is not None:
        data = zstandard.ZstdDecompressor().stream_reader(io.BytesIO(raw)).read()
    else:
        raise RuntimeError("нужен модуль zstandard: pip install zstandard")
    with tarfile.open(fileobj=io.BytesIO(data)) as tf:
        for m in tf.getmembers():
            if any(m.name.startswith(p) for p in want_prefixes):
                tf.extract(m, BASE)
                print("  extracted:", m.name)

for pkg, prefixes in [
    ("rtl-sdr", ["Library/include/rtl-sdr.h", "Library/lib/", "Library/bin/rtlsdr.dll",
                 "include/rtl-sdr.h", "lib/", "bin/rtlsdr.dll", "rtlsdr.dll"]),
    ("libusb",  ["Library/lib/libusb-1.0.lib", "Library/bin/libusb-1.0.dll",
                 "lib/libusb-1.0.dll.a", "bin/libusb-1.0.dll", "libusb-1.0.dll"]),
]:
    dist = latest_win64(pkg)
    print("==", pkg, dist.get("version"), dist["attrs"]["build"])
    download_and_extract(dist, prefixes)

print("DONE")