#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Ohmblobs' look (web/ohm.css) on a page: its style added at the end of the page's <head>, after the page's own, so
the colours are the same on every page (ours and fm1-base's installer, backup and front pages).
    tools/brand_style.py PAGE.html ...      (in place)
    from brand_style import styled; html = styled(html)"""
import sys
from pathlib import Path

CSS = (Path(__file__).resolve().parent.parent / "web" / "ohm.css").read_text()
MARK = "<!-- ohm.css -->"


def styled(html):
    if MARK in html:
        return html
    if "</head>" not in html:
        raise SystemExit("brand_style: no </head> in the page")
    return html.replace("</head>", f"{MARK}\n<style>\n{CSS}</style>\n</head>", 1)


if __name__ == "__main__":
    for f in sys.argv[1:]:
        p = Path(f)
        p.write_text(styled(p.read_text()))
        print(f"style    {f}")
