import contextlib
import io
import os
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

from tools import wad_patch


def fixture(payload):
    header = bytearray(304)
    header[:4] = b"RW\x03\x04"
    struct.pack_into("<I", header, 268, 1)
    struct.pack_into("<III", header, 280, len(header), len(payload), len(payload))
    return bytes(header) + payload


class WadFileSafety(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.game = self.root / "first"
        self.mod = self.root / "second"
        self.output = self.root / "output"
        self.game.write_bytes(fixture(b"first"))
        self.mod.write_bytes(fixture(b"second"))

    def snapshot(self):
        return {p.name: p.read_bytes() for p in self.root.iterdir()}

    def invoke(self, *paths):
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
            wad_patch.main([str(path) for path in paths])

    def assert_refused(self, *paths):
        before = self.snapshot()
        with self.assertRaises(SystemExit) as error:
            self.invoke(*paths)
        self.assertNotEqual(error.exception.code, 0)
        self.assertEqual(before, self.snapshot())

    def test_requires_explicit_paths(self):
        self.assert_refused()
        self.assert_refused(self.game, self.mod)

    def test_outputs_only_a_new_file(self):
        before = self.snapshot()
        self.invoke(self.game, self.mod, self.output)
        after = self.snapshot()
        self.assertTrue(after.pop(self.output.name))
        self.assertEqual(before, after)
        self.assert_refused(self.game, self.mod, self.output)

    def test_refuses_either_input_and_alias(self):
        alias = self.root / "alias"
        os.link(self.mod, alias)
        for target in (self.game, self.mod, alias):
            with self.subTest(target=target):
                self.assert_refused(self.game, self.mod, target)

    def test_rejects_invalid_ranges_in_either_input(self):
        for source in (self.game, self.mod):
            good = source.read_bytes()
            overlap = bytearray(good)
            struct.pack_into("<I", overlap, 280, 272)
            for bad in (good[:271], good[:303], good[:-1], overlap):
                with self.subTest(source=source, size=len(bad)):
                    source.write_bytes(bad)
                    self.assert_refused(self.game, self.mod, self.output)
            source.write_bytes(good)

    def test_failed_flush_removes_staging_file(self):
        with patch.object(os, "fsync", side_effect=OSError("disk full")) as sync:
            self.assert_refused(self.game, self.mod, self.output)
            sync.assert_called_once()

    def test_interruption_removes_staging_file(self):
        before = self.snapshot()
        with patch.object(os, "fsync", side_effect=KeyboardInterrupt):
            with self.assertRaises(KeyboardInterrupt):
                self.invoke(self.game, self.mod, self.output)
        self.assertEqual(before, self.snapshot())

    def test_does_not_overwrite_a_late_arriving_file(self):
        expected = self.snapshot()
        expected[self.output.name] = b"other writer"
        with patch.object(os, "fsync", side_effect=lambda _: self.output.write_bytes(b"other writer")):
            with self.assertRaises(SystemExit) as error:
                self.invoke(self.game, self.mod, self.output)
            self.assertNotEqual(error.exception.code, 0)
        self.assertEqual(expected, self.snapshot())
