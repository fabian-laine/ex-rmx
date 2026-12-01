# SPDX-FileCopyrightText: 2026 ex-rmx contributors
# SPDX-License-Identifier: AGPL-3.0-or-later
"""Downloads freely licensed vocal material and writes manifests.

- ccMixter a cappellas, CC BY (2.5/3.0/4.0) and CC0 only, with a per-file
  attribution list (required by CC BY);
- VocalSet (CC BY 4.0, Zenodo 1193957);
- LibriTTS-R train-clean-100 (CC BY 4.0, OpenSLR 141), spoken word.

ShareAlike, NonCommercial and NoDerivatives material is never downloaded.
"""

import argparse
import csv
import json
import re
import subprocess
import time
import urllib.parse
import urllib.request
from pathlib import Path

import soundfile as sf

UA = "ex-rmx-dataset-builder/0.1"
AUDIO_EXT = {".mp3", ".flac", ".wav", ".ogg"}


def get(url: str, retries: int = 4) -> bytes:
    for i in range(retries):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": UA})
            with urllib.request.urlopen(req, timeout=120) as r:
                return r.read()
        except Exception as e:  # noqa: BLE001
            if i == retries - 1:
                raise
            time.sleep(5 * (i + 1))
    raise RuntimeError("unreachable")


def license_id(url: str) -> str | None:
    u = url.lower()
    if "publicdomain/zero" in u:
        return "CC0-1.0"
    m = re.search(r"licenses/by/(\d\.\d)", u)
    if m:  # plain BY only: by-sa, by-nc, by-nd do not match this pattern
        return f"CC-BY-{m.group(1)}"
    return None


def manifest_line(path: Path, stem: str, lic: str, source: str, group: str) -> str | None:
    try:
        info = sf.info(path)
    except Exception:  # noqa: BLE001
        return None
    if info.frames < info.samplerate:  # < 1 s
        return None
    return json.dumps({"path": str(path), "stem": stem, "license": lic, "source": source, "group": group,
                       "frames": info.frames, "sr": info.samplerate})


def fetch_ccmixter(out: Path, manifest, max_files: int):
    dest = out / "ccmixter"
    dest.mkdir(parents=True, exist_ok=True)
    attribution = open(out / "ccmixter_ATTRIBUTION.csv", "w", newline="")
    w = csv.writer(attribution)
    w.writerow(["file", "title", "artist", "url", "license"])
    seen, count = set(), 0
    for lic_query in ("by", "pd"):
        offset = 0
        while count < max_files:
            q = urllib.parse.urlencode({"tags": "acappella", "lic": lic_query, "f": "json", "limit": 15, "offset": offset})
            text = get(f"https://ccmixter.org/api/query?{q}").decode("utf-8", "replace")
            uploads = json.loads(text, strict=False) if text.strip() else []
            if not uploads:
                break
            offset += len(uploads)
            for up in uploads:
                lic = license_id(up.get("license_url", ""))
                if lic is None:
                    continue
                files = [f for f in up.get("files", []) if Path(f.get("file_name", "")).suffix.lower() in AUDIO_EXT]
                tagged = [f for f in files if (f.get("file_extra") or {}).get("type") == "pella"
                          or "acappella" in str((f.get("file_extra") or {}).get("ccud", ""))]
                chosen = tagged or (files if len(files) == 1 else [])
                for f in chosen:
                    key = f.get("file_id")
                    if key in seen or not f.get("download_url"):
                        continue
                    seen.add(key)
                    path = dest / f"{up['upload_id']}_{key}{Path(f['file_name']).suffix.lower()}"
                    if not path.exists():
                        try:
                            path.write_bytes(get(f["download_url"]))
                        except Exception as e:  # noqa: BLE001
                            print("skip", f["download_url"], e)
                            continue
                        time.sleep(0.5)  # be gentle with a community-run server
                    line = manifest_line(path, "vocals", lic, "ccmixter", f"ccmixter-{up['upload_id']}")
                    if line:
                        manifest.write(line + "\n")
                        w.writerow([path.name, up.get("upload_name"), up.get("user_real_name") or up.get("user_name"),
                                    up.get("file_page_url"), up.get("license_url")])
                        count += 1
            print(f"ccmixter[{lic_query}] offset {offset}: {count} files", flush=True)
            time.sleep(1.0)
    attribution.close()


def fetch_archive(url: str, dest: Path):
    dest.mkdir(parents=True, exist_ok=True)
    if url.endswith(".zip") or "zip" in url:
        tmp = dest / "download.zip"
        subprocess.run(["curl", "-fsSL", "--retry", "5", "-A", UA, "-o", str(tmp), url], check=True)
        subprocess.run(["unzip", "-q", "-o", str(tmp), "-d", str(dest)], check=True)
        tmp.unlink()
    else:
        subprocess.run(f"curl -fsSL --retry 5 -A '{UA}' '{url}' | tar xz -C '{dest}'", shell=True, check=True)


def zenodo_files(record: int):
    d = json.loads(get(f"https://zenodo.org/api/records/{record}").decode(), strict=False)
    lic = (d.get("metadata", {}).get("license") or {}).get("id", "")
    return lic, [(f["key"], f["links"]["self"]) for f in d.get("files", [])]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out", type=Path)
    ap.add_argument("manifests", type=Path)
    ap.add_argument("--only", nargs="*", default=["ccmixter", "vocalset", "libritts"])
    ap.add_argument("--max-ccmixter", type=int, default=5000)
    args = ap.parse_args()
    args.manifests.mkdir(parents=True, exist_ok=True)

    if "vocalset" in args.only:
        lic, files = zenodo_files(1193957)
        assert lic.lower() == "cc-by-4.0", f"VocalSet license changed: {lic}"
        dest = args.out / "vocalset"
        for key, url in files:
            if key.lower().endswith(".zip"):
                fetch_archive(url, dest)
        with open(args.manifests / "vocals_vocalset.jsonl", "w") as m:
            for p in sorted(dest.rglob("*.wav")):
                line = manifest_line(p, "vocals", "CC-BY-4.0", "vocalset", "vocalset-" + p.parent.name)
                if line:
                    m.write(line + "\n")
        print("vocalset done", flush=True)

    if "libritts" in args.only:
        dest = args.out / "libritts_r"
        fetch_archive("https://www.openslr.org/resources/141/train_clean_100.tar.gz", dest)
        with open(args.manifests / "vocals_libritts.jsonl", "w") as m:
            for p in sorted(dest.rglob("*.wav")):
                line = manifest_line(p, "vocals", "CC-BY-4.0", "libritts_r", "libritts-" + p.parent.parent.name)
                if line:
                    m.write(line + "\n")
        print("libritts done", flush=True)

    if "ccmixter" in args.only:
        with open(args.manifests / "vocals_ccmixter.jsonl", "w") as m:
            fetch_ccmixter(args.out, m, args.max_ccmixter)
        print("ccmixter done", flush=True)


if __name__ == "__main__":
    main()
