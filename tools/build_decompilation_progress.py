"""Build a deterministic, self-contained decompilation progress report."""
from __future__ import annotations

import argparse
import difflib
import hashlib
import html
import json
import os
from pathlib import Path
import sys
import tomllib

ROOT = Path(__file__).resolve().parents[1]
SCHEMA_VERSION = 1
REPLACEMENT_STATUSES = {"behavioral", "matching"}
REPLACEMENT_KEYS = {
    "symbol", "label", "unit", "status", "source", "documentation", "verification", "notes", "absorbs", "size",
}

# States that mean readable source owns the bytes.
SOURCE_LIKE = {"matching", "source", "reference"}
STATUS_DETAILS = {
    "matching": {
        "label": "Byte-matched source",
        "color": "#00876c",
        "description": "Readable source whose preservation result is byte-identical for the original body.",
    },
    "source": {
        "label": "Behavioral source",
        "color": "#57a773",
        "description": "Complete readable source verified against an independent behavioral oracle.",
    },
    "reference": {
        "label": "Reference source",
        "color": "#8fbf6a",
        "description": "Complete verified source that the game does not link: the host or the recompiled original runs instead.",
    },
    "absorbed": {
        "label": "Absorbed split entry",
        "color": "#9cc8aa",
        "description": "A non-independent split fragment wholly covered by a complete source replacement.",
    },
    "generated": {
        "label": "Static recompilation",
        "color": "#6c8ebf",
        "description": "Original machine code translated mechanically by the static recompiler.",
    },
    "stubbed": {
        "label": "Stubbed",
        "color": "#e0a458",
        "description": "A declared entry emitted with an empty body by the current generation inputs.",
    },
    "ignored": {
        "label": "Ignored or native",
        "color": "#9b7bb8",
        "description": "A declared entry omitted from generation, often because a host/runtime replacement owns it.",
    },
    "mixed-source": {
        "label": "Mixed overlapping source",
        "color": "#c9b458",
        "description": "A memory range covered by both source-owned and non-source declarations.",
    },
    "unclassified": {
        "label": "Unclassified section bytes",
        "color": "#3f4852",
        "description": "Bytes inside a code section but outside every declared function range.",
    },
}


class ReportError(ValueError):
    pass


def read_toml(path: Path) -> dict:
    try:
        return tomllib.loads(path.read_text(encoding="utf-8"))
    except FileNotFoundError as error:
        raise ReportError(f"missing input: {path}") from error
    except tomllib.TOMLDecodeError as error:
        raise ReportError(f"{path}: invalid TOML: {error}") from error


def require(mapping: dict, key: str, where: str):
    if key not in mapping:
        raise ReportError(f"{where}: missing required key {key!r}")
    return mapping[key]


def load_definition(path: Path) -> dict:
    data = read_toml(path)
    if data.get("schema_version") != SCHEMA_VERSION:
        raise ReportError(f"{path}: schema_version must be {SCHEMA_VERSION}")
    project = require(data, "project", str(path))
    report = require(data, "report", str(path))
    for key in ("name", "target", "method", "symbols", "recompile_config", "documentation"):
        require(project, key, "project")
    require(report, "output", "report")
    require(report, "title", "report")
    for table in ("replacement", "reference"):
        if not isinstance(data.get(table, []), list):
            raise ReportError(f"{table} must be an array of tables")
    replacements = recovered(data)
    seen = set()
    absorbed_seen = {}
    for index, entry in enumerate(replacements):
        where = f"replacement[{index}]"
        unknown = sorted(set(entry) - REPLACEMENT_KEYS)
        if unknown:
            raise ReportError(f"{where}: unknown keys: {', '.join(unknown)}")
        for key in ("symbol", "label", "unit", "status", "source", "documentation", "verification"):
            require(entry, key, where)
        if entry["status"] not in REPLACEMENT_STATUSES:
            raise ReportError(
                f"{where}: status must be one of {', '.join(sorted(REPLACEMENT_STATUSES))}"
            )
        if entry["symbol"] in seen:
            raise ReportError(f"{where}: duplicate symbol {entry['symbol']}")
        seen.add(entry["symbol"])
        absorbs = entry.get("absorbs", [])
        if not isinstance(absorbs, list) or not all(isinstance(name, str) for name in absorbs):
            raise ReportError(f"{where}: absorbs must be a list of symbol names")
        if entry["symbol"] in absorbs:
            raise ReportError(f"{where}: a replacement cannot absorb itself")
        for absorbed in absorbs:
            if absorbed in seen:
                raise ReportError(f"{where}: {absorbed} is both a replacement and an absorbed entry")
            owner = absorbed_seen.get(absorbed)
            if owner is not None:
                raise ReportError(f"{where}: {absorbed} is already absorbed by {owner}")
            absorbed_seen[absorbed] = entry["symbol"]
    both = sorted(set(absorbed_seen) & seen)
    if both:
        raise ReportError(f"symbols cannot be both replacements and absorbed entries: {', '.join(both)}")
    return data


def recovered(definition: dict) -> list[dict]:
    """Every recovered body: the replacements the game links, then the references it does not."""
    return [*definition.get("replacement", []), *definition.get("reference", [])]


def replacement_symbol_list(path: Path) -> list[str]:
    return [entry["symbol"] for entry in load_definition(path).get("replacement", [])]


def resolve_inside(base: Path, value: str, key: str) -> Path:
    path = Path(value)
    if path.is_absolute():
        raise ReportError(f"{key} must be relative to the decompilation configuration: {value}")
    resolved = (base / path).resolve()
    try:
        resolved.relative_to(base)
    except ValueError as error:
        raise ReportError(f"{key} escapes the decompilation project: {value}") from error
    return resolved


def load_inputs(config_path: Path) -> dict:
    definition = load_definition(config_path)
    base = config_path.resolve().parent
    project = definition["project"]
    paths = {
        "symbols": resolve_inside(base, project["symbols"], "project.symbols"),
        "recompile_config": resolve_inside(base, project["recompile_config"], "project.recompile_config"),
        "documentation": resolve_inside(base, project["documentation"], "project.documentation"),
        "output": resolve_inside(base, definition["report"]["output"], "report.output"),
    }
    for key in ("symbols", "recompile_config", "documentation"):
        if not paths[key].is_file():
            raise ReportError(f"{key} does not exist: {paths[key]}")
    for index, entry in enumerate(recovered(definition)):
        for key in ("source", "documentation"):
            where = f"replacement[{index}].{key}"
            path = resolve_inside(base, entry[key], where)
            if not path.is_file():
                raise ReportError(f"replacement {key} does not exist: {path}")
    return {"definition": definition, "base": base, "paths": paths}


def load_symbols(path: Path) -> tuple[list[dict], list[dict]]:
    data = read_toml(path)
    raw_sections = data.get("section")
    if not isinstance(raw_sections, list) or not raw_sections:
        raise ReportError(f"{path}: expected at least one [[section]]")
    sections = []
    functions = []
    names = set()
    section_names = set()
    for section_index, raw in enumerate(raw_sections):
        where = f"section[{section_index}]"
        section = {
            "index": section_index,
            "name": require(raw, "name", where),
            "rom": int(require(raw, "rom", where)),
            "vram": int(require(raw, "vram", where)),
            "size": int(require(raw, "size", where)),
        }
        if not isinstance(section["name"], str) or not section["name"]:
            raise ReportError(f"{where}: name must be a non-empty string")
        if section["name"] in section_names:
            raise ReportError(f"{where}: duplicate section name {section['name']}")
        section_names.add(section["name"])
        if section["size"] <= 0:
            raise ReportError(f"{where}: size must be positive")
        sections.append(section)
        for raw_function in raw.get("functions", []):
            name = require(raw_function, "name", where)
            if name in names:
                raise ReportError(f"{where}: duplicate function name {name}")
            names.add(name)
            function = {
                "name": name,
                "sectionIndex": section_index,
                "vram": int(require(raw_function, "vram", where)),
                "size": int(require(raw_function, "size", where)),
            }
            if function["size"] <= 0:
                raise ReportError(f"{where}: {name} size must be positive")
            end = function["vram"] + function["size"]
            section_end = section["vram"] + section["size"]
            if function["vram"] < section["vram"] or end > section_end:
                raise ReportError(f"{where}: {name} lies outside {section['name']}")
            functions.append(function)
    return sections, functions


def union_intervals(ranges: list[tuple[int, int]]) -> list[tuple[int, int]]:
    if not ranges:
        return []
    out = []
    start, end = sorted(ranges)[0]
    for next_start, next_end in sorted(ranges)[1:]:
        if next_start <= end:
            end = max(end, next_end)
        else:
            out.append((start, end))
            start, end = next_start, next_end
    out.append((start, end))
    return out


def range_size(ranges: list[tuple[int, int]]) -> int:
    return sum(end - start for start, end in union_intervals(ranges))


def sectioned_range_size(functions: list[dict], sections: list[dict], statuses: set[str]) -> int:
    total = 0
    for section in sections:
        ranges = [
            (function["vram"], function["end"])
            for function in functions
            if function["sectionIndex"] == section["index"] and function["status"] in statuses
        ]
        total += range_size(ranges)
    return total


def complement(section: dict, intervals: list[tuple[int, int]]) -> list[tuple[int, int]]:
    out = []
    cursor = section["vram"]
    end = section["vram"] + section["size"]
    for start, stop in intervals:
        if cursor < start:
            out.append((cursor, start))
        cursor = max(cursor, stop)
    if cursor < end:
        out.append((cursor, end))
    return out


def classify_functions(definition: dict, recompile_config: dict, functions: list[dict]) -> tuple[dict[str, str], dict[str, str]]:
    replacements = {entry["symbol"]: entry for entry in recovered(definition)}
    references = {entry["symbol"] for entry in definition.get("reference", [])}
    by_name = {function["name"]: function for function in functions}
    missing = sorted(set(replacements) - set(by_name))
    if missing:
        raise ReportError(f"replacement symbols absent from the symbol table: {', '.join(missing)}")

    absorbed_by = {}
    for entry in replacements.values():
        primary = by_name[entry["symbol"]]
        primary_end = primary["vram"] + primary["size"]
        for absorbed_name in entry.get("absorbs", []):
            absorbed = by_name.get(absorbed_name)
            if absorbed is None:
                raise ReportError(f"absorbed symbol absent from the symbol table: {absorbed_name}")
            absorbed_end = absorbed["vram"] + absorbed["size"]
            if (absorbed["sectionIndex"] != primary["sectionIndex"]
                    or absorbed["vram"] < primary["vram"] or absorbed_end > primary_end):
                raise ReportError(
                    f"{absorbed_name} is not wholly inside replacement {entry['symbol']}"
                )
            absorbed_by[absorbed_name] = entry["symbol"]

    patches = recompile_config.get("patches", {})
    stubbed = set(patches.get("stubs", []))
    ignored = set(patches.get("ignored", []))
    statuses = {}
    for function in functions:
        name = function["name"]
        replacement = replacements.get(name)
        if replacement:
            status = ("matching" if replacement["status"] == "matching" else
                      "reference" if name in references else "source")
        elif name in absorbed_by:
            status = "absorbed"
        elif name in stubbed:
            status = "stubbed"
        elif name in ignored:
            status = "ignored"
        else:
            status = "generated"
        statuses[name] = status
    return statuses, absorbed_by


def sweep_coverage(sections: list[dict], functions: list[dict], statuses: dict[str, str]):
    weights = [0.0 for _ in functions]
    overlap_counts = [1 for _ in functions]
    memory = []
    holes = []
    unique_by_section = []
    for section in sections:
        section_indices = [
            index for index, function in enumerate(functions)
            if function["sectionIndex"] == section["index"]
        ]
        points = {section["vram"], section["vram"] + section["size"]}
        for index in section_indices:
            function = functions[index]
            points.add(function["vram"])
            points.add(function["vram"] + function["size"])
        ordered = sorted(points)
        section_memory = []
        for start, end in zip(ordered, ordered[1:]):
            if start == end:
                continue
            active = [
                index for index in section_indices
                if functions[index]["vram"] <= start
                and functions[index]["vram"] + functions[index]["size"] >= end
                and statuses[functions[index]["name"]] != "absorbed"
            ]
            if active:
                share = (end - start) / len(active)
                active_states = set()
                for index in active:
                    weights[index] += share
                    overlap_counts[index] = max(overlap_counts[index], len(active))
                    active_states.add(statuses[functions[index]["name"]])
                if active_states <= {"matching"}:
                    state = "matching"
                elif active_states <= SOURCE_LIKE:
                    state = "source" if "source" in active_states else "reference"
                elif active_states & SOURCE_LIKE:
                    state = "mixed-source"
                elif "generated" in active_states:
                    state = "generated"
                elif "stubbed" in active_states:
                    state = "stubbed"
                elif "ignored" in active_states:
                    state = "ignored"
                else:
                    state = "unclassified"
            else:
                state = "unclassified"
            if section_memory and section_memory[-1]["state"] == state and section_memory[-1]["end"] == start:
                section_memory[-1]["end"] = end
                section_memory[-1]["size"] += end - start
            else:
                section_memory.append({
                    "section": section["name"],
                    "start": start,
                    "end": end,
                    "size": end - start,
                    "state": state,
                })
        memory.extend(section_memory)
        intervals = [
            (functions[index]["vram"], functions[index]["vram"] + functions[index]["size"])
            for index in section_indices
        ]
        merged = union_intervals(intervals)
        unique_by_section.append(merged)
        holes.extend(
            {"section": section["name"], "start": start, "end": end, "size": end - start}
            for start, end in complement(section, merged)
        )
    return weights, overlap_counts, memory, holes, unique_by_section


def normalized_digest(paths: list[Path]) -> str:
    digest = hashlib.sha256()
    for path in paths:
        digest.update(path.name.encode("utf-8"))
        digest.update(b"\0")
        digest.update(path.read_bytes().replace(b"\r\n", b"\n"))
        digest.update(b"\0")
    return digest.hexdigest()


def build_report(config_path: Path) -> tuple[dict, Path, Path, Path]:
    inputs = load_inputs(config_path)
    definition = inputs["definition"]
    paths = inputs["paths"]
    base = inputs["base"]
    sections, functions = load_symbols(paths["symbols"])
    recompile_config = read_toml(paths["recompile_config"])
    statuses, absorbed_by = classify_functions(definition, recompile_config, functions)
    weights, overlap_counts, memory, holes, unique_by_section = sweep_coverage(
        sections, functions, statuses
    )

    replacements = {entry["symbol"]: entry for entry in recovered(definition)}
    linked = {entry["symbol"] for entry in definition.get("replacement", [])}
    output_functions = []
    for index, function in enumerate(functions):
        section = sections[function["sectionIndex"]]
        name = function["name"]
        replacement = replacements.get(name, {})
        output_functions.append({
            "name": name,
            "section": section["name"],
            "sectionIndex": function["sectionIndex"],
            "vram": function["vram"],
            "end": function["vram"] + function["size"],
            "size": function["size"],
            "status": statuses[name],
            "weight": round(weights[index], 3),
            "overlapCount": overlap_counts[index],
            "label": replacement.get("label", ""),
            "unit": replacement.get("unit", ""),
            "source": replacement.get("source", ""),
            "documentation": replacement.get("documentation", ""),
            "verification": replacement.get("verification", ""),
            "notes": replacement.get("notes", ""),
            "linked": name in linked,
            "tracked": statuses[name] != "absorbed",
            "absorbedBy": absorbed_by.get(name, ""),
        })

    declared_sum = sum(function["size"] for function in output_functions)
    unique_code = sum(sum(end - start for start, end in intervals) for intervals in unique_by_section)
    section_bytes = sum(section["size"] for section in sections)
    source_bytes = sectioned_range_size(output_functions, sections, SOURCE_LIKE)
    matching_bytes = sectioned_range_size(output_functions, sections, {"matching"})
    source_count = sum(function["status"] in SOURCE_LIKE for function in output_functions)
    linked_count = sum(function["linked"] for function in output_functions)
    linked_bytes = sectioned_range_size([f for f in output_functions if f["linked"]], sections, SOURCE_LIKE)
    matching_count = sum(function["status"] == "matching" for function in output_functions)
    declared_functions = len(output_functions)
    absorbed_count = sum(function["status"] == "absorbed" for function in output_functions)
    tracked_functions = declared_functions - absorbed_count
    totals = {
        "functions": tracked_functions,
        "declaredFunctions": declared_functions,
        "absorbedFunctions": absorbed_count,
        "sourceFunctions": source_count,
        "linkedFunctions": linked_count,
        "matchingFunctions": matching_count,
        "functionPercent": (source_count / tracked_functions * 100) if tracked_functions else 0.0,
        "declaredBytes": declared_sum,
        "uniqueCodeBytes": unique_code,
        "sectionBytes": section_bytes,
        "sourceBytes": source_bytes,
        "linkedBytes": linked_bytes,
        "matchingBytes": matching_bytes,
        "sourcePercent": (source_bytes / unique_code * 100) if unique_code else 0.0,
        "matchingPercent": (matching_bytes / unique_code * 100) if unique_code else 0.0,
        "sectionSourcePercent": (source_bytes / section_bytes * 100) if section_bytes else 0.0,
        "duplicatedDeclaredBytes": declared_sum - unique_code,
        "unclassifiedBytes": sum(hole["size"] for hole in holes),
        "mixedSourceBytes": sum(segment["size"] for segment in memory if segment["state"] == "mixed-source"),
    }

    for section in sections:
        intervals = unique_by_section[section["index"]]
        section["uniqueCodeBytes"] = sum(end - start for start, end in intervals)
        section["end"] = section["vram"] + section["size"]

    input_digest = normalized_digest([
        config_path.resolve(), paths["symbols"], paths["recompile_config"],
    ])
    report = {
        "schemaVersion": SCHEMA_VERSION,
        "project": definition["project"],
        "report": definition["report"],
        "inputDigest": input_digest,
        "totals": totals,
        "statuses": STATUS_DETAILS,
        "sections": sections,
        "holes": holes,
        "memory": memory,
        "functions": output_functions,
    }
    return report, paths["output"], paths["documentation"], base


def posix_relative(target: Path, start: Path) -> str:
    return Path(os.path.relpath(target, start)).as_posix()


def render_html(report: dict, output_path: Path, documentation_path: Path, project_root: Path) -> str:
    output_directory = output_path.parent
    enriched = dict(report)
    enriched["links"] = {
        "documentation": posix_relative(documentation_path, output_directory),
        "rootPrefix": posix_relative(project_root, output_directory) or ".",
    }
    payload = json.dumps(enriched, ensure_ascii=False, separators=(",", ":")).replace("</", "<\\/")
    title = html.escape(report["report"]["title"])
    return TEMPLATE.replace("__TITLE__", title).replace("__DATA__", payload)


def write_or_check(config_path: Path, output_override: Path | None, check: bool) -> int:
    report, configured_output, documentation, project_root = build_report(config_path)
    output = output_override.resolve() if output_override else configured_output
    rendered = render_html(report, output, documentation, project_root)
    if check:
        if not output.is_file():
            print(f"missing generated report: {output}", file=sys.stderr)
            return 1
        current = output.read_text(encoding="utf-8")
        if current == rendered:
            print(f"Decompilation report is current: {output}")
            return 0
        diff = difflib.unified_diff(
            current.splitlines(), rendered.splitlines(),
            fromfile=str(output), tofile="regenerated", lineterm=""
        )
        print(f"generated report is stale: {output}", file=sys.stderr)
        print("\n".join(list(diff)[:120]), file=sys.stderr)
        return 1
    output.parent.mkdir(parents=True, exist_ok=True)
    with output.open("w", encoding="utf-8", newline="\n") as stream:
        stream.write(rendered)
    totals = report["totals"]
    print(f"wrote {output}")
    print(
        "source-owned: "
        f"{totals['sourceFunctions']}/{totals['functions']} functions "
        f"({totals['functionPercent']:.2f}%), "
        f"{totals['sourceBytes']}/{totals['uniqueCodeBytes']} unique code bytes "
        f"({totals['sourcePercent']:.2f}%)"
    )
    return 0


TEMPLATE = r"""<!doctype html>
<!-- Generated by tools/build_decompilation_progress.py; do not edit by hand. -->
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>__TITLE__</title>
<style>
:root {
  color-scheme: light;
  --background: #f4f6f8;
  --panel: #ffffff;
  --text: #17202a;
  --muted: #5f6c7b;
  --border: #d9e0e7;
  --shadow: 0 10px 30px rgba(23, 32, 42, 0.08);
  --focus: #245d9e;
}
* { box-sizing: border-box; }
body {
  margin: 0;
  background: var(--background);
  color: var(--text);
  font-family: Inter, ui-sans-serif, system-ui, -apple-system, BlinkMacSystemFont, "Segoe UI", sans-serif;
  line-height: 1.45;
}
header {
  background: linear-gradient(135deg, #17202a, #26394d);
  color: white;
  padding: 2rem clamp(1rem, 4vw, 3rem);
}
header h1 { margin: 0 0 0.4rem; font-size: clamp(1.6rem, 3vw, 2.5rem); }
header p { margin: 0.2rem 0; color: #d8e1eb; max-width: 76rem; }
header a { color: #a9d5ff; }
main { padding: 1.25rem clamp(1rem, 4vw, 3rem) 3rem; }
.cards {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(14rem, 1fr));
  gap: 1rem;
  margin-bottom: 1rem;
}
.card, .panel {
  background: var(--panel);
  border: 1px solid var(--border);
  border-radius: 0.8rem;
  box-shadow: var(--shadow);
}
.card { padding: 1rem; }
.card .value { font-size: 1.75rem; font-weight: 750; margin: 0.2rem 0; }
.card .label, .muted { color: var(--muted); }
.progress {
  height: 0.55rem;
  overflow: hidden;
  background: #e7ebef;
  border-radius: 99px;
  margin-top: 0.65rem;
}
.progress > span { display: block; height: 100%; background: #57a773; }
.panel { padding: 1rem; margin: 1rem 0; }
.panel h2, .panel h3 { margin-top: 0; }
.legend { display: flex; flex-wrap: wrap; gap: 0.55rem 1rem; margin: 0.5rem 0 1rem; }
.legend-item { display: inline-flex; align-items: center; gap: 0.4rem; color: var(--muted); }
.swatch { width: 0.9rem; height: 0.9rem; border-radius: 0.2rem; display: inline-block; }
.memory-section { margin: 1.1rem 0; }
.memory-heading {
  display: flex;
  justify-content: space-between;
  gap: 1rem;
  flex-wrap: wrap;
  color: var(--muted);
  font-size: 0.9rem;
}
.memory-bar {
  position: relative;
  height: 2.4rem;
  margin-top: 0.4rem;
  overflow: hidden;
  border: 1px solid #aeb8c2;
  border-radius: 0.45rem;
  background: #39424d;
}
.memory-segment {
  position: absolute;
  top: 0;
  bottom: 0;
  border-right: 1px solid rgba(255,255,255,0.08);
  cursor: crosshair;
}
.controls {
  display: flex;
  flex-wrap: wrap;
  gap: 0.75rem;
  align-items: end;
  margin: 0.8rem 0;
}
label { display: grid; gap: 0.25rem; color: var(--muted); font-size: 0.9rem; }
input, select {
  min-width: 13rem;
  border: 1px solid var(--border);
  border-radius: 0.45rem;
  padding: 0.55rem 0.65rem;
  color: var(--text);
  background: white;
  font: inherit;
}
input:focus, select:focus, .tile:focus { outline: 2px solid var(--focus); outline-offset: 2px; }
.treemap-wrap {
  position: relative;
  width: 100%;
  aspect-ratio: 16 / 9;
  min-height: 24rem;
  overflow: hidden;
  border: 1px solid var(--border);
  border-radius: 0.65rem;
  background: #24303d;
}
.tile {
  position: absolute;
  overflow: hidden;
  border: 1px solid rgba(255,255,255,0.45);
  color: white;
  padding: 0.25rem;
  font-size: 0.72rem;
  line-height: 1.15;
  cursor: pointer;
  text-shadow: 0 1px 2px rgba(0,0,0,0.55);
}
.tile.dim { opacity: 0.15; }
.tile.match { outline: 3px solid #fff200; z-index: 3; }
.tile span { display: block; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.detail {
  margin-top: 0.8rem;
  padding: 0.8rem;
  border-left: 4px solid #57a773;
  background: #f2f7f4;
  border-radius: 0.35rem;
}
.grid-two {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(min(100%, 34rem), 1fr));
  gap: 1rem;
}
.table-wrap { overflow-x: auto; }
table { width: 100%; border-collapse: collapse; font-size: 0.92rem; }
th, td { padding: 0.5rem 0.55rem; border-bottom: 1px solid var(--border); text-align: left; vertical-align: top; }
th { color: var(--muted); font-weight: 650; white-space: nowrap; }
td.numeric, th.numeric { text-align: right; font-variant-numeric: tabular-nums; }
code { background: #eef1f4; border-radius: 0.25rem; padding: 0.05rem 0.25rem; }
a { color: #1f5e9e; }
footer { color: var(--muted); font-size: 0.9rem; max-width: 90rem; }
.empty { color: var(--muted); padding: 1rem; }
@media (max-width: 700px) {
  .treemap-wrap { min-height: 18rem; }
  input, select { min-width: 100%; width: 100%; }
  label { width: 100%; }
}
</style>
</head>
<body>
<header>
  <h1>__TITLE__</h1>
  <p id="subtitle"></p>
  <p><a id="method-link" href="#">Read the decompilation approach</a></p>
</header>
<main>
  <section class="cards" id="summary" aria-label="Progress summary"></section>

  <section class="panel">
    <h2>Legend and measurement</h2>
    <div class="legend" id="legend"></div>
    <p class="muted" id="status-counts"></p>
    <p class="muted">
      Function progress compares completely recovered entries with independent symbol entries.
      Reference source is recovered and verified, but the game does not link it.
      Non-independent split fragments absorbed by a complete replacement are excluded from that
      denominator rather than counted as remaining work.
      Byte progress compares ranges covered by complete source replacements with declared function
      ranges. Ranges are unioned within each code section and then summed, so overlays reusing one
      runtime address remain distinct bodies. Overlapping declarations do not double-count bytes in
      the headline percentage; coverage that also has a non-source declaration is reported as
      mixed-source. In the function treemap, shared bytes are divided evenly between the entries that
      cover them so overlapping alternate entries retain visible area without inflating the whole.
      Unclassified bytes are inside a declared code section but outside every function range; they
      remain part of the preservation target even though they are not in the code-byte denominator.
    </p>
  </section>

  <section class="panel">
    <h2>Memory map</h2>
    <p class="muted">The linear runtime address space. Select a colored range to inspect the declarations covering it.</p>
    <div id="memory"></div>
    <div class="detail" id="memory-detail" hidden></div>
  </section>

  <section class="panel">
    <h2>Function treemap</h2>
    <p class="muted">Area is proportional to effective code bytes. Select a status to isolate it; search to highlight entries.</p>
    <div class="controls">
      <label>Status
        <select id="status-filter"></select>
      </label>
      <label>Search functions, units, or labels
        <input id="search" type="search" placeholder="For example: vehicle, menu, func_80019D20">
      </label>
    </div>
    <div class="treemap-wrap" id="treemap" role="img" aria-label="Function size treemap colored by decompilation status"></div>
    <div class="detail" id="function-detail" hidden></div>
  </section>

  <div class="grid-two">
    <section class="panel">
      <h2>Recovered source</h2>
      <div class="table-wrap"><table id="source-table"></table></div>
    </section>
    <section class="panel">
      <h2>Largest remaining declarations</h2>
      <div class="table-wrap"><table id="remaining-table"></table></div>
    </section>
  </div>

  <section class="panel" id="search-panel" hidden>
    <h2>Search results</h2>
    <div class="table-wrap"><table id="search-table"></table></div>
  </section>

  <footer>
    <p id="digest"></p>
    <p>This report is generated from checked-in symbol, recompilation, and replacement-registry inputs. It contains no ROM bytes.</p>
  </footer>
</main>
<script>
const REPORT = __DATA__;

const number = new Intl.NumberFormat(undefined);
const percentFormat = new Intl.NumberFormat(undefined, {minimumFractionDigits: 2, maximumFractionDigits: 2});
const hex = value => "0x" + value.toString(16).padStart(8, "0");
const esc = value => String(value ?? "").replace(/[&<>'"]/g, character => ({
  "&": "&amp;", "<": "&lt;", ">": "&gt;", "'": "&#39;", '"': "&quot;"
}[character]));
const pct = value => percentFormat.format(value) + "%";
const statusOf = key => REPORT.statuses[key] || {label: key, color: "#777", description: ""};
const sourceLike = status => ["source", "matching", "reference"].includes(status);

function link(path, text) {
  if (!path) return "";
  const href = REPORT.links.rootPrefix === "." ? path : REPORT.links.rootPrefix + "/" + path;
  return `<a href="${esc(href)}">${esc(text || path)}</a>`;
}

function renderSummary() {
  const t = REPORT.totals;
  const cards = [
    {
      label: "Complete source function entries",
      value: `${number.format(t.sourceFunctions)} / ${number.format(t.functions)}`,
      detail: `${pct(t.functionPercent)} of independent entries; ${number.format(t.absorbedFunctions)} split fragments absorbed`,
      width: t.functionPercent
    },
    {
      label: "Recovered source code coverage",
      value: `${number.format(t.sourceBytes)} / ${number.format(t.uniqueCodeBytes)}`,
      detail: `${pct(t.sourcePercent)} of unique declared code bytes; ${number.format(t.mixedSourceBytes)} bytes overlap non-source declarations`,
      width: t.sourcePercent
    },
    {
      label: "Source linked into the game",
      value: `${number.format(t.linkedBytes)} bytes`,
      detail: `${number.format(t.linkedFunctions)} entries. The rest of the recovered source is reference only: the host or the recompiled original runs instead`,
      width: t.uniqueCodeBytes ? t.linkedBytes / t.uniqueCodeBytes * 100 : 0
    },
    {
      label: "Byte-matched preservation",
      value: `${number.format(t.matchingBytes)} bytes`,
      detail: `${number.format(t.matchingFunctions)} entries, ${pct(t.matchingPercent)} of unique code`,
      width: t.matchingPercent
    },
    {
      label: "Unclassified section bytes",
      value: number.format(t.unclassifiedBytes),
      detail: `${number.format(t.duplicatedDeclaredBytes)} bytes are duplicated by overlapping declarations`,
      width: t.sectionBytes ? t.unclassifiedBytes / t.sectionBytes * 100 : 0
    }
  ];
  document.getElementById("summary").innerHTML = cards.map(card => `
    <article class="card">
      <div class="label">${esc(card.label)}</div>
      <div class="value">${esc(card.value)}</div>
      <div class="muted">${esc(card.detail)}</div>
      <div class="progress"><span style="width:${Math.max(0, Math.min(100, card.width))}%"></span></div>
    </article>`).join("");
}

function renderLegend() {
  document.getElementById("legend").innerHTML = Object.entries(REPORT.statuses).map(([key, status]) => `
    <span class="legend-item" title="${esc(status.description)}">
      <span class="swatch" style="background:${esc(status.color)}"></span>${esc(status.label)}
    </span>`).join("");
  const counts = new Map();
  for (const f of REPORT.functions.filter(f => f.tracked)) counts.set(f.status, (counts.get(f.status) || 0) + 1);
  document.getElementById("status-counts").textContent = "Independent entries: " +
    ["matching", "source", "reference", "generated", "stubbed", "ignored"]
      .map(status => `${statusOf(status).label} ${number.format(counts.get(status) || 0)}`)
      .join(" · ");
}

function renderMemory() {
  const host = document.getElementById("memory");
  host.innerHTML = REPORT.sections.map(section => {
    const segments = REPORT.memory.filter(segment => segment.section === section.name).map(segment => {
      const left = (segment.start - section.vram) / section.size * 100;
      const width = segment.size / section.size * 100;
      const state = statusOf(segment.state);
      return `<div class="memory-segment" tabindex="0" data-section="${esc(section.name)}" data-start="${segment.start}" data-end="${segment.end}"
        style="left:${left}%;width:${width}%;background:${esc(state.color)}"
        title="${esc(`${state.label}: ${hex(segment.start)}..${hex(segment.end)}, ${number.format(segment.size)} bytes`)}"></div>`;
    }).join("");
    return `<section class="memory-section">
      <div class="memory-heading"><strong>${esc(section.name)}</strong>
      <span>${hex(section.vram)}..${hex(section.end)} · ${number.format(section.size)} bytes span · ${number.format(section.uniqueCodeBytes)} declared code bytes</span></div>
      <div class="memory-bar">${segments}</div>
    </section>`;
  }).join("");
  host.querySelectorAll(".memory-segment").forEach(segment => {
    const show = () => showMemoryRange(segment.dataset.section, Number(segment.dataset.start), Number(segment.dataset.end));
    segment.addEventListener("click", show);
    segment.addEventListener("keydown", event => { if (event.key === "Enter" || event.key === " ") show(); });
  });
}

function overlapping(start, end, f) {
  return f.vram < end && f.end > start;
}

function showMemoryRange(sectionName, start, end) {
  const matches = REPORT.functions.filter(f => f.section === sectionName && overlapping(start, end, f));
  const counts = new Map();
  for (const f of matches) counts.set(f.status, (counts.get(f.status) || 0) + 1);
  const detail = document.getElementById("memory-detail");
  detail.hidden = false;
  detail.innerHTML = `<strong>${hex(start)}..${hex(end)}</strong> · ${number.format(end - start)} bytes ·
    ${number.format(matches.length)} covering declaration${matches.length === 1 ? "" : "s"}<br>
    ${[...counts].map(([status, count]) => `${esc(statusOf(status).label)}: ${number.format(count)}`).join(" · ")}
    ${matches.length ? `<ol>${matches.slice(0, 20).map(f => `<li><button type="button" class="linklike" data-function="${esc(f.name)}">${esc(f.name)}</button>
      ${esc(statusOf(f.status).label)}, ${number.format(f.size)} bytes</li>`).join("")}</ol>
      ${matches.length > 20 ? `<p class="muted">Only the first 20 declarations are listed.</p>` : ""}` : ""}`;
  detail.querySelectorAll("[data-function]").forEach(button => {
    button.addEventListener("click", () => showFunction(REPORT.functions.find(f => f.name === button.dataset.function)));
  });
}

function layoutBinary(items, x, y, width, height, output) {
  if (!items.length) return;
  if (items.length === 1) {
    output.push({item: items[0], x, y, width, height});
    return;
  }
  const total = items.reduce((sum, item) => sum + item.weight, 0);
  const half = total / 2;
  let accumulated = 0;
  let cut = 0;
  while (cut < items.length - 1 && (accumulated + items[cut].weight <= half || cut === 0)) {
    accumulated += items[cut].weight;
    cut += 1;
  }
  const first = items.slice(0, cut);
  const second = items.slice(cut);
  const fraction = accumulated / total;
  if (width >= height) {
    const firstWidth = width * fraction;
    layoutBinary(first, x, y, firstWidth, height, output);
    layoutBinary(second, x + firstWidth, y, width - firstWidth, height, output);
  } else {
    const firstHeight = height * fraction;
    layoutBinary(first, x, y, width, firstHeight, output);
    layoutBinary(second, x, y + firstHeight, width, height - firstHeight, output);
  }
}

function filteredFunctions() {
  const filter = document.getElementById("status-filter").value;
  return REPORT.functions
    .filter(f => f.tracked)
    .filter(f => filter === "all" || f.status === filter)
    .filter(f => f.weight > 0)
    .sort((a, b) => b.weight - a.weight || a.name.localeCompare(b.name));
}

function renderTreemap() {
  const host = document.getElementById("treemap");
  const query = document.getElementById("search").value.trim().toLowerCase();
  const items = filteredFunctions();
  const rects = [];
  layoutBinary(items, 0, 0, 1, 1, rects);
  if (!rects.length) {
    host.innerHTML = `<div class="empty">No functions match this status.</div>`;
    return;
  }
  host.innerHTML = rects.map(rect => {
    const f = rect.item;
    const status = statusOf(f.status);
    const haystack = `${f.name} ${f.label} ${f.unit}`.toLowerCase();
    const matched = query && haystack.includes(query);
    const dim = query && !matched;
    const x = rect.x * 100, y = rect.y * 100, width = rect.width * 100, height = rect.height * 100;
    const label = width > 9 && height > 6 ? `<span>${esc(f.label || f.name)}</span><span>${number.format(f.size)} B</span>` : "";
    return `<div class="tile ${dim ? "dim" : ""} ${matched ? "match" : ""}" tabindex="0" data-function="${esc(f.name)}"
      style="left:${x}%;top:${y}%;width:${width}%;height:${height}%;background:${esc(status.color)}"
      title="${esc(`${f.name}\n${status.label}\n${hex(f.vram)}..${hex(f.end)}\n${number.format(f.size)} declared bytes; effective ${number.format(Math.round(f.weight))} bytes`)}">${label}</div>`;
  }).join("");
  host.querySelectorAll(".tile").forEach(tile => {
    const show = () => showFunction(REPORT.functions.find(f => f.name === tile.dataset.function));
    tile.addEventListener("click", show);
    tile.addEventListener("keydown", event => { if (event.key === "Enter" || event.key === " ") show(); });
  });
}

function row(functions, includeVerification) {
  return functions.map(f => `<tr>
    <td><code>${esc(f.name)}</code>${f.label ? `<br>${esc(f.label)}` : ""}</td>
    <td>${esc(statusOf(f.status).label)}${f.absorbedBy ? `<br><span class="muted">absorbed by <code>${esc(f.absorbedBy)}</code></span>` : ""}</td>
    <td class="numeric">${hex(f.vram)}</td>
    <td class="numeric">${number.format(f.size)}</td>
    <td class="numeric">${number.format(Math.round(f.weight))}</td>
    ${includeVerification ? `<td>${esc(f.verification)}${f.documentation ? `<br>${link(f.documentation, "Evidence")}` : ""}${f.source ? ` · ${link(f.source, "Source")}` : ""}</td>` : ""}
  </tr>`).join("");
}

function tableHead(includeVerification) {
  return `<thead><tr><th>Function</th><th>Status</th><th class="numeric">Address</th>
    <th class="numeric">Declared bytes</th><th class="numeric">Effective bytes</th>
    ${includeVerification ? "<th>Verification and links</th>" : ""}</tr></thead>`;
}

function renderTables() {
  const sources = REPORT.functions.filter(f => sourceLike(f.status)).sort((a, b) => a.unit.localeCompare(b.unit) || a.name.localeCompare(b.name));
  document.getElementById("source-table").innerHTML = tableHead(true) + `<tbody>${row(sources, true)}</tbody>`;
  const remaining = REPORT.functions.filter(f => f.tracked && !sourceLike(f.status)).sort((a, b) => b.size - a.size || a.name.localeCompare(b.name)).slice(0, 100);
  document.getElementById("remaining-table").innerHTML = tableHead(false) + `<tbody>${row(remaining, false)}</tbody>`;
}

function renderSearchResults() {
  const query = document.getElementById("search").value.trim().toLowerCase();
  const panel = document.getElementById("search-panel");
  if (query.length < 2) {
    panel.hidden = true;
    return;
  }
  const matches = REPORT.functions.filter(f => `${f.name} ${f.label} ${f.unit}`.toLowerCase().includes(query))
    .sort((a, b) => b.size - a.size || a.name.localeCompare(b.name)).slice(0, 200);
  panel.hidden = false;
  document.getElementById("search-table").innerHTML = tableHead(true) + `<tbody>${row(matches, true)}</tbody>`;
}

function showFunction(f) {
  if (!f) return;
  const detail = document.getElementById("function-detail");
  detail.hidden = false;
  detail.innerHTML = `<strong><code>${esc(f.name)}</code>${f.label ? ` — ${esc(f.label)}` : ""}</strong><br>
    ${esc(statusOf(f.status).label)} · ${hex(f.vram)}..${hex(f.end)} ·
    ${number.format(f.size)} declared bytes · effective ${number.format(Math.round(f.weight))} bytes ·
    ${f.tracked ? `overlap coverage count ${number.format(f.overlapCount)}` : `absorbed by ${esc(f.absorbedBy)}`}<br>
    ${f.unit ? `Unit: ${esc(f.unit)}<br>` : ""}
    ${f.verification ? `${esc(f.verification)}<br>` : ""}
    ${f.notes ? `${esc(f.notes)}<br>` : ""}
    ${f.documentation ? `${link(f.documentation, "Evidence documentation")} ` : ""}
    ${f.source ? `${link(f.source, "Readable source")}` : ""}`;
  detail.scrollIntoView({behavior: "smooth", block: "nearest"});
}

function initialize() {
  document.getElementById("subtitle").textContent = `${REPORT.project.target} · ${REPORT.project.method}`;
  document.getElementById("method-link").href = REPORT.links.documentation;
  document.getElementById("digest").textContent = `Input digest ${REPORT.inputDigest}; schema version ${REPORT.schemaVersion}.`;
  const filter = document.getElementById("status-filter");
  const statuses = [...new Set(REPORT.functions.filter(f => f.tracked).map(f => f.status))];
  filter.innerHTML = `<option value="all">All statuses</option>` + statuses.map(status =>
    `<option value="${esc(status)}">${esc(statusOf(status).label)}</option>`).join("");
  filter.addEventListener("change", renderTreemap);
  document.getElementById("search").addEventListener("input", () => {
    renderTreemap();
    renderSearchResults();
  });
  renderSummary();
  renderLegend();
  renderMemory();
  renderTreemap();
  renderTables();
}

initialize();
</script>
</body>
</html>
"""


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--config", type=Path, default=ROOT / "decompilation.toml")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args(argv)
    try:
        return write_or_check(args.config.resolve(), args.output, args.check)
    except ReportError as error:
        print(f"decompilation progress: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
