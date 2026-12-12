#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""One name from brand.json, for the shell and the workflows: tools/brand_get.py name | slug | town | ..."""
import json
import sys
from pathlib import Path

b = json.loads((Path(__file__).resolve().parent.parent / "brand.json").read_text())
print(b[sys.argv[1]])
