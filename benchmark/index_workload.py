#!/usr/bin/env python3
"""Time repeatable end-to-end builds and lookups on a generated ELF corpus."""

import argparse
import json
from pathlib import Path
import shutil
import statistics
import subprocess
import tempfile
import time


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--symfind", type=Path, required=True)
    parser.add_argument("--compiler", default="cc")
    parser.add_argument("--files", type=int, default=64)
    parser.add_argument("--symbols", type=int, default=512)
    parser.add_argument("--runs", type=int, default=3)
    args = parser.parse_args()
    if args.files < 1 or args.symbols < 10 or args.runs < 1:
        parser.error("--files and --runs must be positive, and --symbols must be at least 10")

    with tempfile.TemporaryDirectory(prefix="symfind-benchmark-") as workdir:
        root = Path(workdir)
        scan = root / "scan"
        scan.mkdir()
        db = root / "symbols.db"
        conf = root / "symfind.conf"
        conf.write_text(json.dumps({"database_path": str(db), "database_scan_path": str(scan)}))

        source = root / "fixture.c"
        source.write_text("".join(
            f"int symbol_{idx:05d}(void) {{ return {idx}; }}\n" for idx in range(args.symbols)
        ))
        obj = root / "fixture.o"
        subprocess.run([args.compiler, "-x", "c", "-O0", "-c", source, "-o", obj], check=True)
        for idx in range(args.files):
            shutil.copyfile(obj, scan / f"fixture_{idx:05d}.o")

        samples = {}

        def measure(label, flags):
            start = time.perf_counter()
            result = subprocess.run(
                [str(args.symfind.resolve()), "--config", str(conf), *flags],
                text=True, capture_output=True,
            )
            samples.setdefault(label, []).append((time.perf_counter() - start) * 1000)
            if result.returncode:
                raise RuntimeError(f"{label} exited with {result.returncode}\n{result.stderr}{result.stdout}")
            return result

        for _ in range(args.runs):
            db.unlink(missing_ok=True)
            measure("Full build", ["-m", "build_db"])
            rebuild = measure("Unchanged rebuild", ["-m", "build_db", "--debug"])
            if f"Reused {args.files} of {args.files} candidate files" not in rebuild.stderr:
                raise RuntimeError(f"Incremental build did not reuse every file\n{rebuild.stderr}")
            exact = measure("Exact lookup", ["symbol_00000"])
            if exact.stdout.count("fixture_") != args.files:
                raise RuntimeError("Incorrect exact lookup reference count")
            regex = measure("Regex lookup", ["-r", r"^symbol_0000[0-9]$"])
            if regex.stdout.count("fixture_") != 10 * args.files:
                raise RuntimeError("Incorrect regex lookup reference count")
            fuzzy = measure("Fuzzy lookup", ["-f", "symbl_00000"])
            if "symbol_00000" not in fuzzy.stdout:
                raise RuntimeError("Fuzzy lookup missed the expected symbol")

        print(f"{args.files} ELF files, {args.symbols} generated symbols, {db.stat().st_size:,} database bytes")
        for label, measurements in samples.items():
            print(f"{label:20} {statistics.median(measurements):9.2f} ms  (median of {args.runs})")


if __name__ == "__main__":
    main()
