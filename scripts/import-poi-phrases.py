#!/usr/bin/env python3
"""Import Android's primary POI phrases; pass OsmAnd/OsmAnd/res as the argument."""
import json
import pathlib
import sys
import xml.etree.ElementTree as ET

source = pathlib.Path(sys.argv[1])
destination = pathlib.Path(__file__).resolve().parent.parent / "resources" / "poi-phrases"
destination.mkdir(parents=True, exist_ok=True)
for language, directory in (("en", "values"), ("fr", "values-fr"), ("de", "values-de"), ("ar", "values-ar")):
    root = ET.parse(source / directory / "phrases.xml").getroot()
    result = {}
    for entry in root.findall("string"):
        key = entry.get("name", "")
        if not key.startswith("poi_"):
            continue
        text = "".join(entry.itertext()).split(";", 1)[0].strip()
        # Android string resources escape literal punctuation with a backslash.
        text = text.replace("\\'", "'").replace('\\"', '"').replace("\\@", "@").replace("\\?", "?").replace("\\\\", "\\")
        if text:
            result[key[4:]] = text
    (destination / f"{language}.json").write_text(
        json.dumps(result, ensure_ascii=False, sort_keys=True, indent=2) + "\n", encoding="utf-8"
    )
