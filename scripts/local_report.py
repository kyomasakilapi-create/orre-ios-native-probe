"""Atomic local diagnostic output with explicit protection of source inputs."""
import json
import os
from pathlib import Path
import tempfile


def write_report(output: Path, value: dict, *, report_type: str, inputs=()):
    if output.suffix.lower() != ".json":
        raise ValueError("diagnostic output must have .json suffix")
    for part in (output, *output.parents):
        if part.is_symlink() or (hasattr(part, "is_junction") and part.is_junction()):
            raise ValueError("linked output paths are forbidden")
    target = output.resolve()
    if any(target == Path(p).resolve() for p in inputs):
        raise ValueError("output collides with a source input")
    if target.exists():
        previous = json.loads(target.read_text(encoding="utf-8"))
        if not isinstance(previous, dict) or previous.get("report_type") != report_type:
            raise ValueError("refusing to overwrite unrelated diagnostic output")
    value = dict(value, report_type=report_type)
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile("w", encoding="utf-8", newline="\n", dir=target.parent,
                                     prefix=target.name + ".", suffix=".tmp", delete=False) as stream:
        temporary = Path(stream.name)
        json.dump(value, stream, ensure_ascii=False, indent=2)
        stream.write("\n"); stream.flush(); os.fsync(stream.fileno())
    os.replace(temporary, target)
