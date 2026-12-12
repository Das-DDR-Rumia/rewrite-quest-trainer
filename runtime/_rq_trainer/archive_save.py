"""Apply collection globals to the isolated profile without changing read.sav."""
import argparse
import hashlib
import os
import shutil
import struct
import tempfile
from datetime import datetime
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
PROFILE = ROOT / "save_lab_en"
BACKUP = HERE / "backups" / "archive-baseline"
STOCK = ROOT / "savedata_en"
EXE = ROOT / "SiglusEngine_RQArchive.exe"
STOCK_HASH = "7c5d2d5b8d5f7eda156cbbe40c04f2967b1f06573b88bf09f5e1d1be57b77335"
ARCHIVE_HASH = "ddd051abe21b3b6bb52d6e14b3bc14c850253aa8808b6a0941b483af9f1fc94c"

try:
    from siglus_ssu import cgm, sav
except ImportError as error:
    (HERE / "archive_save_error.log").write_text(
        "Install siglus-ssu==0.5.10 with the Python selected in rq_trainer.ini.\n",
        encoding="utf-8",
    )
    raise SystemExit(1) from error


def digest(data):
    return hashlib.sha256(data).hexdigest()


def list_saves(source):
    return sorted(path for path in source.iterdir()
                  if path.is_file() and not path.is_symlink()
                  and path.suffix.lower() in {".sav", ".bmp", ".ini"})


def save_hashes(source):
    return {path.name: digest(path.read_bytes()) for path in list_saves(source)}


def copy_saves(source, destination):
    before = save_hashes(source)
    if not {"global.sav", "read.sav"} <= before.keys():
        raise ValueError("No complete English-language save directory was found")
    for name in before:
        shutil.copy2(source / name, destination / name)
    if before != save_hashes(source) or before != save_hashes(destination):
        raise ValueError("Save files changed while preparing the copy. Retry after leaving the save menu.")


def initialize_profile():
    if not EXE.exists():
        raw = (ROOT / "SiglusEngine_SteamEN.exe").read_bytes()
        if digest(raw) != STOCK_HASH:
            raise ValueError("Unsupported Steam executable")
        old, new = [name.encode("utf-16-le") for name in ("savedata_en", "save_lab_en")]
        if raw.count(old) != 1:
            raise ValueError("Unexpected save-path layout")
        archive = raw.replace(old, new, 1)
        if digest(archive) != ARCHIVE_HASH:
            raise ValueError("The isolated executable did not match the verified build")
        replace_file(EXE, archive)
    elif digest(EXE.read_bytes()) != ARCHIVE_HASH:
        raise ValueError("Existing isolated executable did not match the verified build")
    if not BACKUP.exists():
        BACKUP.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="baseline-", dir=BACKUP.parent) as tmp:
            pending = Path(tmp) / "saves"
            pending.mkdir()
            copy_saves(STOCK, pending)
            pending.rename(BACKUP)
    if not PROFILE.exists():
        reset_profile()


def patch_global(original, flags):
    meta = sav._parse_global_for_patch(original)
    raw = bytearray(meta["raw"])
    layout = meta["payload_layout"]
    changed = set()

    def set_word(section, i, value, mask=0xFFFFFFFF):
        region = layout[section]
        if not 0 <= i < region["count"]:
            raise ValueError(f"{section}[{i}]")
        offset = region["data_offset"] + 4 * i
        old = struct.unpack_from("<I", raw, offset)[0]
        struct.pack_into("<I", raw, offset, (old & ~mask) | value)
        changed.update(range(offset, offset + 4))

    if flags & 1:
        gallery = cgm.decode_cgm((ROOT / "dat" / "mode.cgm").read_bytes())
        ids = {entry[1] for entry in gallery["entries"]}
        if not gallery["ok"] or len(ids) != 96:
            raise ValueError("Unexpected gallery table")
        for i in ids:
            set_word("cg_table", i, 1, 1)
    if flags & 2:
        for i in range(1, 284):
            bit = 18880 + i
            set_word("Z", bit // 32, 1 << (bit % 32), 1 << (bit % 32))
    if flags & 4:
        for i in range(1, 62):
            bit = 19520 + i
            set_word("Z", bit // 32, 1 << (bit % 32), 1 << (bit % 32))
    if flags & 8:
        for i in range(23):
            bit = 2 * (25696 + i)
            set_word("G", bit // 32, 1 << (bit % 32), 3 << (bit % 32))
    packed = sav._pack_tnm_data(bytes(raw))
    result = struct.pack("<III", meta["major"], meta["minor"], len(packed)) + packed
    decoded = sav._parse_global_for_patch(result)["raw"]
    if decoded != bytes(raw) or any(a != b and i not in changed
                                     for i, (a, b) in enumerate(zip(decoded, meta["raw"]))):
        raise ValueError("Global save verification failed")
    return result


def replace_file(path, data):
    fd, temporary = tempfile.mkstemp(prefix=path.name + ".", dir=path.parent)
    pending = Path(temporary)
    try:
        with os.fdopen(fd, "wb") as file:
            file.write(data)
            file.flush()
            os.fsync(file.fileno())
        os.replace(pending, path)
    finally:
        pending.unlink(missing_ok=True)


def snapshot_read_flags():
    source = PROFILE if PROFILE.is_dir() else STOCK
    data = sav.parse_read_sav((source / "read.sav").read_bytes())
    flags = data["flags"]
    scenes = [f"seen09100_f{i:02}" for i in range(1, 12)]
    output = "".join("".join("1" if value else "0" for value in flags[name]) + "\n"
                     for name in scenes)
    replace_file(HERE / "archive_read_flags.txt", output.encode("ascii"))


def reset_profile():
    name = datetime.now().strftime("profile-%Y%m%d-%H%M%S-%f")
    retired = HERE / "backups" / name
    pending = Path(tempfile.mkdtemp(prefix=".save_lab_", dir=ROOT))
    try:
        copy_saves(BACKUP, pending)
        if PROFILE.exists():
            PROFILE.rename(retired)
        try:
            pending.rename(PROFILE)
        except OSError:
            if retired.exists():
                retired.rename(PROFILE)
            raise
    finally:
        if pending.is_dir():
            shutil.rmtree(pending)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("action", choices=("apply", "status", "reset", "verify"))
    parser.add_argument("flags", nargs="?", type=int, default=0, choices=range(16))
    args = parser.parse_args()
    if args.action == "verify":
        original = ((BACKUP if BACKUP.is_dir() else STOCK) / "global.sav").read_bytes()
        for flags in range(1, 16):
            assert patch_global(original, flags)
        return
    if PROFILE.resolve() != ROOT / "save_lab_en" or PROFILE.is_symlink():
        raise ValueError("Isolated profile path failed validation")
    if args.action == "reset":
        if not BACKUP.is_dir():
            raise ValueError("Create the isolated profile first")
        reset_profile()
    if args.action == "apply":
        initialize_profile()
    if args.action == "apply" and args.flags:
        path = PROFILE / "global.sav"
        original = path.read_bytes()
        patched = patch_global(original, args.flags)
        if patched != original:
            replacement = HERE / "backups" / ("global-" + datetime.now().strftime("%Y%m%d-%H%M%S-%f") + ".sav")
            replace_file(replacement, original)
            replace_file(path, patched)
    snapshot_read_flags()


if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        (HERE / "archive_save_error.log").write_text(str(error) + "\n", encoding="utf-8")
        raise
