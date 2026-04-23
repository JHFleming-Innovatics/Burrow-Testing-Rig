# -*- mode: python ; coding: utf-8 -*-
#
# BUILD INSTRUCTIONS
# ------------------
#   cd c:\Git\Testing_Jig_V2.0\GUI
#   pyinstaller --clean load_cell_analyzer.spec
#
# Output: GUI\dist\TestingRigCSVDataPlotter.exe
#

from pathlib import Path

app_dir   = Path(SPECPATH)
icon_path = app_dir / "app_icon.ico"

block_cipher = None

from PyInstaller.utils.hooks import collect_all
pg_datas, pg_binaries, pg_hiddenimports = collect_all("pyqtgraph")

a = Analysis(
    [str(app_dir / "load_cell_analyzer.py")],
    pathex=[str(app_dir)],
    binaries=pg_binaries,
    datas=pg_datas + ([(str(icon_path), '.')] if icon_path.exists() else []),
    hiddenimports=pg_hiddenimports + [
        "numpy",
        "pandas",
        "pandas._libs.tslibs.timedeltas",
        "pandas._libs.tslibs.nattype",
        "pandas._libs.tslibs.np_datetime",
    ],
    hookspath=[],
    hooksconfig={},
    runtime_hooks=[],
    excludes=[
        "matplotlib", "openpyxl", "serial", "scipy",
        "tkinter", "_tkinter",
    ],
    win_no_prefer_redirects=False,
    win_private_assemblies=False,
    cipher=block_cipher,
    noarchive=False,
)

pyz = PYZ(a.pure, a.zipped_data, cipher=block_cipher)

exe = EXE(
    pyz,
    a.scripts,
    a.binaries,
    a.zipfiles,
    a.datas,
    [],
    name="TestingRigCSVDataPlotter",
    debug=False,
    bootloader_ignore_signals=False,
    strip=False,
    upx=True,
    console=False,                      # windowed app
    icon=str(icon_path) if icon_path.exists() else None,
)
