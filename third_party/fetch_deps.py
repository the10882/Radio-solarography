# -*- coding: utf-8 -*-
"""Скачивание win-64 пакетов rtl-sdr и libusb с conda-forge и распаковка
   заголовочных файлов / DLL / импорт-библиотек в third_party.
   Версии зафиксированы в PINNED; скачанное сверяется по SHA256 из API.
   ВНИМАНИЕ: MSVC runtime DLL (msvcp140.dll, vcruntime140*.dll), необходимые
   DLL-кам librtlsdr/libusb, скриптом НЕ скачиваются - их нужно положить
   в third_party\\Library\\bin вручную (например, из состава VC++ Redistributable).
   Автор: Згода Алексей Викторович (UB3DXV)."""
import hashlib
import io
import json
import os
import sys
import tarfile
import urllib.request
import zipfile

try:
    import zstandard
except ImportError:
    zstandard = None

BASE = os.path.dirname(os.path.abspath(__file__))

# Зафиксированные версии (совпадают с README)
PINNED = {
    "rtl-sdr": "2.0.3",
    "libusb":  "1.0.30",
}


def api(url):
    with urllib.request.urlopen(url, timeout=60) as r:
        return json.load(r)


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for blk in iter(lambda: f.read(1 << 20), b""):
            h.update(blk)
    return h.hexdigest()


def pick_win64(pkg):
    """Вернуть (dist, version): win-64 дистрибутив заданной (PINNED)
    или последней версии пакета."""
    ver = PINNED.get(pkg)
    if ver is None:
        info = api(f"https://api.anaconda.org/package/conda-forge/{pkg}")
        ver = info["latest_version"] if "latest_version" in info else info["versions"][-1]
    d = api(f"https://api.anaconda.org/release/conda-forge/{pkg}/{ver}")
    cands = [f for f in d["distributions"] if f["attrs"].get("subdir") == "win-64"]
    if not cands:
        raise RuntimeError(f"в release {pkg} {ver} нет win-64 дистрибутивов")
    cands.sort(key=lambda f: (f.get("version", ""), f["attrs"].get("build_number", 0)))
    return cands[-1], ver


def download_and_extract(dist, want_prefixes):
    url = "https:" + dist["download_url"] if dist["download_url"].startswith("//") else dist["download_url"]
    print("download:", url)
    zp = os.path.join(BASE, dist["basename"].replace("/", "_"))
    urllib.request.urlretrieve(url, zp)

    #- сверка SHA256 из API anaconda.org
    want = dist["attrs"].get("checksum_sha256")
    if want:
        got = sha256_file(zp)
        if got.lower() != want.lower():
            os.remove(zp)
            raise RuntimeError(f"SHA256 не совпал: ожидалось {want}, получено {got}")
        print("  sha256 OK")
    else:
        print("  ВНИМАНИЕ: в API нет SHA256 - проверка пропущена")

    #- .conda = zip c tar.zst внутри
    if zstandard is None:
        os.remove(zp)
        raise RuntimeError("нужен модуль zstandard: pip install zstandard")
    with zipfile.ZipFile(zp) as z:
        inner = [n for n in z.namelist() if n.endswith(".tar.zst")][0]
        raw = z.read(inner)
    data = zstandard.ZstdDecompressor().stream_reader(io.BytesIO(raw)).read()

    #- allowlist по префиксам + filter='data' на Python >= 3.12
    kwargs = {"filter": "data"} if sys.version_info >= (3, 12) else {}
    with tarfile.open(fileobj=io.BytesIO(data)) as tf:
        for m in tf.getmembers():
            if any(m.name.startswith(p) for p in want_prefixes):
                tf.extract(m, BASE, **kwargs)
                print("  extracted:", m.name)

    os.remove(zp)   #- скачанный архив в third_party не оставляем


for pkg, prefixes in [
    ("rtl-sdr", ["Library/include/rtl-sdr.h", "Library/lib/", "Library/bin/rtlsdr.dll",
                 "include/rtl-sdr.h", "lib/", "bin/rtlsdr.dll", "rtlsdr.dll"]),
    ("libusb",  ["Library/lib/libusb-1.0.lib", "Library/bin/libusb-1.0.dll",
                 "lib/libusb-1.0.dll.a", "bin/libusb-1.0.dll", "libusb-1.0.dll"]),
]:
    dist, ver = pick_win64(pkg)
    print("==", pkg, ver, dist["attrs"].get("build"))
    download_and_extract(dist, prefixes)

print("DONE")