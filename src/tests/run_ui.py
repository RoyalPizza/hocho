"""Play the scripts in src/tests/ui against the real window.

    python src/tests/run_ui.py [name...]     all of them, or only these

Each script gets its own copy of ui/project and its own settings. {project} in a script is
that copy. Pictures taken with "shot {shots}/x.bmp" end up in obj/ui/shots. The commands are
described in src/driver.hpp.
"""
import pathlib
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPTS = ROOT / "src" / "tests" / "ui"
OUTPUT = ROOT / "obj" / "ui"
TIMEOUT_SECONDS = 60


def run(script: pathlib.Path) -> tuple[str, bool, str]:
    folder = OUTPUT / script.stem
    shutil.copytree(SCRIPTS / "project", folder / "project")
    text = script.read_text(encoding="utf-8")
    text = text.replace("{project}", str(folder / "project"))
    text = text.replace("{shots}", str(OUTPUT / "shots"))
    played = folder / "script.txt"
    played.write_text(text, encoding="utf-8")
    report = folder / "report.txt"
    command = [str(ROOT / "bin" / "hocho.exe"), "--data", str(folder / "data"),
               "--drive", str(played), str(report)]
    try:
        code = subprocess.run(command, timeout=TIMEOUT_SECONDS).returncode
    except subprocess.TimeoutExpired:
        return script.stem, False, "did not finish"
    result = report.read_text(encoding="utf-8") if report.exists() else "no report"
    return script.stem, code == 0, result.strip()


def main() -> int:
    names = sys.argv[1:]
    scripts = [s for s in sorted(SCRIPTS.glob("*.txt")) if not names or s.stem in names]
    shutil.rmtree(OUTPUT, ignore_errors=True)
    (OUTPUT / "shots").mkdir(parents=True, exist_ok=True)
    # A few at a time. The clipboard is shared by all programs: that script runs alone.
    shared = [s for s in scripts if s.stem != "clipboard"]
    alone = [s for s in scripts if s.stem == "clipboard"]
    with ThreadPoolExecutor(max_workers=4) as pool:
        results = list(pool.map(run, shared)) + [run(s) for s in alone]
    for name, is_ok, report in results:
        print(f"{'ok    ' if is_ok else 'FAILED'} {name}" + ("" if is_ok else f"\n{report}"))
    failed = sum(not is_ok for _, is_ok, _ in results)
    print(f"{len(results)} scripts, {failed} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
