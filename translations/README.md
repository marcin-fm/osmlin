# Interface translations

The display language menu offers the system default, English and the available
partial catalogs. The choice is global, independent of map-label language, and
applies after restarting the application. The selected locale controls Qt
number/date formatting and text direction as well as catalog selection. An
unknown saved preference falls back to the system locale; missing catalogs and
messages fall back to English source text.

The six shared Main strings in each catalog use the corresponding
`shared_string_*` translations from OsmAnd's Android `res/values-{fr,de,ar}`
resources. The recording count is separately translated for Qt numerus rules;
it is not claimed to be an Android string. These catalogs intentionally cover
only those seven messages in their named QML contexts, not all occurrences of
the same English text elsewhere. Review context and placeholders before
reusing Android wording.

Builds require Qt LinguistTools. The localization tests load the generated QM
files and exercise QML translations, plural forms, fallback and layout direction.
They do not establish full-screen RTL layout or large-text accessibility.
