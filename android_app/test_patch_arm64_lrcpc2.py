import struct
import unittest

from patch_arm64_lrcpc2 import (
    Lrcpc2Variant,
    PatchResult,
    classify_lrcpc2,
    patch_elf_lrcpc2,
    rewrite_lrcpc2_to_unscaled,
)


def encode_lrcpc2(size: int, opc: int, imm9: int, rn: int, rt: int) -> int:
    return (
        ((size & 0x3) << 30)
        | (0x19 << 24)
        | ((opc & 0x3) << 22)
        | ((imm9 & 0x1FF) << 12)
        | ((rn & 0x1F) << 5)
        | (rt & 0x1F)
    )


def encode_unscaled(size: int, opc: int, imm9: int, rn: int, rt: int) -> int:
    return (
        ((size & 0x3) << 30)
        | (0x38 << 24)
        | ((opc & 0x3) << 22)
        | ((imm9 & 0x1FF) << 12)
        | ((rn & 0x1F) << 5)
        | (rt & 0x1F)
    )


def build_synthetic_aarch64_elf(
    text_words: tuple[int, ...],
    rodata_words: tuple[int, ...],
    e_machine: int = 183,
    ei_class: int = 2,
    ei_data: int = 1,
) -> tuple[bytes, int, int]:
    header_size = 64
    text_offset = header_size
    text_bytes = struct.pack("<" + "I" * len(text_words), *text_words)
    rodata_offset = text_offset + len(text_bytes)
    rodata_bytes = struct.pack("<" + "I" * len(rodata_words), *rodata_words)
    shoff = rodata_offset + len(rodata_bytes)

    e_ident = struct.pack(
        "<4sBBBBB7x",
        b"\x7fELF",
        ei_class,
        ei_data,
        1,
        0,
        0,
    )
    ehdr = struct.pack(
        "<16sHHIQQQIHHHHHH",
        e_ident,
        3,
        e_machine,
        1,
        0,
        0,
        shoff,
        0,
        64,
        56,
        0,
        64,
        3,
        0,
    )

    sh_null = b"\x00" * 64
    sh_text = struct.pack(
        "<IIQQQQIIQQ",
        1,
        1,
        0x6,
        0x1000,
        text_offset,
        len(text_bytes),
        0,
        0,
        4,
        0,
    )
    sh_rodata = struct.pack(
        "<IIQQQQIIQQ",
        7,
        1,
        0x2,
        0x2000,
        rodata_offset,
        len(rodata_bytes),
        0,
        0,
        4,
        0,
    )
    return ehdr + text_bytes + rodata_bytes + sh_null + sh_text + sh_rodata, text_offset, rodata_offset


class TestPatchArm64Lrcpc2(unittest.TestCase):
    def test_crash_site_encodings(self) -> None:
        self.assertEqual(classify_lrcpc2(0x9900422A), Lrcpc2Variant.STLUR_32)
        self.assertEqual(rewrite_lrcpc2_to_unscaled(0x9900422A), 0xB800422A)
        self.assertEqual(classify_lrcpc2(0x9947C341), Lrcpc2Variant.LDAPUR_32)
        self.assertEqual(rewrite_lrcpc2_to_unscaled(0x9947C341), 0xB847C341)

    def test_all_valid_variants(self) -> None:
        imm9_values = (0x100, 0x1FC, 0x000, 0x004, 0x0FF)
        self.assertEqual(len(Lrcpc2Variant), 13)
        for variant in Lrcpc2Variant:
            size, opc = variant.value
            for imm9 in imm9_values:
                for rn, rt in ((0, 0), (17, 10), (31, 31)):
                    insn = encode_lrcpc2(size, opc, imm9, rn, rt)
                    expected = encode_unscaled(size, opc, imm9, rn, rt)
                    self.assertEqual(classify_lrcpc2(insn), variant)
                    self.assertEqual(rewrite_lrcpc2_to_unscaled(insn), expected)

    def test_undefined_pairs_ignored(self) -> None:
        for size, opc in ((2, 3), (3, 2), (3, 3)):
            insn = encode_lrcpc2(size, opc, 0x014, 17, 10)
            self.assertIsNone(classify_lrcpc2(insn))
            self.assertEqual(rewrite_lrcpc2_to_unscaled(insn), insn)

    def test_non_lrcpc2_instructions_ignored(self) -> None:
        non_lrcpc2 = (0xD503201F, 0xB8BFC1AD, 0x889FFDAC, 0xB940018C, 0x2E003002)
        for insn in non_lrcpc2:
            self.assertIsNone(classify_lrcpc2(insn))
            self.assertEqual(rewrite_lrcpc2_to_unscaled(insn), insn)

    def test_patch_elf_lrcpc2_sections_and_idempotency(self) -> None:
        text_words = (0x9900422A, 0x9947C341, 0xD503201F, 0x99C1422A, 0xD981422A)
        rodata_words = (0x9947C341, 0x9900422A)
        raw_elf, text_off, rodata_off = build_synthetic_aarch64_elf(text_words, rodata_words)

        result = patch_elf_lrcpc2(raw_elf)
        self.assertIsInstance(result, PatchResult)
        self.assertEqual(result.total_patched, 2)
        self.assertEqual(
            dict(result.counts_by_variant),
            {Lrcpc2Variant.STLUR_32: 1, Lrcpc2Variant.LDAPUR_32: 1},
        )

        patched_text = struct.unpack_from("<5I", result.patched_bytes, text_off)
        self.assertEqual(
            patched_text,
            (0xB800422A, 0xB847C341, 0xD503201F, 0x99C1422A, 0xD981422A),
        )
        patched_rodata = struct.unpack_from("<2I", result.patched_bytes, rodata_off)
        self.assertEqual(patched_rodata, rodata_words)

        second_pass = patch_elf_lrcpc2(result.patched_bytes)
        self.assertEqual(second_pass.total_patched, 0)
        self.assertEqual(second_pass.counts_by_variant, ())
        self.assertEqual(second_pass.patched_bytes, result.patched_bytes)

    def test_invalid_elf_rejected(self) -> None:
        with self.assertRaises(ValueError):
            patch_elf_lrcpc2(b"not-an-elf")

        bad_machine, _, _ = build_synthetic_aarch64_elf((0xD503201F,), (), e_machine=62)
        with self.assertRaises(ValueError):
            patch_elf_lrcpc2(bad_machine)

        bad_class, _, _ = build_synthetic_aarch64_elf((0xD503201F,), (), ei_class=1)
        with self.assertRaises(ValueError):
            patch_elf_lrcpc2(bad_class)

        bad_endian, _, _ = build_synthetic_aarch64_elf((0xD503201F,), (), ei_data=2)
        with self.assertRaises(ValueError):
            patch_elf_lrcpc2(bad_endian)


if __name__ == "__main__":
    unittest.main()
