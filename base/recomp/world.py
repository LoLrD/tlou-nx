import bisect
import re
import struct
from collections import defaultdict
from pathlib import Path

from iced_x86 import Decoder, FlowControl, InstructionInfoFactory, Instruction, OpAccess, OpKind

import flow
import image as images
from registers import owner

REGION = 20
WRITES = (OpAccess.WRITE, OpAccess.COND_WRITE, OpAccess.READ_WRITE, OpAccess.READ_COND_WRITE)
ENDLESS = ("__stack_chk_fail", "abort", "exit", "_exit", "sceKernelDebugRaiseException", "_Exit")


class World:
    def __init__(self, image: images.Image, names: Path, loose: list[int] | None = None):
        self.image = image
        self.memory = bytes(image.memory)
        self.functions = dict(image.functions)
        self.code_end = max(start + size for start, size in self.functions.items())
        known = {images.nid(name): name for name in names.read_text().split()}
        self.imports = {}
        for index in sorted({index for _, index, _ in image.imported}):
            symbol = image.symbols[index]
            self.imports[index] = known.get(symbol.nid, "nid_" + re.sub(r"\W", lambda m: f"_{ord(m[0]):x}", symbol.nid))
        self.slots = {target: index for target, index, _ in image.imported}
        self.unsupported = defaultdict(list)
        self.setters = {}
        self.replaced: frozenset[int] = frozenset()
        self.idle: frozenset[int] = frozenset()
        self.needs: dict[int, frozenset[str]] = {}
        self.uses: dict[int, frozenset[str]] = {}
        self.answers: dict[int, frozenset[str]] = {}
        self.given: dict[int, frozenset[str]] = {}
        self.small: frozenset[int] = frozenset()
        self.info = InstructionInfoFactory()
        self.stubs: dict[int, str] = {}
        self.missing: set[int] = set()
        self.endless = self.find_endless()
        self.add_loose_functions(self.find_loose_functions() if loose is None else loose)

    def find_endless(self) -> frozenset[int]:
        start = (self.code_end + 15) & ~15
        stubs = range(start, start + 16 * (len(self.imports) + 1), 16)
        return frozenset(at for at in stubs if self.stub(at) in ENDLESS)

    def stub(self, at: int) -> str | None:
        if at in self.stubs:
            return self.stubs[at]
        ins = next(iter(Decoder(64, self.memory[at:at + 16], ip=at)))
        if ins.flow_control == FlowControl.INDIRECT_BRANCH and ins.op0_kind == OpKind.MEMORY and ins.is_ip_rel_memory_operand \
                and ins.ip_rel_memory_address in self.slots:
            self.stubs[at] = self.imports[self.slots[ins.ip_rel_memory_address]]
            return self.stubs[at]
        return None

    def jumps(self, start: int, end: int) -> set[int]:
        found = set()
        for ins in flow.discover(self.memory, start, end, self.endless).code.values():
            if ins.flow_control in (FlowControl.CALL, FlowControl.UNCONDITIONAL_BRANCH, FlowControl.CONDITIONAL_BRANCH):
                target = ins.near_branch_target
                if not start <= target < end and target < self.code_end:
                    found.add(target)
        return found

    def find_loose_functions(self) -> list[int]:
        starts = sorted(self.functions)
        bounds = [*starts, self.code_end]

        def outside(targets: set[int]) -> set[int]:
            return {t for t in targets if t < self.code_end and images.function_at(starts, self.functions, t) is None}

        targets = {value for _, value in self.image.relative}
        targets.update((self.image.tags[images.DT_INIT], self.image.tags[images.DT_FINI], self.image.entry))
        for start in starts:
            targets |= self.jumps(start, start + self.functions[start])
        found, waiting = set(), outside(targets)
        while waiting:
            start = waiting.pop()
            found.add(start)
            end = bounds[bisect.bisect_right(bounds, start)]
            waiting |= outside(self.jumps(start, end)) - found
        return sorted(found)

    def add_loose_functions(self, loose: list[int]) -> None:
        self.loose = loose
        bounds = sorted({*self.functions, *loose, self.code_end})
        for start in loose:
            self.functions[start] = bounds[bisect.bisect_right(bounds, start)] - start

    def name(self, start: int) -> str:
        return f"f_{start:07x}"

    def definition(self, start: int) -> str:
        return self.name(start) + ("_original" if start in self.replaced else "")

    def callee(self, target: int) -> str:
        if target in self.functions:
            return self.name(target)
        stub = self.stub(target)
        if stub:
            return f"imp_{stub}"
        self.missing.add(target)
        return f"f_missing_{target:x}"

    def data_address(self, at: int) -> str:
        return f"(u64)(G_{at >> REGION:02x} + {at & (1 << REGION) - 1:#x})"

    def address(self, at: int) -> str:
        if at in self.functions:
            return f"(u64)&{self.name(at)}"
        return self.data_address(at)

    def written(self, ins: Instruction) -> set[str]:
        return {owner(used.register) for used in self.info.info(ins).used_registers() if used.access in WRITES} - {None}

    def stores(self, ins: Instruction) -> bool:
        return any(used.access in WRITES for used in self.info.info(ins).used_memory())

    def pointer(self, at: int) -> int:
        return struct.unpack_from("<Q", self.memory, at)[0]
