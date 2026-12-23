#!/usr/bin/env python3
"""One program, two UIs. Both implement the same C functions (nx_ui_*, nx_fe_*:
what the core tells a UI), so in one binary each needs names of its own:

  names   ui-names.h: while a UI is compiled (NX_UI_GUI or NX_UI_TUI defined),
          nx_ui_print is really nx_gui_print or nx_tui_print
  calls   ui-calls.c: the nx_ui_print the core calls, which passes it on to
          the UI that's running (nx_ui_is_tui)

usage: gen-ui.py names|calls OUT HEADER..."""
import re
import sys

what, out, headers = sys.argv[1], sys.argv[2], sys.argv[3:]
funcs, seen = [], set()
for h in headers:
    text = re.sub(r"/\*.*?\*/", "", open(h, encoding="utf-8").read(), flags=re.S)
    for ret, name, args in re.findall(r"^((?:const )?\w+ +\*?)((?:nx_ui_|nx_fe_|ui_)\w+) \(([^;{]*)\);", text, flags=re.M | re.S):
        if name not in seen and name != "nx_fe_args_done":      # that one chooses the UI
            seen.add(name)
            funcs.append((" ".join(ret.split()) + ("" if "*" in ret else " "), name, " ".join(args.split())))


def ours(name, ui):
    return f"nx_{ui}_" + re.sub(r"^(nx_)?", "", name, count=1)


def passed(args):
    if args in ("", "void"):
        return ""
    return ", ".join(re.search(r"(\w+)\s*(\[\w*\])?$", a.strip()).group(1) for a in args.split(","))


with open(out, "w", encoding="utf-8") as f:
    f.write("/* made by gen-ui.py */\n")
    if what == "names":
        for macro, ui in (("NX_UI_GUI", "gui"), ("NX_UI_TUI", "tui")):
            f.write(f"#ifdef {macro}\n")
            f.writelines(f"#define {n} {ours(n, ui)}\n" for _, n, _ in funcs)
            f.write("#endif\n")
    else:
        f.write('#include "config.h"\n#include "bridge.h"\n#include "bridge-bnc.h"\n#include "glue.h"\n\nint nx_ui_is_tui;\n')
        for ret, name, args in funcs:
            back = "" if ret.strip() == "void" else "return "
            f.write("\n#ifdef HAVE_GUI\n" + f"{ret}{ours(name, 'gui')} ({args});\n#endif\n"
                    "#ifdef HAVE_TUI\n" + f"{ret}{ours(name, 'tui')} ({args});\n#endif\n"
                    f"{ret}{name} ({args})\n{{\n"
                    "#if defined HAVE_GUI && defined HAVE_TUI\n"
                    f"\tif (nx_ui_is_tui)\n\t\t{back}{ours(name, 'tui')} ({passed(args)});\n\telse\n\t\t{back}{ours(name, 'gui')} ({passed(args)});\n"
                    "#elif defined HAVE_TUI\n"
                    f"\t{back}{ours(name, 'tui')} ({passed(args)});\n"
                    "#else\n"
                    f"\t{back}{ours(name, 'gui')} ({passed(args)});\n"
                    "#endif\n}\n")
