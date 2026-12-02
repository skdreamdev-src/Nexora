"""Starts the Nexora voice service inside the portable build.

The launcher runs it with the bundled Python in isolated mode (python -I run_voice.py ...):
the package's dependencies come from the site-packages folder next to this file and the
package itself from src/, so nothing installed on the PC is used.
"""
import os
import runpy
import site
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
os.environ.setdefault("HF_HUB_OFFLINE", "1")  # every model is bundled: never download
site.addsitedir(os.path.join(HERE, "site-packages"))
sys.path.insert(0, os.path.join(HERE, "src"))
sys.argv[0] = "nexora_voice"
runpy.run_module("nexora_voice", run_name="__main__", alter_sys=True)
