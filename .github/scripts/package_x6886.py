#!/usr/bin/env python3
"""Package the independent shell module in CI, without an Android toolchain."""
import hashlib
from pathlib import Path
import re
import zipfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "variants/x6886"


def main():
    for hook in ("service.sh", "post-fs-data.sh", "post-mount.sh", "boot-completed.sh", "system.prop"):
        if (SOURCE / hook).exists():
            raise ValueError(f"automatic boot payload is forbidden: {hook}")
    metadata = dict(line.split("=", 1) for line in (SOURCE / "module.prop").read_text().splitlines()
                    if "=" in line)
    version = metadata["version"]
    if not re.fullmatch(r"v[0-9]+\.[0-9]+\.[0-9]+", version):
        raise ValueError("invalid module version")
    destination = ROOT / "dist" / f"YinZero-X6886-Extreme-{version}.zip"
    destination.parent.mkdir(exist_ok=True)
    with zipfile.ZipFile(destination, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for path in sorted(SOURCE.rglob("*")):
            if not path.is_file():
                continue
            data = path.read_bytes()
            data.decode("utf-8")  # Reject binary payloads and accidental generated artifacts.
            if path.is_symlink() or path.suffix in {".c", ".so", ".pyc"}:
                raise ValueError(f"unexpected payload: {path}")
            name = path.relative_to(SOURCE).as_posix()
            info = zipfile.ZipInfo(name, date_time=(2026, 1, 1, 0, 0, 0))
            info.create_system = 3
            executable = path.suffix == ".sh" or path.name in {"update-binary", "logcat"}
            info.external_attr = (0o100755 if executable else 0o100644) << 16
            info.compress_type = zipfile.ZIP_DEFLATED
            archive.writestr(info, data)
    with zipfile.ZipFile(destination) as archive:
        assert archive.testzip() is None
        assert "module.prop" in archive.namelist() and "common.sh" in archive.namelist()
        assert not any(name.startswith("bin/") for name in archive.namelist())
    checksum = hashlib.sha256(destination.read_bytes()).hexdigest()
    destination.with_suffix(".zip.sha256").write_text(f"{checksum}  {destination.name}\n")
    print(destination)


if __name__ == "__main__":
    main()
