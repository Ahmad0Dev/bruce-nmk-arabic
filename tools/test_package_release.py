#!/usr/bin/env python3
"""Offline packaging safety checks; no serial, network or firmware execution."""
import hashlib
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

import package_release as release


def image(version="NMK-Arabic-test", chip=9, payload_size=256):
    header = bytearray(24)
    header[0], header[1], header[23] = 0xE9, 1, 1
    struct.pack_into("<H", header, 12, chip)
    segment = bytearray(payload_size)
    struct.pack_into("<I", segment, 0, 0xABCD5432)
    sdk_version = b"idf-fixture"
    segment[16:16 + len(sdk_version)] = sdk_version
    segment[160:160 + len(version)] = version.encode("ascii")
    checksum = 0xEF
    for value in segment:
        checksum ^= value
    data = bytes(header) + struct.pack("<II", 0x3C000020, len(segment)) + segment
    data += bytes((len(data) | 15) - len(data)) + bytes([checksum])
    return data + hashlib.sha256(data).digest()


def table(offset=0x10000, size=0x470000, overlap=False):
    rows = struct.pack("<HBBII16sI", 0x50AA, 1, 2, 0x9000, 0x6000, b"nvs", 0)
    rows += struct.pack("<HBBII16sI", 0x50AA, 0, 0, offset, size, b"factory", 0)
    rows += struct.pack("<HBBII16sI", 0x50AA, 1, 0x82,
                        offset + size - (1 if overlap else 0), 0x10000, b"spiffs", 0)
    return rows + b"\xeb\xeb" + b"\xff" * 14 + hashlib.md5(rows).digest() + b"\xff" * 32


class ImageTests(unittest.TestCase):
    def test_valid_image(self):
        self.assertEqual(release.image_info(image())["sdk_descriptor_version"], "idf-fixture")

    def test_wrong_chip(self):
        with self.assertRaisesRegex(ValueError, "ESP32-S3"):
            release.image_info(image(chip=0))

    def test_checksum_corruption(self):
        data = bytearray(image())
        data[-33] ^= 1
        with self.assertRaisesRegex(ValueError, "checksum"):
            release.image_info(bytes(data))

    def test_validation_hash_corruption(self):
        data = bytearray(image())
        data[-1] ^= 1
        with self.assertRaisesRegex(ValueError, "validation hash"):
            release.image_info(bytes(data))

    def test_truncation_and_trailing_bytes(self):
        for data in (image()[:12], image()[:27], image()[:60], image()[:-1], image() + b"x"):
            with self.subTest(length=len(data)), self.assertRaises(ValueError):
                release.image_info(data)

    def test_partition_integrity_and_offset(self):
        self.assertEqual(release.partition_info(table())["offset"], 0x10000)
        for data in (table(offset=0), table()[:-33], table(overlap=True)):
            with self.subTest(data=data[:12]), self.assertRaises(ValueError):
                release.partition_info(data)
        data = bytearray(table())
        data[40] ^= 1
        with self.assertRaisesRegex(ValueError, "MD5"):
            release.partition_info(bytes(data))


class PackageTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="nmk-package-check-")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.build = self.root / "build"
        self.build.mkdir()
        self.output = self.root / "output"
        self.csv = self.root / "custom_16Mb.csv"
        self.csv.write_text("factory,app,factory,0x10000,0x470000,\n", encoding="utf-8")
        board = self.root / "boards" / release.TARGET
        board.mkdir(parents=True)
        (board / (release.TARGET + ".ini")).write_text(
            "[env:" + release.TARGET + "]\nboard_build.partitions = custom_16Mb.csv\n",
            encoding="utf-8")
        self.config = self.root / "platformio.ini"
        self.config.write_text("[env]\nbuild_flags = -DBRUCE_VERSION='\"NMK-Arabic-test\"'\n",
                               encoding="utf-8")
        (self.build / "firmware.bin").write_bytes(image())
        (self.build / "partitions.bin").write_bytes(table())
        self.git_mock = patch.object(release, "git", side_effect=lambda root, *args:
                                     "a" * 40 if args[0] == "rev-parse" else "")
        self.git_mock.start()
        self.addCleanup(self.git_mock.stop)

    def test_app_only_package_and_hashes(self):
        result = release.package(self.root, self.build, self.output)
        manifest = json.loads((result / "manifest.json").read_text(encoding="utf-8"))
        self.assertTrue(manifest["app_only"])
        self.assertEqual(manifest["flash_offset"], "0x10000")
        self.assertEqual(manifest["version"], "NMK-Arabic-test")
        self.assertEqual(manifest["image_checks"]["sdk_descriptor_version"], "idf-fixture")
        self.assertFalse(manifest["hardware_tested_by_packager"])
        self.assertEqual(list(result.glob("*.bin")), [result / manifest["artifact"]])
        self.assertEqual((result / manifest["artifact"]).read_bytes(), image())
        for line in (result / "SHA256SUMS.txt").read_text().splitlines():
            digest, name = line.split("  ", 1)
            self.assertEqual(digest, hashlib.sha256((result / name).read_bytes()).hexdigest())
        self.assertNotIn(str(self.root), (result / "manifest.json").read_text())

    def test_refuses_overwrite(self):
        self.output.mkdir()
        sentinel = self.output / "preserve.txt"
        sentinel.write_text("keep")
        with self.assertRaisesRegex(ValueError, "already exists"):
            release.package(self.root, self.build, self.output)
        self.assertEqual(sentinel.read_text(), "keep")

    def test_rejects_dirty_source(self):
        with patch.object(release, "git", return_value=" M src/main.cpp"):
            with self.assertRaisesRegex(ValueError, "Commit source"):
                release.package(self.root, self.build, self.output)
        self.assertFalse(self.output.exists())

    def test_rejects_stale_image_version(self):
        self.config.write_text('-DBRUCE_VERSION=\'"next-version"\'\n', encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "Image version"):
            release.package(self.root, self.build, self.output)
        self.assertFalse(self.output.exists())

    def test_rejects_mismatched_partition(self):
        self.csv.write_text("factory,app,factory,0x10000,0x460000,\n", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "configured CSV"):
            release.package(self.root, self.build, self.output)

    def test_rejects_oversized_image(self):
        self.csv.write_text("factory,app,factory,0x10000,0x100,\n", encoding="utf-8")
        (self.build / "partitions.bin").write_bytes(table(size=0x100))
        with self.assertRaisesRegex(ValueError, "does not fit"):
            release.package(self.root, self.build, self.output)
        self.assertFalse(self.output.exists())


if __name__ == "__main__":
    unittest.main(verbosity=2)
