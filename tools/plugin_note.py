#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The installer's note about the plugin (plugin/): no FM-1, or a DAW? The pet as a VST3 / AU instrument.
make_installer.py (the file) and make_site.sh (install/) both add it, before the page's </main>."""
REL = "https://github.com/BestChickCorea/ohmblobs/releases/latest/download/"
NOTE = ('<p class="small plugin-note"><strong>In your DAW:</strong> the whole pet as a VST3 / AU instrument, for a '
        f'<a href="{REL}Ohmblobs-Plugin-Mac.zip">Mac</a> (VST3 + AU) or <a href="{REL}Ohmblobs-Plugin-Windows.zip">Windows</a> '
        '(VST3). Each zip has a <i>How to install.txt</i>.</p>\n')


def with_plugin_note(html: str) -> str:
    if "plugin-note" in html or "</main>" not in html:
        return html
    return html.replace("</main>", NOTE + "</main>", 1)


if __name__ == "__main__":
    import sys
    p = sys.argv[1]
    s = open(p, encoding="utf-8").read()
    open(p, "w", encoding="utf-8").write(with_plugin_note(s))
