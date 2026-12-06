from dataclasses import dataclass
from enum import Enum
import struct
from typing import Optional


class Lrcpc2Variant(Enum):
    STLURB = (0, 0)
    LDAPURB = (0, 1)
    LDAPURSB_64 = (0, 2)
    LDAPURSB_32 = (0, 3)
    STLURH = (1, 0)
    LDAPURH = (1, 1)
    LDAPURSH_64 = (1, 2)
    LDAPURSH_32 = (1, 3)
    STLUR_32 = (2, 0)
    LDAPUR_32 = (2, 1)
    LDAPURSW = (2, 2)
    STLUR_64 = (3, 0)
    LDAPUR_64 = (3, 1)


@dataclass(frozen=True)
class PatchResult:
    patched_bytes: bytes
    total_patched: int
    counts_by_variant: tuple[tuple[Lrcpc2Variant, int], ...]


LRCPC2_MASK: int = 0x3F200C00
LRCPC2_MATCH: int = 0x19000000
LRCPC2_TO_UNSCALED_XOR: int = 0x21000000

ELF_MAGIC: bytes = b"\x7fELF"
ELFCLASS64: int = 2
ELFDATA2LSB: int = 1
EM_AARCH64: int = 183
SHF_EXECINSTR: int = 0x4

_VARIANT_TABLE: tuple[Optional[Lrcpc2Variant], ...] = (
    Lrcpc2Variant.STLURB,
    Lrcpc2Variant.LDAPURB,
    Lrcpc2Variant.LDAPURSB_64,
    Lrcpc2Variant.LDAPURSB_32,
    Lrcpc2Variant.STLURH,
    Lrcpc2Variant.LDAPURH,
    Lrcpc2Variant.LDAPURSH_64,
    Lrcpc2Variant.LDAPURSH_32,
    Lrcpc2Variant.STLUR_32,
    Lrcpc2Variant.LDAPUR_32,
    Lrcpc2Variant.LDAPURSW,
    None,
    Lrcpc2Variant.STLUR_64,
    Lrcpc2Variant.LDAPUR_64,
    None,
    None,
)


def classify_lrcpc2(word: int) -> Optional[Lrcpc2Variant]:
    if (word & LRCPC2_MASK) != LRCPC2_MATCH:
        return None
    size = (word >> 30) & 0x3
    opc = (word >> 22) & 0x3
    return _VARIANT_TABLE[(size << 2) | opc]


def rewrite_lrcpc2_to_unscaled(word: int) -> int:
    if classify_lrcpc2(word) is None:
        return word
    return word ^ LRCPC2_TO_UNSCALED_XOR


def patch_elf_lrcpc2(elf_data: bytes) -> PatchResult:
    if len(elf_data) < 64:
        raise ValueError("Input shorter than 64-byte ELF header")
    if elf_data[:4] != ELF_MAGIC or elf_data[4] != ELFCLASS64 or elf_data[5] != ELFDATA2LSB:
        raise ValueError("Expected 64-bit little-endian ELF")
    e_machine = struct.unpack_from("<H", elf_data, 18)[0]
    if e_machine != EM_AARCH64:
        raise ValueError(f"Expected EM_AARCH64 ({EM_AARCH64}), got {e_machine}")

    e_shoff = struct.unpack_from("<Q", elf_data, 40)[0]
    e_shentsize, e_shnum = struct.unpack_from("<HH", elf_data, 58)
    if e_shentsize < 64 or e_shoff + e_shentsize * e_shnum > len(elf_data):
        raise ValueError("Invalid ELF section header table bounds")

    buf = bytearray(elf_data)
    counts = [0] * 16
    total_patched = 0

    for sec_idx in range(e_shnum):
        sh_pos = e_shoff + sec_idx * e_shentsize
        _, _, sh_flags, _, sh_offset, sh_size = struct.unpack_from("<IIQQQQ", buf, sh_pos)
        if not (sh_flags & SHF_EXECINSTR) or sh_size < 4:
            continue
        if sh_offset + sh_size > len(buf):
            raise ValueError(f"Executable section {sec_idx} exceeds file size")
        aligned_size = sh_size & ~3
        if aligned_size == 0:
            continue
        mv = memoryview(buf)[sh_offset:sh_offset + aligned_size].cast("I")
        try:
            for idx, word in enumerate(mv):
                if (word & LRCPC2_MASK) != LRCPC2_MATCH:
                    continue
                key = (((word >> 30) & 0x3) << 2) | ((word >> 22) & 0x3)
                if _VARIANT_TABLE[key] is None:
                    continue
                mv[idx] = word ^ LRCPC2_TO_UNSCALED_XOR
                counts[key] += 1
                total_patched += 1
        finally:
            mv.release()

    summary: list[tuple[Lrcpc2Variant, int]] = []
    for key, variant in enumerate(_VARIANT_TABLE):
        if variant is not None and counts[key] > 0:
            summary.append((variant, counts[key]))

    return PatchResult(
        patched_bytes=bytes(buf),
        total_patched=total_patched,
        counts_by_variant=tuple(summary),
    )
