"""
Load Cell Analyzer -- CSV viewer for Testing Jig data.

Features
--------
* Import CSVs: pick major category (Coba / Anspach), auto-sort sub-category
  from filename suffix (_P1, _P2, _N1, _N2).
* Main view: Force Magnitude + Force Angle plots (polar decomposition).
* Pop-up window: Z-axis and Y-axis force plots with Measure / Tare.
* Category-based colouring with visibility toggles.
* Automatic Gradient Compensation (average or minimum of settling regions).
* Cutting efficiency U = integral(F ds) / V  and force ratio R = Fh/Fv.
* Integration-region vertical lines on magnitude plot.
* Single-file, PyInstaller-friendly.

Dependencies: PyQt5, pyqtgraph, numpy, pandas
"""

from __future__ import annotations

import re
import sys
import math
from pathlib import Path
from typing import Optional
from dataclasses import dataclass, field

import numpy as np
import pandas as pd
from PyQt5 import QtCore, QtGui, QtWidgets

try:
    import openpyxl
    from openpyxl.styles import Font, PatternFill, Alignment
    _OPENPYXL_AVAILABLE = True
except ImportError:
    _OPENPYXL_AVAILABLE = False
import pyqtgraph as pg

# ---------------------------------------------------------------------------
# App-wide settings
# ---------------------------------------------------------------------------
APP_TITLE = "Testing Jig CSV Data Plotter"
APP_VERSION = "4.0.0"


def _resource_path(relative: str) -> str:
    base = getattr(sys, "_MEIPASS", str(Path(__file__).resolve().parent))
    return str(Path(base) / relative)


# =====================================================================
# TIMING
#
# The user selects the cut-start time interactively (default 6.5 s).
# Other points are derived dynamically from cutting speed:
#   settling_start = cut_start - SETTLING_DURATION
#   cut_end        = cut_start + CUTTING_DISTANCE_MM / speed
#   settling_end   = cut_end   + SETTLING_DURATION
#
# P1 always starts cutting 600 ms before the other sub-categories.
# To align all data, P1 time data is shifted forward by P1_TIME_SHIFT_S
# at import so that its cut start visually matches the others.
# =====================================================================

DEFAULT_CUT_START_S = 6.5       # seconds -- user can change at runtime
SETTLING_DURATION    = 1.0       # seconds before/after cut
P1_TIME_SHIFT_S      = 0.6       # P1 starts 600 ms earlier; shift to align

CUTTING_DISTANCE_MM = 120.0
G_TO_N               = 9.80665e-3  # multiply raw CSV gram values → Newtons


def compute_timing(cut_start_s: float,
                   cutting_speed_mm_per_min: float,
                   cutting_distance_mm: float = CUTTING_DISTANCE_MM,
                   settling_duration_s: float = SETTLING_DURATION
                   ) -> Optional[dict]:
    if cutting_speed_mm_per_min <= 0 or cut_start_s < 0:
        return None
    speed_mms = cutting_speed_mm_per_min / 60.0
    cut_end = cut_start_s + cutting_distance_mm / speed_mms
    return {
        "settling_start": cut_start_s - settling_duration_s,
        "cut_start":      cut_start_s,
        "cut_end":        cut_end,
        "settling_end":   cut_end + settling_duration_s,
    }


# ---------------------------------------------------------------------------
# Category definitions & colours
# ---------------------------------------------------------------------------
MAJOR_CATEGORIES = ("Coba", "Anspach")
DUT_TYPES = ("Bur", "Drill", "Craniotome")
SUB_CATEGORIES = ("P1", "P2", "P3", "P4", "N1", "N2", "N3", "N4", "Uncategorized")

# Regex for detecting sub-category from filename (case-insensitive).
# Only matches the recognised suffixes; files that don't match are imported
# as "Uncategorized".
_SUB_RE = re.compile(r"-(P[1-4]|N[1-4])\s*$", re.IGNORECASE)

CATEGORY_COLOURS = {
    # Coba: positive cuts (P) -- blues; negative cuts (N) -- deeper blues
    ("Coba",    "P1"):            ( 60, 120, 255),   # bright blue
    ("Coba",    "P2"):            (100, 180, 255),   # sky blue
    ("Coba",    "P3"):            (  0, 210, 230),   # cyan-blue
    ("Coba",    "P4"):            (100, 240, 200),   # aquamarine
    ("Coba",    "N1"):            ( 30,  70, 200),   # deep blue
    ("Coba",    "N2"):            (140, 210, 255),   # pale blue
    ("Coba",    "N3"):            ( 60,  30, 180),   # violet-blue
    ("Coba",    "N4"):            (185, 190, 245),   # pale blue-violet
    ("Coba",    "Uncategorized"): (140, 160, 200),   # muted blue-grey
    # Anspach: positive cuts (P) -- oranges/ambers; negative cuts (N) -- dark oranges
    ("Anspach", "P1"):            (255, 140,   0),   # orange
    ("Anspach", "P2"):            (255, 190,  60),   # golden orange
    ("Anspach", "P3"):            (255,  80,  40),   # red-orange
    ("Anspach", "P4"):            (255, 230,  90),   # warm yellow
    ("Anspach", "N1"):            (210,  90,   0),   # dark orange
    ("Anspach", "N2"):            (255, 220, 120),   # light orange
    ("Anspach", "N3"):            (155,  45,   0),   # brown-orange
    ("Anspach", "N4"):            (245, 205, 160),   # peach
    ("Anspach", "Uncategorized"): (200, 165, 115),   # muted tan
}


# ---------------------------------------------------------------------------
# Dataset container
# ---------------------------------------------------------------------------
@dataclass
class Dataset:
    path: Path
    label: str
    df: pd.DataFrame
    colour: tuple
    index: int
    major_category: str
    sub_category: str
    groove_width_mm: Optional[float] = None    # used in Bur mode
    plunge_depth_mm: Optional[float] = None    # used in Drill mode


# ---------------------------------------------------------------------------
# Geometry helper
# ---------------------------------------------------------------------------
def compute_groove_volume(bur_diameter_mm: float,
                          width_of_cut_mm: float,
                          cutting_distance_mm: float = CUTTING_DISTANCE_MM,
                          ) -> Optional[float]:
    R = bur_diameter_mm / 2.0
    a = width_of_cut_mm / 2.0
    if a > R or a <= 0 or R <= 0:
        return None
    h = R - math.sqrt(R * R - a * a)
    d_prime = R - h
    area = R * R * math.acos(d_prime / R) - d_prime * math.sqrt(
        R * R - d_prime * d_prime)
    return area * cutting_distance_mm


def compute_drill_volume(drill_diameter_mm: float,
                         plunge_depth_mm: float) -> Optional[float]:
    """Volume of material removed by a drill (cylinder).

    V = π × (d/2)² × plunge_depth

    Note: the correct formula is π*(d/2)²*h, NOT (d*π/2)²*h.
    """
    if drill_diameter_mm <= 0 or plunge_depth_mm <= 0:
        return None
    r = drill_diameter_mm / 2.0
    return math.pi * r * r * plunge_depth_mm


def compute_craniotome_volume(diameter_mm: float,
                              bone_thickness_mm: float,
                              cutting_distance_mm: float) -> Optional[float]:
    """Volume of material removed by a craniotome (rectangular kerf).

    V = diameter × bone_thickness × cutting_distance
    """
    if diameter_mm <= 0 or bone_thickness_mm <= 0 or cutting_distance_mm <= 0:
        return None
    return diameter_mm * bone_thickness_mm * cutting_distance_mm


# ---------------------------------------------------------------------------
# Auto-gradient (hysteresis) compensation
# ---------------------------------------------------------------------------
def auto_compensate(y_raw: np.ndarray, t_arr: np.ndarray,
                    timing: dict, use_min: bool = False,
                    pre_dead_zone_s: float = 0.3,
                    post_dead_zone_s: float = 0.5) -> np.ndarray:
    """Subtract a piecewise-linear offset.

    *use_min*          -- use np.min instead of np.mean for the reference
                          values of both settling regions.
    *pre_dead_zone_s*  -- seconds to skip at the END of the pre-cut
                          settling region before computing the reference
                          value (force may not yet be settled there).
    *post_dead_zone_s* -- seconds to skip at the START of the post-cut
                          settling region before computing the reference
                          value (force may still be decaying there).
    """
    if timing is None:
        return y_raw.copy()
    n = len(y_raw)
    i_ss = int(np.argmin(np.abs(t_arr - timing["settling_start"])))
    i_cs = int(np.argmin(np.abs(t_arr - timing["cut_start"])))
    i_ce = int(np.argmin(np.abs(t_arr - timing["cut_end"])))
    i_se = int(np.argmin(np.abs(t_arr - timing["settling_end"])))

    if i_cs <= i_ss or i_ce <= i_cs or i_se <= i_ce:
        return y_raw.copy()

    # Pre-cut dead zone: skip the last *pre_dead_zone_s* seconds of the
    # pre-cut settling region (closest to the cut start).
    pre_end = timing["cut_start"] - pre_dead_zone_s
    i_pre_end = int(np.argmin(np.abs(t_arr - pre_end)))
    # Clamp so we always have at least one sample
    i_pre_end = max(min(i_pre_end, i_cs - 1), i_ss)

    # Post-cut dead zone: skip the first *post_dead_zone_s* seconds
    post_start = timing["cut_end"] + post_dead_zone_s
    i_post_start = int(np.argmin(np.abs(t_arr - post_start)))
    # Clamp so we always have at least one sample
    i_post_start = min(max(i_post_start, i_ce + 1), i_se)

    reducer = np.min if use_min else np.mean
    pre_val = float(reducer(y_raw[i_ss:i_pre_end + 1]))
    post_val = float(reducer(y_raw[i_post_start:i_se + 1]))

    ramp = np.empty(n, dtype=float)
    ramp[:i_cs] = pre_val
    ramp[i_cs:i_ce + 1] = np.linspace(pre_val, post_val, i_ce - i_cs + 1)
    if i_ce + 1 < n:
        ramp[i_ce + 1:] = post_val

    return y_raw - ramp


# ---------------------------------------------------------------------------
# PickablePlot  (used in Z/Y popup)
# ---------------------------------------------------------------------------
class PickablePlot(pg.PlotWidget):
    timePicked = QtCore.pyqtSignal(str, float)

    def __init__(self, axis_id: str, title: str = "",
                 y_label: str = "Force (N)", parent=None):
        super().__init__(parent=parent, title=title)
        self._axis_id = axis_id
        self.setLabel("bottom", "Time", units="s")
        self.setLabel("left", y_label)
        self.showGrid(x=True, y=True, alpha=0.3)
        self.setMouseEnabled(x=True, y=True)
        self.enableAutoRange()
        self._init_legend()
        self._curves: dict = {}
        self._t_arrays: dict = {}
        self._y_arrays: dict = {}
        self._markers: list = []
        self._picked_times: list = []
        self._pick_mode = False
        self._tare_mode = False

    def _init_legend(self):
        self.addLegend(offset=(-10, 10), labelTextColor="#e0e0e0",
                       pen=pg.mkPen("#555"),
                       brush=pg.mkBrush(45, 45, 45, 200))

    def _rebuild_legend(self):
        legend = self.getPlotItem().legend
        if legend is not None:
            legend.clear()
            for curve in self._curves.values():
                name = curve.opts.get("name")
                if name:
                    legend.addItem(curve, name)

    def add_curve(self, ds: Dataset, y: np.ndarray,
                  display_name: Optional[str] = None):
        t = ds.df["t"].to_numpy(dtype=float)
        pen = pg.mkPen(color=ds.colour, width=1.5)
        curve = self.plot(t, y, pen=pen, name=display_name)
        self._curves[ds.index] = curve
        self._t_arrays[ds.index] = t
        self._y_arrays[ds.index] = y

    def remove_curve(self, ds_index: int):
        curve = self._curves.pop(ds_index, None)
        if curve is not None:
            self.removeItem(curve)
        self._t_arrays.pop(ds_index, None)
        self._y_arrays.pop(ds_index, None)
        self._rebuild_legend()

    def clear_all(self):
        self.clear()
        self._curves.clear()
        self._t_arrays.clear()
        self._y_arrays.clear()
        self._markers.clear()
        self._picked_times.clear()
        self._init_legend()

    def enter_pick_mode(self):
        self._pick_mode = True
        self._tare_mode = False
        self._picked_times.clear()
        self._clear_markers()

    def exit_pick_mode(self):
        self._pick_mode = False

    def enter_tare_mode(self):
        self._tare_mode = True
        self._pick_mode = False
        self._picked_times.clear()
        self._clear_markers()

    def exit_tare_mode(self):
        self._tare_mode = False

    @property
    def picked_times(self) -> list:
        return list(self._picked_times)

    def value_at_time(self, ds_index: int, t_val: float):
        t_arr = self._t_arrays.get(ds_index)
        y_arr = self._y_arrays.get(ds_index)
        if t_arr is None or y_arr is None or len(t_arr) == 0:
            return None
        idx = int(np.argmin(np.abs(t_arr - t_val)))
        return float(y_arr[idx])

    def _clear_markers(self):
        for m in self._markers:
            self.removeItem(m)
        self._markers.clear()

    def _add_marker(self, x, y, color=(255, 80, 80)):
        scatter = pg.ScatterPlotItem(
            [x], [y], size=12, pen=pg.mkPen(None),
            brush=pg.mkBrush(color), symbol="o")
        self.addItem(scatter)
        self._markers.append(scatter)

    def _snap_to_nearest_time(self, scene_pos):
        if not self._t_arrays:
            return None
        vb = self.getPlotItem().vb
        mouse_point = vb.mapSceneToView(scene_pos)
        mx = mouse_point.x()
        best_t = None
        best_dist = float("inf")
        for t_arr in self._t_arrays.values():
            if len(t_arr) == 0:
                continue
            idx = int(np.argmin(np.abs(t_arr - mx)))
            dist = abs(t_arr[idx] - mx)
            if dist < best_dist:
                best_dist = dist
                best_t = float(t_arr[idx])
        return best_t

    def _is_active(self):
        return self._pick_mode or self._tare_mode

    def mousePressEvent(self, ev):
        if self._is_active() and ev.button() == QtCore.Qt.LeftButton:
            t_val = self._snap_to_nearest_time(ev.pos())
            if t_val is None:
                return super().mousePressEvent(ev)
            if self._tare_mode:
                for ds_idx in self._t_arrays:
                    y_val = self.value_at_time(ds_idx, t_val)
                    if y_val is not None:
                        self._add_marker(t_val, y_val, color=(0, 200, 0))
                self.timePicked.emit(self._axis_id, t_val)
                return
            if len(self._picked_times) >= 2:
                self._picked_times.clear()
                self._clear_markers()
            self._picked_times.append(t_val)
            mc = (255, 80, 80) if len(self._picked_times) == 1 \
                else (80, 80, 255)
            for ds_idx in self._t_arrays:
                y_val = self.value_at_time(ds_idx, t_val)
                if y_val is not None:
                    self._add_marker(t_val, y_val, color=mc)
            self.timePicked.emit(self._axis_id, t_val)
            return
        super().mousePressEvent(ev)


# ---------------------------------------------------------------------------
# Polar Plots -- magnitude & angle vs time  (main view)
# ---------------------------------------------------------------------------
class PolarDualPlot(QtWidgets.QWidget):
    def __init__(self, parent=None):
        super().__init__(parent)
        layout = QtWidgets.QVBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(2)

        self.plot_mag = pg.PlotWidget(
            title="Combined Force Magnitude  sqrt(GZ\u00b2 + GY\u00b2)")
        self.plot_mag.setLabel("bottom", "Time", units="s")
        self.plot_mag.setLabel("left", "Force (N)")
        self.plot_mag.showGrid(x=True, y=True, alpha=0.3)
        self.plot_mag.setMouseEnabled(x=True, y=True)
        self.plot_mag.enableAutoRange()
        self._init_legend(self.plot_mag)

        self.plot_ang = pg.PlotWidget(
            title="Force Angle  atan2(GY, GZ)")
        self.plot_ang.setLabel("bottom", "Time", units="s")
        self.plot_ang.setLabel("left", "Angle (\u00b0)")
        self.plot_ang.showGrid(x=True, y=True, alpha=0.3)
        self.plot_ang.setMouseEnabled(x=True, y=True)
        self.plot_ang.enableAutoRange()
        self._init_legend(self.plot_ang)

        layout.addWidget(self.plot_mag, stretch=1)
        layout.addWidget(self.plot_ang, stretch=1)

        self._mag_curves: dict = {}
        self._ang_curves: dict = {}
        self._vlines_mag: list = []   # InfiniteLine items on magnitude plot
        self._vlines_ang: list = []   # InfiniteLine items on angle plot
        self._show_vlines = False

    @staticmethod
    def _init_legend(pw: pg.PlotWidget):
        pw.addLegend(offset=(-10, 10), labelTextColor="#e0e0e0",
                     pen=pg.mkPen("#555"),
                     brush=pg.mkBrush(45, 45, 45, 200))

    @staticmethod
    def _rebuild_legend(pw: pg.PlotWidget, curves: dict):
        legend = pw.getPlotItem().legend
        if legend is not None:
            legend.clear()
            for curve in curves.values():
                name = curve.opts.get("name")
                if name:
                    legend.addItem(curve, name)

    def add_curve(self, ds: Dataset, gz: np.ndarray, gy: np.ndarray,
                  display_name: Optional[str] = None):
        t = ds.df["t"].to_numpy(dtype=float)
        mag = np.sqrt(gz ** 2 + gy ** 2)
        ang = np.degrees(np.arctan2(gy, gz))
        pen = pg.mkPen(color=ds.colour, width=1.5)
        mc = self.plot_mag.plot(t, mag, pen=pen, name=display_name)
        ac = self.plot_ang.plot(t, ang, pen=pen, name=display_name)
        self._mag_curves[ds.index] = mc
        self._ang_curves[ds.index] = ac

    def remove_curve(self, ds_index: int):
        mc = self._mag_curves.pop(ds_index, None)
        if mc is not None:
            self.plot_mag.removeItem(mc)
        ac = self._ang_curves.pop(ds_index, None)
        if ac is not None:
            self.plot_ang.removeItem(ac)
        self._rebuild_legend(self.plot_mag, self._mag_curves)
        self._rebuild_legend(self.plot_ang, self._ang_curves)

    def clear_all(self):
        self.plot_mag.clear()
        self.plot_ang.clear()
        self._mag_curves.clear()
        self._ang_curves.clear()
        self._clear_vlines()
        self._init_legend(self.plot_mag)
        self._init_legend(self.plot_ang)

    def enableAutoRange(self):
        self.plot_mag.enableAutoRange()
        self.plot_ang.enableAutoRange()

    def grab(self):
        return super().grab()

    # -- integration region vertical lines ---------------------------------

    def _clear_vlines(self):
        for vl in self._vlines_mag:
            self.plot_mag.removeItem(vl)
        self._vlines_mag.clear()
        for vl in self._vlines_ang:
            self.plot_ang.removeItem(vl)
        self._vlines_ang.clear()

    def set_integration_lines(self, time_pairs: list):
        """Draw vertical dotted lines at each (cut_start, cut_end) pair."""
        self._clear_vlines()
        if not self._show_vlines:
            return
        seen = set()
        for t_start, t_end in time_pairs:
            for t_val in (t_start, t_end):
                t_r = round(t_val, 6)
                if t_r in seen:
                    continue
                seen.add(t_r)
                pen = pg.mkPen(color=(255, 255, 100, 160), width=1.5,
                               style=QtCore.Qt.DashLine)
                vl_m = pg.InfiniteLine(pos=t_val, angle=90, pen=pen)
                vl_a = pg.InfiniteLine(pos=t_val, angle=90,
                                       pen=pg.mkPen(color=(255, 255, 100, 160),
                                                    width=1.5,
                                                    style=QtCore.Qt.DashLine))
                self.plot_mag.addItem(vl_m)
                self.plot_ang.addItem(vl_a)
                self._vlines_mag.append(vl_m)
                self._vlines_ang.append(vl_a)

    def toggle_lines(self, show: bool):
        self._show_vlines = show
        if not show:
            self._clear_vlines()

    def toggle_legends(self, show: bool):
        for pw in (self.plot_mag, self.plot_ang):
            legend = pw.getPlotItem().legend
            if legend is not None:
                legend.setVisible(show)


# ---------------------------------------------------------------------------
# Category Import Dialog  -- just asks for major category
# ---------------------------------------------------------------------------
class CategoryImportDialog(QtWidgets.QDialog):
    def __init__(self, current_dut: str = "Bur", parent=None):
        super().__init__(parent)
        self.setWindowTitle("Select Major Category")
        self.setMinimumWidth(300)
        layout = QtWidgets.QVBoxLayout(self)

        layout.addWidget(QtWidgets.QLabel(
            "Select the major category for the files you are about\n"
            "to import. Sub-categories will be detected automatically\n"
            "from filenames (e.g. \u2026-P1.csv, \u2026-N2.csv)."))
        layout.addSpacing(10)
        layout.addWidget(QtWidgets.QLabel("Major category:"))
        self.combo_major = QtWidgets.QComboBox()
        self.combo_major.addItems(MAJOR_CATEGORIES)
        layout.addWidget(self.combo_major)

        layout.addSpacing(6)
        layout.addWidget(QtWidgets.QLabel("Device Under Test (DUT):"))
        self.combo_dut = QtWidgets.QComboBox()
        self.combo_dut.addItems(DUT_TYPES)
        self.combo_dut.setCurrentText(current_dut)
        self.combo_dut.setToolTip(
            "Determines whether P1 data is time-shifted at import.\n"
            "Bur: P1 shifted +600 ms to align cuts.\n"
            "Drill / Craniotome: no shift applied.")
        layout.addWidget(self.combo_dut)

        layout.addSpacing(10)
        buttons = QtWidgets.QDialogButtonBox(
            QtWidgets.QDialogButtonBox.Ok | QtWidgets.QDialogButtonBox.Cancel)
        buttons.accepted.connect(self.accept)
        buttons.rejected.connect(self.reject)
        layout.addWidget(buttons)

    @property
    def major(self) -> str:
        return self.combo_major.currentText()

    @property
    def dut_type(self) -> str:
        return self.combo_dut.currentText()


# ---------------------------------------------------------------------------
# Properties Dialog  -- DUT type, global settings, per-dataset measurements
# ---------------------------------------------------------------------------
class PropertiesDialog(QtWidgets.QDialog):
    def __init__(self, datasets: dict,
                 cutting_speed: float, bur_diameter: float,
                 pre_dead_zone_s: float = 0.3,
                 post_dead_zone_s: float = 0.5,
                 cutting_distance: float = CUTTING_DISTANCE_MM,
                 dut_type: str = "Bur",
                 bone_thickness_mm: float = 7.0,
                 plunge_depth_mm: float = 10.0,
                 settling_duration_s: float = SETTLING_DURATION,
                 parent=None):
        super().__init__(parent)
        self.setWindowTitle("Properties")
        self.setMinimumSize(700, 520)
        self._datasets = datasets

        layout = QtWidgets.QVBoxLayout(self)

        # -- global settings --
        global_box = QtWidgets.QGroupBox("Global Settings (all datasets)")
        gl = QtWidgets.QFormLayout(global_box)

        self.combo_dut = QtWidgets.QComboBox()
        self.combo_dut.addItems(DUT_TYPES)
        self.combo_dut.setCurrentText(dut_type)
        gl.addRow("Device Under Test:", self.combo_dut)

        self.lbl_speed = QtWidgets.QLabel("Cutting speed:")
        self.spin_speed = QtWidgets.QDoubleSpinBox()
        self.spin_speed.setRange(1, 100000)
        self.spin_speed.setValue(cutting_speed)
        self.spin_speed.setDecimals(1)
        self.spin_speed.setSuffix(" mm/min")
        gl.addRow(self.lbl_speed, self.spin_speed)

        self.lbl_diameter = QtWidgets.QLabel("Bur nominal diameter:")
        self.spin_diameter = QtWidgets.QDoubleSpinBox()
        self.spin_diameter.setRange(0.1, 100)
        self.spin_diameter.setValue(bur_diameter)
        self.spin_diameter.setDecimals(2)
        self.spin_diameter.setSuffix(" mm")
        gl.addRow(self.lbl_diameter, self.spin_diameter)

        self.lbl_cut_distance = QtWidgets.QLabel("Cutting distance:")
        self.spin_cut_distance = QtWidgets.QDoubleSpinBox()
        self.spin_cut_distance.setRange(1.0, 10000.0)
        self.spin_cut_distance.setValue(cutting_distance)
        self.spin_cut_distance.setDecimals(1)
        self.spin_cut_distance.setSuffix(" mm")
        self.spin_cut_distance.setToolTip(
            "Length of the cutting stroke used for timing and efficiency "
            "calculations. Default: 120.0 mm.")
        gl.addRow(self.lbl_cut_distance, self.spin_cut_distance)

        # Drill-only: global plunge depth
        self.lbl_plunge = QtWidgets.QLabel("Plunge depth:")
        self.spin_plunge_depth = QtWidgets.QDoubleSpinBox()
        self.spin_plunge_depth.setRange(0.1, 1000.0)
        self.spin_plunge_depth.setValue(plunge_depth_mm)
        self.spin_plunge_depth.setDecimals(2)
        self.spin_plunge_depth.setSuffix(" mm")
        self.spin_plunge_depth.setToolTip(
            "Depth drilled per pass. Used as the feed distance and\n"
            "for the cylinder volume: V = π×(d/2)²×plunge_depth.")
        gl.addRow(self.lbl_plunge, self.spin_plunge_depth)

        self.spin_dead_zone = QtWidgets.QDoubleSpinBox()
        self.spin_dead_zone.setRange(0.0, 5.0)
        self.spin_dead_zone.setValue(post_dead_zone_s)
        self.spin_dead_zone.setDecimals(3)
        self.spin_dead_zone.setSuffix(" s")
        self.spin_dead_zone.setSingleStep(0.05)
        self.spin_dead_zone.setToolTip(
            "Time to skip at the start of the post-cut settling region\n"
            "before computing the gradient compensation reference value.\n"
            "Increase this if the force is still decaying just after the\n"
            "cut ends. Default: 0.500 s.")
        gl.addRow("Post-cut dead zone:", self.spin_dead_zone)

        self.spin_pre_dead_zone = QtWidgets.QDoubleSpinBox()
        self.spin_pre_dead_zone.setRange(0.0, 5.0)
        self.spin_pre_dead_zone.setValue(pre_dead_zone_s)
        self.spin_pre_dead_zone.setDecimals(3)
        self.spin_pre_dead_zone.setSuffix(" s")
        self.spin_pre_dead_zone.setSingleStep(0.05)
        self.spin_pre_dead_zone.setToolTip(
            "Time to exclude at the END of the pre-cut settling region\n"
            "(just before cut start) when computing the gradient\n"
            "compensation reference value. Default: 0.300 s.")
        gl.addRow("Pre-cut dead zone:", self.spin_pre_dead_zone)

        self.spin_settling = QtWidgets.QDoubleSpinBox()
        self.spin_settling.setRange(0.1, 30.0)
        self.spin_settling.setValue(settling_duration_s)
        self.spin_settling.setDecimals(2)
        self.spin_settling.setSuffix(" s")
        self.spin_settling.setSingleStep(0.25)
        self.spin_settling.setToolTip(
            "Duration of the settling window before and after the cut.\n"
            "Used to locate the reference samples for gradient compensation\n"
            "and to define the integration region limits.\n"
            "Increase if the force takes longer to stabilise. Default: 1.00 s.")
        gl.addRow("Settling duration:", self.spin_settling)

        layout.addWidget(global_box)

        # -- craniotome-specific settings (shown only in Craniotome mode) --
        self.crani_box = QtWidgets.QGroupBox("Craniotome Settings")
        crani_gl = QtWidgets.QFormLayout(self.crani_box)
        self.spin_bone_thickness = QtWidgets.QDoubleSpinBox()
        self.spin_bone_thickness.setRange(0.1, 200.0)
        self.spin_bone_thickness.setValue(bone_thickness_mm)
        self.spin_bone_thickness.setDecimals(2)
        self.spin_bone_thickness.setSuffix(" mm")
        self.spin_bone_thickness.setToolTip(
            "Thickness of the simulated bone sample.\n"
            "Used in craniotome volume:  V = diameter \u00d7 bone_thickness \u00d7 cutting_distance")
        crani_gl.addRow("Simulated bone thickness:", self.spin_bone_thickness)
        layout.addWidget(self.crani_box)

        # -- per-dataset groove width (Bur mode only) --
        self.per_dataset_widget = QtWidgets.QWidget()
        pd_layout = QtWidgets.QVBoxLayout(self.per_dataset_widget)
        pd_layout.setContentsMargins(0, 0, 0, 0)
        self.lbl_per_dataset = QtWidgets.QLabel(
            "Per-dataset average groove width:")
        pd_layout.addWidget(self.lbl_per_dataset)
        self.table = QtWidgets.QTableWidget()
        self.table.setColumnCount(4)
        self.table.setHorizontalHeaderLabels([
            "Dataset", "Category", "Sub-cat",
            "Avg Groove Width (mm)",
        ])
        header = self.table.horizontalHeader()
        header.setStretchLastSection(True)
        header.setSectionResizeMode(0, QtWidgets.QHeaderView.Stretch)

        self._ds_order = sorted(datasets.keys())
        self.table.setRowCount(len(self._ds_order))
        for row, ds_idx in enumerate(self._ds_order):
            ds = datasets[ds_idx]
            for col, text in enumerate(
                    [ds.label, ds.major_category, ds.sub_category]):
                item = QtWidgets.QTableWidgetItem(text)
                item.setFlags(item.flags() & ~QtCore.Qt.ItemIsEditable)
                self.table.setItem(row, col, item)
            txt = f"{ds.groove_width_mm:.3f}" \
                if ds.groove_width_mm is not None else ""
            self.table.setItem(row, 3, QtWidgets.QTableWidgetItem(txt))

        pd_layout.addWidget(self.table)
        layout.addWidget(self.per_dataset_widget, stretch=1)

        buttons = QtWidgets.QDialogButtonBox(
            QtWidgets.QDialogButtonBox.Ok | QtWidgets.QDialogButtonBox.Cancel)
        buttons.accepted.connect(self.accept)
        buttons.rejected.connect(self.reject)
        layout.addWidget(buttons)

        # -- wire up DUT type changes --
        self.combo_dut.currentIndexChanged.connect(self._on_dut_changed)
        self._on_dut_changed(self.combo_dut.currentIndex())

    def _on_dut_changed(self, dut_idx: int):
        dut = DUT_TYPES[dut_idx]
        is_drill = (dut == "Drill")
        is_crani = (dut == "Craniotome")
        is_bur   = (dut == "Bur")

        # Diameter label
        _diam_labels = {
            "Bur":        "Bur nominal diameter:",
            "Drill":      "Drill nominal diameter:",
            "Craniotome": "Craniotome nominal diameter:",
        }
        self.lbl_diameter.setText(_diam_labels.get(dut, "Nominal diameter:"))

        # Speed label
        self.lbl_speed.setText(
            "Plunge speed:" if is_drill else "Cutting speed:")
        self.spin_speed.setToolTip(
            "Feed rate into the material (axial plunge rate).\n"
            "Used with plunge depth to compute the cut time window."
            if is_drill else "")

        # Cutting distance label / visibility
        self.lbl_cut_distance.setText("Cutting distance:")
        self.lbl_cut_distance.setVisible(not is_drill)
        self.spin_cut_distance.setVisible(not is_drill)

        # Plunge depth row only for Drill
        self.lbl_plunge.setVisible(is_drill)
        self.spin_plunge_depth.setVisible(is_drill)

        # Dead zone / settling rows hidden for Drill (no gradient compensation)
        for w in (self.spin_dead_zone, self.spin_pre_dead_zone,
                  self.spin_settling):
            w.setEnabled(not is_drill)

        # Show/hide craniotome group
        self.crani_box.setVisible(is_crani)

        # Per-dataset groove width only for Bur
        self.per_dataset_widget.setVisible(is_bur)

    def get_global_values(self) -> tuple:
        """Returns (cutting_speed, bur_diameter, pre_dead_zone_s,
        post_dead_zone_s, cutting_distance_mm, dut_type, bone_thickness_mm,
        plunge_depth_mm, settling_duration_s)."""
        return (self.spin_speed.value(),
                self.spin_diameter.value(),
                self.spin_pre_dead_zone.value(),
                self.spin_dead_zone.value(),
                self.spin_cut_distance.value(),
                self.combo_dut.currentText(),
                self.spin_bone_thickness.value(),
                self.spin_plunge_depth.value(),
                self.spin_settling.value())

    def apply_measurements(self):
        """Save per-dataset groove widths back to Dataset objects (Bur only)."""
        dut = self.combo_dut.currentText()
        if dut != "Bur":
            return  # Drill and Craniotome use global values only
        for row, ds_idx in enumerate(self._ds_order):
            ds = self._datasets[ds_idx]
            item = self.table.item(row, 3)
            w_text = item.text().strip() if item else ""
            try:
                val = float(w_text) if w_text else None
            except ValueError:
                raise ValueError(
                    f"Invalid groove width for {ds.label}: '{w_text}'")
            ds.groove_width_mm = val


# ---------------------------------------------------------------------------
# Efficiency Results Dialog
# ---------------------------------------------------------------------------
class EfficiencyResultsDialog(QtWidgets.QDialog):
    def __init__(self, results: list, dut_type: str = "Bur", parent=None):
        super().__init__(parent)
        self.setWindowTitle("Cutting Performance Metrics")
        self.setMinimumSize(950, 350)
        layout = QtWidgets.QVBoxLayout(self)

        _width_lbl = {"Bur": "Width (mm)", "Drill": "Plunge (mm)",
                      "Craniotome": "BoneH (mm)"}
        cols = ["Dataset", "Category", "Sub",
                "Speed (mm/min)", _width_lbl.get(dut_type, "Meas. (mm)"),
                "Dia (mm)", "Volume (mm\u00b3)", "\u222bF\u00b7ds (N\u00b7mm)",
                "U (N/mm\u00b2)", "U (g/mm\u00b2)", "U (J/m\u00b3)", "\u03b7 (mm\u00b3/J)", "R (Fh/Fv)"]
        if dut_type == "Craniotome":
            cols.append("Avg Force (N)")
        table = QtWidgets.QTableWidget()
        table.setColumnCount(len(cols))
        table.setHorizontalHeaderLabels(cols)
        table.setRowCount(len(results))
        table.horizontalHeader().setStretchLastSection(True)
        table.setEditTriggers(QtWidgets.QAbstractItemView.NoEditTriggers)

        _keys = ["label", "major", "sub", "speed",
                 "width", "dia", "volume", "integral", "U", "U_g", "U_m3", "eta", "R"]
        if dut_type == "Craniotome":
            _keys.append("avg_force")
        for row, r in enumerate(results):
            for col, key in enumerate(_keys):
                if key == "U_g":
                    # Derive g/mm² from N/mm² on the fly
                    u_n = r.get("U")
                    val = u_n / G_TO_N if isinstance(u_n, float) else ""
                else:
                    val = r.get(key, "")
                if isinstance(val, float):
                    if key in ("U", "U_g"):
                        text = f"{val:.4f}"
                    elif key == "U_m3":
                        text = f"{val:.1f}"
                    elif key == "eta":
                        text = f"{val:.2f}"
                    elif key == "R":
                        text = f"{val:.4f}"
                    else:
                        text = f"{val:.3f}"
                else:
                    text = str(val)
                table.setItem(row, col, QtWidgets.QTableWidgetItem(text))

        layout.addWidget(table)

        # -- average SCE summary per major category --
        summary_layout = QtWidgets.QHBoxLayout()
        for major, colour in (("Coba", ( 60, 120, 255)),
                               ("Anspach", (255, 140, 0))):
            u_vals   = [r["U"]   for r in results
                        if r.get("major") == major and isinstance(r.get("U"),    float)]
            um3_vals = [r["U_m3"] for r in results
                        if r.get("major") == major and isinstance(r.get("U_m3"), float)]
            eta_vals = [r["eta"]  for r in results
                        if r.get("major") == major and isinstance(r.get("eta"),  float)]
            r_vals   = [r["R"]   for r in results
                        if r.get("major") == major and isinstance(r.get("R"),    float)]
            if u_vals:
                avg_u   = sum(u_vals)   / len(u_vals)
                avg_ug  = avg_u / G_TO_N
                avg_um3 = sum(um3_vals) / len(um3_vals) if um3_vals else float('nan')
                avg_eta = sum(eta_vals) / len(eta_vals) if eta_vals else float('nan')
                avg_r   = sum(r_vals)   / len(r_vals)   if r_vals   else float('nan')
                lbl = QtWidgets.QLabel(
                    f"<b>{major}</b>  avg U = {avg_u:.4f} N/mm\u00b2"
                    f"  ({avg_ug:.4f} g/mm\u00b2)"
                    f"  ({avg_um3:.1f} J/m\u00b3)"
                    f"  |  avg \u03b7 = {avg_eta:.2f} mm\u00b3/J"
                    f"  |  avg R = {avg_r:.4f}"
                    f"  <i>({len(u_vals)} dataset(s))</i>")
                cr, cg, cb = colour
                lbl.setStyleSheet(
                    f"color: rgb({cr},{cg},{cb}); font-size: 13px; "
                    "padding: 4px 10px;")
                summary_layout.addWidget(lbl)
        summary_layout.addStretch()
        layout.addLayout(summary_layout)

        close_btn = QtWidgets.QPushButton("Close")
        close_btn.clicked.connect(self.accept)
        layout.addWidget(close_btn, alignment=QtCore.Qt.AlignRight)


# ---------------------------------------------------------------------------
# Z / Y Axes Pop-up Window
# ---------------------------------------------------------------------------
class ZYAxesWindow(QtWidgets.QWidget):
    """Separate window showing Z-axis and Y-axis force plots with
    Measure and Tare functionality."""

    dataChanged = QtCore.pyqtSignal()   # emitted after tare -> main replots

    def __init__(self, analyzer):
        super().__init__()
        self._analyzer = analyzer
        self.setWindowTitle("Z / Y Axis Force Plots")
        self.resize(1300, 800)

        root = QtWidgets.QVBoxLayout(self)

        # -- Z row --
        z_row = QtWidgets.QHBoxLayout()
        self.plot_z = PickablePlot("z", title="Z-Axis Load Cell  (GZ)",
                                   y_label="Force (N)")
        self.info_z = self._make_info_panel("Z")
        z_row.addWidget(self.plot_z, stretch=1)
        z_row.addWidget(self.info_z["scroll"])
        root.addLayout(z_row, stretch=1)

        # -- Y row --
        y_row = QtWidgets.QHBoxLayout()
        self.plot_y = PickablePlot("y", title="Y-Axis Load Cell  (GY)",
                                   y_label="Force (N)")
        self.info_y = self._make_info_panel("Y")
        y_row.addWidget(self.plot_y, stretch=1)
        y_row.addWidget(self.info_y["scroll"])
        root.addLayout(y_row, stretch=1)

        # -- action bar --
        bar = QtWidgets.QHBoxLayout()
        self.btn_measure = QtWidgets.QPushButton("Measure \u0394 Force")
        self.btn_tare = QtWidgets.QPushButton("Tare (Set Zero)")
        self.btn_reset = QtWidgets.QPushButton("Reset Zoom")
        self.btn_cancel = QtWidgets.QPushButton("Cancel")
        self.btn_cancel.setEnabled(False)
        for b in (self.btn_measure, self.btn_tare, self.btn_reset,
                  self.btn_cancel):
            b.setMinimumHeight(32)
            bar.addWidget(b)
        root.addLayout(bar)

        self.lbl_status = QtWidgets.QLabel("")
        self.lbl_status.setStyleSheet("font-weight: bold;")
        self.lbl_status.setWordWrap(True)
        self.lbl_status.setMaximumHeight(40)
        root.addWidget(self.lbl_status)

        # -- connections --
        self.btn_measure.clicked.connect(self._enter_measure)
        self.btn_tare.clicked.connect(self._enter_tare)
        self.btn_reset.clicked.connect(self._reset_zoom)
        self.btn_cancel.clicked.connect(self._cancel_mode)
        self.plot_z.timePicked.connect(self._on_time_picked)
        self.plot_y.timePicked.connect(self._on_time_picked)

    # -- info panels -------------------------------------------------------

    @staticmethod
    def _make_info_panel(axis: str) -> dict:
        scroll = QtWidgets.QScrollArea()
        scroll.setWidgetResizable(True)
        scroll.setFixedWidth(250)
        scroll.setStyleSheet(
            "QScrollArea { border: 1px solid #555; background: #2d2d2d; }")
        container = QtWidgets.QWidget()
        layout = QtWidgets.QVBoxLayout(container)
        layout.setAlignment(QtCore.Qt.AlignTop)
        layout.setContentsMargins(6, 6, 6, 6)
        header = QtWidgets.QLabel(f"{axis}-Axis  \u0394 Force")
        header.setStyleSheet(
            "font-weight: bold; font-size: 13px; color: #e0e0e0;")
        layout.addWidget(header)
        layout.addStretch()
        scroll.setWidget(container)
        return {"scroll": scroll, "container": container, "layout": layout,
                "header": header, "result_labels": {}}

    def _update_info_panel(self, panel: dict, results: dict):
        for lbl in panel["result_labels"].values():
            panel["layout"].removeWidget(lbl)
            lbl.deleteLater()
        panel["result_labels"] = {}
        for ds_idx, info in results.items():
            r, g, b = info["colour"]
            lbl = QtWidgets.QLabel(info["text"])
            lbl.setWordWrap(True)
            lbl.setStyleSheet(
                f"color: rgb({r},{g},{b}); font-size: 12px; padding: 2px 0;")
            panel["layout"].insertWidget(
                panel["layout"].count() - 1, lbl)
            panel["result_labels"][ds_idx] = lbl

    def _clear_info_panels(self):
        for panel in (self.info_z, self.info_y):
            for lbl in panel["result_labels"].values():
                panel["layout"].removeWidget(lbl)
                lbl.deleteLater()
            panel["result_labels"] = {}

    # -- refresh -----------------------------------------------------------

    def refresh(self):
        """Re-plot all visible curves from the main analyzer."""
        self.plot_z.clear_all()
        self.plot_y.clear_all()
        a = self._analyzer
        visible = a._visible_categories()
        for ds in a._datasets.values():
            if (ds.major_category, ds.sub_category) not in visible:
                continue
            gz = a._compensated_array(ds, "GZ")
            gy = a._compensated_array(ds, "GY")
            dname = f"{ds.major_category} {ds.sub_category}: {ds.label}"
            self.plot_z.add_curve(ds, gz, dname)
            self.plot_y.add_curve(ds, gy, dname)

    # -- modes -------------------------------------------------------------

    def _enter_measure(self):
        if not self._analyzer._datasets:
            self.lbl_status.setText("Load a CSV first.")
            return
        self.plot_z.enter_pick_mode()
        self.plot_y.enter_pick_mode()
        self.btn_cancel.setEnabled(True)
        self.lbl_status.setText(
            "MEASURE: click two points on either graph \u2026")

    def _enter_tare(self):
        if not self._analyzer._datasets:
            self.lbl_status.setText("Load a CSV first.")
            return
        self.plot_z.enter_tare_mode()
        self.plot_y.enter_tare_mode()
        self.btn_cancel.setEnabled(True)
        self.lbl_status.setText(
            "TARE: click one point to zero ALL datasets (RAM only) \u2026")

    def _cancel_mode(self):
        self.plot_z.exit_pick_mode()
        self.plot_z.exit_tare_mode()
        self.plot_y.exit_pick_mode()
        self.plot_y.exit_tare_mode()
        self.btn_cancel.setEnabled(False)
        self.lbl_status.setText("")

    def _reset_zoom(self):
        self.plot_z.enableAutoRange()
        self.plot_y.enableAutoRange()

    # -- time picked -------------------------------------------------------

    def _on_time_picked(self, axis_id: str, t_val: float):
        plot = self.plot_z if axis_id == "z" else self.plot_y
        panel = self.info_z if axis_id == "z" else self.info_y
        axis_label = "Z" if axis_id == "z" else "Y"
        col = "GZ" if axis_id == "z" else "GY"

        if plot._tare_mode:
            self._do_tare(t_val, col, axis_label)
            return

        times = plot.picked_times
        if len(times) < 2:
            self.lbl_status.setText(
                f"MEASURE: Point 1 at t={t_val:.4f} s \u2014 "
                "now click Point 2 \u2026")
            return

        t1, t2 = times[0], times[1]
        results: dict = {}
        lines = []
        for ds in self._analyzer._datasets.values():
            if not self._analyzer._is_visible(ds):
                continue
            v1 = plot.value_at_time(ds.index, t1)
            v2 = plot.value_at_time(ds.index, t2)
            if v1 is not None and v2 is not None:
                delta = v2 - v1
                results[ds.index] = {
                    "label": ds.label,
                    "colour": ds.colour,
                    "text": (f"[{ds.major_category} {ds.sub_category}] "
                             f"{ds.label}\n"
                             f"  P1 (t={t1:.4f}s): {v1:.6f} N\n"
                             f"  P2 (t={t2:.4f}s): {v2:.6f} N\n"
                             f"  \u0394 = {delta:+.6f} N  "
                             f"(|\u0394| = {abs(delta):.6f} N)"),
                }
                lines.append(f"{ds.label}: \u0394={delta:+.6f} N")

        self._update_info_panel(panel, results)
        self.lbl_status.setText(
            f"{axis_label}-Axis  |  " + "  \u00b7  ".join(lines))

    def _do_tare(self, t_val: float, col: str, axis_label: str):
        offsets: dict = {}
        msg_lines = []
        for ds in self._analyzer._datasets.values():
            t_arr = ds.df["t"].to_numpy(dtype=float)
            idx = int(np.argmin(np.abs(t_arr - t_val)))
            offset = float(ds.df[col].iloc[idx])
            offsets[ds.index] = offset
            msg_lines.append(f"  {ds.label}: subtract {offset:.6f} N")

        reply = QtWidgets.QMessageBox.question(
            self, "Confirm Tare",
            f"Tare {axis_label}-axis at t \u2248 {t_val:.4f} s?\n\n"
            + "\n".join(msg_lines)
            + "\n\nRAM only \u2013 use Save CSV to export.",
            QtWidgets.QMessageBox.Yes | QtWidgets.QMessageBox.No)
        if reply != QtWidgets.QMessageBox.Yes:
            self._cancel_mode()
            return

        for ds in self._analyzer._datasets.values():
            ds.df[col] = ds.df[col] - offsets[ds.index]

        self._cancel_mode()
        self._clear_info_panels()
        self.lbl_status.setText(
            f"Tare applied: {axis_label}-axis zeroed at "
            f"t \u2248 {t_val:.4f} s  (RAM only).")
        self.dataChanged.emit()


# ---------------------------------------------------------------------------
# Main Window
# ---------------------------------------------------------------------------
class AnalyzerWindow(QtWidgets.QMainWindow):
    def __init__(self):
        super().__init__()
        self.setWindowTitle(f"{APP_TITLE}  v{APP_VERSION}")
        self.resize(1400, 900)

        self._datasets: dict = {}
        self._next_index = 0
        self._gradient_active = False
        self._gradient_use_min = False
        self._post_dead_zone_s = 0.5
        self._pre_dead_zone_s = 0.3
        self._cutting_speed_mmpm = 700.0
        self._bur_diameter_mm = 6.0
        self._cut_start_s = DEFAULT_CUT_START_S
        self._show_integration_lines = False
        self._showing_polar = False   # False = Z/Y view (default)
        self._selecting_cut_start = False
        self._cutting_distance_mm = CUTTING_DISTANCE_MM
        self._dut_type = "Bur"
        self._bone_thickness_mm = 8.0
        self._plunge_depth_mm = 6.0
        self._settling_duration_s = SETTLING_DURATION

        self._build_ui()
        self._connect_signals()

    # -- UI ----------------------------------------------------------------

    def _build_ui(self):
        central = QtWidgets.QWidget()
        self.setCentralWidget(central)
        root_layout = QtWidgets.QHBoxLayout(central)

        # ===== LEFT: plots + action bar =====
        left = QtWidgets.QVBoxLayout()

        # -- toolbar --
        toolbar = QtWidgets.QHBoxLayout()
        self.btn_open = QtWidgets.QPushButton("Add CSV(s) \u2026")
        self.btn_open.setMinimumWidth(120)
        self.btn_save_image = QtWidgets.QPushButton("Save Image \u2026")
        self.btn_save_image.setMinimumWidth(120)
        self.btn_properties = QtWidgets.QPushButton("Properties \u2026")
        self.btn_properties.setMinimumWidth(120)
        self.btn_toggle_view = QtWidgets.QPushButton("Show Mag/Angle")
        self.btn_toggle_view.setToolTip(
            "Toggle between Z/Y force plots and\n"
            "magnitude/angle (polar) plots.")
        self.btn_toggle_view.setMinimumWidth(130)
        self.btn_select_cut_start = QtWidgets.QPushButton(
            "Select Start of Cut")
        self.btn_select_cut_start.setToolTip(
            "Click on the graph to set the global cut-start time.\n"
            "P1 data is auto-shifted +600 ms to align with other cuts.")
        self.btn_select_cut_start.setMinimumWidth(140)
        self.lbl_cut_start = QtWidgets.QLabel(
            f"Cut start: {DEFAULT_CUT_START_S:.3f} s")
        self.lbl_cut_start.setStyleSheet(
            "color: #e0e0e0; font-weight: bold; padding: 0 6px;")
        toolbar.addWidget(self.btn_open)
        toolbar.addWidget(self.btn_save_image)
        toolbar.addWidget(self.btn_properties)
        toolbar.addWidget(self.btn_toggle_view)
        toolbar.addWidget(self.btn_select_cut_start)
        toolbar.addWidget(self.lbl_cut_start)
        toolbar.addStretch()
        left.addLayout(toolbar)

        # -- Stacked plot area: page 0 = Z/Y, page 1 = Polar --
        self.plot_stack = QtWidgets.QStackedWidget()

        # Page 0: Z / Y force plots with info panels
        zy_page = QtWidgets.QWidget()
        zy_layout = QtWidgets.QVBoxLayout(zy_page)
        zy_layout.setContentsMargins(0, 0, 0, 0)
        zy_layout.setSpacing(2)

        z_row = QtWidgets.QHBoxLayout()
        self.plot_z = PickablePlot("z", title="Z-Axis Load Cell  (GZ)",
                                   y_label="Force (N)")
        self.info_z = self._make_info_panel("Z")
        z_row.addWidget(self.plot_z, stretch=1)
        z_row.addWidget(self.info_z["scroll"])
        zy_layout.addLayout(z_row, stretch=1)

        y_row = QtWidgets.QHBoxLayout()
        self.plot_y = PickablePlot("y", title="Y-Axis Load Cell  (GY)",
                                   y_label="Force (N)")
        self.info_y = self._make_info_panel("Y")
        y_row.addWidget(self.plot_y, stretch=1)
        y_row.addWidget(self.info_y["scroll"])
        zy_layout.addLayout(y_row, stretch=1)

        # Z/Y action buttons
        zy_bar = QtWidgets.QHBoxLayout()
        self.btn_measure = QtWidgets.QPushButton("Measure \u0394 Force")
        self.btn_tare = QtWidgets.QPushButton("Tare (Set Zero)")
        self.btn_cancel_zy = QtWidgets.QPushButton("Cancel")
        self.btn_cancel_zy.setEnabled(False)
        for b in (self.btn_measure, self.btn_tare, self.btn_cancel_zy):
            b.setMinimumHeight(32)
            zy_bar.addWidget(b)
        zy_layout.addLayout(zy_bar)

        self.plot_stack.addWidget(zy_page)          # index 0

        # Page 1: Polar (magnitude + angle)
        self.plot_polar = PolarDualPlot()
        self.plot_stack.addWidget(self.plot_polar)   # index 1

        self.plot_stack.setCurrentIndex(0)  # Z/Y is default
        left.addWidget(self.plot_stack, stretch=1)

        # -- action bar --
        action_bar = QtWidgets.QHBoxLayout()
        self.btn_gradient = QtWidgets.QPushButton("Gradient Comp.")
        self.btn_gradient.setToolTip(
            "Apply automatic gradient compensation using\n"
            "settling-period averages or minima (RAM only).")
        self.btn_clear_gradient = QtWidgets.QPushButton("Clear Gradient")
        self.btn_clear_gradient.setEnabled(False)

        self.combo_grad_mode = QtWidgets.QComboBox()
        self.combo_grad_mode.addItems(["Average", "Minimum"])
        self.combo_grad_mode.setToolTip(
            "Choose whether to use the average or the minimum\n"
            "of the settling regions for gradient compensation.")
        self.combo_grad_mode.setFixedWidth(100)

        self.btn_efficiency = QtWidgets.QPushButton("Calc. Efficiency")
        self.btn_efficiency.setToolTip(
            "Calculate cutting efficiency for datasets with\n"
            "groove width set in Properties.")

        self.combo_eff_source = QtWidgets.QComboBox()
        self.combo_eff_source.addItems(["Y-Force Only", "Magnitude (Z+Y)", "Z-Force Only"])
        self.combo_eff_source.setToolTip(
            "Force source for the efficiency integral:\n"
            "  Y-Force Only  \u2014  uses |GY|\n"
            "  Magnitude (Z+Y) \u2014  uses sqrt(GZ\u00b2 + GY\u00b2)\n"
            "  Z-Force Only  \u2014  uses |GZ|")
        self.combo_eff_source.setFixedWidth(155)

        self.chk_lines = QtWidgets.QCheckBox("Show Int. Lines")
        self.chk_lines.setToolTip(
            "Show / hide vertical lines on the magnitude plot\n"
            "indicating the integration region for efficiency.")
        self.chk_lines.setStyleSheet("color: #e0e0e0;")

        self.chk_legends = QtWidgets.QCheckBox("Show Legends")
        self.chk_legends.setChecked(True)
        self.chk_legends.setToolTip("Show / hide the plot legends.")
        self.chk_legends.setStyleSheet("color: #e0e0e0;")

        self.btn_reset_view = QtWidgets.QPushButton("Reset Zoom")

        for b in (self.btn_gradient, self.btn_clear_gradient,
                  self.btn_efficiency, self.btn_reset_view):
            b.setMinimumHeight(32)
            action_bar.addWidget(b)

        action_bar.addWidget(self.combo_grad_mode)
        action_bar.addWidget(self.combo_eff_source)
        action_bar.addWidget(self.chk_lines)
        action_bar.addWidget(self.chk_legends)
        action_bar.addWidget(self.btn_reset_view)
        left.addLayout(action_bar)

        # -- status --
        self.lbl_status = QtWidgets.QLabel("")
        self.lbl_status.setStyleSheet("font-weight: bold;")
        self.lbl_status.setWordWrap(True)
        self.lbl_status.setMaximumHeight(48)
        left.addWidget(self.lbl_status)

        root_layout.addLayout(left, stretch=4)

        # ===== RIGHT: category filters + dataset list =====
        right = QtWidgets.QVBoxLayout()

        cat_box = QtWidgets.QGroupBox("Category Filters")
        cat_box.setStyleSheet(
            "QGroupBox { font-weight: bold; font-size: 13px; "
            "color: #e0e0e0; }")
        cat_layout = QtWidgets.QGridLayout(cat_box)
        self.category_checks: dict = {}
        for col_idx, major in enumerate(MAJOR_CATEGORIES):
            for row_idx, sub in enumerate(SUB_CATEGORIES):
                key = (major, sub)
                r, g, b = CATEGORY_COLOURS[key]
                cb = QtWidgets.QCheckBox(f"{major} {sub}")
                cb.setChecked(True)
                cb.setStyleSheet(f"color: rgb({r},{g},{b});")
                cat_layout.addWidget(cb, row_idx, col_idx)
                self.category_checks[key] = cb
        right.addWidget(cat_box)

        ds_header = QtWidgets.QLabel("Datasets")
        ds_header.setStyleSheet(
            "font-weight: bold; font-size: 14px; color: #e0e0e0;")
        right.addWidget(ds_header)

        self.ds_list = QtWidgets.QListWidget()
        self.ds_list.setStyleSheet(
            "QListWidget { background: #2d2d2d; border: 1px solid #555; }"
            "QListWidget::item { padding: 2px; }"
            "QListWidget::item:selected { background: #3a5070; }")
        self.ds_list.setMinimumWidth(200)
        right.addWidget(self.ds_list, stretch=1)

        btn_row = QtWidgets.QHBoxLayout()
        self.btn_remove = QtWidgets.QPushButton("Remove")
        self.btn_remove.setMinimumHeight(28)
        self.btn_remove_all = QtWidgets.QPushButton("Remove All")
        self.btn_remove_all.setMinimumHeight(28)
        btn_row.addWidget(self.btn_remove)
        btn_row.addWidget(self.btn_remove_all)
        right.addLayout(btn_row)

        self.btn_save_csv = QtWidgets.QPushButton("Save CSV \u2026")
        self.btn_save_csv.setToolTip(
            "Save the selected dataset\u2019s offset-corrected data.")
        self.btn_save_csv.setMinimumHeight(28)
        right.addWidget(self.btn_save_csv)

        self.btn_export_xlsx = QtWidgets.QPushButton("Export as XLSX \u2026")
        self.btn_export_xlsx.setToolTip(
            "Calculate performance metrics and export a summary\n"
            "spreadsheet grouped by DUT sample.\n"
            "Requires openpyxl (pip install openpyxl).")
        self.btn_export_xlsx.setMinimumHeight(28)
        right.addWidget(self.btn_export_xlsx)

        right_widget = QtWidgets.QWidget()
        right_widget.setLayout(right)
        right_widget.setFixedWidth(240)
        root_layout.addWidget(right_widget)

    # -- signals -----------------------------------------------------------

    def _connect_signals(self):
        self.btn_open.clicked.connect(self._open_csvs)
        self.btn_save_image.clicked.connect(self._save_image)
        self.btn_properties.clicked.connect(self._open_properties)
        self.btn_toggle_view.clicked.connect(self._toggle_plot_view)
        self.btn_select_cut_start.clicked.connect(self._start_cut_start_selection)
        self.btn_measure.clicked.connect(self._enter_measure)
        self.btn_tare.clicked.connect(self._enter_tare)
        self.btn_cancel_zy.clicked.connect(self._cancel_zy_mode)
        self.plot_z.timePicked.connect(self._on_zy_time_picked)
        self.plot_y.timePicked.connect(self._on_zy_time_picked)
        self.btn_remove.clicked.connect(self._remove_selected)
        self.btn_remove_all.clicked.connect(self._remove_all)
        self.btn_save_csv.clicked.connect(self._save_offset_corrected)
        self.btn_export_xlsx.clicked.connect(self._export_xlsx)
        self.btn_gradient.clicked.connect(self._apply_gradient)
        self.btn_clear_gradient.clicked.connect(self._clear_gradient)
        self.combo_grad_mode.currentIndexChanged.connect(
            self._on_grad_mode_changed)
        self.btn_efficiency.clicked.connect(self._calc_efficiency)
        self.chk_lines.stateChanged.connect(self._on_lines_toggled)
        self.chk_legends.stateChanged.connect(self._on_legends_toggled)
        self.btn_reset_view.clicked.connect(self._reset_zoom)

        for cb in self.category_checks.values():
            cb.stateChanged.connect(self._on_category_toggled)

    # -- category visibility -----------------------------------------------

    def _visible_categories(self) -> set:
        return {k for k, cb in self.category_checks.items() if cb.isChecked()}

    def _is_visible(self, ds: Dataset) -> bool:
        return (ds.major_category, ds.sub_category) in \
            self._visible_categories()

    def _on_category_toggled(self, _state):
        self._replot_all()

    # -- file loading (auto-categorise by filename) ------------------------

    def _open_csvs(self):
        # 1. Ask major category and DUT type
        cat_dlg = CategoryImportDialog(
            current_dut=self._dut_type, parent=self)
        if cat_dlg.exec_() != QtWidgets.QDialog.Accepted:
            return
        major = cat_dlg.major
        dut_type = cat_dlg.dut_type

        # Update global DUT type to match what was selected at import
        self._dut_type = dut_type

        # 2. File picker
        start_dir = ""
        if self._datasets:
            last = list(self._datasets.values())[-1]
            start_dir = str(last.path.parent)

        paths, _ = QtWidgets.QFileDialog.getOpenFileNames(
            self, "Add Testing Jig CSV(s)", start_dir,
            "CSV files (*.csv);;All files (*)")
        if not paths:
            return

        # 3. Auto-categorise
        added = 0
        for p in paths:
            stem = Path(p).stem
            m = _SUB_RE.search(stem)
            sub = m.group(1).upper() if m else "Uncategorized"
            if self._add_csv_data(Path(p), major, sub, dut_type):
                added += 1

        if added:
            self._replot_all()
            self._refresh_dataset_list()
            self._set_status(
                f"Added {added} file(s) to {major}.")

    def _add_csv_data(self, path: Path, major: str, sub: str,
                      dut_type: Optional[str] = None) -> bool:
        if dut_type is None:
            dut_type = self._dut_type
        for ds in self._datasets.values():
            if ds.path == path:
                self._set_status(f"Already loaded: {path.name}")
                return False
        try:
            df = pd.read_csv(path)
        except Exception as exc:
            QtWidgets.QMessageBox.critical(self, "Load Error", str(exc))
            return False

        required = {"t", "GY", "GZ"}
        if not required.issubset(set(df.columns)):
            QtWidgets.QMessageBox.critical(
                self, "Format Error",
                f"CSV must contain columns: {', '.join(sorted(required))}.\n"
                f"Found: {', '.join(df.columns)}")
            return False

        # P1 starts 600 ms earlier -- shift its time axis to align
        # (Bur mode only: drills and craniotomes all start at the same time)
        if sub == "P1" and dut_type == "Bur":
            df["t"] = df["t"] + P1_TIME_SHIFT_S

        # Convert raw gram readings to Newtons (1 g = 9.80665e-3 N).
        # The original CSV values are preserved on Save CSV by the inverse.
        df["GY"] = df["GY"] * G_TO_N
        df["GZ"] = df["GZ"] * G_TO_N

        idx = self._next_index
        self._next_index += 1
        colour = CATEGORY_COLOURS.get((major, sub), (200, 200, 200))
        label = path.stem

        ds = Dataset(path=path, label=label, df=df, colour=colour,
                     index=idx, major_category=major, sub_category=sub)
        self._datasets[idx] = ds
        return True

    # -- timing / compensation helpers -------------------------------------

    def _ds_timing(self, ds: Dataset) -> Optional[dict]:
        if self._dut_type == "Drill":
            # For drills the 'cut distance' is the plunge depth and the
            # speed is the plunge speed (stored in _cutting_speed_mmpm).
            return compute_timing(self._cut_start_s, self._cutting_speed_mmpm,
                                  self._plunge_depth_mm,
                                  self._settling_duration_s)
        return compute_timing(self._cut_start_s, self._cutting_speed_mmpm,
                              self._cutting_distance_mm,
                              self._settling_duration_s)

    def _compensated_array(self, ds: Dataset, col: str) -> np.ndarray:
        y_raw = ds.df[col].to_numpy(dtype=float)
        if not self._gradient_active or self._dut_type == "Drill":
            return y_raw
        timing = self._ds_timing(ds)
        if timing is None:
            return y_raw
        t_arr = ds.df["t"].to_numpy(dtype=float)
        return auto_compensate(y_raw, t_arr, timing,
                               use_min=self._gradient_use_min,
                               pre_dead_zone_s=self._pre_dead_zone_s,
                               post_dead_zone_s=self._post_dead_zone_s)

    def _efficiency_compensated_array(self, ds: Dataset,
                                      col: str) -> np.ndarray:
        y_raw = ds.df[col].to_numpy(dtype=float)
        if self._dut_type in ("Drill", "Craniotome"):
            return y_raw
        timing = self._ds_timing(ds)
        if timing is None:
            return y_raw
        t_arr = ds.df["t"].to_numpy(dtype=float)
        return auto_compensate(y_raw, t_arr, timing,
                               use_min=self._gradient_use_min,
                               pre_dead_zone_s=self._pre_dead_zone_s,
                               post_dead_zone_s=self._post_dead_zone_s)

    # -- plotting ----------------------------------------------------------

    def _add_curve(self, ds: Dataset):
        gz = self._compensated_array(ds, "GZ")
        gy = self._compensated_array(ds, "GY")
        dname = f"{ds.major_category} {ds.sub_category}: {ds.label}"
        self.plot_polar.add_curve(ds, gz, gy, dname)
        self.plot_z.add_curve(ds, gz, dname)
        self.plot_y.add_curve(ds, gy, dname)

    def _replot_all(self):
        self.plot_polar.clear_all()
        self.plot_z.clear_all()
        self.plot_y.clear_all()
        visible = self._visible_categories()
        for ds in self._datasets.values():
            if (ds.major_category, ds.sub_category) in visible:
                self._add_curve(ds)
        self._update_integration_lines()

    def _update_integration_lines(self):
        """Recompute and redraw integration-region lines on all plots."""
        pairs = []
        visible = self._visible_categories()
        seen_subs = set()
        for ds in self._datasets.values():
            if (ds.major_category, ds.sub_category) not in visible:
                continue
            if ds.sub_category in seen_subs:
                continue
            seen_subs.add(ds.sub_category)
            timing = self._ds_timing(ds)
            if timing is not None:
                pairs.append((timing["cut_start"], timing["cut_end"]))
        self.plot_polar.set_integration_lines(pairs)
        # Also draw on Z/Y plots if lines are enabled
        self._update_zy_vlines(pairs)

    def _update_zy_vlines(self, pairs: list):
        """Draw/clear integration lines on the Z and Y PickablePlots."""
        for plot in (self.plot_z, self.plot_y):
            for vl in getattr(plot, '_int_vlines', []):
                plot.removeItem(vl)
            plot._int_vlines = []
        if not self._show_integration_lines:
            return
        pen = pg.mkPen(color=(255, 255, 100, 160), width=1.5,
                       style=QtCore.Qt.DashLine)
        seen = set()
        for t_start, t_end in pairs:
            for t_val in (t_start, t_end):
                t_r = round(t_val, 6)
                if t_r in seen:
                    continue
                seen.add(t_r)
                for plot in (self.plot_z, self.plot_y):
                    vl = pg.InfiniteLine(pos=t_val, angle=90,
                                        pen=pg.mkPen(
                                            color=(255, 255, 100, 160),
                                            width=1.5,
                                            style=QtCore.Qt.DashLine))
                    plot.addItem(vl)
                    plot._int_vlines.append(vl)

    # -- dataset management ------------------------------------------------

    def _remove_selected(self):
        current = self.ds_list.currentItem()
        if current is None:
            self._set_status("Select a dataset to remove.")
            return
        ds_idx = current.data(QtCore.Qt.UserRole)
        ds = self._datasets.pop(ds_idx, None)
        if ds is None:
            return
        self.plot_polar.remove_curve(ds_idx)
        self.plot_z.remove_curve(ds_idx)
        self.plot_y.remove_curve(ds_idx)
        self._refresh_dataset_list()
        self._update_integration_lines()
        self._set_status(f"Removed: {ds.label}")

    def _remove_all(self):
        if not self._datasets:
            self._set_status("No datasets loaded.")
            return
        n = len(self._datasets)
        self._datasets.clear()
        self._next_index = 0
        self.plot_polar.clear_all()
        self.plot_z.clear_all()
        self.plot_y.clear_all()
        self._clear_info_panels()
        self._refresh_dataset_list()
        self._update_integration_lines()
        self._gradient_active = False
        self.btn_clear_gradient.setEnabled(False)
        self._set_status(f"Removed all {n} dataset(s).")

    def _refresh_dataset_list(self):
        self.ds_list.clear()
        for ds in self._datasets.values():
            r, g, b = ds.colour
            item = QtWidgets.QListWidgetItem(
                f"  \u25a0  [{ds.major_category} {ds.sub_category}] "
                f"{ds.label}")
            item.setForeground(QtGui.QColor(r, g, b))
            item.setData(QtCore.Qt.UserRole, ds.index)
            self.ds_list.addItem(item)

    # -- view toggle (Z/Y <-> Mag/Angle) --------------------------------

    def _toggle_plot_view(self):
        if self._showing_polar:
            self.plot_stack.setCurrentIndex(0)
            self.btn_toggle_view.setText("Show Mag/Angle")
            self._showing_polar = False
        else:
            self.plot_stack.setCurrentIndex(1)
            self.btn_toggle_view.setText("Show Z/Y Axes")
            self._showing_polar = True

    # -- Z/Y measure / tare ------------------------------------------------

    @staticmethod
    def _make_info_panel(axis: str) -> dict:
        scroll = QtWidgets.QScrollArea()
        scroll.setWidgetResizable(True)
        scroll.setFixedWidth(250)
        scroll.setStyleSheet(
            "QScrollArea { border: 1px solid #555; background: #2d2d2d; }")
        container = QtWidgets.QWidget()
        layout = QtWidgets.QVBoxLayout(container)
        layout.setAlignment(QtCore.Qt.AlignTop)
        layout.setContentsMargins(6, 6, 6, 6)
        header = QtWidgets.QLabel(f"{axis}-Axis  \u0394 Force")
        header.setStyleSheet(
            "font-weight: bold; font-size: 13px; color: #e0e0e0;")
        layout.addWidget(header)
        layout.addStretch()
        scroll.setWidget(container)
        return {"scroll": scroll, "container": container, "layout": layout,
                "header": header, "result_labels": {}}

    def _update_info_panel(self, panel: dict, results: dict):
        for lbl in panel["result_labels"].values():
            panel["layout"].removeWidget(lbl)
            lbl.deleteLater()
        panel["result_labels"] = {}
        for ds_idx, info in results.items():
            r, g, b = info["colour"]
            lbl = QtWidgets.QLabel(info["text"])
            lbl.setWordWrap(True)
            lbl.setStyleSheet(
                f"color: rgb({r},{g},{b}); font-size: 12px; padding: 2px 0;")
            panel["layout"].insertWidget(
                panel["layout"].count() - 1, lbl)
            panel["result_labels"][ds_idx] = lbl

    def _clear_info_panels(self):
        for panel in (self.info_z, self.info_y):
            for lbl in panel["result_labels"].values():
                panel["layout"].removeWidget(lbl)
                lbl.deleteLater()
            panel["result_labels"] = {}

    def _enter_measure(self):
        if not self._datasets:
            self._set_status("Load a CSV first.")
            return
        self.plot_z.enter_pick_mode()
        self.plot_y.enter_pick_mode()
        self.btn_cancel_zy.setEnabled(True)
        self._set_status(
            "MEASURE: click two points on either graph \u2026")

    def _enter_tare(self):
        if not self._datasets:
            self._set_status("Load a CSV first.")
            return
        self.plot_z.enter_tare_mode()
        self.plot_y.enter_tare_mode()
        self.btn_cancel_zy.setEnabled(True)
        self._set_status(
            "TARE: click one point to zero ALL datasets (RAM only) \u2026")

    def _cancel_zy_mode(self):
        self.plot_z.exit_pick_mode()
        self.plot_z.exit_tare_mode()
        self.plot_y.exit_pick_mode()
        self.plot_y.exit_tare_mode()
        self.btn_cancel_zy.setEnabled(False)
        self._selecting_cut_start = False
        self._set_status("")

    def _start_cut_start_selection(self):
        if not self._datasets:
            self._set_status("Load a CSV first.")
            return
        # Switch to Z/Y view if on polar
        if self._showing_polar:
            self._toggle_plot_view()
        self._selecting_cut_start = True
        self.plot_z.enter_pick_mode()
        self.plot_y.enter_pick_mode()
        self.btn_cancel_zy.setEnabled(True)
        self._set_status(
            "Click on either graph to set the start-of-cut time \u2026")

    def _on_zy_time_picked(self, axis_id: str, t_val: float):
        # -- cut-start selection mode takes priority --
        if self._selecting_cut_start:
            self._cut_start_s = t_val
            self._selecting_cut_start = False
            self._cancel_zy_mode()
            self.lbl_cut_start.setText(f"Cut start: {t_val:.3f} s")
            self._set_status(
                f"Start of cut set to {t_val:.4f} s  \u2014 "
                "all timing derived from this point.")
            self._replot_all()
            return

        plot = self.plot_z if axis_id == "z" else self.plot_y
        panel = self.info_z if axis_id == "z" else self.info_y
        axis_label = "Z" if axis_id == "z" else "Y"
        col = "GZ" if axis_id == "z" else "GY"

        if plot._tare_mode:
            self._do_tare(t_val, col, axis_label)
            return

        times = plot.picked_times
        if len(times) < 2:
            self._set_status(
                f"MEASURE: Point 1 at t={t_val:.4f} s \u2014 "
                "now click Point 2 \u2026")
            return

        t1, t2 = times[0], times[1]
        results: dict = {}
        lines = []
        for ds in self._datasets.values():
            if not self._is_visible(ds):
                continue
            v1 = plot.value_at_time(ds.index, t1)
            v2 = plot.value_at_time(ds.index, t2)
            if v1 is not None and v2 is not None:
                delta = v2 - v1
                results[ds.index] = {
                    "label": ds.label,
                    "colour": ds.colour,
                    "text": (f"[{ds.major_category} {ds.sub_category}] "
                             f"{ds.label}\n"
                             f"  P1 (t={t1:.4f}s): {v1:.6f} N\n"
                             f"  P2 (t={t2:.4f}s): {v2:.6f} N\n"
                             f"  \u0394 = {delta:+.6f} N  "
                             f"(|\u0394| = {abs(delta):.6f} N)"),
                }
                lines.append(f"{ds.label}: \u0394={delta:+.6f} N")

        self._update_info_panel(panel, results)
        self._set_status(
            f"{axis_label}-Axis  |  " + "  \u00b7  ".join(lines))

    def _do_tare(self, t_val: float, col: str, axis_label: str):
        offsets: dict = {}
        msg_lines = []
        for ds in self._datasets.values():
            t_arr = ds.df["t"].to_numpy(dtype=float)
            idx = int(np.argmin(np.abs(t_arr - t_val)))
            offset = float(ds.df[col].iloc[idx])
            offsets[ds.index] = offset
            msg_lines.append(f"  {ds.label}: subtract {offset:.6f} N")

        reply = QtWidgets.QMessageBox.question(
            self, "Confirm Tare",
            f"Tare {axis_label}-axis at t \u2248 {t_val:.4f} s?\n\n"
            + "\n".join(msg_lines)
            + "\n\nRAM only \u2013 use Save CSV to export.",
            QtWidgets.QMessageBox.Yes | QtWidgets.QMessageBox.No)
        if reply != QtWidgets.QMessageBox.Yes:
            self._cancel_zy_mode()
            return

        for ds in self._datasets.values():
            ds.df[col] = ds.df[col] - offsets[ds.index]

        self._cancel_zy_mode()
        self._clear_info_panels()
        self._set_status(
            f"Tare applied: {axis_label}-axis zeroed at "
            f"t \u2248 {t_val:.4f} s  (RAM only).")
        self._replot_all()

    # -- properties --------------------------------------------------------

    def _open_properties(self):
        if not self._datasets:
            self._set_status("Load CSV(s) first.")
            return
        dlg = PropertiesDialog(
            self._datasets, self._cutting_speed_mmpm,
            self._bur_diameter_mm,
            self._pre_dead_zone_s, self._post_dead_zone_s,
            self._cutting_distance_mm,
            self._dut_type,
            self._bone_thickness_mm,
            self._plunge_depth_mm,
            self._settling_duration_s,
            parent=self)
        if dlg.exec_() == QtWidgets.QDialog.Accepted:
            try:
                dlg.apply_measurements()
            except ValueError as exc:
                QtWidgets.QMessageBox.critical(
                    self, "Input Error", str(exc))
                return
            speed, dia, pre_dz, post_dz, cut_dist, dut, bone_t, plunge, \
                settling = dlg.get_global_values()
            self._cutting_speed_mmpm = speed
            self._bur_diameter_mm = dia
            self._pre_dead_zone_s = pre_dz
            self._post_dead_zone_s = post_dz
            self._cutting_distance_mm = cut_dist
            self._dut_type = dut
            self._bone_thickness_mm = bone_t
            self._plunge_depth_mm = plunge
            self._settling_duration_s = settling
            self._replot_all()
            self._set_status("Properties updated.")

    # -- gradient compensation ---------------------------------------------

    def _apply_gradient(self):
        if not self._datasets:
            self._set_status("Load a CSV first.")
            return
        self._gradient_use_min = (self.combo_grad_mode.currentIndex() == 1)
        self._gradient_active = True
        self.btn_clear_gradient.setEnabled(True)
        self._replot_all()
        mode_label = "minima" if self._gradient_use_min else "averages"
        self._set_status(
            f"Gradient compensation applied using settling-period "
            f"{mode_label} (RAM only).")

    def _clear_gradient(self):
        self._gradient_active = False
        self.btn_clear_gradient.setEnabled(False)
        self._replot_all()
        self._set_status("Gradient compensation cleared.")

    def _on_grad_mode_changed(self, _idx):
        if self._gradient_active:
            self._gradient_use_min = (
                self.combo_grad_mode.currentIndex() == 1)
            self._replot_all()
            mode_label = "minima" if self._gradient_use_min else "averages"
            self._set_status(
                f"Gradient mode changed to {mode_label}.")

    # -- integration lines toggle ------------------------------------------

    def _on_lines_toggled(self, state):
        self._show_integration_lines = bool(state)
        self.plot_polar.toggle_lines(self._show_integration_lines)
        self._update_integration_lines()

    def _on_legends_toggled(self, state):
        show = bool(state)
        self.plot_polar.toggle_legends(show)
        for plot in (self.plot_z, self.plot_y):
            legend = plot.getPlotItem().legend
            if legend is not None:
                legend.setVisible(show)

    # -- cutting efficiency ------------------------------------------------

    def _calc_efficiency(self):
        if not self._datasets:
            self._set_status("Load a CSV first.")
            return

        results = []
        skipped = 0
        for ds in self._datasets.values():
            # Per-dataset requirement check
            if self._dut_type == "Bur" and ds.groove_width_mm is None:
                skipped += 1
                continue

            timing = self._ds_timing(ds)
            if timing is None:
                skipped += 1
                continue

            gz = self._efficiency_compensated_array(ds, "GZ")
            gy = self._efficiency_compensated_array(ds, "GY")
            t_arr = ds.df["t"].to_numpy(dtype=float)

            i_start = int(np.argmin(np.abs(t_arr - timing["cut_start"])))
            i_end = int(np.argmin(np.abs(t_arr - timing["cut_end"])))
            if i_end <= i_start:
                skipped += 1
                continue

            gz_cut = gz[i_start:i_end + 1]
            gy_cut = gy[i_start:i_end + 1]
            src_idx = self.combo_eff_source.currentIndex()
            if src_idx == 1:
                f_eff = np.sqrt(gz_cut ** 2 + gy_cut ** 2)
            elif src_idx == 2:
                f_eff = np.abs(gz_cut)
            else:
                f_eff = np.abs(gy_cut)
            t_cut = t_arr[i_start:i_end + 1]
            dt = t_cut[-1] - t_cut[0]
            if dt <= 0:
                skipped += 1
                continue

            force_time_integral = float(np.trapezoid(f_eff, t_cut))

            # Volume and feed distance depend on DUT type
            if self._dut_type == "Drill":
                feed_dist = self._plunge_depth_mm
                volume = compute_drill_volume(self._bur_diameter_mm,
                                              self._plunge_depth_mm)
                display_width = self._plunge_depth_mm
            elif self._dut_type == "Craniotome":
                feed_dist = self._cutting_distance_mm
                volume = compute_craniotome_volume(
                    self._bur_diameter_mm,
                    self._bone_thickness_mm,
                    self._cutting_distance_mm)
                display_width = self._bone_thickness_mm
            else:  # Bur
                feed_dist = self._cutting_distance_mm
                volume = compute_groove_volume(self._bur_diameter_mm,
                                               ds.groove_width_mm,
                                               self._cutting_distance_mm)
                display_width = ds.groove_width_mm

            if volume is None or volume <= 0:
                skipped += 1
                continue

            feed_rate = feed_dist / dt
            force_dist_integral = force_time_integral * feed_rate
            # force_dist_integral is in N·mm (force in N, feed in mm)
            U = force_dist_integral / volume          # N/mm²
            U_m3 = U * 1e6                            # J/m³  (1 N/mm² = 1 MPa = 1e6 J/m³)
            U_mm3 = U * 1e-3                          # J/mm³ (1 N/mm² = 1e-3 J/mm³)
            eta = 1000.0 * volume / force_dist_integral  # mm³/J  (1 N·mm = 1e-3 J)

            mean_gy = float(np.mean(np.abs(gy_cut)))
            mean_gz = float(np.mean(np.abs(gz_cut)))
            R = mean_gy / mean_gz if mean_gz > 1e-12 else float('inf')

            avg_force = float(np.mean(f_eff)) if self._dut_type == "Craniotome" \
                else None

            results.append({
                "label": ds.label,
                "major": ds.major_category,
                "sub": ds.sub_category,
                "speed": self._cutting_speed_mmpm,
                "width": display_width,
                "dia": self._bur_diameter_mm,
                "volume": volume,
                "integral": force_dist_integral,
                "U": U,
                "U_m3": U_m3,
                "U_mm3": U_mm3,
                "eta": eta,
                "R": R,
                "avg_force": avg_force,
            })

        if not results:
            if self._dut_type == "Bur":
                hint = ("No datasets with valid groove width.  "
                        "Use Properties to enter values.")
            elif self._dut_type == "Drill":
                hint = ("No datasets with valid plunge depth.  "
                        "Use Properties to enter values.")
            else:
                hint = "No valid efficiency results (check Properties settings)."
            self._set_status(f"{hint}  ({skipped} skipped)")
            return

        # Activate gradient compensation on the plots so they reflect the
        # same compensated data that was used for the efficiency calculation.
        if self._dut_type not in ("Drill", "Craniotome") and not self._gradient_active:
            self._gradient_active = True
            self.btn_clear_gradient.setEnabled(True)
            self._replot_all()

        dlg = EfficiencyResultsDialog(results, self._dut_type, parent=self)
        dlg.exec_()
        msg = f"Efficiency calculated for {len(results)} dataset(s)"
        if skipped:
            msg += f", {skipped} skipped"
        self._set_status(msg + ".")

    # -- helpers -----------------------------------------------------------

    # Regex that parses the expected filename format:
    #   {optional_prefix}{YYYYMMDD_HHMMSS}_({SKU})-{SampleID}[-{SubCat}]
    # Bur/Craniotome example:  Data_20260409_092010_(S-6DC-G1)-S1-P2
    # Drill example:           Data_20260409_092010_(S-6DC-G1)-S1
    _FNAME_RE = re.compile(
        r"^.*?(?P<ts>\d{8}[_\-]\d{6})_\((?P<sku>[^)]+)\)-(?P<sid>S[\d.]+)"
        r"(?:-(?P<sub>P[1-4]|N[1-4]))?$",
        re.IGNORECASE,
    )

    def _compute_all_metrics(self) -> list:
        """Run the same calculation as _calc_efficiency and return results list.
        Datasets that cannot be computed (missing groove width, bad timing, etc.)
        are silently skipped; the caller decides what to do."""
        results = []
        for ds in self._datasets.values():
            if self._dut_type == "Bur" and ds.groove_width_mm is None:
                continue
            timing = self._ds_timing(ds)
            if timing is None:
                continue
            gz = self._efficiency_compensated_array(ds, "GZ")
            gy = self._efficiency_compensated_array(ds, "GY")
            t_arr = ds.df["t"].to_numpy(dtype=float)
            i_start = int(np.argmin(np.abs(t_arr - timing["cut_start"])))
            i_end   = int(np.argmin(np.abs(t_arr - timing["cut_end"])))
            if i_end <= i_start:
                continue
            gz_cut = gz[i_start:i_end + 1]
            gy_cut = gy[i_start:i_end + 1]
            src_idx = self.combo_eff_source.currentIndex()
            if src_idx == 1:
                f_eff = np.sqrt(gz_cut ** 2 + gy_cut ** 2)
            elif src_idx == 2:
                f_eff = np.abs(gz_cut)
            else:
                f_eff = np.abs(gy_cut)
            t_cut = t_arr[i_start:i_end + 1]
            dt = t_cut[-1] - t_cut[0]
            if dt <= 0:
                continue
            force_time_integral = float(np.trapezoid(f_eff, t_cut))
            if self._dut_type == "Drill":
                feed_dist   = self._plunge_depth_mm
                volume      = compute_drill_volume(self._bur_diameter_mm,
                                                   self._plunge_depth_mm)
            elif self._dut_type == "Craniotome":
                feed_dist   = self._cutting_distance_mm
                volume      = compute_craniotome_volume(
                    self._bur_diameter_mm,
                    self._bone_thickness_mm,
                    self._cutting_distance_mm)
            else:
                feed_dist   = self._cutting_distance_mm
                volume      = compute_groove_volume(self._bur_diameter_mm,
                                                    ds.groove_width_mm,
                                                    self._cutting_distance_mm)
            if volume is None or volume <= 0:
                continue
            feed_rate            = feed_dist / dt
            force_dist_integral  = force_time_integral * feed_rate
            U                    = force_dist_integral / volume
            U_mm3                = U * 1e-3
            avg_force = float(np.mean(f_eff)) if self._dut_type == "Craniotome" else None
            results.append({
                "label":     ds.label,
                "major":     ds.major_category,
                "sub":       ds.sub_category,
                "U":         U,
                "U_mm3":     U_mm3,
                "avg_force": avg_force,
            })
        return results

    def _export_xlsx(self):
        if not _OPENPYXL_AVAILABLE:
            QtWidgets.QMessageBox.critical(
                self, "Missing Dependency",
                "openpyxl is required for XLSX export.\n"
                "Install it with:  pip install openpyxl")
            return
        if not self._datasets:
            self._set_status("Load CSV(s) first.")
            return

        # Ask for a filename
        start_dir = ""
        if self._datasets:
            start_dir = str(list(self._datasets.values())[-1].path.parent)
        path, _ = QtWidgets.QFileDialog.getSaveFileName(
            self, "Export Performance Metrics as XLSX", start_dir,
            "Excel Workbook (*.xlsx);;All files (*)")
        if not path:
            return

        metrics = self._compute_all_metrics()
        if not metrics:
            QtWidgets.QMessageBox.warning(
                self, "No Data",
                "No metrics could be computed.\n"
                "Check Properties (groove widths, etc.) and try again.")
            return

        is_drill       = (self._dut_type == "Drill")
        is_craniotome  = (self._dut_type == "Craniotome")

        # ---- Parse filenames and group by (SKU, SampleID) ----------------
        groups: dict = {}        # (sku, sid) -> list of entry dicts
        fallback: list = []      # entries that didn't match the pattern

        for r in metrics:
            m = self._FNAME_RE.match(r["label"])
            if m:
                key = (m.group("sku"), m.group("sid"))
                entry = {
                    "sub":       (m.group("sub") or "").upper(),
                    "U_mm3":     r["U_mm3"],
                    "avg_force": r.get("avg_force"),
                    "_ts":       m.group("ts"),
                }
                groups.setdefault(key, []).append(entry)
            else:
                fallback.append(r)

        # Sort entries within each group by timestamp (earliest first)
        for key in groups:
            groups[key].sort(key=lambda e: e["_ts"])

        # ---- Build workbook -----------------------------------------------
        wb = openpyxl.Workbook()
        ws = wb.active
        ws.title = "SCE by Sample"

        hdr_font = Font(bold=True, color="FFFFFF")
        hdr_fill = PatternFill("solid", fgColor="1F4E79")
        avg_fill = PatternFill("solid", fgColor="2E75B6")
        avg_font = Font(bold=True, color="FFFFFF")
        centre   = Alignment(horizontal="center")

        # [$-409] forces US-English locale in Excel so the decimal separator
        # is always a period, regardless of the machine's regional settings.
        num_fmt  = "[$-409]0.000000"

        def _write_header(headers):
            for ci, h in enumerate(headers, start=1):
                c = ws.cell(row=1, column=ci, value=h)
                c.font = hdr_font
                c.fill = hdr_fill
                c.alignment = centre

        def _write_avg(row_idx, col, u_values):
            avg_val = sum(u_values) / len(u_values) if u_values else None
            c = ws.cell(row=row_idx, column=col, value=avg_val)
            if avg_val is not None:
                c.number_format = num_fmt
            c.fill = avg_fill
            c.font = avg_font

        if is_drill:
            # ---- Drill layout: one U column per cut (sorted by timestamp) -
            max_cuts = max((len(v) for v in groups.values()), default=1)
            headers = ["SKU", "Sample ID"]
            for i in range(1, max_cuts + 1):
                headers.append(f"Cut {i}  U (J/mm\u00b3)")
            headers.append("Avg U (J/mm\u00b3)")
            _write_header(headers)

            for row_idx, (key, entries) in enumerate(
                    sorted(groups.items()), start=2):
                sku, sid = key
                ws.cell(row=row_idx, column=1, value=sku)
                ws.cell(row=row_idx, column=2, value=sid)
                u_vals = []
                for cut_num, entry in enumerate(entries, start=1):
                    u_val = entry["U_mm3"]
                    c = ws.cell(row=row_idx, column=2 + cut_num, value=u_val)
                    c.number_format = num_fmt
                    u_vals.append(u_val)
                _write_avg(row_idx, 3 + max_cuts, u_vals)

        elif is_craniotome:
            # ---- Craniotome layout: one Avg Force column per sub-category -
            used_subs = set()
            for entries in groups.values():
                for e in entries:
                    if e["sub"]:
                        used_subs.add(e["sub"])
            _sub_order = [s for s in SUB_CATEGORIES
                          if s in used_subs and s != "Uncategorized"]

            headers = ["SKU", "Sample ID"]
            for sub in _sub_order:
                headers.append(f"{sub}  Avg Force (N)")
            headers.append("Avg Force (N)")
            _write_header(headers)

            for row_idx, (key, entries) in enumerate(
                    sorted(groups.items()), start=2):
                sku, sid = key
                ws.cell(row=row_idx, column=1, value=sku)
                ws.cell(row=row_idx, column=2, value=sid)
                # Map sub-cat -> avg_force (last entry wins if duplicated)
                sub_map = {e["sub"]: e["avg_force"] for e in entries if e["sub"]}
                f_vals = []
                for ci, sub in enumerate(_sub_order, start=3):
                    f_val = sub_map.get(sub)
                    if f_val is not None:
                        c = ws.cell(row=row_idx, column=ci, value=f_val)
                        c.number_format = num_fmt
                        f_vals.append(f_val)
                _write_avg(row_idx, 2 + len(_sub_order) + 1, f_vals)

        else:
            # ---- Bur layout: one U column per sub-category ---------------
            # Determine which sub-categories appear, in canonical order
            used_subs = set()
            for entries in groups.values():
                for e in entries:
                    if e["sub"]:
                        used_subs.add(e["sub"])
            _sub_order = [s for s in SUB_CATEGORIES
                          if s in used_subs and s != "Uncategorized"]

            headers = ["SKU", "Sample ID"]
            for sub in _sub_order:
                headers.append(f"{sub}  U (J/mm\u00b3)")
            headers.append("Avg U (J/mm\u00b3)")
            _write_header(headers)

            for row_idx, (key, entries) in enumerate(
                    sorted(groups.items()), start=2):
                sku, sid = key
                ws.cell(row=row_idx, column=1, value=sku)
                ws.cell(row=row_idx, column=2, value=sid)
                # Map sub-cat -> U value (last entry wins if duplicated)
                sub_map = {e["sub"]: e["U_mm3"] for e in entries if e["sub"]}
                u_vals = []
                for ci, sub in enumerate(_sub_order, start=3):
                    u_val = sub_map.get(sub)
                    if u_val is not None:
                        c = ws.cell(row=row_idx, column=ci, value=u_val)
                        c.number_format = num_fmt
                        u_vals.append(u_val)
                _write_avg(row_idx, 2 + len(_sub_order) + 1, u_vals)

        # ---- Fallback rows (unrecognised filenames) -----------------------
        if fallback:
            next_row = ws.max_row + 2
            ws.cell(row=next_row, column=1,
                    value="— Unmatched filenames (no pattern) —")
            next_row += 1
            for r in fallback:
                ws.cell(row=next_row, column=1, value=r["label"])
                ws.cell(row=next_row, column=2, value=r["sub"])
                val = r.get("avg_force") if is_craniotome else r["U_mm3"]
                c = ws.cell(row=next_row, column=3, value=val)
                c.number_format = num_fmt
                next_row += 1

        # ---- Auto-fit column widths --------------------------------------
        for col_cells in ws.columns:
            max_len = max(
                (len(str(c.value)) if c.value is not None else 0)
                for c in col_cells)
            ws.column_dimensions[
                col_cells[0].column_letter].width = min(max_len + 4, 32)

        try:
            wb.save(path)
            self._set_status(
                f"Exported: {Path(path).name}  "
                f"({len(groups)} sample(s), {len(metrics)} cut(s))")
        except Exception as exc:
            QtWidgets.QMessageBox.critical(
                self, "Export Error", f"Could not write file:\n{exc}")

    def _save_offset_corrected(self):
        current = self.ds_list.currentItem()
        if current is None:
            self._set_status("Select a dataset to save.")
            return
        ds_idx = current.data(QtCore.Qt.UserRole)
        ds = self._datasets.get(ds_idx)
        if ds is None:
            return
        default_name = ds.path.parent / f"{ds.path.stem}_offset_corrected.csv"
        path, _ = QtWidgets.QFileDialog.getSaveFileName(
            self, f"Save offset-corrected CSV \u2013 {ds.label}",
            str(default_name),
            "CSV files (*.csv);;All files (*)")
        if not path:
            return
        try:
            # Deconvert N → g so the saved file matches the original format.
            save_df = ds.df.copy()
            save_df["GY"] = save_df["GY"] / G_TO_N
            save_df["GZ"] = save_df["GZ"] / G_TO_N
            save_df.to_csv(path, index=False)
            self._set_status(f"Saved: {Path(path).name}")
        except Exception as exc:
            QtWidgets.QMessageBox.critical(
                self, "Save Error", f"Could not write file:\n{exc}")

    def _save_image(self):
        start_dir = ""
        if self._datasets:
            start_dir = str(
                list(self._datasets.values())[-1].path.parent)
        path, _ = QtWidgets.QFileDialog.getSaveFileName(
            self, "Save Plot Image", start_dir,
            "PNG Image (*.png);;JPEG Image (*.jpg *.jpeg)")
        if not path:
            return
        current = self.plot_stack.currentWidget()
        px = current.grab()
        if px.save(path):
            self._set_status(f"Image saved: {Path(path).name}")
        else:
            QtWidgets.QMessageBox.critical(
                self, "Save Error",
                f"Could not save image to:\n{path}")

    def _reset_zoom(self):
        self.plot_polar.enableAutoRange()
        self.plot_z.enableAutoRange()
        self.plot_y.enableAutoRange()

    def _set_status(self, msg: str):
        self.lbl_status.setText(msg)


# ---------------------------------------------------------------------------
# Entry point
# ---------------------------------------------------------------------------
def main():
    QtWidgets.QApplication.setAttribute(
        QtCore.Qt.AA_EnableHighDpiScaling, True)
    QtWidgets.QApplication.setAttribute(
        QtCore.Qt.AA_UseHighDpiPixmaps, True)

    app = QtWidgets.QApplication(sys.argv)
    app.setApplicationName(APP_TITLE)

    _icon_path = _resource_path("app_icon.ico")
    if Path(_icon_path).exists():
        app.setWindowIcon(QtGui.QIcon(_icon_path))

    # -- Dark theme --
    dark = QtGui.QPalette()
    _c = QtGui.QColor
    dark.setColor(QtGui.QPalette.Window,          _c(45,  45,  45))
    dark.setColor(QtGui.QPalette.WindowText,      _c(224, 224, 224))
    dark.setColor(QtGui.QPalette.Base,            _c(30,  30,  30))
    dark.setColor(QtGui.QPalette.AlternateBase,   _c(53,  53,  53))
    dark.setColor(QtGui.QPalette.ToolTipBase,     _c(30,  30,  30))
    dark.setColor(QtGui.QPalette.ToolTipText,     _c(224, 224, 224))
    dark.setColor(QtGui.QPalette.Text,            _c(224, 224, 224))
    dark.setColor(QtGui.QPalette.Button,          _c(58,  58,  58))
    dark.setColor(QtGui.QPalette.ButtonText,      _c(224, 224, 224))
    dark.setColor(QtGui.QPalette.BrightText,      _c(255, 255, 255))
    dark.setColor(QtGui.QPalette.Highlight,       _c(41,  121, 255))
    dark.setColor(QtGui.QPalette.HighlightedText, _c(255, 255, 255))
    dark.setColor(QtGui.QPalette.Link,            _c(100, 181, 246))
    dark.setColor(QtGui.QPalette.Disabled,
                  QtGui.QPalette.ButtonText, _c(110, 110, 110))
    dark.setColor(QtGui.QPalette.Disabled,
                  QtGui.QPalette.Text,       _c(110, 110, 110))
    app.setPalette(dark)
    app.setStyleSheet(
        "QToolTip { color: #e0e0e0; background-color: #2d2d2d; "
        "  border: 1px solid #555; }"
        "QMessageBox { background-color: #2d2d2d; }"
        "QPushButton { background-color: #3a3a3a; color: #e0e0e0; "
        "  border: 1px solid #555; border-radius: 4px; padding: 4px 10px; }"
        "QPushButton:hover { background-color: #4a4a4a; }"
        "QPushButton:pressed { background-color: #2a2a2a; }"
        "QPushButton:disabled { color: #6e6e6e; background-color: #333; }"
        "QComboBox { background-color: #3a3a3a; color: #e0e0e0; "
        "  border: 1px solid #555; border-radius: 4px; padding: 2px 6px; }"
        "QComboBox:hover { background-color: #4a4a4a; }"
        "QComboBox::drop-down { border: none; width: 18px; }"
        "QComboBox QAbstractItemView { background-color: #3a3a3a; "
        "  color: #e0e0e0; selection-background-color: #2979ff; "
        "  selection-color: #ffffff; border: 1px solid #555; }"
        "QDoubleSpinBox, QSpinBox { background-color: #3a3a3a; "
        "  color: #e0e0e0; border: 1px solid #555; border-radius: 4px; "
        "  padding: 2px 4px; }"
        "QDoubleSpinBox:disabled, QSpinBox:disabled { "
        "  color: #6e6e6e; background-color: #333; }"
        "QLineEdit { background-color: #3a3a3a; color: #e0e0e0; "
        "  border: 1px solid #555; border-radius: 4px; padding: 2px 4px; }"
        "QTableWidget { background-color: #2d2d2d; color: #e0e0e0; "
        "  gridline-color: #555; }"
        "QTableWidget QTableCornerButton::section { background: #3a3a3a; }"
        "QHeaderView::section { background-color: #3a3a3a; color: #e0e0e0; "
        "  border: 1px solid #555; padding: 3px; }"
        "QFileDialog { background-color: #2d2d2d; }"
        "QScrollBar:horizontal { background: #2a2a2a; height: 10px; "
        "  margin: 0; }"
        "QScrollBar::handle:horizontal { background: #555; "
        "  border-radius: 5px; min-width: 20px; }"
        "QScrollBar::handle:horizontal:hover { background: #6e6e6e; }"
        "QScrollBar::add-line:horizontal, "
        "  QScrollBar::sub-line:horizontal { width: 0; }"
        "QScrollBar:vertical { background: #2a2a2a; width: 10px; "
        "  margin: 0; }"
        "QScrollBar::handle:vertical { background: #555; "
        "  border-radius: 5px; min-height: 20px; }"
        "QScrollBar::handle:vertical:hover { background: #6e6e6e; }"
        "QScrollBar::add-line:vertical, "
        "  QScrollBar::sub-line:vertical { height: 0; }"
        "QScrollBar::add-page, QScrollBar::sub-page { background: none; }"
    )

    pg.setConfigOptions(antialias=True)
    pg.setConfigOption('background', '#2d2d2d')
    pg.setConfigOption('foreground', '#e0e0e0')

    win = AnalyzerWindow()
    win.show()
    sys.exit(app.exec_())


if __name__ == "__main__":
    main()
