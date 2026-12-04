"""ObjectKart Mod SDK - character mod creator/editor.

A small tkinter-based tool for creating and adjusting character mods.
Features:
  - Edit all character JSON fields (identity, gameplay, appearance, sprites).
  - Load / preview an atlas PNG with a frame grid overlay.
  - Generate a ready-to-install mod pack under Content/Mods/<pack>/.
  - Live 3D preview of the character billboard on a kart (orbit camera).

Run:  python sdk.py
"""
import copy
import json
import os
import math
import shutil
import tkinter as tk
from tkinter import ttk, filedialog, colorchooser, messagebox

try:
    from PIL import Image, ImageTk
    HAS_PIL = True
except Exception:
    HAS_PIL = False

HERE = os.path.dirname(os.path.abspath(__file__))
TEMPLATE_PATH = os.path.join(HERE, "templates", "character_template.json")

DEFAULT_CHAR = None
if os.path.exists(TEMPLATE_PATH):
    with open(TEMPLATE_PATH, encoding="utf-8") as f:
        DEFAULT_CHAR = json.load(f)


def deep_copy(obj):
    return copy.deepcopy(obj)


class Vec3:
    def __init__(self, x, y, z):
        self.x, self.y, self.z = x, y, z


def project(px, py, pz, cam, w, h):
    """Perspective projection with orbit camera. Returns (sx, sy, depth)."""
    # rotate around Y then X
    cy = math.cos(cam.yaw)
    sy = math.sin(cam.yaw)
    cx = math.cos(cam.pitch)
    sx = math.sin(cam.pitch)
    x = px * cy + pz * sy
    z = -px * sy + pz * cy
    y = py
    # pitch
    y2 = y * cx - z * sx
    z2 = y * sx + z * cx
    # translate by camera distance
    z2 += cam.dist
    if z2 <= 0.1:
        z2 = 0.1
    f = cam.fov / z2
    sx2 = w * 0.5 + x * f
    sy2 = h * 0.5 - y2 * f
    return sx2, sy2, z2


class Camera:
    def __init__(self):
        self.yaw = 0.6
        self.pitch = 0.35
        self.dist = 6.0
        self.fov = 400.0


class Preview3D(tk.Canvas):
    def __init__(self, master, char_data, **kw):
        super().__init__(master, **kw)
        self.char_data = char_data
        self.cam = Camera()
        self._drag_start = None
        self._turntable = False
        self._turntable_job = None
        self.atlas_img = None
        self.body_frames = []
        self.fw = 64; self.fh = 64; self.cols = 8
        self.bind("<ButtonPress-1>", self._on_press)
        self.bind("<B1-Motion>", self._on_drag)
        self.bind("<MouseWheel>", self._on_wheel)
        self.bind("<Configure>", lambda e: self.redraw())

    def set_char(self, char_data):
        self.char_data = char_data
        cd = char_data or {}
        sp = cd.get("sprites", {})
        self.body_frames = sp.get("body", []) or []
        self.fw = sp.get("frame_width", 64)
        self.fh = sp.get("frame_height", 64)
        self.cols = sp.get("columns", 8)
        self.redraw()

    def set_atlas(self, img):
        self.atlas_img = img
        self.redraw()

    def _current_frame_idx(self):
        if not self.body_frames:
            return None
        n = len(self.body_frames)
        ang = (self.cam.yaw / (2 * math.pi)) % 1.0
        i = int(round(ang * n)) % n
        return self.body_frames[i]

    def toggle_turntable(self):
        self._turntable = not self._turntable
        if self._turntable:
            self._tick_turntable()
        elif self._turntable_job is not None:
            self.after_cancel(self._turntable_job)
            self._turntable_job = None

    def _tick_turntable(self):
        if not self._turntable:
            return
        self.cam.yaw += 0.02
        self.redraw()
        self._turntable_job = self.after(30, self._tick_turntable)

    def _on_press(self, e):
        self._drag_start = (e.x, e.y, self.cam.yaw, self.cam.pitch)

    def _on_drag(self, e):
        if not self._drag_start:
            return
        x0, y0, yaw0, pitch0 = self._drag_start
        self.cam.yaw = yaw0 + (e.x - x0) * 0.01
        self.cam.pitch = max(-1.2, min(1.2, pitch0 + (e.y - y0) * 0.01))
        self.redraw()

    def _on_wheel(self, e):
        self.cam.dist = max(2.0, min(15.0, self.cam.dist - e.delta / 120.0))
        self.redraw()

    def redraw(self):
        self.delete("all")
        w = self.winfo_width() or 400
        h = self.winfo_height() or 300
        cd = self.char_data or {}
        color = cd.get("color", [0.9, 0.4, 0.3])
        height = cd.get("height", 1.15)
        mount = cd.get("mount", [0, 0.62, 0.12])

        # ground grid
        for i in range(-6, 7):
            a = project(i, 0, -6, self.cam, w, h)
            b = project(i, 0, 6, self.cam, w, h)
            self.create_line(a[0], a[1], b[0], b[1], fill="#334", width=1)
            a = project(-6, 0, i, self.cam, w, h)
            b = project(6, 0, i, self.cam, w, h)
            self.create_line(a[0], a[1], b[0], b[1], fill="#334", width=1)

        # kart box
        kart = [
            (-0.8, 0.0, -1.2), (0.8, 0.0, -1.2), (0.8, 0.0, 1.2), (-0.8, 0.0, 1.2),
            (-0.8, 0.6, -1.2), (0.8, 0.6, -1.2), (0.8, 0.6, 1.2), (-0.8, 0.6, 1.2),
        ]
        edges = [(0, 1), (1, 2), (2, 3), (3, 0), (4, 5), (5, 6), (6, 7), (7, 4),
                 (0, 4), (1, 5), (2, 6), (3, 7)]
        pts = [project(p[0], p[1], p[2], self.cam, w, h) for p in kart]
        for a, b in edges:
            self.create_line(pts[a][0], pts[a][1], pts[b][0], pts[b][1], fill="#889", width=2)

        # character billboard sprite at mount
        mx, my, mz = mount
        center = project(mx, my + height * 0.5, mz, self.cam, w, h)
        depth = center[2]
        scale = 400.0 / max(0.1, depth) * (height / 1.15)
        fw = max(1, int(self.fw * scale * 0.5))
        fh = max(1, int(self.fh * scale * 0.5))
        frame_idx = self._current_frame_idx()
        drawn = False
        if self.atlas_img is not None and frame_idx is not None:
            try:
                from PIL import Image, ImageTk
                c = frame_idx % self.cols
                r = frame_idx // self.cols
                x0 = c * self.fw; y0 = r * self.fh
                frame = self.atlas_img.crop((x0, y0, x0 + self.fw, y0 + self.fh))
                disp = frame.resize((max(1, fw), max(1, fh)))
                self._tkimg3d = ImageTk.PhotoImage(disp)
                self.create_image(center[0], center[1], image=self._tkimg3d)
                drawn = True
            except Exception:
                drawn = False
        if not drawn:
            r, g, b = color
            fill = "#%02x%02x%02x" % (int(r * 255), int(g * 255), int(b * 255))
            hw = 0.45
            hh = height
            quad = [
                (mx - hw, my, mz), (mx + hw, my, mz),
                (mx + hw, my + hh, mz), (mx - hw, my + hh, mz),
            ]
            qpts = [project(p[0], p[1], p[2], self.cam, w, h) for p in quad]
            self.create_polygon([c for pt in qpts for c in (pt[0], pt[1])],
                                fill=fill, outline="#fff", width=1)
        # mount marker
        mx, my, mz = mount
        mpt = project(mx, my, mz, self.cam, w, h)
        self.create_oval(mpt[0]-4, mpt[1]-4, mpt[0]+4, mpt[1]+4, fill="#ff0", outline="#000")
        self.create_text(mpt[0]+8, mpt[1], text="mount", fill="#ff0", font=("Consolas", 8), anchor="w")
        # silhouette circle hint
        self.create_text(w // 2, 20, text=cd.get("display_name", "CHARACTER"),
                         fill="#fff", font=("Consolas", 12, "bold"))


class Preview2D(tk.Canvas):
    """2D cylindrical billboard: shows the sprite frame for the current view angle."""
    def __init__(self, master, char_data, **kw):
        super().__init__(master, **kw)
        self.char_data = char_data
        self.atlas_img = None
        self.yaw = 0.0  # view angle (radians)
        self._drag = None
        self.bind("<ButtonPress-1>", self._on_press)
        self.bind("<B1-Motion>", self._on_drag)
        self.bind("<Configure>", lambda e: self.redraw())

    def set_char(self, char_data):
        self.char_data = char_data
        self.redraw()

    def set_atlas(self, img):
        self.atlas_img = img
        self.redraw()

    def _on_press(self, e):
        self._drag = (e.x, self.yaw)

    def _on_drag(self, e):
        if self._drag is None:
            return
        x0, yaw0 = self._drag
        self.yaw = yaw0 + (e.x - x0) * 0.02
        self.redraw()

    def _frame_index(self):
        cd = self.char_data or {}
        sp = cd.get("sprites", {})
        body = sp.get("body", [])
        if not body:
            return None
        n = len(body)
        # map yaw to 0..n-1
        ang = (self.yaw / (2 * math.pi)) % 1.0
        idx = int(round(ang * n)) % n
        return body[idx], idx

    def redraw(self):
        self.delete("all")
        w = self.winfo_width() or 400
        h = self.winfo_height() or 300
        cd = self.char_data or {}
        self.create_rectangle(0, 0, w, h, fill="#1a1a2e", outline="")
        self.create_text(w//2, 18, text=f"Billboard view: drag to rotate camera", fill="#aaa", font=("Consolas", 9))
        res = self._frame_index()
        if res is None:
            self.create_text(w//2, h//2, text="No body frames", fill="#888", font=("Consolas", 12))
            return
        frame_idx, view_idx = res
        # draw frame from atlas
        sp = cd.get("sprites", {})
        fw = sp.get("frame_width", 64); fh = sp.get("frame_height", 64)
        cols = sp.get("columns", 8)
        aw = sp.get("atlas_width", 0); ah = sp.get("atlas_height", 0)
        if self.atlas_img is None:
            # placeholder colored rect with index
            size = min(w, h) // 2
            x0 = (w - size)//2; y0 = (h - size)//2
            self.create_rectangle(x0, y0, x0+size, y0+size, fill="#e05c4c", outline="#fff")
            self.create_text(w//2, h//2, text=str(frame_idx), fill="#fff", font=("Consolas", 24, "bold"))
        else:
            img = self.atlas_img
            c = frame_idx % cols
            r = frame_idx // cols
            x0 = c * fw; y0 = r * fh
            # crop via PIL then convert to PhotoImage
            try:
                from PIL import Image, ImageTk
                frame = img.crop((x0, y0, x0+fw, y0+fh))
                scale = min((w*0.6)/fw, (h*0.6)/fh)
                nw, nh = max(1, int(fw*scale)), max(1, int(fh*scale))
                disp = frame.resize((nw, nh))
                self._tkimg = ImageTk.PhotoImage(disp)
                self.create_image(w//2, h//2, image=self._tkimg)
            except Exception:
                self.create_text(w//2, h//2, text=f"frame {frame_idx}", fill="#fff")
        self.create_text(w//2, h-24, text=f"view {view_idx+1}/{len(cd.get('sprites',{}).get('body',[]) or [1])}  frame #{frame_idx}",
                         fill="#fff", font=("Consolas", 10, "bold"))


class CharEditor(tk.Tk):
    def __init__(self):
        super().__init__()
        self.title("ObjectKart Mod SDK - Character Editor")
        self.geometry("1180x760")
        self.char_data = deep_copy(DEFAULT_CHAR) if DEFAULT_CHAR else {}
        self._undo_stack = []
        self._redo_stack = []
        self._push_undo()
        self.atlas_path = None
        self.atlas_img = None  # PIL image
        self._slot_images = [None] * 16
        self.atlas_tk = None

        self._build_ui()
        self.bind_all('<Control-z>', lambda e: self.undo())
        self.bind_all('<Control-y>', lambda e: self.redo())
        self.bind_all('<Control-n>', lambda e: self.new_char())
        self.bind_all('<Control-o>', lambda e: self.open_json())
        self.bind_all('<Control-s>', lambda e: self.save_json())
        self.bind_all('<Control-r>', lambda e: self.reset_char())
        self._load_fields_from_data()
        self.preview.redraw()
        self.preview2d.redraw()
        # status bar
        self.status_var = tk.StringVar(value="Ready")
        ttk.Label(self, textvariable=self.status_var, relief=tk.SUNKEN, anchor="w").pack(side=tk.BOTTOM, fill=tk.X)

    # ---------- UI ----------
    def _build_ui(self):
        # top toolbar
        bar = ttk.Frame(self)
        bar.pack(side=tk.TOP, fill=tk.X, padx=6, pady=4)
        # File group
        ttk.Label(bar, text="File:").pack(side=tk.LEFT, padx=(2, 0))
        ttk.Button(bar, text="New", command=self.new_char).pack(side=tk.LEFT, padx=1)
        ttk.Button(bar, text="Open", command=self.open_json).pack(side=tk.LEFT, padx=1)
        ttk.Button(bar, text="Save", command=self.save_json).pack(side=tk.LEFT, padx=1)
        ttk.Button(bar, text="Reset", command=self.reset_char).pack(side=tk.LEFT, padx=1)
        ttk.Separator(bar, orient=tk.VERTICAL).pack(side=tk.LEFT, fill=tk.Y, padx=4)
        # Atlas group
        ttk.Label(bar, text="Atlas:").pack(side=tk.LEFT, padx=(2, 0))
        ttk.Button(bar, text="Load", command=self.load_atlas).pack(side=tk.LEFT, padx=1)
        ttk.Button(bar, text="Create", command=self.create_atlas_from_images).pack(side=tk.LEFT, padx=1)
        ttk.Separator(bar, orient=tk.VERTICAL).pack(side=tk.LEFT, fill=tk.Y, padx=4)
        # Actions group
        ttk.Button(bar, text="Validate", command=self.validate).pack(side=tk.LEFT, padx=1)
        ttk.Button(bar, text="Emotions", command=self.edit_emotions).pack(side=tk.LEFT, padx=1)
        ttk.Button(bar, text="Export", command=self.export_pack).pack(side=tk.LEFT, padx=1)
        ttk.Button(bar, text="Undo", command=self.undo).pack(side=tk.LEFT, padx=1)
        ttk.Button(bar, text="Redo", command=self.redo).pack(side=tk.LEFT, padx=1)

        # main paned
        paned = ttk.PanedWindow(self, orient=tk.HORIZONTAL)
        paned.pack(fill=tk.BOTH, expand=True, padx=6, pady=4)

        # left: form in scrollable canvas
        left_frame = ttk.Frame(paned)
        paned.add(left_frame, weight=1)
        canvas = tk.Canvas(left_frame)
        sb = ttk.Scrollbar(left_frame, orient=tk.VERTICAL, command=canvas.yview)
        canvas.configure(yscrollcommand=sb.set)
        sb.pack(side=tk.RIGHT, fill=tk.Y)
        canvas.pack(side=tk.LEFT, fill=tk.BOTH, expand=True)
        self.form = ttk.Frame(canvas)
        canvas.create_window((0, 0), window=self.form, anchor="nw")
        self.form.bind("<Configure>", lambda e: canvas.configure(scrollregion=canvas.bbox("all")))

        # right: preview + atlas
        right = ttk.Frame(paned)
        paned.add(right, weight=1)
        pnb = ttk.Notebook(right)
        pnb.pack(fill=tk.BOTH, expand=True, padx=4, pady=4)
        tab3d = ttk.Frame(pnb)
        pnb.add(tab3d, text="3D Preview")
        ttk.Label(tab3d, text="Drag to orbit, wheel to zoom").pack()
        self.preview = Preview3D(tab3d, self.char_data, bg="#1a1a2e", width=520, height=300)
        self.preview.pack(fill=tk.BOTH, expand=True, padx=4, pady=4)
        pctrl = ttk.Frame(tab3d)
        pctrl.pack(fill=tk.X, padx=4, pady=2)
        ttk.Button(pctrl, text="Turntable", command=self.preview.toggle_turntable).pack(side=tk.LEFT, padx=2)
        ttk.Button(pctrl, text="Screenshot", command=self.screenshot_preview).pack(side=tk.LEFT, padx=2)
        tab2d = ttk.Frame(pnb)
        pnb.add(tab2d, text="2D Billboard")
        ttk.Label(tab2d, text="Drag to rotate camera; sprite follows view angle").pack()
        self.preview2d = Preview2D(tab2d, self.char_data, bg="#1a1a2e", width=520, height=300)
        self.preview2d.pack(fill=tk.BOTH, expand=True, padx=4, pady=4)
        ttk.Label(right, text="Atlas Preview").pack()
        self.atlas_canvas = tk.Canvas(right, bg="#222", height=220)
        self.atlas_canvas.pack(fill=tk.X, padx=4, pady=4)
        self.atlas_canvas.bind("<Motion>", self._atlas_hover)
        self.atlas_canvas.bind("<Button-1>", self._atlas_click)
        self._atlas_sx = 1.0
        self._atlas_sy = 1.0
        self._atlas_fw = 64
        self._atlas_fh = 64
        self._atlas_cols = 8
        self._atlas_tooltip = None

        self._build_form(self.form)

    def _slider_entry(self, parent, var, lo, hi, step):
        f = ttk.Frame(parent)
        e = ttk.Entry(f, textvariable=var, width=6)
        e.pack(side=tk.LEFT)
        sc = ttk.Scale(f, from_=lo, to=hi, orient=tk.HORIZONTAL, variable=var, length=120)
        sc.pack(side=tk.LEFT, padx=4)
        return f

    def _color_entry(self, parent, var):
        f = ttk.Frame(parent)
        e = ttk.Entry(f, textvariable=var)
        e.pack(side=tk.LEFT, fill=tk.X, expand=True)
        def pick():
            try:
                parts = [float(x) for x in var.get().split(",")]
                init = "#%02x%02x%02x" % (int(parts[0]*255), int(parts[1]*255), int(parts[2]*255))
            except Exception:
                init = "#e05c4c"
            c = colorchooser.askcolor(color=init, title="Pick color")
            if c and c[0]:
                r, g, b = c[0]
                var.set("{:.2f},{:.2f},{:.2f}".format(r/255, g/255, b/255))
        ttk.Button(f, text="Pick", command=pick).pack(side=tk.LEFT, padx=2)
        return f

    def _build_form(self, parent):
        nb = ttk.Notebook(parent)
        nb.pack(fill=tk.BOTH, expand=True)

        def make_tab(name):
            outer = ttk.Frame(nb)
            nb.add(outer, text=name)
            canvas = tk.Canvas(outer)
            sb = ttk.Scrollbar(outer, orient=tk.VERTICAL, command=canvas.yview)
            canvas.configure(yscrollcommand=sb.set)
            sb.pack(side=tk.RIGHT, fill=tk.Y)
            canvas.pack(side=tk.LEFT, fill=tk.BOTH, expand=True)
            inner = ttk.Frame(canvas)
            canvas.create_window((0, 0), window=inner, anchor="nw")
            inner.bind("<Configure>", lambda e: canvas.configure(scrollregion=canvas.bbox("all")))
            inner.columnconfigure(1, weight=1)
            return inner

        def section(parent, title, r):
            lbl = ttk.Label(parent, text=title, font=("Consolas", 10, "bold"))
            lbl.grid(row=r[0], column=0, columnspan=2, sticky="w", pady=(10, 2))
            r[0] += 1

        def row(parent, r, label, widget_factory):
            ttk.Label(parent, text=label).grid(row=r[0], column=0, sticky="w", padx=4, pady=2)
            w = widget_factory(parent)
            w.grid(row=r[0], column=1, sticky="ew", padx=4, pady=2)
            r[0] += 1
            return w

        # ---- Basic tab ----
        basic = make_tab("Basic")
        r = [0]
        section(basic, "Basic info", r)
        self.v_id = tk.StringVar()
        row(basic, r, "id", lambda p: ttk.Entry(p, textvariable=self.v_id))
        self.v_name = tk.StringVar()
        row(basic, r, "display_name", lambda p: ttk.Entry(p, textvariable=self.v_name))
        self.v_desc = tk.StringVar()
        row(basic, r, "description", lambda p: ttk.Entry(p, textvariable=self.v_desc))
        self.v_kart = tk.StringVar()
        row(basic, r, "kart", lambda p: ttk.Entry(p, textvariable=self.v_kart))
        section(basic, "Appearance", r)
        self.v_height = tk.DoubleVar()
        row(basic, r, "height", lambda p: self._slider_entry(p, self.v_height, 0.5, 2.0, 0.01))
        self.v_color = tk.StringVar()
        row(basic, r, "color (r,g,b)", lambda p: self._color_entry(p, self.v_color))

        # ---- Sprites tab ----
        sprites = make_tab("Sprites")
        r = [0]
        section(sprites, "Atlas size", r)
        self.v_aw = tk.IntVar()
        row(sprites, r, "atlas_width", lambda p: ttk.Entry(p, textvariable=self.v_aw))
        self.v_ah = tk.IntVar()
        row(sprites, r, "atlas_height", lambda p: ttk.Entry(p, textvariable=self.v_ah))
        section(sprites, "Frame size", r)
        self.v_fw = tk.IntVar()
        row(sprites, r, "frame_width", lambda p: ttk.Entry(p, textvariable=self.v_fw))
        self.v_fh = tk.IntVar()
        row(sprites, r, "frame_height", lambda p: ttk.Entry(p, textvariable=self.v_fh))
        self.v_cols = tk.IntVar()
        row(sprites, r, "columns", lambda p: ttk.Entry(p, textvariable=self.v_cols))
        section(sprites, "Frames", r)
        self.v_body = tk.StringVar()
        row(sprites, r, "body frames", lambda p: ttk.Entry(p, textvariable=self.v_body))
        self.v_wheel_frame = tk.IntVar()
        row(sprites, r, "wheel frame", lambda p: ttk.Entry(p, textvariable=self.v_wheel_frame))
        self.v_pivot = tk.StringVar()
        row(sprites, r, "pivot (x,y)", lambda p: ttk.Entry(p, textvariable=self.v_pivot))
        self.v_atlas_file = tk.StringVar()
        row(sprites, r, "atlas_file", lambda p: ttk.Entry(p, textvariable=self.v_atlas_file))
        # atlas tools
        tools = ttk.Frame(sprites)
        tools.grid(row=r[0], column=0, columnspan=2, sticky="w", pady=6)
        r[0] += 1
        ttk.Button(tools, text="Angle Slots (16 views)", command=self.edit_angle_slots).pack(side=tk.LEFT, padx=2)
        ttk.Button(tools, text="Create from images", command=self.create_atlas_from_images).pack(side=tk.LEFT, padx=2)
        ttk.Button(tools, text="Placeholder", command=self.create_placeholder_atlas).pack(side=tk.LEFT, padx=2)
        ttk.Button(tools, text="Slice", command=self.slice_atlas).pack(side=tk.LEFT, padx=2)

        # ---- Advanced tab ----
        adv = make_tab("Advanced")
        r = [0]
        section(adv, "Gameplay (advanced)", r)
        self.v_hyst = tk.DoubleVar()
        row(adv, r, "view_hysteresis", lambda p: self._slider_entry(p, self.v_hyst, 0.0, 1.0, 0.01))
        self.v_skill = tk.DoubleVar()
        row(adv, r, "ai_skill", lambda p: self._slider_entry(p, self.v_skill, 0.0, 1.0, 0.01))
        self.v_agg = tk.DoubleVar()
        row(adv, r, "ai_aggression", lambda p: self._slider_entry(p, self.v_agg, 0.0, 2.0, 0.01))
        self.v_sil = tk.StringVar()
        row(adv, r, "silhouette", lambda p: ttk.Entry(p, textvariable=self.v_sil))
        self.v_mount = tk.StringVar()
        row(adv, r, "mount (x,y,z)", lambda p: ttk.Entry(p, textvariable=self.v_mount))
        self.v_wheel = tk.StringVar()
        row(adv, r, "steering_wheel (oy,scale,rs)", lambda p: ttk.Entry(p, textvariable=self.v_wheel))
        section(adv, "Emotions", r)
        self.v_emotions = tk.StringVar()
        row(adv, r, "emotions (comma)", lambda p: ttk.Entry(p, textvariable=self.v_emotions))
        self.v_defemo = tk.StringVar()
        row(adv, r, "default_emotion", lambda p: ttk.Entry(p, textvariable=self.v_defemo))

        # trace updates to preview
        for v in (self.v_color, self.v_height, self.v_name, self.v_mount):
            v.trace_add("write", lambda *a: self.preview.redraw())

    def _load_fields_from_data(self):
        d = self.char_data or {}
        self.v_id.set(d.get("id", ""))
        self.v_name.set(d.get("display_name", ""))
        self.v_desc.set(d.get("description", ""))
        self.v_kart.set(d.get("kart", ""))
        self.v_height.set(d.get("height", 1.15))
        self.v_color.set(",".join(str(x) for x in d.get("color", [0.9, 0.4, 0.3])))
        self.v_hyst.set(d.get("view_hysteresis", 0.55))
        self.v_skill.set(d.get("ai_skill", 0.95))
        self.v_agg.set(d.get("ai_aggression", 1.0))
        self.v_sil.set(d.get("silhouette", "circle"))
        self.v_mount.set(",".join(str(x) for x in d.get("mount", [0, 0.6, 0.1])))
        sw = d.get("steering_wheel", {})
        self.v_wheel.set("{},{},{}".format(sw.get("offset_y", 0.16), sw.get("scale", 0.52), sw.get("rotation_scale", 0.55)))
        sp = d.get("sprites", {})
        self.v_aw.set(sp.get("atlas_width", 512))
        self.v_ah.set(sp.get("atlas_height", 448))
        self.v_fw.set(sp.get("frame_width", 64))
        self.v_fh.set(sp.get("frame_height", 64))
        self.v_cols.set(sp.get("columns", 8))
        self.v_body.set(",".join(str(x) for x in sp.get("body", [])))
        self.v_wheel_frame.set(sp.get("wheel", -1))
        self.v_pivot.set(",".join(str(x) for x in sp.get("pivot", [0.5, 0.95])))
        self.v_atlas_file.set(sp.get("atlas_file", ""))
        self.v_emotions.set(",".join(d.get("emotions", [])))
        self.v_defemo.set(d.get("default_emotion", "normal"))

    def _collect_data(self):
        self._push_undo()
        def parse_list(s, cast=float):
            out = []
            for tok in s.replace(";", ",").split(","):
                tok = tok.strip()
                if tok == "":
                    continue
                out.append(cast(tok))
            return out
        d = deep_copy(self.char_data) if self.char_data else {}
        d["id"] = self.v_id.get().strip()
        d["display_name"] = self.v_name.get().strip()
        d["description"] = self.v_desc.get().strip()
        d["kart"] = self.v_kart.get().strip()
        d["height"] = float(self.v_height.get())
        d["color"] = parse_list(self.v_color.get(), float)
        d["view_hysteresis"] = float(self.v_hyst.get())
        d["ai_skill"] = float(self.v_skill.get())
        d["ai_aggression"] = float(self.v_agg.get())
        d["silhouette"] = self.v_sil.get().strip()
        d["mount"] = parse_list(self.v_mount.get(), float)
        oy, sc, rs = [x.strip() for x in self.v_wheel.get().split(",")]
        d["steering_wheel"] = {"offset_y": float(oy), "scale": float(sc), "rotation_scale": float(rs)}
        sp = d.setdefault("sprites", {})
        sp["atlas_width"] = int(self.v_aw.get())
        sp["atlas_height"] = int(self.v_ah.get())
        sp["frame_width"] = int(self.v_fw.get())
        sp["frame_height"] = int(self.v_fh.get())
        sp["columns"] = int(self.v_cols.get())
        sp["body"] = parse_list(self.v_body.get(), int)
        sp["wheel"] = int(self.v_wheel_frame.get())
        sp["pivot"] = parse_list(self.v_pivot.get(), float)
        sp["atlas_file"] = self.v_atlas_file.get().strip()
        d["emotions"] = [e.strip() for e in self.v_emotions.get().split(",") if e.strip()]
        d["default_emotion"] = self.v_defemo.get().strip()
        # emotions reuse body frames unless customized
        sp = d.setdefault("sprites", {})
        body = sp.get("body", [])
        emo_map = sp.setdefault("emotions", {})
        for emo in d["emotions"]:
            if emo not in emo_map:
                emo_map[emo] = list(body)
        sp["emotions"] = emo_map
        # rebuild color for preview
        self.char_data = d
        return d

    def _push_undo(self):
        try:
            self._undo_stack.append(deep_copy(self.char_data))
            if len(self._undo_stack) > 50:
                self._undo_stack.pop(0)
            self._redo_stack = []
        except Exception:
            pass

    def redo(self):
        if not self._redo_stack:
            messagebox.showinfo("Redo", "Nothing to redo.")
            return
        self._undo_stack.append(deep_copy(self.char_data))
        self.char_data = deep_copy(self._redo_stack.pop())
        self._load_fields_from_data()
        self.preview.set_char(self.char_data)
        self.preview2d.set_char(self.char_data)
        self._refresh_atlas()
        self.status_var.set("Redo")

    def undo(self):
        if len(self._undo_stack) <= 1:
            messagebox.showinfo("Undo", "Nothing to undo.")
            return
        popped = self._undo_stack.pop()  # discard current
        self._redo_stack.append(popped)
        self.char_data = deep_copy(self._undo_stack[-1])
        self._load_fields_from_data()
        self.preview.set_char(self.char_data)
        self.preview2d.set_char(self.char_data)
        self._refresh_atlas()

    def screenshot_preview(self):
        if not HAS_PIL:
            messagebox.showerror("Pillow", "Pillow required")
            return
        try:
            from PIL import ImageGrab
            x = self.preview.winfo_rootx()
            y = self.preview.winfo_rooty()
            w = self.preview.winfo_width()
            h = self.preview.winfo_height()
            img = ImageGrab.grab(bbox=(x, y, x + w, y + h))
        except Exception as e:
            messagebox.showerror("Screenshot", str(e))
            return
        path = filedialog.asksaveasfilename(defaultextension=".png", filetypes=[("PNG", "*.png")])
        if path:
            img.save(path)
            self.status_var.set(f"Screenshot saved: {os.path.basename(path)}")

    def new_char(self):
        self.char_data = deep_copy(DEFAULT_CHAR) if DEFAULT_CHAR else {}
        self._undo_stack = [deep_copy(self.char_data)]
        self.atlas_path = None
        self.atlas_img = None
        self.atlas_tk = None
        self._load_fields_from_data()
        self.preview.set_char(self.char_data)
        self.preview2d.set_char(self.char_data)
        self._refresh_atlas()
        self.status_var.set("New character created")

    def reset_char(self):
        if not messagebox.askyesno("Reset", "Discard all changes and reset to template defaults?"):
            return
        self.char_data = deep_copy(DEFAULT_CHAR) if DEFAULT_CHAR else {}
        self._undo_stack = [deep_copy(self.char_data)]
        self.atlas_path = None
        self.atlas_img = None
        self.atlas_tk = None
        self._load_fields_from_data()
        self.preview.set_char(self.char_data)
        self.preview2d.set_char(self.char_data)
        self.atlas_canvas.delete("all")
        self.status_var.set("Reset to template defaults")

    def create_placeholder_atlas(self):
        if not HAS_PIL:
            messagebox.showerror("Pillow", "Pillow required")
            return
        try:
            fw = int(self.v_fw.get()); fh = int(self.v_fh.get())
            cols = int(self.v_cols.get())
        except Exception:
            fw, fh, cols = 64, 64, 8
        n = messagebox.askinteger("Placeholder", "How many frames?", initialvalue=cols*4, minvalue=1, maxvalue=4096)
        if not n:
            return
        rows = (n + cols - 1) // cols
        from PIL import Image, ImageDraw, ImageFont
        atlas = Image.new("RGBA", (cols*fw, rows*fh), (30, 30, 40, 255))
        draw = ImageDraw.Draw(atlas)
        for i in range(n):
            c = i % cols; r = i // cols
            x0, y0 = c*fw, r*fh
            color = ( (i*37)%200+40, (i*73)%200+40, (i*113)%200+40, 255)
            draw.rectangle([x0+2, y0+2, x0+fw-3, y0+fh-3], fill=color, outline=(255,255,255,180))
            draw.text((x0+4, y0+4), str(i), fill=(255,255,255,255))
        out = filedialog.asksaveasfilename(defaultextension=".png", filetypes=[("PNG", "*.png")], title="Save placeholder atlas")
        if not out:
            return
        atlas.save(out)
        self.atlas_path = out
        self.v_aw.set(cols*fw); self.v_ah.set(rows*fh)
        self.v_body.set(",".join(str(i) for i in range(min(16, n))))
        self._collect_data()
        self._refresh_atlas()
        self.status_var.set(f"Placeholder atlas: {n} frames")

    def slice_atlas(self):
        if not self.atlas_path or not HAS_PIL:
            messagebox.showinfo("Slice", "Load an atlas first.")
            return
        from PIL import Image
        img = Image.open(self.atlas_path)
        d = self._collect_data()
        sp = d.get("sprites", {})
        fw = sp.get("frame_width", 64); fh = sp.get("frame_height", 64)
        cols = sp.get("columns", 8)
        rows = sp.get("atlas_height", img.height) // fh
        outdir = filedialog.askdirectory(title="Choose output folder for frames")
        if not outdir:
            return
        cnt = 0
        for r in range(rows):
            for c in range(cols):
                idx = r*cols + c
                if c*fw + fw > img.width or r*fh + fh > img.height:
                    continue
                frame = img.crop((c*fw, r*fh, c*fw+fw, r*fh+fh))
                frame.save(os.path.join(outdir, f"frame_{idx:03d}.png"))
                cnt += 1
        self.status_var.set(f"Sliced {cnt} frames to {outdir}")
        messagebox.showinfo("Slice", f"Saved {cnt} frames.")

    def edit_angle_slots(self):
        if not HAS_PIL:
            messagebox.showerror("Pillow", "Pillow required")
            return
        from PIL import Image, ImageTk
        # 16 view directions, clockwise starting from front (camera in front of character)
        dir_labels = [
            "0: Front", "1: Front-Right", "2: Front-Right", "3: Right-Front",
            "4: Right", "5: Right-Back", "6: Right-Back", "7: Back-Right",
            "8: Back", "9: Back-Left", "10: Back-Left", "11: Left-Back",
            "12: Left", "13: Left-Front", "14: Front-Left", "15: Front-Left",
        ]
        win = tk.Toplevel(self)
        win.title("Angle Slots (16 views)")
        win.geometry("560x620")
        ttk.Label(win, text="Each slot = one camera angle around the character.").pack(pady=2)
        ttk.Label(win, text="Slot 0 = camera in FRONT. Going clockwise: 4=Right, 8=Back, 12=Left.", foreground="#888").pack()
        # compass diagram
        comp = tk.Canvas(win, width=120, height=120, bg="#222", highlightthickness=0)
        comp.pack(pady=4)
        cx, cy, rad = 60, 60, 46
        comp.create_oval(cx-rad, cy-rad, cx+rad, cy+rad, outline="#555")
        for i in range(16):
            ang = (i / 16.0) * 2 * math.pi - math.pi/2
            x = cx + rad * math.cos(ang)
            y = cy + rad * math.sin(ang)
            comp.create_line(cx, cy, x, y, fill="#444")
            comp.create_text(x, y, text=str(i), fill="#fff", font=("Consolas", 8, "bold"))
        comp.create_text(cx, cy-6, text="F", fill="#0f0", font=("Consolas", 10, "bold"))
        comp.create_text(cx+rad+8, cy, text="R", fill="#0f0", font=("Consolas", 10, "bold"))
        comp.create_text(cx, cy+rad+8, text="B", fill="#0f0", font=("Consolas", 10, "bold"))
        comp.create_text(cx-rad-8, cy, text="L", fill="#0f0", font=("Consolas", 10, "bold"))
        grid = ttk.Frame(win)
        grid.pack(padx=8, pady=4)
        slot_buttons = []
        slot_labels = []
        def thumb(img):
            if img is None:
                return None
            try:
                t = img.copy().convert("RGBA")
                t.thumbnail((56, 56))
                return ImageTk.PhotoImage(t)
            except Exception:
                return None
        def refresh_slot(i):
            btn = slot_buttons[i]
            img = self._slot_images[i]
            if img is not None:
                ti = thumb(img)
                btn.config(image=ti, text="")
                btn.image = ti
            else:
                btn.config(image="", text=dir_labels[i], font=("Consolas", 8))
                btn.image = None
        def pick(i):
            path = filedialog.askopenfilename(title=f"Choose image for slot {i}",
                                            filetypes=[("Images", "*.png;*.jpg;*.jpeg")], parent=win)
            if not path:
                return
            try:
                im = Image.open(path).convert("RGBA")
            except Exception as e:
                messagebox.showerror("Slot", str(e), parent=win); return
            self._slot_images[i] = im
            refresh_slot(i)
        for i in range(16):
            r, c = divmod(i, 4)
            cell = ttk.Frame(grid)
            cell.grid(row=r, column=c, padx=3, pady=3)
            b = tk.Button(cell, text=dir_labels[i], width=10, height=3, command=lambda i=i: pick(i),
                          font=("Consolas", 8))
            b.pack()
            lbl = ttk.Label(cell, text=dir_labels[i], font=("Consolas", 7))
            lbl.pack()
            slot_buttons.append(b)
            refresh_slot(i)
        def build():
            imgs = [im for im in self._slot_images if im is not None]
            if len(imgs) == 0:
                messagebox.showinfo("Slots", "No images assigned.", parent=win); return
            # fill missing slots with first image
            filled = [im if im is not None else imgs[0] for im in self._slot_images]
            # normalize
            fw = max(im.width for im in filled)
            fh = max(im.height for im in filled)
            norm = []
            for im in filled:
                canvas = Image.new("RGBA", (fw, fh), (0, 0, 0, 0))
                off = ((fw - im.width)//2, (fh - im.height)//2)
                canvas.paste(im, off, im)
                norm.append(canvas)
            cols = 4
            rows = (len(norm) + cols - 1)//cols
            atlas = Image.new("RGBA", (cols*fw, rows*fh), (0, 0, 0, 0))
            for i, im in enumerate(norm):
                c = i % cols; r = i // cols
                atlas.paste(im, (c*fw, r*fh), im)
            out = filedialog.asksaveasfilename(defaultextension=".png", filetypes=[("PNG", "*.png")], title="Save atlas", parent=win)
            if not out:
                return
            atlas.save(out)
            self.atlas_path = out
            self.v_aw.set(cols*fw); self.v_ah.set(rows*fh)
            self.v_fw.set(fw); self.v_fh.set(fh)
            self.v_cols.set(cols)
            self.v_body.set(",".join(str(i) for i in range(len(norm))))
            self.v_wheel_frame.set(-1)
            self._collect_data()
            self._refresh_atlas()
            self.status_var.set(f"Atlas built from {len(norm)} slots")
            messagebox.showinfo("Slots", f"Atlas saved: {out}", parent=win)
        def clear_all():
            self._slot_images = [None]*16
            for i in range(16):
                refresh_slot(i)
        btns = ttk.Frame(win)
        btns.pack(fill=tk.X, padx=8, pady=6)
        ttk.Button(btns, text="Build Atlas", command=build).pack(side=tk.LEFT, padx=2)
        ttk.Button(btns, text="Clear All", command=clear_all).pack(side=tk.LEFT, padx=2)

    def create_atlas_from_images(self):
        if not HAS_PIL:
            messagebox.showerror("Pillow missing", "Pillow is required.")
            return
        paths = filedialog.askopenfilenames(title="Select sprite images (frames in order)",
                                            filetypes=[("Images", "*.png;*.jpg;*.jpeg")])
        if not paths:
            return
        imgs = []
        for pth in paths:
            try:
                imgs.append(Image.open(pth).convert("RGBA"))
            except Exception as e:
                messagebox.showerror("Atlas", str(e)); return
        if not imgs:
            return
        # uniform frame size = max dimensions
        fw = max(im.width for im in imgs)
        fh = max(im.height for im in imgs)
        # normalize each to fw x fh (centered)
        norm = []
        for im in imgs:
            canvas = Image.new("RGBA", (fw, fh), (0, 0, 0, 0))
            off = ((fw - im.width) // 2, (fh - im.height) // 2)
            canvas.paste(im, off, im)
            norm.append(canvas)
        # choose columns
        cols = max(1, int(math.ceil(math.sqrt(len(norm)))))
        rows = (len(norm) + cols - 1) // cols
        atlas = Image.new("RGBA", (cols * fw, rows * fh), (0, 0, 0, 0))
        for i, im in enumerate(norm):
            c = i % cols
            r = i // cols
            atlas.paste(im, (c * fw, r * fh), im)
        out = filedialog.asksaveasfilename(defaultextension=".png", filetypes=[("PNG", "*.png")],
                                          title="Save atlas PNG")
        if not out:
            return
        atlas.save(out)
        # update fields
        self.atlas_path = out
        self.v_aw.set(cols * fw)
        self.v_ah.set(rows * fh)
        self.v_fw.set(fw)
        self.v_fh.set(fh)
        self.v_cols.set(cols)
        self.v_body.set(",".join(str(i) for i in range(len(norm))))
        self.v_wheel_frame.set(-1)
        self._collect_data()
        self._refresh_atlas()
        self.status_var.set(f"Atlas created: {len(norm)} frames -> {cols}x{rows}, saved {os.path.basename(out)}")
        messagebox.showinfo("Atlas created",
                            f"{len(norm)} frames -> {cols}x{rows} grid, frame {fw}x{fh}.\nSaved: {out}")

    def open_json(self):
        path = filedialog.askopenfilename(filetypes=[("JSON", "*.json")])
        if not path:
            return
        with open(path, encoding="utf-8") as f:
            self.char_data = json.load(f)
        self._undo_stack = [deep_copy(self.char_data)]
        self._load_fields_from_data()
        self.status_var.set(f"Loaded: {os.path.basename(path)}")
        self.preview.set_char(self.char_data)
        self.preview2d.set_char(self.char_data)
        # try load atlas relative
        sp = self.char_data.get("sprites", {})
        af = sp.get("atlas_file", "")
        if af:
            base = os.path.dirname(path)
            full = os.path.join(base, af)
            if os.path.exists(full):
                self.atlas_path = full
                self._refresh_atlas()

    def save_json(self):
        d = self._collect_data()
        path = filedialog.asksaveasfilename(defaultextension=".json", filetypes=[("JSON", "*.json")])
        if not path:
            return
        with open(path, "w", encoding="utf-8") as f:
            json.dump(d, f, indent=2)
            f.write("\n")
        self.status_var.set(f"Saved: {os.path.basename(path)}")
        messagebox.showinfo("Saved", path)

    def load_atlas(self):
        path = filedialog.askopenfilename(filetypes=[("Images", "*.png;*.jpg;*.jpeg")])
        if not path:
            return
        if not HAS_PIL:
            messagebox.showerror("Pillow missing", "Pillow is required for atlas preview.")
            return
        self.atlas_path = path
        self.v_atlas_file.set(os.path.basename(path))
        self._refresh_atlas()

    def _atlas_frame_at(self, x, y):
        fw = self._atlas_fw or 1
        fh = self._atlas_fh or 1
        cols = self._atlas_cols or 1
        sx = self._atlas_sx or 1.0
        sy = self._atlas_sy or 1.0
        col = int(x / (fw * sx))
        row = int(y / (fh * sy))
        idx = row * cols + col
        if idx < 0:
            return None
        return idx

    def _atlas_hover(self, e):
        idx = self._atlas_frame_at(e.x, e.y)
        if idx is None:
            self.atlas_canvas.delete("tooltip")
            return
        self.atlas_canvas.delete("tooltip")
        self.atlas_canvas.create_text(e.x + 12, e.y + 4, text=f"#{idx}", fill="#ff0",
                                      font=("Consolas", 9, "bold"), tags="tooltip", anchor="nw")

    def _atlas_click(self, e):
        idx = self._atlas_frame_at(e.x, e.y)
        if idx is None:
            return
        # ask what to assign
        choice = messagebox.askquestion("Assign frame", f"Assign frame {idx} to:\nYes = body, No = cancel")
        # simple: append to body if yes
        if choice == "yes":
            cur = [int(t) for t in self.v_body.get().replace(";", ",").split(",") if t.strip()]
            if idx not in cur:
                cur.append(idx)
            self.v_body.set(",".join(str(x) for x in cur))
            self._collect_data()
            self._refresh_atlas()
            self.status_var.set(f"Frame {idx} added to body")

    def _refresh_atlas(self):
        self.atlas_canvas.delete("all")
        if not self.atlas_path or not HAS_PIL:
            return
        try:
            img = Image.open(self.atlas_path)
        except Exception as e:
            messagebox.showerror("Atlas", str(e))
            return
        self.atlas_img = img
        self.preview.set_atlas(img)
        self.preview2d.set_atlas(img)
        # fit to canvas
        cw = self.atlas_canvas.winfo_width() or 400
        ch = 220
        scale = min(cw / img.width, ch / img.height)
        nw, nh = max(1, int(img.width * scale)), max(1, int(img.height * scale))
        disp = img.resize((nw, nh))
        self.atlas_tk = ImageTk.PhotoImage(disp)
        self.atlas_canvas.create_image(0, 0, anchor="nw", image=self.atlas_tk)
        # grid overlay
        try:
            sp = self._collect_data().get("sprites", {})
        except Exception:
            sp = {}
        fw = sp.get("frame_width", 64)
        fh = sp.get("frame_height", 64)
        cols = sp.get("columns", 8)
        aw = sp.get("atlas_width", img.width)
        ah = sp.get("atlas_height", img.height)
        sx = nw / aw
        sy = nh / ah
        rows = ah // fh if fh else 1
        self._atlas_sx = sx
        self._atlas_sy = sy
        self._atlas_fw = fw
        self._atlas_fh = fh
        self._atlas_cols = cols
        for c in range(cols + 1):
            x = c * fw * sx
            self.atlas_canvas.create_line(x, 0, x, rows * fh * sy, fill="#0f0", width=1)
        for r in range(rows + 1):
            y = r * fh * sy
            self.atlas_canvas.create_line(0, y, cols * fw * sx, y, fill="#0f0", width=1)

    def edit_emotions(self):
        d = self._collect_data()
        sp = d.setdefault("sprites", {})
        emotions = sp.setdefault("emotions", {})
        emo_list = list(emotions.keys()) or ["normal"]
        win = tk.Toplevel(self)
        win.title("Emotion Frame Editor")
        win.geometry("420x360")
        ttk.Label(win, text="Emotion:").pack(anchor="w", padx=8, pady=4)
        emo_var = tk.StringVar(value=emo_list[0] if emo_list else "normal")
        cb = ttk.Combobox(win, textvariable=emo_var, values=emo_list, state="readonly")
        cb.pack(fill=tk.X, padx=8)
        grid = ttk.Frame(win)
        grid.pack(padx=8, pady=8)
        entries = []
        for i in range(16):
            r, c = divmod(i, 4)
            e = ttk.Entry(grid, width=5)
            e.grid(row=r, column=c, padx=2, pady=2)
            entries.append(e)
        def load():
            frames = emotions.get(emo_var.get(), list(range(16)))
            for i, e in enumerate(entries):
                e.delete(0, tk.END)
                if i < len(frames):
                    e.insert(0, str(frames[i]))
        def save():
            frames = []
            for e in entries:
                t = e.get().strip()
                frames.append(int(t) if t else 0)
            emotions[emo_var.get()] = frames
            sp["emotions"] = emotions
            self.char_data = d
            self._load_fields_from_data()
            self._refresh_atlas()
            self.status_var.set(f"Emotion '{emo_var.get()}' updated")
        def fill_seq():
            start = messagebox.askinteger("Fill", "Start frame index:", initialvalue=0, parent=win)
            if start is None:
                return
            for i, e in enumerate(entries):
                e.delete(0, tk.END)
                e.insert(0, str(start + i))
        cb.bind("<<ComboboxSelected>>", lambda e: load())
        btns = ttk.Frame(win)
        btns.pack(fill=tk.X, padx=8, pady=4)
        ttk.Button(btns, text="Load", command=load).pack(side=tk.LEFT, padx=2)
        ttk.Button(btns, text="Fill sequential", command=fill_seq).pack(side=tk.LEFT, padx=2)
        ttk.Button(btns, text="Save", command=save).pack(side=tk.LEFT, padx=2)
        load()

    def validate(self):
        d = self._collect_data()
        errors = []
        if not d.get("id"):
            errors.append("id is required")
        if not d.get("display_name"):
            errors.append("display_name is required")
        sp = d.get("sprites", {})
        if sp.get("atlas_width", 0) <= 0 or sp.get("atlas_height", 0) <= 0:
            errors.append("atlas dimensions invalid")
        if sp.get("frame_width", 0) <= 0 or sp.get("frame_height", 0) <= 0:
            errors.append("frame dimensions invalid")
        if sp.get("columns", 0) <= 0:
            errors.append("columns must be > 0")
        # validate frame indices
        aw = sp.get("atlas_width", 0)
        ah = sp.get("atlas_height", 0)
        fw = sp.get("frame_width", 1)
        fh = sp.get("frame_height", 1)
        cols = sp.get("columns", 1)
        rows = ah // fh if fh else 0
        maxidx = cols * rows - 1
        for idx in sp.get("body", []):
            if idx < 0 or idx > maxidx:
                errors.append(f"body frame {idx} out of range (0..{maxidx})")
        for emo, frames in sp.get("emotions", {}).items():
            for idx in frames:
                if idx < 0 or idx > maxidx:
                    errors.append(f"emotion {emo} frame {idx} out of range")
        if errors:
            messagebox.showerror("Validation errors", "\n".join(errors))
        else:
            messagebox.showinfo("Validation", "OK - character definition is valid.")

    def export_pack(self):
        d = self._collect_data()
        if not d.get("id"):
            messagebox.showerror("Export", "id is required")
            return
        pack_name = d["id"].split(".")[0] if "." in d["id"] else "mymod"
        # sanitize
        pack_name = "".join(ch for ch in pack_name if ch.isalnum() or ch in "-_").lower() or "mymod"
        char_slug = d["id"].split(".")[-1] if "." in d["id"] else d["id"]
        char_slug = "".join(ch for ch in char_slug if ch.isalnum() or ch in "-_").lower() or "character"

        out_root = filedialog.askdirectory(title="Choose output root (Content/Mods or a mod folder)")
        if not out_root:
            return
        pack_root = os.path.join(out_root, pack_name)
        char_dir = os.path.join(pack_root, "Characters", char_slug)
        os.makedirs(char_dir, exist_ok=True)

        # write character json
        char_path = os.path.join(char_dir, char_slug + ".json")
        with open(char_path, "w", encoding="utf-8") as f:
            json.dump(d, f, indent=2)
            f.write("\n")

        # copy atlas
        if self.atlas_path and os.path.exists(self.atlas_path):
            shutil.copy2(self.atlas_path, os.path.join(char_dir, os.path.basename(self.atlas_path)))
            d["sprites"]["atlas_file"] = os.path.basename(self.atlas_path)
            # rewrite with atlas_file
            with open(char_path, "w", encoding="utf-8") as f:
                json.dump(d, f, indent=2)
                f.write("\n")

        # manifest
        manifest = {
            "schema": 1,
            "id": pack_name,
            "name": pack_name.upper(),
            "version": "0.1.0",
            "game_version": "0.1.0",
            "dependencies": [],
            "characters": [f"Characters/{char_slug}/{char_slug}.json"],
            "karts": [],
            "tracks": [],
            "items": [],
        }
        with open(os.path.join(pack_root, "manifest.json"), "w", encoding="utf-8") as f:
            json.dump(manifest, f, indent=2)
            f.write("\n")

        # install instructions
        with open(os.path.join(pack_root, "README.txt"), "w", encoding="utf-8") as f:
            f.write("ObjectKart character mod pack: " + pack_name + "\n")
            f.write("Copy this folder to Content/Mods/ in your ObjectKart installation.\n")

        messagebox.showinfo("Exported", f"Mod pack written to:\n{pack_root}")


if __name__ == "__main__":
    app = CharEditor()
    app.mainloop()
