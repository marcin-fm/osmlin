# Android POI type phrases

The JSON files contain the primary `poi_*` phrases and their semicolon-separated synonyms from OsmAnd
Android `OsmAnd/res/values*/phrases.xml` at revision
`5bfbc7375d90f224c4f87099ba6bb23ad0286208`. Regenerate using
`python3 scripts/import-poi-phrases.py /path/to/OsmAnd/OsmAnd/res`.
Supported UI catalog languages are French, German and Arabic; missing strings
and other locales fall back to English, then humanized unknown subtype keys.
