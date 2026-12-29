"""DLL의 어느 함수도 게임 주 스레드의 1MB 스택을 혼자 많이 쓰지 못하게 막는다.

시험 장면을 만드는 함수가 AutoTest::Tick에 끼워 넣어져 한 함수가 690KB를 썼고, 그 안에서 능력치를 다시 계산하다가 스택이 넘쳤다
(2026-12-29). 크기는 x64 unwind 정보에서 읽는다. 여기서 실패하면 큰 임시 객체를 만드는 함수에 __declspec(noinline)을 붙이거나 힙으로 옮긴다.
"""
import os
import struct
from pathlib import Path

import pytest

LIMIT = 256 * 1024


def largest_frame(image: bytes) -> int:
    header = struct.unpack_from("<I", image, 0x3C)[0]
    sections, optional_size = struct.unpack_from("<H", image, header + 6)[0], struct.unpack_from("<H", image, header + 20)[0]
    optional = header + 24
    table = [struct.unpack_from("<IIII", image, optional + optional_size + 40 * i + 8) for i in range(sections)]

    def offset(rva: int) -> int:
        return next(rva - start + raw for size, start, raw_size, raw in table if start <= rva < start + max(size, raw_size))

    def frame(rva: int) -> int:
        at = offset(rva)
        count, index, total = image[at + 2], 0, 0
        while index < count:
            code = at + 4 + 2 * index
            operation, info = image[code + 1] & 15, image[code + 1] >> 4
            if operation == 1:  # UWOP_ALLOC_LARGE
                total += 8 * struct.unpack_from("<H", image, code + 2)[0] if info == 0 else struct.unpack_from("<I", image, code + 2)[0]
            index += {1: 2 if info == 0 else 3, 4: 2, 8: 2, 5: 3, 9: 3}.get(operation, 1)
        if image[at] >> 3 & 4:  # UNW_FLAG_CHAININFO
            total += frame(struct.unpack_from("<I", image, at + 4 + 2 * ((count + 1) & ~1) + 8)[0])
        return total

    exceptions, size = struct.unpack_from("<II", image, optional + 112 + 8 * 3)
    start = offset(exceptions)
    return max(frame(struct.unpack_from("<I", image, start + 12 * i + 8)[0]) for i in range(size // 12))


def test_no_function_takes_a_quarter_of_the_main_stack():
    package = os.getenv("POE_DEV_PACKAGE")
    if not package:
        pytest.skip("POE_DEV_PACKAGE가 없음")
    used = largest_frame((Path(package) / "SKSE/Plugins/SkyrimPoE.dll").read_bytes())
    assert used < LIMIT, f"한 함수가 스택을 {used // 1024}KB 씀"
