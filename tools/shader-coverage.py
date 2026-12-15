#!/usr/bin/env python3
"""Scores a play session's shader coverage from the emulator's log: the last "Coverage <n>"
block the emulator printed (at start, then whenever shaders or pipelines are made, and at exit).

  python shader-coverage.py shad_log.txt [more logs...]

The target is no shader translated in play (5a = 0). Pipelines made in play whose shaders were
all ready (5c, ready) are a smaller cost of their own; those that needed a translation are not.
5d gives what building them took: on the builder threads for graphics pipelines (the draw is
left out meanwhile), on the draw's thread for compute ones.
"""
import re
import sys

LINE = re.compile(r"Coverage (\d+) (\w+): (.*)$")
PAIR = re.compile(r"([\w\[\].]+)=(\d+)")
# One line per shader translated in play: its stage, the engine pass and vertex factory it was
# compiled for, and what kept the store from having it.
OTHER = re.compile(r"Shader stored for other draws: (\w+) shader 0x[0-9a-f]+ \[(.*?)\], "
                   r"differing in: ([^|]*)")
NOT_STORED = re.compile(r"Shader not stored: (\w+) shader 0x[0-9a-f]+ \[(.*?)\](.*)$")


def last_block(path):
    blocks = {}
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = LINE.search(line.rstrip("\n"))
            if m:
                blocks.setdefault(int(m.group(1)), {})[m.group(2)] = m.group(3)
    return blocks[max(blocks)] if blocks else None


def misses_by_pass(path):
    """(stage, pass, why) -> number of shaders translated in play."""
    counts = {}
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = OTHER.search(line)
            if m:
                key = (m.group(1), m.group(2), m.group(3).strip())
            else:
                m = NOT_STORED.search(line)
                if not m:
                    continue
                key = (m.group(1), m.group(2), "not stored" + m.group(3).rstrip())
            counts[key] = counts.get(key, 0) + 1
    return counts


def pairs(text, prefix=""):
    return {k: int(v) for k, v in PAIR.findall(text or "") if k.startswith(prefix)}


def stages(text):
    return " ".join("%s %s" % (k, v) for k, v in pairs(text).items() if k in ("fs", "vs", "cs", "other"))


def report(path):
    block = last_block(path)
    print("== %s" % path)
    if not block:
        print("   no coverage report in this log")
        return
    prebuilt = block.get("prebuilt", "")
    programs, _, rest = prebuilt.partition(" variants ")
    variants = rest.split(" excluded")[0]
    excluded = pairs(prebuilt, "excluded")
    candidates = pairs(block.get("candidate_pipelines"))
    preloaded = pairs(block.get("preloaded_pipelines"))
    translations = block.get("play_translations", "")
    t = pairs(translations)
    differs = pairs(translations, "differs")
    hits = pairs(block.get("play_store_hits"))
    pipelines = pairs(block.get("play_pipelines"))
    builds = pairs(block.get("play_pipeline_builds"))

    def built(kind):
        n = builds.get(kind, 0)
        return "%d, %d ms (%.1f ms each, at most %d)" % (
            n, builds.get(kind + "_ms", 0), builds.get(kind + "_ms", 0) / n if n else 0,
            builds.get(kind + "_max_ms", 0))
    rows = [
        ("1  shaders found (pak index)", stages(block.get("found"))),
        ("2  translated ahead: programs", stages(programs)),
        ("   translated ahead: variants", stages(variants)),
        ("   excluded", ", ".join("%s %d" % (k[9:-1], v) for k, v in excluded.items()) or "-"),
        ("3  candidate pipelines (keys)", "%d, not created %d (other version %d, invalid %d, skipped %d)" % (
            candidates.get("keys", 0), candidates.get("not_created", 0), candidates.get("other_version", 0),
            candidates.get("invalid", 0), candidates.get("skipped", 0))),
        ("4  pipelines created before play", str(preloaded.get("created", 0))),
        ("5a translated in play", "%d (not stored %d, stored for other draws %d)" % (
            t.get("total", 0), t.get("not_stored", 0), t.get("other_specialization", 0))),
        ("   by field", ", ".join("%s %d" % (k[8:-1], v) for k, v in differs.items()) or "-"),
        ("5b store hits", "prebuilt %d, player's cache %d" % (hits.get("prebuilt", 0), hits.get("cache", 0))),
        ("5c pipelines made in play", "graphics: shaders ready %d, needed translation %d; compute: %d, %d" % (
            pipelines.get("graphics_shaders_ready", 0), pipelines.get("graphics_translated", 0),
            pipelines.get("compute_shaders_ready", 0), pipelines.get("compute_translated", 0))),
    ]
    if builds:
        rows += [
            ("5d built: graphics, shaders ready", built("ready")),
            ("   built: graphics, after translation", built("translated")),
            ("   built: compute (on the draw's thread)", built("compute")),
            ("   graphics waiting for a builder", built("queued")),
            ("   graphics built on the draw's thread", str(builds.get("built_on_draw", 0))),
            ("   draws: waited / left out", "%d ms / %d" % (builds.get("draw_wait_ms", 0),
                                                          builds.get("draws_left_out", 0))),
            ("   Vulkan pipeline cache loaded", "%d KiB" % builds.get("vulkan_cache_loaded_kib", 0)),
        ]
    width = max(len(r[0]) for r in rows)
    for name, value in rows:
        print("   %-*s  %s" % (width, name, value))
    print("   target 5a = 0: %s" % ("met" if t.get("total", 0) == 0 else "not met"))
    by_pass = misses_by_pass(path)
    if by_pass:
        print("   5a by pass (stage, pass / vertex factory: why):")
        for (stage, pass_, why), count in sorted(by_pass.items(), key=lambda x: (-x[1], x[0])):
            print("      %4d  %s %s: %s" % (count, stage, pass_ or "?", why))


if __name__ == "__main__":
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(2)
    for log in sys.argv[1:]:
        report(log)
