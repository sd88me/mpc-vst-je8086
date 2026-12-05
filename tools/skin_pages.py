#!/usr/bin/env python3
"""The JE-8086 2.0 skin pages. Each page's coordinates are defined once, here: a Page draws its static art (chassis, black section
panels, print, knob scales, fader slots, the LCD) into a background PNG and records the live widgets (knobs and faders,
value labels, LED keys, LCD fields, list tiles) for TUI.json at exactly the same positions. Structure from JV-880 2.0's skin_pages.py.

Tabs: MAIN, BANKS, OSC, FILTER / AMP, ENVELOPES, EFFECTS, PERFORM, CONTROL (3 sub-tabs), VELOCITY (3 sub-tabs).
MAIN has one combined LCD (bank and patch, key mode, panel, voices, tempo, arpeggio, status) instead of several small displays;
the other tabs share a slim LCD with the bank and patch. Sections follow the JP-8080 panel; each Q-Link group of up to four
controls has its own black section (the MPC's bounds overlay frames it). Content area: 1280 x 628 (110 px down the screen).
"""
import os, re
from PIL import Image, ImageChops, ImageDraw

import make_je_skin as art
import make_tui as tui

_made = set()
KD = 84                    # knob diameter
LCD_TXT = "ff46ff6e"       # live LCD text
WHITE = "ffececec"


def asset(name, make):
    if name not in _made:
        make().save(os.path.join(tui.OUT, name))
        _made.add(name)
    return name


_SRC = None


def spec(key):
    """(min, max, options) of a parameter, from the generated table."""
    global _SRC
    if _SRC is None:
        _SRC = open(os.path.join(tui.ROOT, "src", "params_gen.h")).read()
    m = re.search(r'\{"%s", "[^"]*", (-?[\d.]+)f, (-?[\d.]+)f, (-?[\d.]+)f, (\d+), (ch_\d+|nullptr)' % re.escape(key), _SRC)
    if not m:
        raise SystemExit("skin: no parameter %s" % key)
    lo, hi = float(m.group(1)), float(m.group(2))
    opts = None
    if m.group(5) != "nullptr":
        opts = re.findall(r'"([^"]*)"', re.search(r"%s\[\] = \{(.*?)\};" % m.group(5), _SRC).group(1))
    return lo, hi, opts


def slug(s):
    return re.sub(r"[^A-Za-z0-9]", "_", (s or "blank").replace("+", "p").replace("-", "m").replace("#", "n").replace("/", "_"))


class Page:
    def __init__(self, name, key_name, fn, sub=0):
        self.name, self.key_name, self.fn, self.sub = name, key_name, fn, sub
        self.bg = art.chassis()
        self.d = ImageDraw.Draw(self.bg)
        self.kids, self.groups, self.qlink_sections, self.qlink_rows, self.choices = [], [], [], [], {}
        self.sample, self.env_samples = {}, {}
        self.lcds = []
        self.overlay = []          # +FAV keyboard widgets, in page coordinates

    def inside(self, x, y):
        return any(r[0] - 2 <= x <= r[2] + 2 and r[1] - 2 <= y <= r[3] + 2 for r in self.lcds)

    def lcd(self, x0, y0, x1, y1):
        art.lcd_screen(self.bg, x0, y0, x1, y1)
        self.lcds.append((x0, y0, x1, y1))

    # ---- static art ----
    def section(self, x0, y0, x1, y1, title=None, q=False):
        art.section(self.bg, x0, y0, x1, y1, title, q)

    def legend(self, x, y, text, size=15, col=art.INK, anchor="ma"):
        art.legend(self.d, x, y, text, size, col, anchor)

    # ---- widgets ----
    def value(self, key, x, y, w, h=24, just="horizontallyCentred verticallyCentred", colour=WHITE, size=19.0, sample=None, style="Medium", case="Upper Case"):
        self.kids.append(tui.label("Value", "%d %d %d %d" % (x, y, w, h), remap=tui.P(key), just=just, colour=colour, style=style, h=size, case=case))
        if sample is not None:
            self.sample[key + "$"] = sample

    def knob(self, key, cx, cy, name, sample=0.5, red=False, D=KD, show_value=True):
        """A knob centred at (cx, cy): its name above, the printed scale round it, the value below (drag up / down, Q-Link on
        touch, the big overlay on a double tap)."""
        lo, hi, opts = spec(key)
        bip = lo < 0 < hi
        if opts:
            self.choices[key] = opts
        if name:
            self.legend(cx, cy - int(D * 0.5) - 20, name, 14)   # the face is ~0.72 D; the scale ring at 0.5 D + 3
        art.knob_scale(self.d, cx, cy, D * 0.5 + 3, bip)
        comp = "knob%d%s" % (D, "r" if red else "")
        suffix = "%d%s.png" % (D, "r" if red else "")
        if tui.PROFILE == "native":
            pointer = asset("knob_pointer_" + suffix, lambda: art.knob_pointer(D, red))
            body = asset("knob_body_" + suffix, lambda: art.knob_body(D, red))
            tui.need_control(comp, D, D, "Knob", {"version": 4, "knobType": "RotatingImage",
                             "foregroundImage": pointer, "backgroundImage": body, "imageScale": 1.0,
                             "dragOrientation": "Vertical", "handleName": "Data"})
        elif comp not in tui.CONTROLS:
            frames = tui.KNOB_FRAMES[tui.PROFILE]
            frame_suffix = "" if frames == 128 else "_%df" % frames
            stem = "knob_" + suffix[:-4] + frame_suffix
            pixels = art.knob_strip(D, red, frames)
            parts = art.split_knob_strip(pixels, frames) if tui.PROFILE in tui.CROPPED_PROFILES else None
            if parts:
                body, poses, box = parts
                static = asset(stem + "_body.png", lambda: body)
                strip = asset(stem + "_poses.png", lambda: poses)
                touch = asset(f"knob_touch_{frames}.png", lambda: Image.new("RGBA", (1, frames)))
                tui.need_strip(comp, touch, D, D, frames, (static, strip, box))
            else:
                strip = asset(stem + ".png", lambda: pixels)
                tui.need_strip(comp, strip, D, D, frames)
        self.kids.append(tui.entry(key, comp, {"version": 1, "handleName": "Data"}, "%d %d %d %d" % (cx - D // 2, cy - D // 2, D, D),
                                   remap=tui.P(key), focus="Yes"))
        if show_value:
            self.value(key, cx - 60, cy + D // 2 + 8, 120, 22, size=17.0, colour="ffb4bccc")
        self.sample[key] = sample
        self.sample[key + "$"] = str(int(round(lo + sample * (hi - lo))))

    def fader(self, key, cx, y0, y1, name, sample=0.5, red=False):
        """A long vertical fader: the printed slot from y0 to y1, its name above, the value under it."""
        lo, hi, _ = spec(key)
        bip = lo < 0 < hi
        art.fader_slot(self.bg, cx, y0, y1, bipolar=bip)
        if name:
            self.legend(cx, y0 - 30, name, 15)
        cw = 54
        ch = art.fader_cap(cw, red).height
        h = y1 - y0 + ch
        comp = "fader%dx%d%s" % (cw, h, "r" if red else "")
        if tui.PROFILE in {"native", "compact"}:
            thumb = asset("fader_thumb_%d%s.png" % (cw, "r" if red else ""), lambda: art.fader_cap(cw, red))
            tui.need_control(comp, cw, h, "Slider", {"version": 3, "sliderType": "TrackAndThumb", "direction": "Vertical",
                             "thumbImage": thumb, "thumbTrackVisible": False, "revealedImage": "", "handleName": "Data"})
        else:
            nf = min(128, 16384 // h)  # Maximum texture height in the MPC catalog.
            strip = asset("fader_%dx%d%s.png" % (cw, h, "r" if red else ""), lambda: art.film_strip(
                [art.fader_frame(cw, h, i / (nf - 1), red) for i in range(nf)]))
            tui.need_strip(comp, strip, cw, h, nf)
        self.kids.append(tui.entry(key, comp, {"version": 1, "handleName": "Data"}, "%d %d %d %d" % (cx - cw // 2, y0 - ch // 2, cw, h),
                                   remap=tui.P(key), focus="Yes"))
        self.value(key, cx - 50, y1 + ch // 2 + 4, 100, 22, size=17.0, colour="ffb4bccc")
        self.sample[key] = sample
        self.sample[key + "$"] = str(int(round(lo + sample * (hi - lo))))

    def keyimg(self, x, y, w, h, lit, caption, led=True, size=None, red=False):
        if self.inside(x + 2, y + 2):
            return asset("lcdkey_%dx%d_%s_%s.png" % (w, h, "on" if lit else "off", slug(caption)), lambda: art.lcd_key(w, h, lit, caption, size))
        return asset("key_%dx%d_%s_%s%s%s.png" % (w, h, "on" if lit else "off", slug(caption), "" if led else "_nl", "_r" if red else ""),
                     lambda: art.key(w, h, lit, caption, led=led, red=red, size=size))

    def toggle(self, key, x, y, w, h, caption, lit=False, red=False):
        on, off = self.keyimg(x, y, w, h, True, caption, red=red), self.keyimg(x, y, w, h, False, caption, red=red)
        self.kids.append(tui.button(key, key, on, off, "%d %d %d %d" % (x - 6, y - 6, w + 12, h + 12)))
        _, _, opts = spec(key)
        if opts:
            self.choices[key] = opts
        self.sample[key + "#"] = 1 if lit else 0

    def momentary(self, key, x, y, w, h, caption, size=None, red=False):
        on, off = self.keyimg(x, y, w, h, True, caption, False, size, red), self.keyimg(x, y, w, h, False, caption, False, size, red)
        self.kids.append(tui.button(key, key, on, off, "%d %d %d %d" % (x - 6, y - 6, w + 12, h + 12)))

    def segments(self, key, x, y, w, h, labels=None, cols=None, gap=6, sel=0, row_gap=8, size=None):
        """A radio group with shared key faces and a separate caption for each state."""
        opts = spec(key)[2]
        labels = labels or opts
        cols = cols or len(labels)
        rows = (len(labels) + cols - 1) // cols
        bw = (w - (cols - 1) * gap) // cols
        faces = {}
        captions = []
        for i, lb in enumerate(labels):
            r, c = divmod(i, cols)
            bx, by = x + c * (bw + gap), y + r * (h + row_gap)
            draw = art.lcd_key if self.inside(bx + 2, by + 2) else art.key
            if draw not in faces:
                faces[draw] = [draw(bw, h, lit, "", size=size) for lit in (True, False)]
            images = [draw(bw, h, lit, lb, size=size) for lit in (True, False)]
            captions.append((bx - 6, by - 6, draw, images))

        # Clear the same caption rectangle in both faces. This keeps translucent
        # pixels from the antialiased caption or key edge from being blended twice.
        assets = {}
        for draw, blanks in faces.items():
            changed = Image.new("L", blanks[0].size)
            for _, _, renderer, images in captions:
                if renderer is draw:
                    for blank, image in zip(blanks, images):
                        for band in ImageChops.difference(blank, image).split():
                            changed = ImageChops.lighter(changed, band)
            box = changed.getbbox()
            suffix = f"{draw.__name__}_{bw}x{h}"
            if box:
                suffix += "_" + "_".join(map(str, box))
                for blank in blanks:
                    blank.paste((0, 0, 0, 0), box)
            backgrounds = [asset(f"segment_{suffix}_{state}.png", lambda im=im: im)
                           for state, im in zip(("on", "off"), blanks)]
            assets[draw] = backgrounds, box

        for i, (bx, by, draw, images) in enumerate(captions):
            (on, off), box = assets[draw]
            name = f"{key} {i}"
            if box:
                left, top, right, bottom = box
                caption_on, caption_off = [asset(f"segment_caption_{self.key_name}_{key}_{i}_{state}.png",
                                                 lambda im=im: im.crop(box))
                                           for state, im in zip(("on", "off"), images)]
                self.kids.append(tui.button(name + " caption", key, caption_on, caption_off,
                                            f"{bx + left} {by + top} {right - left} {bottom - top}",
                                            button_id=i, group=len(labels), focus="No"))
            # The full-size key stays above its caption and owns the focus area.
            self.kids.append(tui.button(name, key, on, off, f"{bx} {by} {bw + 12} {h + 12}",
                                        button_id=i, group=len(labels)))
        self.choices[key] = opts or labels
        self.sample[key + "#"] = sel
        return y + rows * h + (rows - 1) * row_gap

    def lcd_field(self, key, x, y, w, h):
        self.kids.append(tui.entry(key + " field", "lcdfield%dx%d" % (w, h), {"version": 1, "handleName": "Data"},
                                   "%d %d %d %d" % (x, y, w, h), remap=tui.P(key), focus="Yes"))
        tui.need_field(w, h)

    def lcd_param(self, key, x, y, w, h, caption, sample, size=24.0):
        """A field of the LCD: a small green caption over the live value (an option's name or the number); drag, the data wheel
        or a Q-Link sets it."""
        art.lcd_caption(self.d, x + 8, y + 4, caption)
        self.value(key, x + 6, y + 20, w - 12, h - 24, just="left verticallyCentred", colour=LCD_TXT, size=size, sample=sample, style="Bold")
        self.lcd_field(key, x, y, w, h)
        _, _, opts = spec(key)
        if opts:
            self.choices[key] = opts

    def hit(self, key, x, y, w, h):
        """An invisible momentary touch zone (on printed LCD arrows)."""
        off = asset("hit_off_%dx%d.png" % (w, h), lambda: Image.new("RGBA", (w, h), (0, 0, 0, 0)))
        on = asset("hit_on_%dx%d.png" % (w, h), lambda: Image.new("RGBA", (w, h), (70, 255, 110, 60)))
        self.kids.append(tui.button(key, key, on, off, "%d %d %d %d" % (x, y, w, h), focus="No"))

    def qlink_group(self, rect, keys):
        self.qlink_sections.append(rect)
        self.qlink_rows.append(keys)

    def qlink_bounds(self):
        """Frame each panel's controls evenly, leaving room for printed captions."""
        boxes = [tuple(map(int, kid["bounds"]["bounds"].split())) for kid in self.kids]
        frames = []
        for x0, y0, x1, y1 in self.qlink_sections:
            controls = [(x, y, w, h) for x, y, w, h in boxes
                        if x0 <= x + w / 2 < x1 and y0 <= y + h / 2 < y1]
            left = min(x for x, y, w, h in controls)
            top = min(y for x, y, w, h in controls)
            right = max(x + w for x, y, w, h in controls)
            bottom = max(y + h for x, y, w, h in controls)
            # Keep each axis symmetric when there is less room at an edge.
            dx = min(10, left, 1280 - right)
            dy = min(24, top, 628 - bottom, max(10, top - y0), max(10, y1 - bottom))
            frames.append("%d %d %d %d" % (left - dx, top - dy, right - left + 2 * dx, bottom - top + 2 * dy))
        return frames

    @property
    def bgname(self):
        return "bg_%s.png" % re.sub(r"[^a-z0-9]+", "_", self.name.lower()).strip("_")

    def background_entries(self, base, bands):
        def image_entry(name, filename, box):
            x0, y0, x1, y1 = box
            data = {"version": 2, "imageType": "Regular", "colour": "0", "image": filename}
            return tui.entry(name, "Image", data, "%d %d %d %d" % (x0, y0, x1 - x0, y1 - y0))

        if bands:
            entries = [image_entry(f"bg {box[1]}", filename, box) for filename, box in bands]
        else:
            image = asset(base.bgname, lambda: base.bg)
            entries = [image_entry("bg", image, (0, 0, *base.bg.size))]
        if base is self:
            return entries
        box = ImageChops.difference(base.bg, self.bg).getbbox()
        if box:
            image = asset(self.bgname[:-4] + "_patch.png", lambda: self.bg.crop(box))
            entries.append(image_entry("bg patch", image, box))
        return entries

    def tab(self, background):
        kids = background + self.kids
        self.groups = self.qlink_bounds()
        return {"version": 1, "tabName": self.key_name, "fnKeyIndex": self.fn, "fnKeySubIndex": self.sub,
                "componentDefinition": tui.component(kids, background=tui.bg("ff1a2030")), "qlinkBoundsData": self.groups}


def shared_backgrounds(pages):
    """Share identical 32-row bands without resampling or changing any page pixels."""
    width, height = pages[0].bg.size
    runs = {}
    for top in range(0, height, 32):
        bottom = min(top + 32, height)
        occupants = {}
        for page in pages:
            pixels = page.bg.crop((0, top, width, bottom)).tobytes()
            occupants.setdefault(pixels, []).append(page)
        for group in occupants.values():
            bands = runs.setdefault(tuple(group), [])
            if bands and bands[-1][1] == top:
                bands[-1] = (bands[-1][0], bottom)
            else:
                bands.append((top, bottom))

    result = {page: [] for page in pages}
    for group, bands in runs.items():
        source = group[0]
        for top, bottom in bands:
            box = (0, top, width, bottom)
            filename = asset(f"{source.bgname[:-4]}_{top}_{bottom}.png", lambda: source.bg.crop(box))
            for page in group:
                result[page].append((filename, box))
    return {page: sorted(bands, key=lambda band: band[1][1]) for page, bands in result.items()}


# ---- shared parts ------------------------------------------------------------------------------------------------------
def fav_keys(p, x, y):
    """+FAV / -FAV (favourites in the MPC's PRESET menu) and the count, on every page."""
    p.value("fav_text", x - 6, y - 26, 220, 20, colour="ffff6a14", size=14.0, style="SemiBold", sample="FAVOURITES 3 / 64")
    p.momentary("fav_save", x, y, 96, 44, "+ FAV", size=16)
    p.momentary("fav_delete", x + 112, y, 96, 44, "- FAV", size=16)
    keyboard(p)


KB_ROWS = [("1234567890", ["kb_bksp"]), ("QWERTYUIOP", []), ("ASDFGHJKL-", []), ("ZXCVBNM", ["kb_space"])]


def keyboard(p):
    """Draw the +FAV naming panel, its live LCD and the keyboard buttons."""
    def make_panel():
        img = art.chassis().convert("RGBA")
        art.section(img, 16, 8, 1264, 620)
        d = ImageDraw.Draw(img)
        art.legend(d, 40, 34, "FAVOURITE NAME", 20, art.ORANGE, anchor="lm")
        art.lcd_screen(img, 300, 14, 1240, 82)
        return img.convert("RGB")
    p.overlay.append(tui.entry("kb panel", "Image", {"version": 2, "imageType": "Regular", "colour": "0",
                                                     "image": asset("kb_panel.png", make_panel)}, "0 0 1280 628"))
    lab = tui.label("Value", "320 22 900 52", remap=tui.P("fav_name"), just="left verticallyCentred", colour=LCD_TXT, style="Bold",
                    h=40.0, case="Original")
    p.overlay.append(lab)
    p.sample["fav_name$"] = "Trancer Lead_"
    kw, kh, gap, x0, y0 = 98, 84, 8, 64, 104

    def kbkey(k, cap, x, y, w, red=False):
        # slug("-") and slug("M") would refer to the same file on Windows.
        caption_file = "dash" if cap == "-" else slug(cap)
        on = asset("kb_%dx%d_on_%s%s.png" % (w, kh, caption_file, "_r" if red else ""), lambda: art.key(w, kh, True, cap, led=False, red=red, size=26 if len(cap) == 1 else 19))
        off = asset("kb_%dx%d_off_%s%s.png" % (w, kh, caption_file, "_r" if red else ""), lambda: art.key(w, kh, False, cap, led=False, red=red, size=26 if len(cap) == 1 else 19))
        p.overlay.append(tui.button(k, k, on, off, "%d %d %d %d" % (x - 6, y - 6, w + 12, kh + 12), focus="No"))
    for r, (chars, extra) in enumerate(KB_ROWS):
        y = y0 + r * (kh + gap)
        x = x0 + r * 30
        for c in chars:
            kbkey("kb_" + ("dash" if c == "-" else c.lower()), c, x, y, kw)
            x += kw + gap
        for k in extra:
            kbkey(k, {"kb_bksp": "DELETE", "kb_space": "SPACE"}[k], x, y, 1216 - x)
    y = y0 + 4 * (kh + gap)
    kbkey("kb_shift", "SHIFT", x0, y, 220)
    kbkey("kb_cancel", "CANCEL", 640 - 130, y, 260)
    kbkey("kb_save", "SAVE", 1216 - 260, y, 260, red=True)


def bank_patch_row(p, x0, x1, y0, y1, big=34.0, split=0.36):
    """The LCD's first line: < BANK > | < PATCH NAME >, the arrows are touch zones, each name also takes the data wheel."""
    d = p.d
    sx = int(x0 + (x1 - x0) * split)
    cy = (y0 + y1) // 2
    for ax, dr in ((x0 + 22, -1), (sx - 22, 1), (sx + 22, -1), (x1 - 22, 1)):
        art.lcd_arrow(d, ax, cy, dr)
    art.lcd_vrule(d, sx, y0 + 6, y1 - 6)
    p.value("bank_name", x0 + 44, y0, sx - x0 - 88, y1 - y0, just="left verticallyCentred", colour=LCD_TXT, size=big * 0.78, style="Bold",
            case="Original", sample="PATCH A")
    p.value("preset_name", sx + 44, y0, x1 - sx - 88, y1 - y0, just="left verticallyCentred", colour=LCD_TXT, size=big, style="Bold",
            case="Original", sample="001 Spit'n Slide Bs")
    p.lcd_field("bank_index", x0 + 44, y0, sx - x0 - 88, y1 - y0)
    p.lcd_field("preset", sx + 44, y0, x1 - sx - 88, y1 - y0)
    for key, x in (("bank_prev", x0), ("bank_next", sx - 44), ("preset_prev", sx), ("preset_next", x1 - 44)):
        p.hit(key, x, y0, 44, y1 - y0)


def header(p):
    """BANKS (the browser): the wordmark, the slim LCD with bank and patch, +FAV / -FAV. The edit pages have no header: more room for controls."""
    w = art.wordmark(54)
    p.bg.paste(w, (14, 14), w)
    p.lcd(262, 16, 1010, 70)
    bank_patch_row(p, 262, 1010, 16, 70, big=30.0)
    fav_keys(p, 1048, 28)


def Y(v):
    """The pages without the patch display: the old y (content from 92 under the header) stretched over 8 .. 620."""
    return int(round(8 + (v - 92) * 612 / 528))


def env_graph(p, kind, keys, x0, y0, x1, y1):
    """A live ADSR graph in a green LCD window (JV-880 2.0's widget): drag the handles; the line follows the four params."""
    p.lcd(x0, y0, x1, y1)
    name = kind + " env"
    p.kids.append(tui.entry(name, "Envelope", tui.envelope([("attackHandle", tui.P(keys[0])), ("decayHandle", tui.P(keys[1])),
                                                            ("sustainHandle", tui.P(keys[2])), ("releaseHandle", tui.P(keys[3]))],
                                                           name, line=LCD_TXT, accent="ff1a5a24"),
                            "%d %d %d %d" % (x0 + 12, y0 + 14, x1 - x0 - 24, y1 - y0 - 28), focus="Yes"))
    p.env_samples[name] = [(0, 0), (.15, 1), (.4, .55), (.72, .55), (.95, 0)]


def knob_row(p, x0, x1, cy, ctl, red=(), D=KD):
    """Knobs evenly over [x0, x1] at height cy. ctl: [(key, name, sample)]."""
    n = len(ctl)
    step = (x1 - x0) / n
    for i, (k, nm, s) in enumerate(ctl):
        p.knob(k, int(x0 + step * (i + 0.5)), cy, nm, s, red=k in red, D=D)


def knob_block(p, x0, y0, x1, y1, title, ctl, extra_q=(), red=(), D=KD, cy=None):
    """A section of up to four knobs in a row = one Q-Link group."""
    p.section(x0, y0, x1, y1, title, q=True)
    knob_row(p, x0 + 6, x1 - 6, cy or y0 + 104, ctl, red, D=D)
    p.qlink_group((x0, y0, x1, y1), [c[0] for c in ctl] + list(extra_q))


# ---------------------------------------------------------------------------------------------------------------------------
def main_page():
    """MAIN: the wordmark with PANIC and GAIN under it; one LCD (bank | patch, status); +FAV / -FAV, RELOAD, INIT. Below: the
    play-mode keys (KEY MODE, PANEL, ARPEGGIATOR, SOLO, VELOCITY) on the left, the FILTER and EFFECTS knobs in the middle, the amp envelope
    as long faders on the right. Each block is a Q-Link group."""
    p = Page("MAIN", "MAIN", 0)
    w = art.wordmark(62)
    p.bg.paste(w, (14, 16), w)
    p.momentary("all_notes_off", 20, 94, 110, 44, "PANIC", size=15, red=True)
    p.legend(150, 98, "GAIN %", 13, art.INK_DIM, anchor="la")
    p.value("gain", 150, 114, 110, 26, just="left verticallyCentred", colour="ffb4bccc", size=20.0, sample="100")
    # the LCD: bank and patch, status
    X0, Y0, X1, Y1 = 290, 16, 1010, 142
    p.lcd(X0, Y0, X1, Y1)
    bank_patch_row(p, X0, X1, Y0, Y0 + 72, big=36.0)
    art.lcd_rule(p.d, X0 + 8, X1 - 8, Y0 + 78)
    p.value("loading_status", X0 + 14, Y0 + 82, 330, 40, just="left verticallyCentred", colour=LCD_TXT, size=18.0, style="Medium",
            case="Original", sample="Ready - ROM loaded")
    p.value("engine_stats", X0 + 360, Y0 + 82, X1 - X0 - 374, 40, just="right verticallyCentred", colour=LCD_TXT, size=18.0,
            style="Medium", case="Original", sample="DROPOUTS 0   CPU 50%")
    fav_keys(p, 1048, 36)
    p.momentary("init_sound", 1048, 98, 64, 44, "INIT", size=14)
    p.momentary("init_patch", 1120, 98, 64, 44, "RELOAD", size=14)
    p.momentary("random_patch", 1192, 98, 64, 44, "RANDOM", size=13, red=True)
    # left: play-mode keys (the panel's KEY MODE / PANEL SELECT / ARPEGGIATOR)
    RX, RW, TOP = 20, 256, 158
    p.section(16, TOP, 284, 620)
    p.legend(RX + RW // 2, TOP + 14, "KEY MODE", 14, art.ORANGE)
    yb = p.segments("key_mode", RX + 8, TOP + 42, RW - 16, 46, gap=8, size=13)
    p.legend(RX + RW // 2, yb + 18, "PANEL", 14, art.ORANGE)
    yb = p.segments("edit_part", RX + 8, yb + 44, RW - 16, 46, gap=8, size=13, sel=2)
    half = (RW - 24) // 2
    p.legend(RX + RW // 2, yb + 18, "ARPEGGIATOR", 14, art.ORANGE)
    p.toggle("arp_switch", RX + 8, yb + 44, half, 46, "ON")
    p.toggle("arp_hold", RX + 16 + half, yb + 44, half, 46, "HOLD")
    p.legend(RX + RW // 2, yb + 108, "SOLO", 14, art.ORANGE)
    p.toggle("mono", RX + 8, yb + 134, half, 46, "MONO")
    p.toggle("legato", RX + 16 + half, yb + 134, half, 46, "LEGATO")
    p.legend(RX + RW // 2, yb + 198, "VELOCITY", 14, art.ORANGE)
    p.toggle("velocity_switch", RX + 8, yb + 224, RW - 16, 46, "VELOCITY")
    # middle: filter and effects knobs
    knob_block(p, 296, TOP, 900, 386, "FILTER", [("cutoff", "CUTOFF", .6), ("resonance", "RESONANCE", .2),
                                                 ("filter_env_depth", "ENV DEPTH", .7), ("key_follow", "KEY FOLLOW", .5)], red=("cutoff",),
               D=104, cy=TOP + 124)
    knob_block(p, 296, 392, 900, 620, "EFFECTS", [("chorus_level", "CHORUS", .3), ("delay_time", "DELAY TIME", .5),
                                                  ("delay_feedback", "FEEDBACK", .3), ("delay_level", "DELAY LEVEL", .3)], D=104, cy=392 + 124)
    # right: the amp envelope, long faders
    p.section(912, TOP, 1264, 620, "AMP ENVELOPE", q=True)
    for i, (k, nm, sm) in enumerate([("amp_attack", "A", .05), ("amp_decay", "D", .5), ("amp_sustain", "S", .8), ("amp_release", "R", .3)]):
        p.fader(k, 960 + i * 85, 242, 552, nm, sm)
    p.qlink_group((912, TOP, 1264, 620), ["amp_attack", "amp_decay", "amp_sustain", "amp_release"])
    return p


def banks_page():
    """BANKS: the 8 banks and the browsed bank's 32 entries (paged) as LCD lists."""
    p = Page("BANKS", "BANKS", 1)
    header(p)
    p.lcd(20, 104, 300, 560)
    p.lcd(324, 104, 1260, 560)
    art.lcd_caption(p.d, 56, 108, "BANK")   # clear of the Q-Link badge in the corner
    names = ["PATCH A", "PATCH B", "PERFORMANCES", "MY BANK"]
    for i in range(8):
        y = 128 + i * 52
        k = "bank_slot_%d" % (i + 1)
        p.value(k, 44, y, 240, 46, just="left verticallyCentred", colour=LCD_TXT, size=20.0, style="Medium", case="Original",
                sample=names[i] if i < len(names) else "")
        p.kids.append(tui.button(k, k, asset("lcdtile_270x46_on.png", lambda: art.lcd_tile(270, 46, True)),
                                 asset("lcdtile_270x46_off.png", lambda: art.lcd_tile(270, 46, False)), "25 %d 270 46" % y))
        p.sample[k + "#"] = 1 if i == 0 else 0
    art.lcd_caption(p.d, 334, 108, "PATCH")
    pn = ["Spit'n Slide Bs", "Velo Decay Bass", "Trance Saw", "Hoover", "Super Strings", "Juno Pad", "Acid Line", "Sync Lead"]
    for i in range(32):
        c, r = divmod(i, 8)
        x, y = 330 + c * 232, 128 + r * 52
        k = "patch_slot_%d" % (i + 1)
        p.value(k, x + 18, y, 206, 46, just="left verticallyCentred", colour=LCD_TXT, size=17.0, style="Medium", case="Original",
                sample="%03d %s" % (i + 1, pn[i % len(pn)]))
        p.kids.append(tui.button(k, k, asset("lcdtile_226x46_on.png", lambda: art.lcd_tile(226, 46, True)),
                                 asset("lcdtile_226x46_off.png", lambda: art.lcd_tile(226, 46, False)), "%d %d 226 46" % (x, y)))
        p.sample[k + "#"] = 1 if i == 0 else 0
    y = 576
    p.momentary("bank_page_prev", 24, y, 110, 40, "< BANKS", size=14)
    p.value("bank_page_text", 140, y, 40, 40, colour=WHITE, size=15.0, sample="1 / 1")
    p.momentary("bank_page_next", 186, y, 110, 40, "BANKS >", size=14)
    p.momentary("patch_page_prev", 330, y, 130, 40, "< PAGE", size=14)
    p.value("patch_page_text", 470, y, 300, 40, colour=WHITE, size=17.0, sample="PAGE 1 / 4")
    p.momentary("patch_page_next", 780, y, 130, 40, "PAGE >", size=14)
    p.d.text((1092, 561), "PAD FAVOURITES", font=art.font(13), fill=(236, 236, 236), anchor="mt")
    p.segments("pad_fav_bank", 925, 581, 334, 32, labels=["OFF", "1-16", "17-32", "33-48", "49-64"], size=14)
    p.qlink_group((16, 0, 1268, 628), ["bank_index", "preset", "patch_page_prev", "patch_page_next"])
    return p


def osc_page():
    """OSC: LFO 1, OSC 1, OSC 2 and OSC COMMON, as on the panel's top-left (waveform keys with LEDs, knobs)."""
    p = Page("OSC", "OSC", 2)
    # LFO 1
    p.section(16, Y(92), 300, Y(356), "LFO 1", q=True)
    p.segments("lfo1_waveform", 30, Y(132), 256, 34, labels=["TRI", "SAW", "SQR", "S/H"], gap=6, size=13)
    knob_row(p, 22, 294, Y(262), [("lfo1_rate", "RATE", .6), ("lfo1_fade", "FADE", 0)], D=96)
    p.qlink_group((16, Y(92), 300, Y(356)), ["lfo1_rate", "lfo1_fade", "lfo1_waveform"])
    # OSC 1
    p.section(312, Y(92), 760, Y(356), "OSC 1", q=True)
    p.segments("osc1_waveform", 328, Y(128), 190, 26, labels=["SUPER SAW", "TRIANGLE MOD", "NOISE", "FEEDBACK OSC", "SQUARE", "SAW", "TRIANGLE"],
               cols=1, gap=0, row_gap=6, size=12)
    knob_row(p, 520, 756, Y(252), [("osc1_ctrl1", "CTRL 1", .4), ("osc1_ctrl2", "CTRL 2", .5)], D=96)
    p.qlink_group((312, Y(92), 760, Y(356)), ["osc1_ctrl1", "osc1_ctrl2", "osc1_waveform"])
    # OSC 2
    p.section(772, Y(92), 1264, Y(356), "OSC 2", q=True)
    p.segments("osc2_waveform", 788, Y(128), 120, 26, labels=["SQUARE", "SAW", "TRIANGLE", "NOISE"], cols=1, gap=0, row_gap=6, size=12)
    p.toggle("osc2_sync", 788, Y(270), 120, 34, "SYNC")
    knob_row(p, 912, 1260, Y(192), [("osc2_range", "RANGE", .5), ("osc2_fine", "FINE / WIDE", .5)], D=74)
    knob_row(p, 912, 1260, Y(310), [("osc2_ctrl1", "CTRL 1", .4), ("osc2_ctrl2", "CTRL 2", .5)], D=74)
    p.qlink_group((772, Y(92), 1264, Y(368)), ["osc2_range", "osc2_fine", "osc2_ctrl1", "osc2_ctrl2"])
    # OSC COMMON
    p.section(16, Y(368), 1264, Y(620), "OSC COMMON", q=True)
    knob_row(p, 22, 820, Y(500), [("osc_balance", "OSC BALANCE", .5), ("cross_mod_depth", "X-MOD DEPTH", 0),
                               ("osc_lfo1_depth", "LFO1 DEPTH", .5), ("osc_shift", "OSC SHIFT", .5)], D=96)
    p.legend(1030, Y(430), "RING", 14, art.ORANGE)
    p.toggle("ring_mod", 960, Y(454), 140, 40, "RING MOD")
    p.legend(1030, Y(518), "LFO 1 & ENV DEST", 14, art.ORANGE)
    p.segments("lfo1_env_dest", 840, Y(544), 400, 40, labels=["OSC 1+2", "OSC 2", "X-MOD"], gap=8, size=13)
    p.qlink_group((16, Y(368), 1264, Y(620)), ["osc_balance", "cross_mod_depth", "osc_lfo1_depth", "osc_shift"])
    return p


def filter_page():
    """FILTER / AMP: the filter (type, slope keys, cutoff, resonance, key follow, LFO 1 depth), the amp (level, LFO mode),
    MODULATION (LFO 2) and the tone control."""
    p = Page("FILTER / AMP", "FILTER", 3)
    p.section(16, Y(92), 760, Y(356), "FILTER", q=True)
    knob_row(p, 22, 590, Y(178), [("cutoff", "CUTOFF FREQ", .6), ("resonance", "RESONANCE", .2), ("key_follow", "KEY FOLLOW", .5)], red=("cutoff",), D=74)
    knob_row(p, 22, 590, Y(296), [("filter_lfo1_depth", "LFO1 DEPTH", .5), ("filter_lfo2_depth", "LFO2 DEPTH", .5), ("filter_env_depth", "ENV DEPTH", .7)], D=74)
    p.segments("filter_type", 610, Y(132), 136, 34, labels=["HPF", "BPF", "LPF"], cols=1, row_gap=8, sel=2, size=13)
    p.segments("cutoff_slope", 610, Y(272), 136, 34, labels=["-12 dB", "-24 dB"], cols=1, row_gap=8, sel=1, size=13)
    p.qlink_group((16, Y(92), 760, Y(356)), ["cutoff", "resonance", "key_follow", "filter_env_depth"])
    p.section(772, Y(92), 1264, Y(356), "AMP", q=True)
    knob_row(p, 778, 1100, Y(178), [("amp_level", "LEVEL", .8), ("amp_lfo1_depth", "LFO1 / PAN", .5)], D=74)
    knob_row(p, 778, 1100, Y(296), [("amp_lfo2_depth", "LFO2 DEPTH", .5), ("gain", "GAIN %", .23)], D=74)
    p.legend(1180, Y(124), "LFO 1 MODE", 13, art.ORANGE)
    p.segments("amp_lfo1_mode", 1116, Y(148), 132, 34, labels=["OFF", "AUTO", "MANUAL"], cols=1, row_gap=8, size=13)
    p.qlink_group((772, Y(92), 1264, Y(356)), ["amp_level", "amp_lfo1_depth", "amp_lfo2_depth", "gain"])
    p.section(16, Y(368), 760, Y(620), "MODULATION (LFO 2)", q=True)
    knob_row(p, 22, 560, Y(510), [("lfo2_rate", "RATE", .5), ("pitch_lfo2_depth", "PITCH DEPTH", .5), ("filter_lfo2_depth", "FILTER DEPTH", .5)], D=96)
    p.legend(660, Y(430), "DEPTH SELECT", 13, art.ORANGE)
    p.segments("lfo2_depth_select", 580, Y(454), 160, 34, labels=["PITCH", "FILTER", "AMP"], cols=1, row_gap=8, size=13)
    p.qlink_group((16, Y(368), 760, Y(620)), ["lfo2_rate", "pitch_lfo2_depth", "filter_lfo2_depth", "lfo2_depth_select"])
    p.section(772, Y(368), 1264, Y(620), "TONE CONTROL", q=True)
    knob_row(p, 778, 1258, Y(510), [("tone_bass", "BASS", .5), ("tone_treble", "TREBLE", .5)], D=96)
    p.qlink_group((772, Y(368), 1264, Y(620)), ["tone_bass", "tone_treble"])
    return p


def env_page():
    """ENVELOPES: a live graph over each ADSR (drag its handles, as on JV-880 2.0), short faders under it as on the panel's bottom
    row; the pitch envelope (depth, A, D) as a big DEPTH knob over two faders."""
    p = Page("ENVELOPES", "ENV", 4)
    GY0, GY1 = 52, 272                      # graph windows
    FY0, FY1 = 372, 548                     # faders
    # PITCH ENV
    p.section(16, 8, 300, 620, "PITCH ENV", q=True)
    p.knob("pitch_env_depth", 158, 170, "DEPTH", .5, red=True, D=110)
    art.bracket(p.d, 60, 256, 300, "ENVELOPE")
    for i, (k, nm, sm) in enumerate([("pitch_env_attack", "A", .1), ("pitch_env_decay", "D", .3)]):
        p.fader(k, 100 + i * 116, FY0, FY1, nm, sm)
    p.qlink_group((16, 8, 300, 620), ["pitch_env_depth", "pitch_env_attack", "pitch_env_decay"])
    blocks = [(312, 788, "FILTER ENV", "filter", [("filter_attack", "A", .05), ("filter_decay", "D", .45), ("filter_sustain", "S", .4),
                                                  ("filter_release", "R", .3)]),
              (800, 1264, "AMP ENV", "amp", [("amp_attack", "A", .05), ("amp_decay", "D", .5), ("amp_sustain", "S", .8), ("amp_release", "R", .3)])]
    for x0, x1, title, kind, ctl in blocks:
        p.section(x0, 8, x1, 620, title, q=True)
        gx1 = x1 - 20
        if kind == "filter":            # DEPTH beside the graph
            gx1 = x1 - 130
            p.knob("filter_env_depth", x1 - 66, 170, "DEPTH", .7, red=True, D=84)
        keys = [c[0] for c in ctl]
        env_graph(p, kind, keys, x0 + 20, GY0, gx1, GY1)
        n = len(ctl)
        step = (x1 - x0 - 20) / n
        xs = [int(x0 + 10 + step * (i + 0.5)) for i in range(n)]
        art.bracket(p.d, xs[0] - 30, xs[-1] + 30, 300, "ENVELOPE")
        for i, (k, nm, sm) in enumerate(ctl):
            p.fader(k, xs[i], FY0, FY1, nm, sm)
        p.qlink_group((x0, 8, x1, 620), keys)
    return p


def fx_page():
    """EFFECTS: chorus (type list on the LCD), delay, portamento, bend, solo / legato and morphing."""
    p = Page("EFFECTS", "EFFECTS", 5)
    p.section(16, Y(92), 630, Y(356), "CHORUS", q=True)
    p.lcd(36, Y(136), 400, Y(320))
    p.lcd_param("chorus_type", 36, Y(140), 364, 80, "TYPE", "SUPER CHORUS SLW", size=22.0)
    art.lcd_rule(p.d, 44, 392, Y(228))
    p.lcd_param("up_chorus_sync", 36, Y(234), 364, 80, "TEMPO SYNC (UPPER)", "OFF", size=22.0)
    knob_row(p, 400, 624, Y(250), [("chorus_level", "LEVEL", .3)], D=96)
    p.qlink_group((16, Y(92), 630, Y(356)), ["chorus_type", "chorus_level", "up_chorus_sync"])
    p.section(642, Y(92), 1264, Y(356), "DELAY", q=True)
    p.lcd(662, Y(136), 900, Y(320))
    p.lcd_param("delay_type", 662, Y(140), 238, 80, "TYPE", "PANNING L->R", size=20.0)
    art.lcd_rule(p.d, 670, 892, Y(228))
    p.lcd_param("up_delay_sync", 662, Y(234), 238, 80, "TEMPO SYNC (UPPER)", "OFF", size=20.0)
    knob_row(p, 904, 1258, Y(250), [("delay_time", "TIME", .5), ("delay_feedback", "FEEDBACK", .3), ("delay_level", "LEVEL", .3)], D=84)
    p.qlink_group((642, Y(92), 1264, Y(356)), ["delay_time", "delay_feedback", "delay_level", "delay_type"])
    p.section(16, Y(368), 630, Y(620), "PORTAMENTO / BEND", q=True)
    p.toggle("portamento", 40, Y(450), 120, 44, "PORTA")
    knob_row(p, 170, 624, Y(500), [("portamento_time", "PORTA TIME", .3), ("bend_up", "BEND UP", .1), ("bend_down", "BEND DOWN", .9)], D=96)
    p.qlink_group((16, Y(368), 630, Y(620)), ["portamento_time", "bend_up", "bend_down", "portamento"])
    p.section(642, Y(368), 1264, Y(620), "CONTROL")
    art.bracket(p.d, 672, 930, Y(430), "SOLO SW")
    p.toggle("mono", 672, Y(450), 120, 44, "MONO")
    p.toggle("legato", 810, Y(450), 120, 44, "LEGATO")
    art.bracket(p.d, 960, 1234, Y(430), "MORPHING")
    p.toggle("morph_bend", 960, Y(450), 130, 44, "BEND MORPH")
    p.toggle("velocity_switch", 1104, Y(450), 130, 44, "VELOCITY")
    art.bracket(p.d, 672, 1234, Y(530), "ACTIVE")
    p.toggle("active_velocity", 672, Y(550), 170, 44, "VELOCITY")
    p.toggle("active_control", 868, Y(550), 170, 44, "CONTROL")
    p.toggle("active_bender", 1064, Y(550), 170, 44, "BENDER")
    return p


def perform_page():
    """PERFORM: key mode, split, part detune, voices, output; the arpeggiator; the upper and lower parts; individual trigger."""
    p = Page("PERFORM", "PERFORM", 6)
    p.section(16, Y(92), 630, Y(356), "KEY MODE", q=True)
    p.segments("key_mode", 36, Y(130), 576, 36, gap=10, size=14)
    p.segments("edit_part", 36, Y(178), 576, 36, labels=["UPPER", "LOWER", "UPPER & LOWER"], gap=10, size=14)
    knob_row(p, 22, 624, Y(284), [("split_point", "SPLIT POINT", .45), ("part_detune", "PART DETUNE", .5)], D=88)
    p.qlink_group((16, Y(92), 630, Y(356)), ["split_point", "part_detune", "key_mode", "edit_part"])
    p.section(642, Y(92), 1264, Y(356), "VOICES / OUTPUT", q=True)
    p.lcd(662, Y(136), 950, Y(196))
    p.lcd_param("voice_assign", 662, Y(136), 288, 60, "VOICE ASSIGN (UPPER-LOWER)", "8-2", size=22.0)
    p.legend(1100, Y(128), "OUTPUT", 14, art.ORANGE)
    p.segments("output_assign", 972, Y(152), 270, 40, labels=["MIX", "PARALLEL"], gap=10, size=14)
    knob_row(p, 648, 1258, Y(284), [("up_transpose", "UPPER TRANSPOSE", .5), ("lo_transpose", "LOWER TRANSPOSE", .5)], D=88)
    p.qlink_group((642, Y(92), 1264, Y(356)), ["voice_assign", "up_transpose", "lo_transpose", "output_assign"])
    p.section(16, Y(368), 1264, Y(620), "ARPEGGIATOR / RPS", q=True)
    p.toggle("arp_switch", 40, Y(420), 110, 44, "ON")
    p.toggle("arp_hold", 40, Y(486), 110, 44, "HOLD")
    p.lcd(180, Y(412), 1010, Y(476))
    lf = [("arp_mode", "MODE", "UP", 160), ("arp_beat", "BEAT", "1/16", 230), ("arp_range", "RANGE", "1 OCT", 140), ("arp_dest", "DEST", "LOWER & UPPER", 300)]
    x = 180
    for k, cap, smp, w in lf:
        p.lcd_param(k, x, Y(412), w, 64, cap, smp, size=20.0)
        x += w
        if x < 1000:
            art.lcd_vrule(p.d, x, Y(418), Y(470))
    knob_row(p, 1020, 1258, Y(470), [("tempo", "TEMPO", .45)], red=("tempo",), D=96)
    p.lcd(180, Y(516), 1010, Y(580))
    tf = [("trigger_dest", "TRIGGER DEST", "FILTER ENV", 260), ("trigger_ch", "TRIGGER CH", "10", 180), ("trigger_note", "TRIGGER NOTE", "ALL", 200),
          ("up_lfo1_sync", "LFO1 SYNC", "OFF", 190)]
    x = 180
    for k, cap, smp, w in tf:
        p.lcd_param(k, x, Y(516), w, 64, cap, smp, size=20.0)
        x += w
        if x < 1000:
            art.lcd_vrule(p.d, x, Y(522), Y(574))
    p.toggle("trigger_switch", 40, Y(552), 110, 44, "TRIGGER")
    p.qlink_group((16, Y(368), 1264, Y(620)), ["arp_mode", "arp_beat", "arp_range", "tempo"])
    return p


ASSIGN = {
    "CONTROL": ("ctl_", ["lfo1_rate", "lfo1_fade", "lfo2_rate", "cross_modulation_depth", "oscillator_balance", "pitch_lfo1_depth",
                         "pitch_lfo2_depth", "pitch_envelope_depth", "pitch_envelope_attack_time", "pitch_envelope_decay_time", "osc1_control1",
                         "osc1_control2", "osc2_range", "osc2_fine_wide", "osc2_control1", "osc2_control2", "cutoff_frequency", "resonance",
                         "cutoff_freq_key_follow", "filter_lfo1_depth", "filter_lfo2_depth", "filter_env_depth", "filter_env_attack_time",
                         "filter_env_decay_time", "filter_env_sustain_level", "filter_env_release_time", "amp_level", "amp_lfo1_depth",
                         "amp_lfo2_depth", "amp_env_attack_time", "amp_env_decay_time", "amp_env_sustain_level", "amp_env_release_time",
                         "tone_control_bass", "tone_control_treble", "multi_effects_level", "delay_time", "delay_feedback", "delay_level",
                         "portamento_time"]),
    "VELOCITY": ("vel_", ["lfo1_rate", "lfo1_fade", "lfo2_rate", "cross_modulation_depth", "oscillator_balance", "pitch_lfo1_depth",
                          "pitch_lfo2_depth", "pitch_envelope_depth", "pitch_envelope_attack_time", "pitch_envelope_decay_time", "osc1_control1",
                          "osc1_control2", "osc2_range", "osc2_fine_wide", "osc2_control1", "osc2_control2", "cutoff_frequency", "resonance",
                          "cutoff_freq_key_follow", "filter_lfo1_depth", "filter_lfo2_depth", "filter_env_depth", "filter_env_attack_time",
                          "filter_env_decay_time", "filter_env_sus_level", "filter_env_release_time", "amp_level", "amp_lfo1_depth",
                          "amp_lfo2_depth", "amp_env_attack_time", "amp_env_decay_time", "amp_env_sustain_level", "amp_env_release_time",
                          "tone_control_bass", "tone_control_treble", "multi_effects_level", "delay_time", "delay_feedback", "delay_level",
                          "portamento_time"]),
}


def nice(s):
    s = s.replace("cutoff_freq_key_follow", "key follow").replace("_time", "").replace("_level", "").replace("envelope", "env")
    s = s.replace("oscillator", "osc").replace("cross_modulation", "x-mod").replace("multi_effects", "multi-fx").replace("control", "ctrl ")
    s = s.replace("_depth", " depth").replace("_", " ").replace("sus", "sustain").replace("ctrl  ", "ctrl ")
    return s.upper().replace("CUTOFF FREQUENCY", "CUTOFF").replace("SUSTAINTAIN", "SUSTAIN").strip()


def assign_pages(title, fn):
    """CONTROL / VELOCITY: the 40 assign depths as LCD knob cells, 16 to a sub-tab (four Q-Link rows of four), three sub-tabs."""
    pre, keys = ASSIGN[title]
    keys = [pre + k for k in keys]
    pages = []
    for sub in range(3):
        part = keys[sub * 16:(sub + 1) * 16]
        p = Page("%s %d" % (title, sub + 1), title, fn, sub)
        rows = [part[i:i + 4] for i in range(0, len(part), 4)]
        for r, row in enumerate(rows):
            y0 = 8 + r * 150
            p.section(16, y0, 1264, y0 + 142, None, q=True)
            for c, k in enumerate(row):
                cx = 16 + 156 + c * 312
                p.knob(k, cx - 86, y0 + 72, "", .5, D=96, show_value=False)
                art.legend(p.d, cx - 48, y0 + 50, nice(k[len(pre):]), 14, art.INK, anchor="la")
                p.value(k, cx - 48, y0 + 72, 160, 30, just="left verticallyCentred", colour="ffff6a14", size=26.0, sample="+0")
            p.qlink_group((16, y0, 1264, y0 + 142), row)
        if sub == 2:
            p.section(16, 8 + len(rows) * 150, 1264, 620, title + (" (MORPH)" if title == "CONTROL" else ""))
            msg = "CONTROL: the depth each control slider / morph sends to a parameter" if title == "CONTROL" else \
                  "VELOCITY: how much key velocity moves each parameter (VELOCITY on the EFFECTS page turns it on)"
            art.legend(p.d, 640, 8 + len(rows) * 150 + 60, msg, 15, art.INK_DIM)
        pages.append(p)
    return pages


def all_pages():
    return [main_page(), banks_page(), osc_page(), filter_page(), env_page(), fx_page(), perform_page()] + \
        assign_pages("CONTROL", 7) + assign_pages("VELOCITY", 8)
