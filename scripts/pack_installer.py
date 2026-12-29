# SPDX-License-Identifier: AGPL-3.0-or-later
# Copyright (C) 2026 MusikaAudio

"""Deterministic payload packer and verifier for Musika Studio Setup (Windows x64).

Subcommands:
  --generate-demos <dir>
      Runs tools/generate_midnight_ballroom.py, generate_pixel_plains.py, and
      generate_voidquake.py, redirecting output strictly into <dir> without
      creating or modifying samples/.

  --pack --stub <MusikaSetup.exe> --version <X.Y.Z>
         --musika-exe <path> --maintenance-exe <path> --output-dir <dir>
         [--runtime-dir <dir>] [--extra-file <src>=<dest> ...] [--demos-dir <dir>]
      Builds:
        - Musika-<ver>-Windows-x64-payload.zip (deterministic, deflate level 9)
        - Musika-<ver>-Windows-x64-payload.zip.sha256
        - Musika-<ver>-Windows-x64-manifest.json (standalone + embedded in zip)
        - Musika-<ver>-Windows-x64-Setup.exe (stub + payload.zip + 64-byte MSKPAYL1 footer)
        - Musika-<ver>-Windows-x64-Setup.exe.sha256
      Recomputes the PE optional header CheckSum after appending the overlay.

  --verify <Setup.exe> [--expected-zip <payload.zip>]
      Parses PE64 IMAGE_DIRECTORY_ENTRY_SECURITY to locate the logical overlay end
      before any trailing Authenticode signature, validates the 64-byte MSKPAYL1 footer,
      checks SHA-256 of the embedded payload, verifies zip CRCs and absence of zip-slip
      entries, and verifies required files + manifest.json hashes.
"""

from __future__ import annotations

import argparse
import datetime
import hashlib
import io
import json
import os
import re
import struct
import sys
import zipfile
from pathlib import Path, PurePosixPath
from typing import Dict, List, Optional, Tuple

PAYLOAD_MAGIC = b"MSKPAYL1"
FOOTER_FORMAT = "<8sQQII32s"
FOOTER_SIZE = struct.calcsize(FOOTER_FORMAT)
assert FOOTER_SIZE == 64

FORMAT_VERSION = 1
DEFAULT_FLAGS = 0
FIXED_ZIP_TIME = (2026, 1, 1, 0, 0, 0)

PE32_MAGIC = 0x10B
PE32PLUS_MAGIC = 0x20B
IMAGE_DIRECTORY_ENTRY_SECURITY = 4

REQUIRED_ZIP_FILES = ("Musika.exe", "MusikaMaintenance.exe", "manifest.json")
DEMO_MODULES = (
    "generate_midnight_ballroom",
    "generate_pixel_plains",
    "generate_voidquake",
)


def is_safe_relative_path(raw: str) -> bool:
    """Reject empty, absolute, drive-prefixed, ADS, null-byte, or traversal paths."""
    if not raw or "\x00" in raw:
        return False
    if raw.startswith("/") or raw.startswith("\\"):
        return False
    if ":" in raw:
        return False
    normalized = raw.replace("\\", "/")
    if normalized.endswith("/"):
        return False
    parts = normalized.split("/")
    for part in parts:
        if part in ("", ".", ".."):
            return False
    return True


def normalize_zip_path(raw: str) -> str:
    path = raw.replace("\\", "/")
    if not is_safe_relative_path(path):
        raise ValueError(f"Unsafe archive relative path: {raw!r}")
    return str(PurePosixPath(path))


def sha256_bytes(data: bytes) -> bytes:
    return hashlib.sha256(data).digest()


def sha256_hex_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def parse_pe_header(data: bytes) -> Tuple[int, int, int, int, int]:
    """Parse PE header from bytes.

    Returns (pe_offset, opt_magic, checksum_offset, sec_dir_offset, sec_dir_size).
    Raises ValueError if not a valid PE32/PE32+ image.
    """
    if len(data) < 64 or data[0:2] != b"MZ":
        raise ValueError("Not a valid PE file (missing MZ header).")

    pe_offset = struct.unpack_from("<I", data, 0x3C)[0]
    if pe_offset + 24 > len(data) or data[pe_offset : pe_offset + 4] != b"PE\x00\x00":
        raise ValueError("Not a valid PE file (missing PE signature).")

    opt_offset = pe_offset + 24
    size_of_opt = struct.unpack_from("<H", data, pe_offset + 20)[0]
    if opt_offset + size_of_opt > len(data) or size_of_opt < 96:
        raise ValueError("Truncated PE optional header.")

    opt_magic = struct.unpack_from("<H", data, opt_offset)[0]
    checksum_offset = opt_offset + 64

    if opt_magic == PE32PLUS_MAGIC:
        num_rva_offset = opt_offset + 108
        data_dir_offset = opt_offset + 112
    elif opt_magic == PE32_MAGIC:
        num_rva_offset = opt_offset + 92
        data_dir_offset = opt_offset + 96
    else:
        raise ValueError(f"Unsupported PE optional header magic: 0x{opt_magic:x}")

    if num_rva_offset + 4 > opt_offset + size_of_opt:
        return pe_offset, opt_magic, checksum_offset, 0, 0

    num_rva = struct.unpack_from("<I", data, num_rva_offset)[0]
    if num_rva <= IMAGE_DIRECTORY_ENTRY_SECURITY:
        return pe_offset, opt_magic, checksum_offset, 0, 0

    entry_offset = data_dir_offset + IMAGE_DIRECTORY_ENTRY_SECURITY * 8
    if entry_offset + 8 > opt_offset + size_of_opt:
        return pe_offset, opt_magic, checksum_offset, 0, 0

    sec_offset, sec_size = struct.unpack_from("<II", data, entry_offset)
    return pe_offset, opt_magic, checksum_offset, sec_offset, sec_size


def compute_pe_checksum(data: bytes, checksum_offset: int) -> int:
    """Standard Windows PE checksum (16-bit one's-complement fold + file length)."""
    total_len = len(data)
    checksum = 0
    # Zero the 4-byte CheckSum field logically without copying the entire image.
    cs_end = checksum_offset + 4
    # Process 2-byte little-endian words.
    mv = memoryview(data)
    even_len = total_len & ~1

    def fold_range(start: int, end: int) -> None:
        nonlocal checksum
        for off in range(start, end, 2):
            word = mv[off] | (mv[off + 1] << 8)
            checksum += word
            checksum = (checksum & 0xFFFF) + (checksum >> 16)

    if checksum_offset % 2 == 0:
        fold_range(0, checksum_offset)
        fold_range(cs_end, even_len)
    else:
        # Rare unaligned header fallback: copy only the checksum window.
        patched = bytearray(data)
        patched[checksum_offset:cs_end] = b"\x00\x00\x00\x00"
        mv_p = memoryview(patched)
        for off in range(0, even_len, 2):
            word = mv_p[off] | (mv_p[off + 1] << 8)
            checksum += word
            checksum = (checksum & 0xFFFF) + (checksum >> 16)

    if total_len & 1:
        last_byte = 0 if checksum_offset <= total_len - 1 < cs_end else mv[total_len - 1]
        checksum += last_byte
        checksum = (checksum & 0xFFFF) + (checksum >> 16)

    checksum = (checksum & 0xFFFF) + (checksum >> 16)
    return (checksum + total_len) & 0xFFFFFFFF


def find_logical_overlay_end(data: bytes) -> Tuple[int, bool]:
    """Return (overlay_end_offset, has_authenticode_dir)."""
    _, _, _, sec_offset, sec_size = parse_pe_header(data)
    file_size = len(data)
    if sec_offset != 0 or sec_size != 0:
        if sec_offset == 0 or sec_size == 0:
            raise ValueError(
                f"Malformed IMAGE_DIRECTORY_ENTRY_SECURITY (offset={sec_offset}, size={sec_size})."
            )
        if sec_offset > file_size or sec_offset + sec_size > file_size:
            raise ValueError(
                f"IMAGE_DIRECTORY_ENTRY_SECURITY out of bounds "
                f"(offset={sec_offset}, size={sec_size}, file_size={file_size})."
            )
        return sec_offset, True
    return file_size, False


def build_deterministic_zip(entries: Dict[str, bytes], out_zip: Path) -> None:
    """Write a deterministic DEFLATE-9 zip archive with fixed timestamps."""
    out_zip.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(out_zip, mode="w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
        for arc_name in sorted(entries.keys()):
            safe_name = normalize_zip_path(arc_name)
            info = zipfile.ZipInfo(filename=safe_name, date_time=FIXED_ZIP_TIME)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.create_system = 0
            info.external_attr = 0o100644 << 16
            zf.writestr(info, entries[arc_name], compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)


def generated_utc_iso() -> str:
    env_epoch = os.environ.get("SOURCE_DATE_EPOCH")
    if env_epoch is not None and env_epoch.strip().isdigit():
        dt = datetime.datetime.fromtimestamp(int(env_epoch.strip()), tz=datetime.timezone.utc)
    else:
        dt = datetime.datetime.now(tz=datetime.timezone.utc).replace(microsecond=0)
    return dt.strftime("%Y-%m-%dT%H:%M:%SZ")


def write_sha256_file(target_path: Path, sha256_hex: str) -> Path:
    sha_path = Path(str(target_path) + ".sha256")
    sha_path.write_text(f"{sha256_hex.lower()}  {target_path.name}\n", encoding="ascii", newline="\n")
    return sha_path


def parse_extra_file(spec: str) -> Tuple[Path, str]:
    if "=" not in spec:
        raise ValueError(f"Expected <src>=<dest> for --extra-file, got: {spec!r}")
    src_str, dest_str = spec.split("=", 1)
    src = Path(src_str)
    if not src.is_file():
        raise FileNotFoundError(f"Extra file not found: {src}")
    dest = normalize_zip_path(dest_str)
    return src, dest


def cmd_generate_demos(out_dir_str: str) -> int:
    out_dir = Path(out_dir_str).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    repo_root = Path(__file__).resolve().parent.parent
    tools_dir = repo_root / "tools"
    samples_dir = (repo_root / "samples").resolve()

    if not tools_dir.is_dir():
        print(f"ERROR: tools directory not found: {tools_dir}", file=sys.stderr)
        return 1

    sys.path.insert(0, str(tools_dir))

    orig_write_text = Path.write_text
    orig_mkdir = Path.mkdir
    written_paths: List[Path] = []

    def redirected_write_text(self: Path, data: str, *args, **kwargs):  # type: ignore[no-untyped-def]
        resolved = self.resolve()
        if resolved.suffix.lower() == ".musika" and resolved.parent == samples_dir:
            target = out_dir / resolved.name
            written_paths.append(target)
            return orig_write_text(target, data, *args, **kwargs)
        return orig_write_text(self, data, *args, **kwargs)

    def guarded_mkdir(self: Path, *args, **kwargs):  # type: ignore[no-untyped-def]
        if self.resolve() == samples_dir:
            return None
        return orig_mkdir(self, *args, **kwargs)

    try:
        Path.write_text = redirected_write_text  # type: ignore[method-assign]
        Path.mkdir = guarded_mkdir  # type: ignore[method-assign]
        for mod_name in DEMO_MODULES:
            mod = __import__(mod_name)
            mod.main()
    finally:
        Path.write_text = orig_write_text  # type: ignore[method-assign]
        Path.mkdir = orig_mkdir  # type: ignore[method-assign]

    if len(written_paths) != len(DEMO_MODULES):
        print(
            f"ERROR: Expected {len(DEMO_MODULES)} demo files, generated {len(written_paths)}.",
            file=sys.stderr,
        )
        return 1

    print(f"Generated {len(written_paths)} demo project(s) into {out_dir}")
    return 0


def cmd_pack(args: argparse.Namespace) -> int:
    if not re.fullmatch(r"\d+\.\d+\.\d+(?:[-+][0-9A-Za-z.-]+)?", args.version):
        print(f"ERROR: Invalid version string: {args.version!r}", file=sys.stderr)
        return 1

    stub_path = Path(args.stub)
    musika_exe = Path(args.musika_exe)
    maintenance_exe = Path(args.maintenance_exe)
    output_dir = Path(args.output_dir)

    for label, p in (
        ("stub", stub_path),
        ("musika-exe", musika_exe),
        ("maintenance-exe", maintenance_exe),
    ):
        if not p.is_file():
            print(f"ERROR: Missing {label} file: {p}", file=sys.stderr)
            return 1

    stub_bytes = stub_path.read_bytes()
    _, opt_magic, checksum_offset, sec_offset, sec_size = parse_pe_header(stub_bytes)
    if opt_magic != PE32PLUS_MAGIC:
        print(f"ERROR: Stub must be a PE32+ (x64) executable, got magic 0x{opt_magic:x}.", file=sys.stderr)
        return 1
    if sec_offset != 0 or sec_size != 0:
        print(
            "ERROR: Stub executable already carries an Authenticode signature. "
            "Pass the unsigned MusikaSetup.exe stub to --pack before Pass-2 signing.",
            file=sys.stderr,
        )
        return 1

    # Collect payload files (archive relative path -> raw bytes).
    entries: Dict[str, bytes] = {}

    def add_file(src: Path, dest: str) -> None:
        safe_dest = normalize_zip_path(dest)
        if safe_dest in entries:
            raise ValueError(f"Duplicate archive entry: {safe_dest}")
        entries[safe_dest] = src.read_bytes()

    add_file(musika_exe, "Musika.exe")
    add_file(maintenance_exe, "MusikaMaintenance.exe")

    if args.runtime_dir:
        runtime_dir = Path(args.runtime_dir)
        if not runtime_dir.is_dir():
            print(f"ERROR: Runtime directory not found: {runtime_dir}", file=sys.stderr)
            return 1
        for dll in sorted(runtime_dir.iterdir()):
            if dll.is_file() and dll.suffix.lower() == ".dll":
                add_file(dll, dll.name)

    for spec in args.extra_file or []:
        src, dest = parse_extra_file(spec)
        add_file(src, dest)

    if args.demos_dir:
        demos_dir = Path(args.demos_dir)
        if not demos_dir.is_dir():
            print(f"ERROR: Demos directory not found: {demos_dir}", file=sys.stderr)
            return 1
        # Only top-level *.musika files; NEVER recurse into Backup/ or subdirectories.
        for item in sorted(demos_dir.iterdir()):
            if item.is_file() and item.suffix.lower() == ".musika":
                add_file(item, f"Demos/{item.name}")

    # Build manifest.json (excludes itself to avoid circular hash).
    manifest_files = []
    for rel_path in sorted(entries.keys()):
        data = entries[rel_path]
        component = "demos" if rel_path.startswith("Demos/") else "core"
        manifest_files.append(
            {
                "path": rel_path,
                "component": component,
                "size": len(data),
                "sha256": hashlib.sha256(data).hexdigest(),
            }
        )

    manifest = {
        "version": args.version,
        "platform": args.platform,
        "generatedUtc": generated_utc_iso(),
        "files": manifest_files,
    }
    manifest_bytes = (json.dumps(manifest, indent=2) + "\n").encode("utf-8")
    entries["manifest.json"] = manifest_bytes

    output_dir.mkdir(parents=True, exist_ok=True)
    prefix = f"Musika-{args.version}-Windows-x64"
    payload_zip_path = output_dir / f"{prefix}-payload.zip"
    manifest_path = output_dir / f"{prefix}-manifest.json"
    setup_exe_path = output_dir / f"{prefix}-Setup.exe"

    build_deterministic_zip(entries, payload_zip_path)
    manifest_path.write_bytes(manifest_bytes)

    payload_bytes = payload_zip_path.read_bytes()
    payload_digest = sha256_bytes(payload_bytes)
    payload_sha256_hex = payload_digest.hex()
    write_sha256_file(payload_zip_path, payload_sha256_hex)

    payload_offset = len(stub_bytes)
    payload_size = len(payload_bytes)
    footer = struct.pack(
        FOOTER_FORMAT,
        PAYLOAD_MAGIC,
        payload_offset,
        payload_size,
        FORMAT_VERSION,
        DEFAULT_FLAGS,
        payload_digest,
    )

    combined = bytearray(stub_bytes)
    combined.extend(payload_bytes)
    combined.extend(footer)

    new_checksum = compute_pe_checksum(bytes(combined), checksum_offset)
    struct.pack_into("<I", combined, checksum_offset, new_checksum)

    setup_exe_path.write_bytes(combined)
    setup_sha256_hex = hashlib.sha256(combined).hexdigest()
    write_sha256_file(setup_exe_path, setup_sha256_hex)

    print(
        f"Packed {setup_exe_path.name} "
        f"(stub={len(stub_bytes)} B, payload={payload_size} B, "
        f"files={len(manifest_files)}, pe_checksum=0x{new_checksum:08x})"
    )
    print(f"  payload.zip : {payload_sha256_hex}")
    print(f"  Setup.exe   : {setup_sha256_hex}")
    return 0


def cmd_verify(args: argparse.Namespace) -> int:
    exe_path = Path(args.verify)
    if not exe_path.is_file():
        print(f"ERROR: Setup executable not found: {exe_path}", file=sys.stderr)
        return 1

    data = exe_path.read_bytes()
    _, opt_magic, checksum_offset, _, _ = parse_pe_header(data)
    if opt_magic != PE32PLUS_MAGIC:
        print(f"ERROR: Expected PE32+ (x64) executable, got magic 0x{opt_magic:x}.", file=sys.stderr)
        return 1

    overlay_end, is_signed = find_logical_overlay_end(data)
    if overlay_end < FOOTER_SIZE:
        print(f"ERROR: Overlay end ({overlay_end}) smaller than footer size ({FOOTER_SIZE}).", file=sys.stderr)
        return 1

    # Try footer directly at overlay_end first; for signed PEs, also accept
    # 1..7 zero-byte Authenticode 8-byte alignment padding before WIN_CERTIFICATE.
    footer_end = None
    candidates = [overlay_end]
    if is_signed:
        for pad in range(1, 8):
            if overlay_end - pad < FOOTER_SIZE:
                break
            if data[overlay_end - pad] != 0:
                break
            candidates.append(overlay_end - pad)

    magic = b""
    payload_offset = 0
    payload_size = 0
    format_version = 0
    flags = 0
    expected_digest = b""
    footer_start = 0

    for cand_end in candidates:
        cand_start = cand_end - FOOTER_SIZE
        c_magic, c_offset, c_size, c_ver, c_flags, c_digest = struct.unpack_from(
            FOOTER_FORMAT, data, cand_start
        )
        if c_magic == PAYLOAD_MAGIC:
            footer_end = cand_end
            footer_start = cand_start
            magic, payload_offset, payload_size, format_version, flags, expected_digest = (
                c_magic, c_offset, c_size, c_ver, c_flags, c_digest
            )
            break

    if footer_end is None:
        raw_magic = data[overlay_end - FOOTER_SIZE : overlay_end - FOOTER_SIZE + 8]
        print(
            f"ERROR: Invalid payload footer magic: {raw_magic!r} (expected {PAYLOAD_MAGIC!r}).",
            file=sys.stderr,
        )
        return 1
    if format_version != FORMAT_VERSION:
        print(f"ERROR: Unsupported footer format version: {format_version}.", file=sys.stderr)
        return 1
    if flags != 0:
        print(f"ERROR: Unexpected footer flags: 0x{flags:x}.", file=sys.stderr)
        return 1
    if payload_offset < 64 or payload_size == 0 or payload_offset + payload_size != footer_start:
        print(
            f"ERROR: Payload bounds mismatch "
            f"(offset={payload_offset}, size={payload_size}, footer_start={footer_start}).",
            file=sys.stderr,
        )
        return 1

    payload_bytes = data[payload_offset : payload_offset + payload_size]
    actual_digest = sha256_bytes(payload_bytes)
    if actual_digest != expected_digest:
        print(
            f"ERROR: Embedded payload SHA-256 mismatch: "
            f"actual={actual_digest.hex()} expected={expected_digest.hex()}",
            file=sys.stderr,
        )
        return 1

    if args.expected_zip:
        exp_zip_path = Path(args.expected_zip)
        if not exp_zip_path.is_file():
            print(f"ERROR: Expected zip not found: {exp_zip_path}", file=sys.stderr)
            return 1
        exp_bytes = exp_zip_path.read_bytes()
        if len(exp_bytes) != payload_size or sha256_bytes(exp_bytes) != actual_digest:
            print(
                f"ERROR: Embedded payload does not match expected zip {exp_zip_path}.",
                file=sys.stderr,
            )
            return 1

    # Verify PE checksum (both unsigned packed binaries and SignPath-signed binaries maintain valid CheckSum).
    stored_checksum = struct.unpack_from("<I", data, checksum_offset)[0]
    computed_checksum = compute_pe_checksum(data, checksum_offset)
    if stored_checksum != computed_checksum:
        print(
            f"ERROR: PE CheckSum mismatch: stored=0x{stored_checksum:08x} computed=0x{computed_checksum:08x}",
            file=sys.stderr,
        )
        return 1

    # Validate embedded zip archive structure, CRCs, zip-slip safety, and manifest hashes.
    try:
        with zipfile.ZipFile(io.BytesIO(payload_bytes), mode="r") as zf:
            bad_member = zf.testzip()
            if bad_member is not None:
                print(f"ERROR: Corrupted zip entry (CRC failure): {bad_member}", file=sys.stderr)
                return 1

            names = set()
            for info in zf.infolist():
                if not is_safe_relative_path(info.filename):
                    print(f"ERROR: Unsafe zip entry path (zip-slip): {info.filename!r}", file=sys.stderr)
                    return 1
                names.add(info.filename)

            for req in REQUIRED_ZIP_FILES:
                if req not in names:
                    print(f"ERROR: Missing required file in embedded payload: {req}", file=sys.stderr)
                    return 1

            manifest = json.loads(zf.read("manifest.json").decode("utf-8"))
            files = manifest.get("files")
            if not isinstance(files, list) or not files:
                print("ERROR: manifest.json 'files' list is missing or empty.", file=sys.stderr)
                return 1

            for entry in files:
                rel_path = entry["path"]
                if not is_safe_relative_path(rel_path):
                    print(f"ERROR: Unsafe manifest path: {rel_path!r}", file=sys.stderr)
                    return 1
                if rel_path not in names:
                    print(f"ERROR: Manifest entry missing from zip: {rel_path}", file=sys.stderr)
                    return 1
                member_bytes = zf.read(rel_path)
                if len(member_bytes) != entry["size"]:
                    print(
                        f"ERROR: Size mismatch for {rel_path}: "
                        f"zip={len(member_bytes)} manifest={entry['size']}",
                        file=sys.stderr,
                    )
                    return 1
                member_sha = hashlib.sha256(member_bytes).hexdigest()
                if member_sha != entry["sha256"].lower():
                    print(
                        f"ERROR: SHA-256 mismatch for {rel_path}: "
                        f"zip={member_sha} manifest={entry['sha256']}",
                        file=sys.stderr,
                    )
                    return 1
    except (zipfile.BadZipFile, KeyError, json.JSONDecodeError, UnicodeDecodeError) as exc:
        print(f"ERROR: Invalid embedded payload zip/manifest: {exc}", file=sys.stderr)
        return 1

    print(
        f"VERIFIED {exe_path.name}: signed={is_signed}, overlay_end={overlay_end}, "
        f"payload={payload_size} B, version={manifest.get('version')}, "
        f"manifest_files={len(files)}, pe_checksum=0x{stored_checksum:08x}"
    )
    return 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description="Musika Studio Setup payload packer & verifier")
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--generate-demos", metavar="DIR", help="Generate demo .musika files into DIR")
    mode.add_argument("--pack", action="store_true", help="Pack Setup.exe, payload.zip, manifest.json, and .sha256")
    mode.add_argument("--verify", metavar="SETUP_EXE", help="Verify embedded payload overlay and manifest")

    parser.add_argument("--stub", help="Unsigned MusikaSetup.exe PE stub")
    parser.add_argument("--version", help="Musika semantic version (X.Y.Z)")
    parser.add_argument("--musika-exe", help="Path to Musika.exe (unsigned or Pass-1 signed)")
    parser.add_argument("--maintenance-exe", help="Path to MusikaMaintenance.exe (unsigned or Pass-1 signed)")
    parser.add_argument("--runtime-dir", help="Optional directory containing MSVC runtime *.dll files")
    parser.add_argument("--extra-file", action="append", help="Repeatable <src>=<dest> archive entry")
    parser.add_argument("--demos-dir", help="Optional directory containing top-level demo *.musika files")
    parser.add_argument("--output-dir", help="Output directory for packed artifacts")
    parser.add_argument("--platform", default="windows-x64", help="Manifest platform string (default: windows-x64)")
    parser.add_argument("--expected-zip", help="Optional payload.zip path to cross-check during --verify")
    return parser


def main(argv: Optional[List[str]] = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)

    if args.generate_demos:
        return cmd_generate_demos(args.generate_demos)

    if args.pack:
        missing = [
            flag
            for flag, val in (
                ("--stub", args.stub),
                ("--version", args.version),
                ("--musika-exe", args.musika_exe),
                ("--maintenance-exe", args.maintenance_exe),
                ("--output-dir", args.output_dir),
            )
            if not val
        ]
        if missing:
            parser.error(f"--pack requires: {', '.join(missing)}")
        return cmd_pack(args)

    return cmd_verify(args)


if __name__ == "__main__":
    raise SystemExit(main())
