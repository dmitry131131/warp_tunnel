"""Refresh the project-wide clangd compilation database from CMake."""

import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory


def main():
    root = Path(__file__).resolve().parents[1]
    builds = (
        (".", "build/Release"),
        ("Frontend", "build/frontend"),
        ("ASM2IR/IRGen", "build/asm-irgen"),
        ("ASM2IR/SIM", "build/sim"),
    )
    for source, build in builds:
        subprocess.run(
            ["cmake", "-S", source, "-B", build, "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON"],
            cwd=root,
            check=True,
        )
    subprocess.run(
        ["cmake", "--build", "build/frontend", "--target", "warp_parser"],
        cwd=root,
        check=True,
    )

    commands = {}
    for _, build in builds:
        database = root / build / "compile_commands.json"
        for entry in json.loads(database.read_text(encoding="utf-8")):
            source = (Path(entry["directory"]) / entry["file"]).resolve()
            # CMake can list one file for several targets. Keep the first command.
            commands.setdefault(source, entry)

    output = root / "build/clangd/compile_commands.json"
    output.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=output.parent) as directory:
        temporary = Path(directory) / output.name
        temporary.write_text(
            json.dumps(list(commands.values()), indent=2) + "\n", encoding="utf-8"
        )
        temporary.replace(output)
    print(f"Wrote {len(commands)} compile commands to {output}")


if __name__ == "__main__":
    main()
