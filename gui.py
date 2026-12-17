"""واجهة عرض بس (Viewer): الكومبايلر كله مكتوب بـ C في src/.
الملف ده بيشغّل البرنامج ./compiler ويوزّع الناتج بتاعه على التابات، مافيهوش أي منطق كومبايلر.
التشغيل:  python3 gui.py   (أو دبل كليك على run_gui.command في الماك)"""
import os
import re
import shutil
import subprocess
import sys
import tkinter as tk
from pathlib import Path
from tkinter import filedialog, ttk
from tkinter import font as tkfont

ROOT = Path(__file__).resolve().parent
COMPILER = ROOT / ("compiler.exe" if os.name == "nt" else "compiler")
TESTS = ROOT / "tests"
BAR = "=" * 72

# اسم التاب  ->  أول الكلام في عنوان القسم اللي في ناتج ./compiler
TABS = [("Tokens", "PHASE 1 - TOKEN"), ("Symbol Table", "PHASE 1/3 - SYMBOL"),
        ("LL Parser", "PHASE 2 - LEFT-MOST"), ("Parse Tree", "PHASE 2 - PARSE TREE"),
        ("Syntax Tree", "PHASE 2 - SYNTAX TREE"),
        ("Diagnostics", "DIAGNOSTICS"), ("3AC", "BONUS PHASE 4"), ("Optimized 3AC", "BONUS PHASE 5")]
TREE_TABS = ("Parse Tree", "Syntax Tree")       # دول بيترسموا من فوق لتحت زي المحاضرة
sys.setrecursionlimit(20000)                    # الشجر ممكن تبقى عميقة (blocks جوه blocks)


def run_compiler(*args, source=None):
    """بيشغّل ./compiler ويرجّع (الناتج، كود الخروج)."""
    p = subprocess.run([str(COMPILER), *args], input=source, capture_output=True,
                       text=True, encoding="utf-8", cwd=ROOT)
    return p.stdout + p.stderr, p.returncode


def split_sections(output):
    """الناتج شكله: BAR / عنوان / BAR / محتوى ... فبنقسمه على خطوط الـ BAR."""
    parts = re.split(r"^" + BAR + r"\n", output, flags=re.M)
    return {parts[i].strip(): parts[i + 1] for i in range(1, len(parts) - 1, 2)}


def find(sections, prefix):
    return next((body for title, body in sections.items() if title.startswith(prefix)), "")


def read_tree(text):
    """بيحوّل الشجرة اللي ./compiler طابعها لعُقد [الاسم, [الأولاد]].
    كل 4 حروف قبل الاسم = مستوى ، و " ── " = ابن واحد في نفس السطر:
        Program ── StmtList
        ├── Stmt ── Decl
        │   ├── Type ── int"""
    root, last = None, []                       # last[d] = آخر عقدة في السطر اللي عمقه d
    for line in text.splitlines():
        m = re.match(r"((?:│   |    )*)([├└]── )?(\S.*)", line)
        if not m:
            continue
        depth = len(m.group(1)) // 4 + (1 if m.group(2) else 0)
        chain = [[label, []] for label in m.group(3).split(" ── ")]
        for parent, kid in zip(chain, chain[1:]):
            parent[1].append(kid)
        if depth == 0:
            root = chain[0]
        else:
            last[depth - 1][1].append(chain[0])
        del last[depth:]
        last.append(chain[-1])
    return root


class TreeView:
    """بترسم الشجرة من فوق لتحت: كل عقدة في دايرة وسهم لكل ابن (زي رسم المحاضرة).
    Zoom بالزراير ، والسحب بالماوس بيحرّك الرسمة."""

    def __init__(self, parent):
        self.text, self.root, self.scale, self.fit_pending = None, None, 1.0, False
        bar = ttk.Frame(parent)
        bar.pack(fill="x")
        ttk.Button(bar, text="Zoom −", command=lambda: self.zoom(1 / 1.25)).pack(side="left")
        ttk.Button(bar, text="Zoom +", command=lambda: self.zoom(1.25)).pack(side="left")
        ttk.Label(bar, text="  blue = inner node   yellow = leaf   (drag to move)").pack(side="left")
        frame = ttk.Frame(parent)
        frame.pack(fill="both", expand=True)
        self.c = tk.Canvas(frame, bg="white")
        ys = ttk.Scrollbar(frame, orient="vertical", command=self.c.yview)
        xs = ttk.Scrollbar(frame, orient="horizontal", command=self.c.xview)
        self.c.configure(yscrollcommand=ys.set, xscrollcommand=xs.set)
        ys.pack(side="right", fill="y")
        xs.pack(side="bottom", fill="x")
        self.c.pack(fill="both", expand=True)
        self.c.bind("<ButtonPress-1>", lambda e: self.c.scan_mark(e.x, e.y))
        self.c.bind("<B1-Motion>", lambda e: self.c.scan_dragto(e.x, e.y, gain=1))
        self.c.bind("<MouseWheel>", lambda e: self.c.yview_scroll(-1 if e.delta > 0 else 1, "units"))
        self.c.bind("<Shift-MouseWheel>", lambda e: self.c.xview_scroll(-1 if e.delta > 0 else 1, "units"))
        self.c.bind("<Configure>", lambda e: self.fit() if self.fit_pending else None)

    def zoom(self, factor):
        self.scale = min(3.0, max(0.2, self.scale * factor))
        self.draw()

    def show(self, text):
        if text != self.text:                   # برنامج جديد
            self.text = text
            self.root = None if text.startswith("No ") else read_tree(text)
            self.fit_pending = True
        self.fit() if self.fit_pending else self.draw()

    def fit(self):
        """نصغّر الرسمة لحد ما الشجرة تدخل في عرض الشاشة (ومش أصغر من 45%)."""
        if self.c.winfo_width() <= 1:           # التاب لسه ماظهرش: نستنى الـ <Configure>
            return
        self.fit_pending = False
        if self.root:
            s = min(1.0, (self.c.winfo_width() - 60) / self.measure(1.0))
            while s > 0.45 and self.measure(s) + 60 * s > self.c.winfo_width():   # الخط مش بيصغر بنفس النسبة بالظبط
                s *= 0.95
            self.scale = max(0.45, s)
        self.draw()

    def measure(self, s):
        """بيحسب عرض كل دايرة (size) وعرض الشجرة اللي تحتها (width) ، وبيرجّع عرض الشجرة كلها."""
        self.font = tkfont.Font(family="Helvetica", size=max(5, round(12 * s)))
        self.h = self.font.metrics("linespace") + 10 * s      # طول الدايرة
        self.size, self.width = {}, {}

        def walk(node):
            w = max(self.h, self.font.measure(node[0]) + 16 * s)
            self.size[id(node)] = w
            kids = sum(walk(k) for k in node[1]) + 12 * s * (len(node[1]) - 1)
            self.width[id(node)] = max(w + 12 * s, kids)
            return self.width[id(node)]
        return walk(self.root)

    def draw(self):
        self.c.delete("all")
        if self.root is None:                   # مفيش شجرة (فيه خطأ): نكتب الرسالة بس
            self.c.create_text(20, 20, anchor="nw", text=self.text.strip(), font=("Helvetica", 13))
            self.c.configure(scrollregion=(0, 0, 10, 10))
            return
        s = self.scale
        self.measure(s)
        gap, level, pad, h = 12 * s, 64 * s, 30 * s, self.h

        def place(node, left, depth):           # بيرسم node واللي تحتها ، وبيرجّع مكانها (x, y)
            y = pad + depth * level
            kids_w = sum(self.width[id(k)] for k in node[1]) + gap * (len(node[1]) - 1)
            kx = left + (self.width[id(node)] - kids_w) / 2
            spots = []
            for kid in node[1]:
                spots.append(place(kid, kx, depth + 1))
                kx += self.width[id(kid)] + gap
            w = self.size[id(node)]
            # الأب فوق نص ولاده بالظبط (زي المحاضرة) ، من غير ما يخرج بره المساحة بتاعته
            x = (spots[0][0] + spots[-1][0]) / 2 if spots else left + self.width[id(node)] / 2
            x = min(max(x, left + w / 2), left + self.width[id(node)] - w / 2)
            for cx, cy in spots:
                self.c.create_line(x, y + h / 2, cx, cy - h / 2, arrow="last", fill="#444")
            color = "#dbe9ff" if node[1] else ("#eeeeee" if node[0] == "ε" else "#fff3c4")
            self.c.create_oval(x - w / 2, y - h / 2, x + w / 2, y + h / 2, fill=color, outline="#333")
            self.c.create_text(x, y, text=node[0], font=self.font, fill="black")
            return x, y

        root_x, _ = place(self.root, pad, 0)
        x0, y0, x1, y1 = self.c.bbox("all")
        total = x1 + pad
        self.c.configure(scrollregion=(0, 0, total, y1 + pad))
        if total > self.c.winfo_width():        # الشجرة أعرض من الشاشة: نبدأ والجذر في النص
            self.c.xview_moveto(max(0.0, (root_x - self.c.winfo_width() / 2) / total))
        else:
            self.c.xview_moveto(0)
        self.c.yview_moveto(0)


class App:
    def __init__(self, root, path=None):
        self.root = root
        root.title("C-Subset Compiler Simulator")
        root.geometry("1440x820")

        bar = ttk.Frame(root, padding=4)
        bar.pack(fill="x")
        ttk.Button(bar, text="Open…", command=self.open).pack(side="left")
        ttk.Label(bar, text="  Example:").pack(side="left")
        examples = [p.relative_to(TESTS).as_posix() for p in sorted(TESTS.glob("*/*.c"))]
        self.example = ttk.Combobox(bar, values=examples, state="readonly", width=34)
        self.example.bind("<<ComboboxSelected>>", lambda _: self.load(TESTS / self.example.get()))
        self.example.pack(side="left", padx=4)
        ttk.Button(bar, text="Run (F5)", command=self.run).pack(side="left", padx=4)
        ttk.Button(bar, text="Run all tests", command=self.run_tests).pack(side="left", padx=4)
        self.status = ttk.Label(bar, text="Pick an example or open a .c file, then press Run.")
        self.status.pack(side="left", padx=10)

        panes = ttk.PanedWindow(root, orient="horizontal")
        panes.pack(fill="both", expand=True)
        left = ttk.Frame(panes)
        panes.add(left, weight=1)
        ttk.Label(left, text="Source program").pack(anchor="w")
        self.src = self.text_box(left, editable=True)
        self.src.configure(width=56)
        self.src.tag_configure("error", background="#ffd6d6")

        self.nb = ttk.Notebook(panes)
        panes.add(self.nb, weight=2)
        self.views, self.frames = {}, {}
        for title in [t for t, _ in TABS] + ["Grammar (CFG)", "Test Results"]:
            frame = ttk.Frame(self.nb)
            self.nb.add(frame, text=title)
            self.frames[title] = frame
            self.views[title] = TreeView(frame) if title in TREE_TABS else self.text_box(frame)
        root.bind("<F5>", lambda _: self.run())

        if shutil.which("make"):                       # لو حد عدّل كود الـ C، نعيد البناء
            subprocess.run(["make", "-s"], cwd=ROOT, capture_output=True)
        if not COMPILER.exists():
            self.status.configure(text="compiler not built: run  make  (or  cc -o compiler src/*.c)",
                                  foreground="#b00020")
            return
        self.show("Grammar (CFG)", run_compiler("--grammar")[0])
        self.show("Test Results", "Press 'Run all tests' to run the 22 test programs.")
        self.load(path or TESTS / "valid" / "v2_for_loop.c")

    @staticmethod
    def text_box(parent, editable=False):
        frame = ttk.Frame(parent)
        frame.pack(fill="both", expand=True)
        t = tk.Text(frame, wrap="none", font="TkFixedFont", undo=editable, bg="white", fg="black",
                    insertbackground="black")
        ys = ttk.Scrollbar(frame, orient="vertical", command=t.yview)
        xs = ttk.Scrollbar(frame, orient="horizontal", command=t.xview)
        t.configure(yscrollcommand=ys.set, xscrollcommand=xs.set)
        ys.pack(side="right", fill="y")
        xs.pack(side="bottom", fill="x")
        t.pack(fill="both", expand=True)
        if not editable:
            t.configure(state="disabled")
        return t

    def show(self, tab, text):
        w = self.views[tab]
        if isinstance(w, TreeView):
            w.show(text)
            return
        w.configure(state="normal")
        w.delete("1.0", "end")
        w.insert("1.0", text)
        w.configure(state="disabled")

    def open(self):
        path = filedialog.askopenfilename(filetypes=[("C source", "*.c"), ("All files", "*")])
        if path:
            self.load(path)

    def load(self, path):
        with open(path, encoding="utf-8", errors="replace") as f:
            text = f.read()
        self.src.delete("1.0", "end")
        self.src.insert("1.0", text)
        self.root.title(f"C-Subset Compiler Simulator - {os.path.basename(path)}")
        try:
            self.example.set(Path(path).resolve().relative_to(TESTS).as_posix())
        except ValueError:                             # ملف من بره فولدر tests
            self.example.set("")
        self.run()

    def run(self):
        output, code = run_compiler("-", source=self.src.get("1.0", "end-1c"))
        sections = split_sections(output)
        for tab, prefix in TABS:
            self.show(tab, find(sections, prefix))

        diagnostics = find(sections, "DIAGNOSTICS")    # نلوّن سطور الأخطاء بالأحمر
        self.src.tag_remove("error", "1.0", "end")
        for line in re.findall(r"at line (\d+)", diagnostics):
            self.src.tag_add("error", f"{line}.0", f"{line}.end")

        failed = code != 0
        result = find(sections, "RESULT").strip() or output.strip()
        self.status.configure(text="Result: " + result, foreground="#b00020" if failed else "#1b5e20")
        self.nb.select(self.frames["Diagnostics" if failed else "Tokens"])

    def run_tests(self):
        output, code = run_compiler("--test")
        self.show("Test Results", output)
        self.nb.select(self.frames["Test Results"])
        self.status.configure(text="Tests: some FAILED (see Test Results)" if code else "Tests: all passed",
                              foreground="#b00020" if code else "#1b5e20")


if __name__ == "__main__":
    window = tk.Tk()
    App(window, sys.argv[1] if len(sys.argv) > 1 else None)
    window.mainloop()
