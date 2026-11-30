"""基本検証・固定版原作の限定関数・間接呼出しを同じ変換経路で生成する。"""
import argparse
from pathlib import Path
from build_guest_probe import build


def build_all(clang, upstream, subset, output, target, native):
    subset, output, native = Path(subset), Path(output), Path(native)
    symbols = subset / "symbols.json"
    objects = []
    for name, source, registered, dispatch in [
        ("basic", native / "probes/guest_probe.c", False, False),
        ("hsd_random", subset / "src/hsd/random.c", True, False),
        ("gs_random", subset / "src/game/gs_math_random_exact_800E0C54.c", True, False),
        ("bridge", native / "probes/bridge_probe.c", True, True)]:
        obj = output / (name + ".o")
        build(clang, upstream, source, obj, target, symbols if registered else None,
              [subset / "include"] if registered else [], dispatch,
              {'OSGetTime': 'orre_subset_OSGetTime', 'colo_fn': 'orre_subset_fn'})
        objects.append(obj)
    return objects


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("clang", "upstream", "subset", "output", "target"): parser.add_argument("--" + name, required=True)
    args = parser.parse_args()
    build_all(args.clang, args.upstream, args.subset, args.output, args.target, Path(__file__).absolute().parent.parent)
