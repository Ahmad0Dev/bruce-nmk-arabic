# NMK: fail the build if the app image does not fit its partition (the bootloader would refuse it).
Import("env")  # type: ignore
import csv, os

def _size(v):
    v = v.strip()
    return int(v, 16) if v.lower().startswith("0x") else int(v.rstrip("Kk")) * (1024 if v[-1:] in "Kk" else 1)

def check(source, target, env):
    bin_path = os.path.join(env.subst("$BUILD_DIR"), "firmware.bin")
    part = env.GetProjectOption("board_build.partitions", "")
    part_path = os.path.join(env.subst("$PROJECT_DIR"), part)
    if not os.path.isfile(bin_path) or not os.path.isfile(part_path):
        return
    limit = None
    for row in csv.reader(l for l in open(part_path) if l.strip() and not l.lstrip().startswith("#")):
        row = [c.strip() for c in row]
        if len(row) >= 5 and row[1] == "app":
            limit = _size(row[4]) if limit is None else max(limit, _size(row[4]))
    if limit is None:
        return
    size = os.path.getsize(bin_path)
    print(f"NMK app size check: {size} / {limit} bytes ({100.0 * size / limit:.1f}%), free {limit - size}")
    if size > limit:
        for f in ("firmware.bin", "firmware.factory.bin"):
            p = os.path.join(env.subst("$BUILD_DIR"), f)
            if os.path.isfile(p):
                os.remove(p)
        env.Exit(f"ERROR: firmware.bin ({size}) is larger than the app partition ({limit}). It would not boot.")

env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", check)
