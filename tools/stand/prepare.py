import re
import sys
from pathlib import Path

folder = Path(sys.argv[1])
for path in [*folder.rglob("*.h"), *folder.rglob("*.cpp")]:
    text = path.read_text()
    text = re.sub(r" noexcept([; {]|$)", r"\1", text, flags=re.M)
    path.write_text(text)


def edit(name: str, *pairs: tuple[str, str]) -> None:
    path = folder / name
    text = path.read_text()
    for old, new in pairs:
        assert text.count(old) >= 1, (name, old)
        text = text.replace(old, new, 1)
    path.write_text(text)


edit("dk_device.cpp",
     ("\tdiagAbortWithResult(MAKERESULT(359, result));", "\t__wrap__ZN2dk6detail10RaiseErrorE8DkResult(result);"),
     ('#include "dk_device.h"\n', '#include "dk_device.h"\nextern "C" [[noreturn]] void __wrap__ZN2dk6detail10RaiseErrorE8DkResult(DkResult result);\n'))
edit("cmdbuf_writer.h",
     ('#include "maxwell/helpers.h"\n', '#include "maxwell/helpers.h"\nextern "C" void stand_over(const void *from, long over);\n'),
     ("\t\tbool m_dirty;\n", "\t\tbool m_dirty;\n\t\tmaxwell::CmdWord* m_limit = nullptr;\n"),
     ("\t\t\t\tm_cmdBuf->m_cmdPos = m_pos;\n", "\t\t\t\tif (m_limit && m_pos > m_limit) stand_over(__builtin_return_address(0), m_pos - m_limit);\n\t\t\t\tm_cmdBuf->m_cmdPos = m_pos;\n"),
     ("\t\t\t\tm_pos = pos = m_cmdBuf->requestCmdMem(size);\n\t\t\treturn pos;", "\t\t\t\tm_pos = pos = m_cmdBuf->requestCmdMem(size);\n\t\t\tm_limit = pos + size;\n\t\t\treturn pos;"))
