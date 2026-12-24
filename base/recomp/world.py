import re
import struct
from collections import defaultdict
from pathlib import Path

from iced_x86 import Decoder, FlowControl, InstructionInfoFactory, Instruction, OpAccess, OpKind

import image as images
from registers import owner

REGION = 20
WRITES = (OpAccess.WRITE, OpAccess.COND_WRITE, OpAccess.READ_WRITE, OpAccess.READ_COND_WRITE)
ENDLESS = ("__stack_chk_fail", "abort", "exit", "_exit", "sceKernelDebugRaiseException", "_Exit")


class World:
    def __init__(self, image: images.Image, names: Path):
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
        self.info = InstructionInfoFactory()
        self.stubs: dict[int, str] = {}
        self.missing: set[int] = set()
        self.add_loose_functions()
        self.endless = frozenset(at for at, name in self.stubs.items() if name in ENDLESS)

    def stub(self, at: int) -> str | None:
        if at in self.stubs:
            return self.stubs[at]
        ins = next(iter(Decoder(64, self.memory[at:at + 16], ip=at)))
        if ins.flow_control == FlowControl.INDIRECT_BRANCH and ins.op0_kind == OpKind.MEMORY and ins.is_ip_rel_memory_operand \
                and ins.ip_rel_memory_address in self.slots:
            self.stubs[at] = self.imports[self.slots[ins.ip_rel_memory_address]]
            return self.stubs[at]
        return None

    def add_loose_functions(self) -> None:
        code = self.image.code
        targets = {value for _, value in self.image.relative if value < self.code_end}
        starts = sorted(self.functions)
        for start in starts:
            for ins in Decoder(64, self.memory[start:start + self.functions[start]], ip=start):
                if ins.flow_control in (FlowControl.CALL, FlowControl.UNCONDITIONAL_BRANCH, FlowControl.CONDITIONAL_BRANCH):
                    target = ins.near_branch_target
                    if target not in self.functions and target < code.file_size \
                            and images.function_at(starts, self.functions, target) is None and not self.stub(target):
                        targets.add(target)
                elif ins.is_ip_rel_memory_operand and ins.op_count == 2 and ins.op1_kind == OpKind.MEMORY:
                    target = ins.ip_rel_memory_address
                    if self.image.tags[images.DT_FINI] == target:
                        targets.add(target)
        targets.update((self.image.tags[images.DT_INIT], self.image.tags[images.DT_FINI], self.image.entry))
        self.loose = sorted(t for t in targets if images.function_at(starts, self.functions, t) is None)
        bounds = sorted({*starts, *self.loose, self.code_end})
        for start in self.loose:
            self.functions[start] = next(b for b in bounds if b > start) - start

    def name(self, start: int) -> str:
        return f"f_{start:07x}"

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

    def pointer(self, at: int) -> int:
        return struct.unpack_from("<Q", self.memory, at)[0]
