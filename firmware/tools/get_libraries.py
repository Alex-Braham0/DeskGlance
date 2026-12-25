"""Fetches the two libraries we use, at fixed versions, into firmware/libraries:  .venv/Scripts/python firmware/tools/get_libraries.py
Run it once after getting the project. Each file must match its fingerprint. Running it again does nothing."""
import hashlib, io, shutil, sys, urllib.request, zipfile
from pathlib import Path

TO = Path(__file__).resolve().parent.parent / "libraries"
LIBRARIES = {  # folder: version, address, SHA-256
    "ArduinoJson": ("7.4.3", "https://github.com/bblanchon/ArduinoJson/releases/download/v7.4.3/ArduinoJson-v7.4.3.h",
                    "ab5fbb8268b846b5f4bc5a5fee11bb2c96f7b8b846f5bef6540afb6a9cc76a5b"),
    "espressif__mdns": ("1.16.1", "https://components-file.espressif.com/components/espressif/mdns/1.16.1/espressif__mdns-v1.16.1.zip",
                        "c81ae1498ef14b7dbd071e134702948f047dbfae9e38a38411de2721a16dcf4e"),
}

for name, (version, address, fingerprint) in LIBRARIES.items():
    folder, note = TO / name, TO / f"{name}.version"
    if folder.is_dir() and note.is_file() and note.read_text() == fingerprint:
        print(f"{name} {version}: already here")
        continue
    data = urllib.request.urlopen(address, timeout=60).read()
    if hashlib.sha256(data).hexdigest() != fingerprint:
        sys.exit(f"{name}: the download isn't the file we expect, so it wasn't used")
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)
    if address.endswith(".zip"):
        zipfile.ZipFile(io.BytesIO(data)).extractall(folder)
    else:
        (folder / f"{name}.h").write_bytes(data)
    note.write_text(fingerprint)
    print(f"{name} {version}: fetched")
