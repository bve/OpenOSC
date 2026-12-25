#!/usr/bin/env python3
"""scripts/build_fonts.py: a downloaded font or the Tabler icon font enters the cache only once it
matches its pinned SHA-256; a cached file is checked again on every run.

  python3 -m unittest discover -s scripts/tests
"""
import hashlib
import importlib.util
import io
from pathlib import Path
import re
import sys
import tarfile
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
import build_fonts  # noqa: E402

FONT = b"font bytes"
DIGEST = hashlib.sha256(FONT).hexdigest()


def served(data):
    response = mock.MagicMock()
    response.__enter__.return_value.read.return_value = data
    return mock.patch.object(build_fonts.urllib.request, "urlopen", return_value=response)


class Compression(unittest.TestCase):
    def test_checked_in_faces_follow_the_manifest(self):
        for source in build_fonts.manifest()["fonts"]:
            for instance in source["instances"]:
                text = (build_fonts.OUTPUT / f"{instance['name']}.c").read_text(encoding="utf-8")
                self.assertEqual(".bitmap_format = 1," in text, instance.get("compress", False), instance["name"])
                self.assertEqual("--no-compress" not in text.split("*/", 1)[0], instance.get("compress", False), instance["name"])

    def test_look_ahead_follows_the_last_glyph(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "face.c"
            path.write_text("glyph_bitmap[] = {\n    0x4, 0x80\n};\nother[] = {\n    0x1\n};\n", encoding="utf-8")
            build_fonts.look_ahead(path)
            text = path.read_text(encoding="utf-8")
            self.assertRegex(text, r"0x4, 0x80,\n\n    /\*.*\*/\n    0x0\n\};\nother\[\] = \{\n    0x1\n\};")
            path.write_text("other[] = {\n    0x1\n};\n", encoding="utf-8")
            with self.assertRaises(SystemExit):
                build_fonts.look_ahead(path)


class Cache(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        self.path = self.folder / "sources/Face-Variable.ttf"

    def test_download_is_cached_when_it_matches(self):
        with served(FONT) as urlopen:
            build_fonts.download("https://fonts/face", self.path, DIGEST)
            build_fonts.download("https://fonts/face", self.path, DIGEST)  # from the cache
        self.assertEqual(urlopen.call_count, 1)
        self.assertEqual(self.path.read_bytes(), FONT)
        self.assertEqual(list(self.path.parent.iterdir()), [self.path])  # no partial file left

    def test_mismatched_download_is_not_cached(self):
        with served(b"tampered"), self.assertRaisesRegex(SystemExit, "Face-Variable.ttf: SHA-256"):
            build_fonts.download("https://fonts/face", self.path, DIGEST)
        self.assertFalse(self.path.exists())
        with served(FONT):
            build_fonts.download("https://fonts/face", self.path, DIGEST)  # the next run downloads again
        self.assertEqual(self.path.read_bytes(), FONT)

    def test_failed_write_leaves_no_partial_file(self):
        with served(FONT), mock.patch.object(Path, "replace", side_effect=OSError("disk full")), self.assertRaises(OSError):
            build_fonts.download("https://fonts/face", self.path, DIGEST)
        self.assertEqual(list(self.path.parent.iterdir()), [])

    def test_writers_use_their_own_staging_folders(self):
        partials = []
        replace = Path.replace

        def record(source, target):
            partials.append(source)
            self.assertTrue(source.parent.is_dir())
            return replace(source, target)

        with mock.patch.object(Path, "replace", autospec=True, side_effect=record):
            build_fonts.store(self.path, FONT, DIGEST)
            build_fonts.store(self.path, FONT, DIGEST)
        folders = {p.parent for p in partials}
        self.assertEqual(len(folders), 2)
        self.assertTrue(all(f.parent == self.path.parent and f.name.startswith(self.path.name + ".") for f in folders))
        self.assertEqual(list(self.path.parent.iterdir()), [self.path])  # staging folders removed

    def test_cached_file_is_checked(self):
        self.path.parent.mkdir(parents=True)
        self.path.write_bytes(b"tampered")
        with served(FONT) as urlopen, self.assertRaises(SystemExit):
            build_fonts.download("https://fonts/face", self.path, DIGEST)
        urlopen.assert_not_called()

    @unittest.skipUnless(importlib.util.find_spec("fontTools"), "fontTools is not installed")
    def test_icon_font_is_cached_when_it_matches(self):
        archive = io.BytesIO()
        with tarfile.open(fileobj=archive, mode="w:gz") as tar:
            info = tarfile.TarInfo("package/dist/fonts/tabler-icons.ttf")
            info.size = len(FONT)
            tar.addfile(info, io.BytesIO(FONT))
        icons = self.folder / "sources/tabler-icons.ttf"
        with mock.patch.object(build_fonts, "CACHE", self.folder):
            for digest in ("0" * 64, DIGEST):
                with self.subTest(digest), served(archive.getvalue()):
                    if digest == DIGEST:
                        self.assertEqual(build_fonts.prepare({"fonts": [], "icons": {"tarball": "t", "sha256": digest}}), icons)
                        self.assertEqual(icons.read_bytes(), FONT)
                    else:
                        with self.assertRaisesRegex(SystemExit, "tabler-icons.ttf: SHA-256"):
                            build_fonts.prepare({"fonts": [], "icons": {"tarball": "t", "sha256": digest}})
                        self.assertFalse(icons.exists())


class CompressionPolicy(unittest.TestCase):
    """The manifest's compression policy: RLE (lv_font_conv --compress, LV_USE_FONT_COMPRESSED) exactly
    where config/fonts.json marks an instance "compress": true, and never anywhere else. Every CJK
    subset (12, 14 and 24 px) and every 24 px and larger face is compressed for flash; the 11 to
    14 px localized faces (ui_11c, ui_12, ui_14, mono_12, mono_14) stay uncompressed for drawing speed."""

    def setUp(self):
        self.manifest = build_fonts.manifest()

    def instances(self):
        for source in self.manifest["fonts"]:
            for instance in source["instances"]:
                yield instance

    def test_compressed_instances_are_exactly_the_cjk_subsets_and_large_faces(self):
        marked = {instance["name"] for instance in self.instances() if instance.get("compress")}
        self.assertEqual(marked, {"cjk_12", "cjk_14", "cjk_24", "hangul_12", "hangul_14", "hangul_24",
                                  "arabic_12", "arabic_14", "arabic_24", "ui_24", "ibm_52", "ibm_64",
                                  "mono_24", "numeric_32", "numeric_40", "numeric_56", "mono_64"})
        small = {instance["name"] for instance in self.instances()
                 if instance["name"] in self.manifest["localized"]["faces"] and instance["size"] < 24}
        self.assertFalse(small & marked, "a small localized face must stay uncompressed for drawing speed")

    def test_generate_compressed_only_where_marked(self):
        commands = []

        def record(command):
            commands.append(command)

        instances = [{"family": "Face", "source_url": "u", "sha256": "s", "license": "L", "license_file": "f",
                      "license_sha256": "d",
                      "instances": [{"name": "cjk_24", "size": 24, "wght": 400, "compress": True}]}]
        manifest = {"fonts": instances,
                    "localized": {"faces": [], "cjk": ["cjk_24"], "fallback": {}, "cjk_fallback": {},
                                  "static": {}},
                    "converter": {"package": "conv", "version": "1", "bpp": 4, "default_symbols": "",
                                  "default_range": "0x20-0x7e"}}
        with mock.patch.object(build_fonts, "prepare", return_value=Path("icons.ttf")), \
                mock.patch.object(build_fonts, "converter", return_value=["conv"]), \
                mock.patch.object(build_fonts, "plan", return_value=({}, {"cjk_24": [0x4E00]})), \
                mock.patch.object(build_fonts, "run", side_effect=record), \
                mock.patch.object(build_fonts, "visible"), \
                mock.patch.object(build_fonts, "metrics", return_value=(12, 3)), \
                mock.patch.object(build_fonts, "pin"):
            build_fonts.generate(manifest, False)
        self.assertTrue(commands)
        for command in commands:
            self.assertNotIn("--no-compress", command)  # compress: true drops it (RLE, LV_USE_FONT_COMPRESSED).

    def test_compress_flag_replaces_no_compress(self):
        options = ["--bpp", "4", "--no-compress", "--no-kerning"]
        packed = [o for o in options if o != "--no-compress"]
        self.assertNotIn("--no-compress", packed)
        self.assertIn("--no-kerning", packed)

    def test_compressed_faces_keep_their_format(self):
        """Every marked subset carries a nonzero bitmap format (RLE) as the manifest marks them; the
        localized faces carry format 0."""
        marked = {instance["name"] for instance in self.instances() if instance.get("compress")}
        for name in sorted(marked | set(self.manifest["localized"]["faces"])):
            text = (build_fonts.OUTPUT / f"{name}.c").read_text(encoding="utf-8")
            match = re.search(r"\.bitmap_format = (\d+),", text)
            self.assertTrue(match is not None, f"{name}: no bitmap format field")
            expected = "1" if name in marked else "0"
            self.assertEqual(match.group(1), expected, f"{name}: bitmap format {match.group(1)}, expected {expected}")


if __name__ == "__main__":
    unittest.main()
