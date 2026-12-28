"""Check exact CTest coverage, including tests which must not exist for a given profile."""
import json
from pathlib import Path
import sys

manifest, media, markdown = sys.argv[1:]
expected = {"chat_limits_test", "chat_media_test", "media_origin_test"}
if media == "ON":
    expected.update({"chat_dib_test", "chat_frame_test", "chat_preview_test", "chat_import_test",
                     "media_cache_test", "media_cache_queue_test"})
    if markdown == "ON":
        expected.add("markdown_history_test")

tests = json.loads(Path(manifest).read_text(encoding="utf-8"))["tests"]
actual = {test["name"] for test in tests}
if actual != expected or len(tests) != len(expected):
    raise SystemExit(f"Wrong media test set. Missing {expected - actual}, extra {actual - expected}")
print(f"Verified {len(expected)} tests", sorted(actual))
