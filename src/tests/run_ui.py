"""Play the scripts in src/tests/ui against the real window.

    python src/tests/run_ui.py [name...] [--asan]     all of them, or only these

Each script gets its own copy of ui/project and its own settings. {project} in a script is
that copy. Pictures taken with "shot {shots}/x.bmp" end up in obj/ui/shots. The commands are
described in src/driver.hpp.

    python src/tests/run_ui.py --asan --monkeys 10 30     random input with seeds 10 to 29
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
EXE = "hocho_asan.exe" if "--asan" in sys.argv else "hocho.exe"


def run(script: pathlib.Path) -> tuple[str, bool, str]:
    folder = OUTPUT / script.stem
    shutil.copytree(SCRIPTS / "project", folder / "project")
    text = script.read_text(encoding="utf-8")
    text = text.replace("{project}", str(folder / "project"))
    text = text.replace("{shots}", str(OUTPUT / "shots"))
    played = folder / "script.txt"
    played.write_text(text, encoding="utf-8")
    report = folder / "report.txt"
    command = [str(ROOT / "bin" / EXE), "--data", str(folder / "data"),
               "--drive", str(played), str(report)]
    try:
        done = subprocess.run(command, timeout=TIMEOUT_SECONDS, capture_output=True,
                                 creationflags=subprocess.BELOW_NORMAL_PRIORITY_CLASS)
        code = done.returncode
    except subprocess.TimeoutExpired:
        return script.stem, False, "did not finish"
    result = report.read_text(encoding="utf-8") if report.exists() else f"crashed ({code:#x})\n" + done.stderr.decode(errors="replace")[:3000]
    return script.stem, code == 0, result.strip()


def main() -> int:
    names = [n for n in sys.argv[1:] if not n.startswith("--")]
    scripts = [s for s in sorted(SCRIPTS.glob("*.txt")) if not names or s.stem in names]
    shutil.rmtree(OUTPUT, ignore_errors=True)
    if "--monkeys" in sys.argv:
        first, last = names[-2:]
        text = (SCRIPTS / "monkey1.txt").read_text(encoding="utf-8")
        (OUTPUT / "monkeys").mkdir(parents=True)
        scripts = [OUTPUT / "monkeys" / f"seed{seed}.txt" for seed in range(int(first), int(last))]
        for script in scripts:
            seed = script.stem[4:]
            script.write_text(text.replace("3000 1", f"3000 {seed}"), encoding="utf-8")
    (OUTPUT / "shots").mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(max_workers=3) as pool:
        results = list(pool.map(run, scripts))
    for name, is_ok, report in results:
        print(f"{'ok    ' if is_ok else 'FAILED'} {name}" + ("" if is_ok else f"\n{report}"))
    failed = sum(not is_ok for _, is_ok, _ in results)
    print(f"{len(results)} scripts, {failed} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
