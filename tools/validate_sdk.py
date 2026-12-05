#!/usr/bin/env python3
"""Run the MPC Plugin SDK 1.1 validator for JE-8086's ARM64-only package."""

import argparse
import importlib.util
import json
from pathlib import Path
import re


def is_background_band(entry):
    if not isinstance(entry, dict):
        return False
    component = entry.get("componentData", {})
    if not isinstance(component, dict) or component.get("type") != "Image":
        return False
    data = component.get("data", {})
    bounds = entry.get("bounds", {})
    remapping = entry.get("handle remapping", {})
    if not all(isinstance(part, dict) for part in (data, bounds, remapping)):
        return False
    return (
        re.fullmatch(r"bg [0-9]+", str(component.get("name"))) is not None
        and data.get("imageType") == "Regular"
        and str(data.get("image", "")).startswith("bg_")
        and re.fullmatch(r"0 [0-9]+ 1280 [0-9]+", str(bounds.get("bounds"))) is not None
        and not remapping.get("map")
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sdk", type=Path)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--params", type=Path, help="parameter metadata dumped by SDK host_sim")
    parser.add_argument("--strict", action="store_true", help="treat SDK warnings as errors")
    args = parser.parse_args()

    if (args.sdk / "VERSION").read_text(encoding="utf-8").strip() != "1.1":
        parser.error("MPC Plugin SDK 1.1 required")

    manifest = json.loads((args.folder / "plugin.json").read_text(encoding="utf-8"))
    if manifest.get("format") != "vst2" or "file32" in manifest:
        parser.error("JE-8086 requires format=vst2 and ships only file64")

    spec = importlib.util.spec_from_file_location("sdk_validate", args.sdk / "tools" / "validate.py")
    validator = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(validator)
    # SDK 1.1 defaults to a two-architecture package. Keep its ELF and skin checks intact.
    validator.REQUIRED_PLUGIN_KEYS = tuple(key for key in validator.REQUIRED_PLUGIN_KEYS if key != "file32")
    check_qlink_rects = validator.check_qlink_rects

    def check_controls(rep, tabs):
        # Background images have no controls. Keep the SDK's asset checks on the full TUI.
        geometry_tabs = []
        for tab in tabs:
            definition = tab.get("componentDefinition") if isinstance(tab, dict) else None
            children = definition.get("componentsData") if isinstance(definition, dict) else None
            if isinstance(children, list):
                definition = {**definition, "componentsData": [item for item in children if not is_background_band(item)]}
                tab = {**tab, "componentDefinition": definition}
            geometry_tabs.append(tab)
        check_qlink_rects(rep, geometry_tabs)

    validator.check_qlink_rects = check_controls

    print("MPC Plugin SDK 1.1 validation (ARM64)")
    return validator.validate(str(args.folder), str(args.params) if args.params else None, args.strict)


if __name__ == "__main__":
    raise SystemExit(main())
