#!/usr/bin/env python3
import os
import sys

path = sys.argv[1]
s = open(path, encoding="latin-1").read()
if "rgb_to_256" in s:
    sys.exit(0)

old = """		case 38:
			char_attr.fcolor = cur_fcolor;
			char_attr.underline = true;
			break;
"""
new = """		case 38:
		case 48: {
			bool fg = param[n] == 38;
			if (n + 2 <= npar && param[n + 1] == 5) {
				if (fg) char_attr.fcolor = param[n + 2];
				else char_attr.bcolor = param[n + 2];
				n += 2;
			} else if (n + 4 <= npar && param[n + 1] == 2) {
				u8 c = rgb_to_256(param[n + 2], param[n + 3], param[n + 4]);
				if (fg) char_attr.fcolor = c;
				else char_attr.bcolor = c;
				n += 4;
			} else if (fg) {
				char_attr.fcolor = cur_fcolor;
				char_attr.underline = true;
			}
			break;
		}
		case 90 ... 97:
			char_attr.fcolor = param[n] - 90 + 8;
			break;
		case 100 ... 107:
			char_attr.bcolor = param[n] - 100 + 8;
			break;
"""
helper = """// the nearest of xterm's 256 colours to a 24-bit one: its 6x6x6 cube
// (16-231) or its 24 greys (232-255), whichever is closer
static u8 rgb_to_256(u16 r, u16 g, u16 b)
{
	static const int steps[6] = { 0, 95, 135, 175, 215, 255 };
	int v[3] = { r > 255 ? 255 : r, g > 255 ? 255 : g, b > 255 ? 255 : b };
	int idx[3], cube = 0, grey = 0;

	for (int i = 0; i < 3; i++) {
		int best = 0;
		for (int k = 1; k < 6; k++) {
			int a = v[i] - steps[k], c = v[i] - steps[best];
			if (a * a < c * c) best = k;
		}
		idx[i] = best;
		cube += (v[i] - steps[best]) * (v[i] - steps[best]);
	}

	int avg = (v[0] + v[1] + v[2]) / 3;
	int gi = avg < 8 ? 0 : avg > 238 ? 23 : (avg - 8 + 5) / 10;
	int gv = 8 + 10 * gi;
	for (int i = 0; i < 3; i++) grey += (v[i] - gv) * (v[i] - gv);

	if (grey < cube) return 232 + gi;
	return 16 + 36 * idx[0] + 6 * idx[1] + idx[2];
}

void VTerm::set_display_attr()
"""
assert s.count(old) == 1 and s.count("void VTerm::set_display_attr()\n") == 1
s = s.replace(old, new).replace("void VTerm::set_display_attr()\n", helper, 1)

# ESC ] and a digit that is not the palette's (ESC ] P): an OSC sequence
old = """	}

	esc_state = ESnormal;
}

void VTerm::reset_palette()
"""
new = """	} else {
		osc_mode = 1;
	}

	esc_state = ESnormal;
}

void VTerm::reset_palette()
"""
assert s.count(old) == 1 and s.count("\tpalette_mode = 0;\n") == 1
s = s.replace(old, new).replace("\tpalette_mode = 0;\n", "\tpalette_mode = 0;\n\tosc_mode = 0;\n")
open(path, "w", encoding="latin-1").write(s)

here = os.path.dirname(path)
h = open(os.path.join(here, "vterm.h"), encoding="latin-1").read()
old = "\tbool q_mode, palette_mode;\n"
assert h.count(old) == 1
h = h.replace(old, old + "\tu8 osc_mode;\n")
open(os.path.join(here, "vterm.h"), "w", encoding="latin-1").write(h)

c = open(os.path.join(here, "vterm.cpp"), encoding="latin-1").read()
old = """		count--;
		rescan = 0;
"""
new = old + """
		// inside an OSC sequence: to its end (BEL, or ESC \\\\) nothing is shown
		if (osc_mode) {
			if (c == 7 || (osc_mode == 2 && c == '\\\\')) osc_mode = 0;
			else osc_mode = (c == 0x1b) ? 2 : 1;
			continue;
		}
"""
assert c.count(old) == 1
c = c.replace(old, new)
old = "\tesc_state = ESnormal;\n"
assert c.count(old) >= 1
c = c.replace(old, old + "\tosc_mode = 0;\n", 1)
open(os.path.join(here, "vterm.cpp"), "w", encoding="latin-1").write(c)

font = os.path.join(here, "..", "font.cpp")
t = open(font, encoding="latin-1").read()
for old, new in (("\tFcBool scalable, antialias;\n", "\tFcBool scalable = FcTrue, antialias = FcTrue;\n"),
                 ("\tFcPatternGetBool(pattern, FC_ANTIALIAS, 0, &antialias);\n", ""),
                 ("\t\tFcBool hinting;\n\t\tint hint_style;\n",
                  "\t\tFcBool hinting = FcTrue;\n\t\tint hint_style = FC_HINT_SLIGHT;\n")):
    assert t.count(old) == 1
    t = t.replace(old, new)
open(font, "w", encoding="latin-1").write(t)

conf = os.path.join(here, "..", "fbconfig.cpp")
t = open(conf, encoding="latin-1").read()
old = '"font-size=12\\n"'
assert t.count(old) == 1
open(conf, "w", encoding="latin-1").write(t.replace(old, '"font-size=14\\n"'))
