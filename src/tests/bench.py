"""Time Hocho on large files and projects, in the real window. Uses bin/hocho.exe: build release.

    python src/tests/bench.py [name...]      all scenarios in src/tests/bench, or those starting so

One at a time and at low priority, so other work on the PC goes on. The test data is made once,
in obj/bench. Results are compared with the last saved ones; --save keeps the new ones.
"""
import json
import pathlib
import random
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPTS = ROOT / "src" / "tests" / "bench"
BENCH = ROOT / "obj" / "bench"
DATA = BENCH / "data"
SAVED = BENCH / "saved.json"
TIMEOUT_SECONDS = 120
WORDS = ("player enemy buffer frame render audio input level entity texture shader vertex "
         "camera light sound score timer queue worker socket packet parser token symbol").split()


def function(random_: random.Random, number: int) -> list[str]:
    a, b, c = (random_.choice(WORDS) for _ in range(3))
    lines = ["", f"// Updates the {a} of a {b}, and returns how many {c}s changed.",
             f"static int {a}_{b}_{number}({a.title()}State& state, int {c}_count, float delta)", "{",
             "    int changed = 0;", f"    for (int i = 0; i < {c}_count; i++)", "    {",
             f"        if (state.{b}s[i].{c} > {random_.randint(1, 999)})", "        {",
             f"            state.{b}s[i].{a}_time += delta * {random_.random():.3f}f;",
             f"            log_info(\"{a} %d is at %f\", i, state.{b}s[i].{a}_time);",
             "            changed++;", "        }", "    }"]
    for _ in range(random_.randint(0, 12)):
        d, e = random_.choice(WORDS), random_.choice(WORDS)
        lines.append(f"    state.{d}_{e} = {d}_{e}_{random_.randint(0, number + 1)}(state, changed, delta);")
    return lines + ["    return changed;", "}"]


def code(seed: int, line_count: int) -> str:
    random_ = random.Random(seed)
    lines = ["#include \"common.hpp\"", "#include <vector>", ""]
    for word in random_.sample(WORDS, 4):
        lines += [f"struct {word.title()}State_{seed}", "{"]
        lines += [f"    float {w}_time = 0.0f;" for w in random_.sample(WORDS, 6)] + ["};", ""]
    number = seed * 100000
    while len(lines) < line_count:
        lines += function(random_, number)
        number += 1
    return "\n".join(lines[:line_count]) + "\n"


def make_project(name: str, file_count: int, line_count: int) -> None:
    folder = DATA / name
    for i in range(file_count):
        part = folder / "src" / WORDS[i % len(WORDS)]
        part.mkdir(parents=True, exist_ok=True)
        kind = "hpp" if i % 3 == 0 else "cpp"
        (part / f"{WORDS[(i * 7) % len(WORDS)]}_{i}.{kind}").write_text(code(i, line_count), "utf-8")
    (folder / f"{name}.hocho").write_text("folders = [\"src\"]\n", "utf-8")


def make_data() -> None:
    if (DATA / "ready").exists():
        return
    print("making the test data...")
    shutil.rmtree(DATA, ignore_errors=True)
    DATA.mkdir(parents=True)
    (DATA / "million.cpp").write_text(code(1, 1_000_000), "utf-8")
    (DATA / "tenthousand.cpp").write_text(code(2, 10_000), "utf-8")
    (DATA / "oneline.cpp").write_text("int a[] = {" + ", ".join(str(i) for i in range(700_000)) + "};\n",
                                      "utf-8")
    part = (ROOT / "README.md").read_text("utf-8").replace("](docs/screenshots/main.png)", "](none.png)")
    (DATA / "big.md").write_text("\n".join((part * 100).splitlines()[:10_000]), "utf-8")
    make_project("files1000", 1000, 300)
    make_project("files10000", 10000, 100)
    errors = [f"src\\file{i % 50}.cpp({i + 1}): error C2065: 'x{i}': undeclared identifier" for i in range(20_000)]
    errors += [f"tenthousand.cpp({i % 9000 + 1},5): warning C4100: unused {i}" for i in range(5000)]
    (DATA / "errors.txt").write_text("\n".join(errors) + "\n", "utf-8")
    (DATA / "flood.hocho").write_text("folders = [\"files1000\"]\n[[command]]\nname = \"Flood\"\n"
                                      "run = \"type million.cpp & type errors.txt\"\n", "utf-8")
    (DATA / "errors.hocho").write_text("folders = [\"files1000\"]\n[[command]]\nname = \"Errors\"\n"
                                       "run = \"type errors.txt\"\n", "utf-8")
    (DATA / "ready").write_text("")


def run(script: pathlib.Path) -> tuple[bool, str]:
    folder = BENCH / "runs" / script.stem
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)
    # Files that are saved by a scenario are copies
    for name in ("million.cpp", "tenthousand.cpp", "oneline.cpp"):
        if "{copy}/" + name in script.read_text("utf-8"):
            shutil.copy(DATA / name, folder / name)
    text = script.read_text("utf-8").replace("{data}", str(DATA)).replace("{copy}", str(folder))
    if "{ui}" in text:
        shutil.copytree(ROOT / "src" / "tests" / "ui" / "project", folder / "ui")
        text = text.replace("{ui}", str(folder / "ui"))
    text = text.replace("{shots}", str(folder))
    (folder / "script.txt").write_text(text, "utf-8")
    report = folder / "report.txt"
    command = [str(ROOT / "bin" / "hocho.exe"), "--data", str(folder / "settings"),
               "--drive", str(folder / "script.txt"), str(report)]
    try:
        code_ = subprocess.run(command, timeout=TIMEOUT_SECONDS,
                               creationflags=subprocess.BELOW_NORMAL_PRIORITY_CLASS).returncode
    except subprocess.TimeoutExpired:
        return False, "did not finish"
    return code_ == 0, report.read_text("utf-8") if report.exists() else f"crashed: {code_:#x}"


def main() -> int:
    names = [n for n in sys.argv[1:] if not n.startswith("--")]
    make_data()
    saved = json.loads(SAVED.read_text("utf-8")) if SAVED.exists() else {}
    is_ok = True
    print(f"{'ms per key press':44}{'typical':>9}{'95%':>9}{'longest':>9}{'frame':>9}   typical before")
    for script in sorted(SCRIPTS.glob("*.txt")):
        if names and not any(script.stem.startswith(n) for n in names):
            continue
        is_passed, report = run(script)
        is_ok = is_ok and is_passed
        print(f"-- {script.stem}{'' if is_passed else '  FAILED'}")
        for line in report.splitlines():
            part = line.split("|")
            if part[0] == "time":
                key = f"{script.stem}: {part[1]}"
                before = f"{saved[key]:.3f}" if key in saved else ""
                saved[key] = float(part[3]) if "--save" in sys.argv else saved.get(key, float(part[3]))
                print(f"   {part[1]:41}" + "".join(f"{float(v):9.2f}" for v in part[3:7]) + f"   {before}")
            elif part[0] == "memory":
                print(f"   {part[1]:41}{float(part[2]):9.1f} MB, {part[3]} handles")
            elif line not in ("ok", ""):
                print("   " + line)
    SAVED.write_text(json.dumps(saved, indent=1), "utf-8")
    return 0 if is_ok else 1


if __name__ == "__main__":
    sys.exit(main())
