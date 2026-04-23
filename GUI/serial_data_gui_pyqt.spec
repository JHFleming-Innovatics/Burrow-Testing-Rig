# -*- mode: python ; coding: utf-8 -*-
#
# BUILD INSTRUCTIONS
# ------------------
# Always run from the GUI/ directory so that distpath and workpath land
# inside GUI/ and not the repo root:
#
#   cd c:\Git\Testing_Jig_V2.0\GUI
#   pyinstaller --clean serial_data_gui_pyqt.spec
#
# Output: GUI\dist\TestingRigReporter\TestingRigReporter.exe
#         Copy the entire  TestingRigReporter\  folder to the target PC or USB.
#         Run TestingRigReporter.exe from inside that folder.
#
# Why onedir?
#   The previous onefile build self-extracts to %TEMP% at launch.
#   Running from USB (or on a PC with strict AV) blocks that extraction.
#   onedir places all DLLs beside the exe – no self-extraction needed,
#   runs directly from USB, network share, or any local folder.
#
# ICON
# ----
# Place a file named  app_icon.ico  in  GUI/  (same folder as this spec).
# To convert a PNG/BMP:  https://convertio.co/png-ico/  (256x256 recommended)
# The icon= line below picks it up automatically.
# If no icon file is present the build still succeeds without one.

from pathlib import Path

app_dir   = Path(SPECPATH)           # always the folder containing this .spec
icon_path = app_dir / "app_icon.ico"

block_cipher = None

# collect_all bundles every file inside the pyqtgraph package (templates,
# Qt designer modules, etc.) that hiddenimports alone would miss.
from PyInstaller.utils.hooks import collect_all
pg_datas, pg_binaries, pg_hiddenimports = collect_all("pyqtgraph")

a = Analysis(
    [str(app_dir / "serial_data_gui_pyqt.py")],
    pathex=[str(app_dir)],
    binaries=pg_binaries,
    datas=pg_datas + ([(str(app_dir / 'app_icon.ico'), '.')] if (app_dir / 'app_icon.ico').exists() else []),
    hiddenimports=pg_hiddenimports + [
        # pyserial
        "serial.tools.list_ports",
        "serial.tools.list_ports_windows",
        # openpyxl
        "openpyxl",
        "openpyxl.cell._writer",
        "openpyxl.styles",
        "openpyxl.utils.dataframe",
        # matplotlib
        "matplotlib",
        "matplotlib.pyplot",
        "matplotlib.backends.backend_qt5agg",
        "matplotlib.backends.backend_agg",
        # PyQt5
        "PyQt5.QtPrintSupport",
        "PyQt5.sip",
    ],
    hookspath=[],
    hooksconfig={},
    runtime_hooks=[],
    excludes=[
        "tkinter",
        "unittest",
        "xmlrpc",
        # "email"  – must NOT be excluded; pkg_resources imports it at bootstrap
        # "html", "http", "urllib"  – also pulled in by pkg_resources indirectly
        "pyqtgraph.opengl",  # optional 3D OpenGL sub-package, not used by this app
        "OpenGL",
    ],
    win_no_prefer_redirects=False,
    win_private_assemblies=False,
    cipher=block_cipher,
    noarchive=False,
)

pyz = PYZ(a.pure, a.zipped_data, cipher=block_cipher)

# ---- Single-file EXE --------------------------------------------------------
# All dependencies are packed into one .exe.  The bootloader extracts them
# to %TEMP% at first launch (~3-5 s), thereafter it is fast.
# Run from a local drive (not directly from USB) for best results.
#
# If the app crashes silently on a target PC, flip console=True, rebuild,
# and run from a terminal to read the Python traceback.
exe = EXE(
    pyz,
    a.scripts,
    a.binaries,
    a.zipfiles,
    a.datas,
    name="TestingRigReporter",
    debug=False,
    bootloader_ignore_signals=False,
    strip=False,
    upx=False,
    upx_exclude=[],
    console=False,
    disable_windowed_traceback=False,
    target_arch=None,
    codesign_identity=None,
    entitlements_file=None,
    icon=str(icon_path) if icon_path.exists() else None,
)
