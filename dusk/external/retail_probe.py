"""Run the ARM diagnostic with a local, PowerPC64 ELF or developer SELF."""
import argparse
from pathlib import Path
import secrets
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("serial")
parser.add_argument("elf", type=Path)
parser.add_argument("--homebrew", action="store_true", help="Use runner-high with a developer SELF")
args = parser.parse_args()
runner = Path(__file__).resolve().parent / "build" / ("runner-high" if args.homebrew else "runner")
if not runner.is_file():
    parser.error("Build the selected runner first (HOMEBREW_HIGH=1 sh build.sh for homebrew)")
with args.elf.open("rb") as guest:
    header = guest.read(20)
if args.elf.stat().st_size > 32 * 1024**2:
    parser.error("Executable exceeds 32 MiB")
if args.homebrew:
    if header[:12] != bytes.fromhex("53434500 00000002 80000001"):
        parser.error("Expected a trusted developer SELF")
elif header[:6] != b"\x7fELF\x02\x02" or header[18:20] != b"\x00\x15":
    parser.error("Expected a big-endian ELF64 PowerPC executable")

directory = "/data/local/tmp/retail-" + secrets.token_hex(12)


def adb(*parts, check=True):
    return subprocess.run(["adb", "-s", args.serial, *parts], timeout=45, check=check)


adb("shell", "mkdir", "-m", "700", directory)
try:
    adb("push", str(runner), directory + "/runner")
    adb("push", str(args.elf.resolve()), directory + "/guest")
    result = adb("shell", f"cd {directory} && chmod 700 runner && ./runner descriptor <guest",
                 check=False)
    raise SystemExit(result.returncode)
finally:
    adb("shell", f"rm -f {directory}/guest {directory}/runner && rmdir {directory}")
