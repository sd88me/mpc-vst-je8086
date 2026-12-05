#!/usr/bin/env python3
"""Write skins/TUI.json + skins/Q-Links.json (the MPC's native skin) and the art they use, from tools/skin_pages.py.
Copied from JV-880 2.0's (Dexed 2.0's structure): reusable knob / fader / LCD field components, Buttons with LEDs, Labels for
live text, Q-Link groups of four per printed section.

    python3 tools/make_tui.py              # -> skins/
    python3 tools/make_tui.py --preview    # also docs/skin-preview/<tab>.png: the page as the MPC should draw it (mock-up)
"""
import argparse, os, re, shutil, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_OUT = os.path.join(ROOT, "skins")
OUT = DEFAULT_OUT
PREVIEW = os.path.join(ROOT, "docs", "skin-preview")
PAGE_TOP = 110
CROPPED_PROFILES = {"cropped": 128, "cropped-65": 65, "shared": 128, "compact": 65}
SHARED_BACKGROUND_PROFILES = {"shared", "compact"}
KNOB_FRAMES = {"optimized": 128, "reference": 128, "65": 65, "33": 33, **CROPPED_PROFILES}
PROFILE = "cropped"
KEYS = re.findall(r'^\s*\{"([^"]+)"', open(os.path.join(ROOT, "src", "params_gen.h")).read(), re.M)   # VST order (generated)


def P(key):
    return "Parameter %d" % KEYS.index(key)


# ---- a JSON writer that keeps key order and allows the overlay widgets' duplicate "version" key ------------------------
class Obj:
    def __init__(self, *pairs):
        self.pairs = list(pairs)


def dump(v, ind=0):
    sp = "  " * ind
    pairs = v.pairs if hasattr(v, "pairs") else list(v.items()) if isinstance(v, dict) else None
    if pairs is not None:
        if not pairs:
            return "{}"
        return "{\n%s\n%s}" % (",\n".join("%s  %s: %s" % (sp, dump(k), dump(x, ind + 1)) for k, x in pairs), sp)
    if isinstance(v, list):
        return "[]" if not v else "[\n%s\n%s]" % (",\n".join(sp + "  " + dump(x, ind + 1) for x in v), sp)
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, (int, float)):
        return repr(v) if isinstance(v, float) else str(v)
    return '"%s"' % str(v).replace("\\", "\\\\").replace('"', '\\"')


# ---- building blocks -----------------------------------------------------------------------------------------------------
def bounds(b, focus="No", visible="Always", ind=None):
    d = {"version": 1, "acceptsHWFocus": focus, "showWhenDataModelInvalid": "Show", "whenVisible": visible,
         "boundsType": "Absolute", "bounds": b}
    if ind:   # bounds version 2 reads additionalInvalidatingHandles (version 1 ignores it: the keyboard showed for good). Shown only while a parameter has a given value (Vavra's naming keyboard: "IndexedEnabling/1/2/Parameter <kb_open>")
        d["version"] = 2
        d["additionalInvalidatingHandles"] = ind
    return d


def entry(name, typ, data, b, remap=None, focus="No", visible="Always", ind=None):
    return {"version": 2, "componentData": {"version": 1, "name": name, "type": typ, "data": data},
            "handle remapping": {"version": 1, "map": [{"key": "Data", "value": remap}] if remap else []},
            "bounds": bounds(b, focus, visible, ind)}


def bg(colour="0", image=""):
    return {"version": 1, "focussed": {"version": 1, "colour": colour, "image": image},
            "unfocussed": {"version": 1, "colour": colour, "image": image}}


def component(children, actions=None, ignore=False, background=None, *, hide_qlink_bounds=False):
    definition = {"version": 4 if hide_qlink_bounds else 2, "actions": actions or [], "backgroundData": background or bg(),
                  "ignoreMousePresses": ignore, "disableCoarseDataWheel": False}
    if hide_qlink_bounds:
        definition["repeats"] = 1
        definition["hideQLinkBounds"] = True
    definition["componentsData"] = children
    return definition


def act(on, handler, extra="", *, handle="Data"):
    return {"version": 1, "onAction": on, "handler": handler, "handleName": handle, "additionalData": extra}


FOCUS = {"version": 1, "backgroundColour": "19ffffff", "outlineColour": "ffff7a1e", "backgroundInset": 4.0, "outlineThickness": 1.0}


def text_style(h=22.0, colour="ffd6d4cc", style="SemiBold", just="left verticallyCentred", case="Upper Case", font="Roboto"):
    return {"version": 1, "font": {"version": 1, "name": font, "style": style, "height": h}, "colour": colour,
            "justification": just, "case": case}


def label(kind, b, remap=None, **ts):
    d = {"version": 1, "textStyle": text_style(**ts), "type": kind, "handleName": "Data" if remap else "Invalid"}
    return entry("label", "Label", d, b, remap)


def button(name, key, on, off, b, button_id=1, group=1, focus="Yes", ind=None):
    return entry(name, "Button", {"version": 2, "onImage": on, "offImage": off, "buttonId": button_id, "numButtonsInGroup": group,
                                  "handleName": "Data", "gestureBehaviour": "Instant"}, b, remap=P(key), focus=focus, ind=ind)


def definitions():
    knob_overlay = component([entry("overlay", "KnobOverlay", Obj(
        ("version", 2), ("version", 1),
        ("actions", [{"version": 1, "onAction": "Focus Lost", "handler": "Focus Lost", "handleName": "Focus Lost", "additionalData": ""}]),
        ("overlayType", "Knob With Header"), ("scaleType", "Linear"), ("polarityType", "Unipolar"),
        ("showMinusSign", True), ("handleName", "Data")), "0 0 1280 800", focus="Yes")], ignore=True)
    return [{"key": "knob overlay", "value": knob_overlay}]


def wrap_button(button, name):
    """Keep the original button and touch target inside an actionable component."""
    bounds = button["bounds"]
    _, _, w, h = bounds["bounds"].split()
    child = {**button, "bounds": {**bounds, "bounds": f"0 0 {w} {h}"}}
    wrapper = entry(name, name, {"version": 1, "handleName": "Data"}, bounds["bounds"],
                    focus=bounds["acceptsHWFocus"])
    return child, wrapper


def favourite_keyboard_definitions(tabs, keyboard):
    # Show Overlay uses screen coordinates and lets the host suspend its Q-Link
    # highlight until the overlay closes. A child of the tab cannot do this.
    name = "favourite keyboard"
    custom = {}
    for tab in tabs:
        kids = tab["componentDefinition"]["componentsData"]
        for i, kid in enumerate(kids):
            if kid["componentData"]["name"] == "fav_save":
                opener = "favourite keyboard opener"
                button, kids[i] = wrap_button(kid, opener)
                custom[opener] = component([button], [
                    act("Mouse Down", "Show Overlay", name, handle=P("fav_name")),
                    act("Enter Pressed", "Toggle Switch", handle=P("fav_save")),
                    act("Enter Pressed", "Show Overlay", name, handle=P("fav_name")),
                ])

    keys = []
    for kid in keyboard:
        x, y, w, h = map(int, kid["bounds"]["bounds"].split())
        key = {**kid, "bounds": {**kid["bounds"], "bounds": f"{x} {y + PAGE_TOP} {w} {h}"}}
        key_name = key["componentData"]["name"]
        if key_name in ("kb_cancel", "kb_save"):
            closer = key_name + " modal"
            button, key = wrap_button(key, closer)
            # The host can remove the overlay before the child button sends its
            # gesture. Send the momentary parameter before closing the overlay.
            custom[closer] = component([button], [
                act("Mouse Down", "Toggle Switch", handle=P(key_name)),
                act("Mouse Down", "Focus Lost", handle="Focus Lost"),
            ])
        keys.append(key)

    custom[name] = component(keys, ignore=True, hide_qlink_bounds=True)
    return [{"key": key, "value": value} for key, value in custom.items()]


def envelope(handles, name, line="ff1a2008", accent="ff1a2008"):
    """The live envelope widget, transparent (the window art shows through), stage letters hidden. handles: [(key, binding)]."""
    return Obj(*([("version", 1), ("envelopeType", "Pitch" if handles[0][0].startswith("pitch") else "ADSR"),
                  ("envelopeStyle", "WithoutHeader"), ("envelopeName", name),
                  ("backgroundColour", "00000000"), ("scaleColour", "00000000"), ("lineColour", line), ("fillColour", "00000000"),
                  ("highlightColour", "2a1a2008"), ("lineWidth", 3), ("handleWidth", 26), ("handleHeight", 26), ("handleShape", "Circle"),
                  ("handleLineWidth", 2), ("handleLineColour", accent), ("handleFillColour", "ffc4dc58"), ("handleTextColour", "00000000"),
                  ("handleLineWidthOnPressed", 3), ("handleLineColourOnPressed", "ff1a2008"), ("handleFillColourOnPressed", "ff1a2008"),
                  ("handleTextColourOnPressed", "00000000"), ("handleArrowLineColourOnPressed", "ff1a2008"),
                  ("handleArrowFillColourOnPressed", "ffc4dc58")]
                 + handles
                 + ([("attackShapeHandle", "Invalid"), ("decayShapeHandle", "Invalid"), ("releaseShapeHandle", "Invalid")]
                    if not handles[0][0].startswith("pitch") else [])
                 + [("forceHideShapeHandles", True), ("forceCurveShape", 0.5), ("curveType", "Quadratic")]))


def adsr_env(a, d, s, r, name):
    return envelope([("attackHandle", P(a)), ("decayHandle", P(d)), ("sustainHandle", P(s)), ("releaseHandle", P(r))], name)


CONTROLS = {}  # component name -> (width, height, SDK widget type, widget data, cropped artwork)
FIELDS = set()


def need_control(name, w, h, kind, data, artwork=None):
    CONTROLS[name] = (w, h, kind, data, artwork)


def need_strip(name, strip, w, h, frames, artwork=None):
    need_control(name, w, h, "Knob", {"version": 3, "knobType": "FilmStrip", "filmStrip": strip, "numFrames": frames,
                 "invert": False, "dragOrientation": "Vertical", "handleName": "Data"}, artwork)


def need_field(w, h):
    FIELDS.add((w, h))


def control_defs():
    """Keep focus, Q-Link on touch, and the double-tap/Enter overlay across all control variants."""
    out = []
    for name, (w, h, kind, data, artwork) in sorted(CONTROLS.items()):
        fb = "-4 -4 %d %d" % (w + 8, h + 8)
        bounds = f"0 0 {w} {h}"
        children = [entry("focus", "Focus", FOCUS, fb, visible="WhenFocussed")]
        if artwork:
            body, strip, (x0, y0, x1, y1) = artwork
            # The SDK Image and Knob widgets round some values to different poses.
            # Use the same widget for the artwork and the full-size touch target.
            poses = {**data, "filmStrip": strip}
            children.extend([
                entry("body", "Image", {"version": 2, "imageType": "Regular", "colour": "0", "image": body}, bounds),
                entry("poses", kind, poses,
                      f"{x0} {y0} {x1 - x0} {y1 - y0}"),
            ])
        # A transparent full-size Knob keeps the original drag and focus bounds.
        children.append(entry("strip", kind, data, bounds))
        out.append({"key": name, "value": component(children,
            actions=[act("Mouse Down", "Q-Link"), act("Double Click", "Show Overlay", "knob overlay"),
                    act("Enter Pressed", "Show Overlay", "knob overlay")])})
    for w, h in sorted(FIELDS):
        ts = {"version": 1, "font": {"version": 1, "name": "Roboto", "style": "Regular", "height": 20.0}, "colour": "00000000",
              "justification": "horizontallyCentred verticallyCentred", "case": "Original"}
        out.append({"key": "lcdfield%dx%d" % (w, h), "value": component([
            entry("focus", "Focus", {"version": 1, "backgroundColour": "2246ff6e", "outlineColour": "ff46ff6e",
                                     "backgroundInset": 0.0, "outlineThickness": 2.0}, "0 0 %d %d" % (w, h), visible="WhenFocussed"),
            entry("field", "Knob", {"version": 4, "knobType": "ValueSlider", "textStyle": ts, "dragOrientation": "Horizontal",
                                    "handleName": "Data"}, "0 0 %d %d" % (w, h)),
        ], actions=[act("Mouse Down", "Q-Link")])})
    return out


def qlinks_for(pages):
    """Screen-mode Q-Links: each page's groups of four, first group on the top knob row (Bank Direction RowTopDown)."""
    maps = []
    for p in pages:
        q = {"Q-Link %d" % n: -1 for n in range(1, 17)}
        for gi, keys in enumerate(p.qlink_rows[:4]):
            for i, key in enumerate(keys[:4]):
                q["Q-Link %d" % (13 - 4 * gi + i)] = KEYS.index(key)
        maps.append({"Tab": p.fn + 1, "SubTab": p.sub + 1, "Bank Direction": "RowTopDown", "Q-Links": q})
    return {"version": 4, "info": {"version": 1, "type": "CompleteDescription"},
            "Screen Mode Q-Links": {"version": 4, "map": maps}, "Program Mode Q-Links": {"Q-Link %d" % n: -1 for n in range(1, 17)}}


# ---- preview: the page as the MPC should draw it (sample values), for mock-up review ------------------------------------
def render_control(img, x, y, w, h, data, value, artwork):
    from PIL import Image

    if data.get("knobType") == "FilmStrip":
        frame = round(value * (data["numFrames"] - 1))
        if artwork:
            body, strip, (x0, y0, x1, y1) = artwork
            with Image.open(os.path.join(OUT, body)) as source:
                pic = source.copy()
            with Image.open(os.path.join(OUT, strip)) as source:
                height = y1 - y0
                pic.paste(source.crop((0, frame * height, x1 - x0, (frame + 1) * height)), (x0, y0))
        else:
            with Image.open(os.path.join(OUT, data["filmStrip"])) as strip:
                pic = strip.crop((0, frame * h, w, (frame + 1) * h))
    elif data.get("knobType") == "RotatingImage":
        with Image.open(os.path.join(OUT, data["backgroundImage"])) as body:
            pic = body.copy()
        with Image.open(os.path.join(OUT, data["foregroundImage"])) as pointer:
            pic.alpha_composite(pointer.rotate(135 - 270 * value, resample=Image.BICUBIC))
    else:
        with Image.open(os.path.join(OUT, data["thumbImage"])) as thumb:
            pic = thumb.copy()
        y += round((1 - value) * (h - pic.height))
    img.paste(pic, (x, y), pic)


def render_preview(page, tab_names, active, qlink_group=0, keyboard=False):
    from PIL import Image, ImageDraw
    import make_je_skin as art
    W, H, TOP = 1280, 800, PAGE_TOP
    img = Image.new("RGB", (W, H), (0, 0, 0))
    d = ImageDraw.Draw(img)
    # MPC chrome: track / plugin / preset bar on top, tab keys at the bottom
    for i, (t, v) in enumerate([("TRACK", "Plugin 001"), ("PLUGIN", "JE-8086 2 Beta"), ("PRESET", "Default")]):
        x = 18 + i * 352
        d.text((x, 30), t, font=art.font(16), fill=(120, 120, 120))
        d.text((x, 54), v, font=art.font(28), fill=(235, 235, 235))
    img.paste(page.bg, (0, TOP))
    S = page.sample
    for k in page.kids + (page.overlay if keyboard else []):
        cd, b = k["componentData"], [int(float(x)) for x in k["bounds"]["bounds"].split()]
        x, y, w, h = b[0], b[1] + TOP, b[2], b[3]
        typ, data = cd["type"], cd["data"]
        remap = k["handle remapping"]["map"][0]["value"] if k["handle remapping"]["map"] else None
        key = KEYS[int(remap.split()[-1])] if remap and remap.startswith("Parameter") else None
        if typ == "Image" and data.get("imageType") == "Regular":
            if k in page.overlay:
                pic = Image.open(os.path.join(OUT, data["image"])).convert("RGBA")
                img.paste(pic, (x, y), pic)
            continue
        if typ in CONTROLS:
            _, _, _, control, artwork = CONTROLS[typ]
            render_control(img, x, y, w, h, control, S.get(key, 0.5), artwork)
        elif typ == "Button":
            on = key is not None and data["buttonId"] == S.get(key + "#", 0 if data["numButtonsInGroup"] > 1 else -1)
            pic = Image.open(os.path.join(OUT, data["onImage" if on else "offImage"])).convert("RGBA")
            img.paste(pic, (x + (w - pic.width) // 2, y + (h - pic.height) // 2), pic)
        elif typ == "Label":
            ts = data["textStyle"]
            txt = S.get(("text", key), S.get(key + "$", "64") if key else "")
            if ts["case"] == "Upper Case":
                txt = txt.upper()
            fnt = art.font(ts["font"]["height"] * 0.92)
            col = ts["colour"]
            rgb = tuple(int(col[i:i + 2], 16) for i in (2, 4, 6))
            just = ts["justification"]
            ax = x if "left" in just else x + w if "right" in just else x + w // 2
            d.text((ax, y + h // 2), txt, font=fnt, fill=rgb, anchor=("l" if "left" in just else "r" if "right" in just else "m") + "m")
        elif typ == "Envelope":
            pts = page.env_samples.get(cd["name"])
            if pts:
                P_ = [(x + px * w, y + (1 - py) * h) for px, py in pts]
                d.line(P_, fill=(70, 255, 110), width=3)
                for q in P_:
                    d.ellipse([q[0] - 8, q[1] - 8, q[0] + 8, q[1] + 8], outline=(26, 32, 8), width=2, fill=(196, 220, 88))
        elif typ.startswith("lcdfield"):
            pass
    if page.groups and qlink_group is not None and not keyboard and qlink_group < len(page.groups):
        gx, gy, gw, gh = [int(v) for v in page.groups[qlink_group].split()]
        d.rectangle([gx, gy + TOP, gx + gw, gy + gh + TOP], outline=art.QLINK, width=2)
        d.rectangle([gx, gy + TOP, gx + 22, gy + TOP + 20], fill=art.QLINK)
        d.text((gx + 11, gy + TOP + 10), "Q", font=art.font(15), fill=(255, 255, 255), anchor="mm")
    kw = W // max(6, min(len(tab_names), 6))
    for i, t in enumerate(tab_names[:6]):
        cx = i * kw + kw // 2
        if i == active:
            d.rectangle([i * kw + 16, 740, i * kw + kw - 16, 744], fill=(232, 31, 64))
        d.text((cx, 770), t, font=art.font(21), fill=(235, 235, 235), anchor="mm")
    return img


def main():
    global OUT, PROFILE
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--profile", choices=(*KNOB_FRAMES, "native"), default=PROFILE,
                        help="skin profile (default: %(default)s)")
    parser.add_argument("--output", help="write the skin to a new or empty directory instead of skins/")
    previews = parser.add_mutually_exclusive_group()
    previews.add_argument("--preview", action="store_true", help="update docs/skin-preview/")
    previews.add_argument("--preview-dir", help="write previews to this directory")
    args = parser.parse_args()
    PROFILE = args.profile
    OUT = os.path.abspath(args.output) if args.output else DEFAULT_OUT
    if args.output and os.path.exists(OUT) and (not os.path.isdir(OUT) or os.listdir(OUT)):
        parser.error("--output must be a new or empty directory")
    if not args.output and os.path.isdir(OUT):
        shutil.rmtree(OUT)
    os.makedirs(OUT, exist_ok=True)
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import skin_pages
    pages = skin_pages.all_pages()
    control_pages = {p.sub: p for p in pages if p.key_name == "CONTROL"}
    bases = {p: control_pages[p.sub] if PROFILE != "reference" and p.key_name == "VELOCITY" else p for p in pages}
    bands = skin_pages.shared_backgrounds(list(dict.fromkeys(bases.values()))) if PROFILE in SHARED_BACKGROUND_PROFILES else {}
    # MPC One Gen 2 displays a blank editor when background bands are nested in
    # a custom component. Each tab can reference the same image files directly.
    tabs = [p.tab(p.background_entries(base, bands.get(base))) for p, base in bases.items()]
    repl, seen = [], set()
    for p in pages:
        for key, labels in p.choices.items():
            if key not in seen:
                seen.add(key)
                repl.append({"key": P(key), "value": labels})
    keyboard = next(p.overlay for p in pages if p.overlay)
    custom = definitions() + control_defs() + favourite_keyboard_definitions(tabs, keyboard)
    tui = {"pageData": {"version": 1,
                        "componentDefinitions": {"version": 2, "importFiles": [], "localComponentDefinitions": custom},
                        "replacementStrings": repl, "info": {"version": 1, "type": "CompleteDescription"}, "tabs": tabs}}
    open(os.path.join(OUT, "TUI.json"), "w").write(dump(tui) + "\n")
    open(os.path.join(OUT, "Q-Links.json"), "w").write(dump(qlinks_for(pages)) + "\n")
    print("wrote", OUT, "-", PROFILE, "profile,", len(tabs), "tabs,", len(os.listdir(OUT)), "files")
    preview = PREVIEW if args.preview else args.preview_dir
    if preview:
        os.makedirs(preview, exist_ok=True)
        keys_by_fn = {}
        for p in pages:
            keys_by_fn.setdefault(p.fn, p.key_name)
        names = [keys_by_fn[i] for i in sorted(keys_by_fn)]
        for p in pages:
            out = os.path.join(preview, "%s.png" % re.sub(r"[^a-z0-9]+", "_", p.name.lower()).strip("_"))
            render_preview(p, names, p.fn).save(out)
            print("preview", out)
            if p.name == "MAIN" and p.overlay:
                render_preview(p, names, p.fn, keyboard=True).save(out.replace(".png", "_keyboard.png"))


if __name__ == "__main__":
    # Run inside the importable module, not __main__: skin_pages imports make_tui, and two copies would keep two slider registries
    # (TUI.json then lacks the slider components: SDK-PORTING.md "imported twice").
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import make_tui
    make_tui.main()
