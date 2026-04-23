"""
@file     drill_test_gui_pyqt.py
@brief    High-rate GUI logger/analyser for drill-performance tests using PyQtGraph.

@details  Designed for **1 ms telemetry** (≈ 1 000 fps) while remaining smooth
          during multi-hour runs. Uses PyQtGraph for high-performance real-time plotting.

          • Single modal dialog collects Test-ID, Burr-ID, Handpiece-ID,
            Operator on connect.
          • **Every UART frame** (1 ms) is written to JSONL format during collection
            → never drop raw data, optimized for streaming performance.
          • For live plots + Excel we decimate to 500 Hz (`REPORT_DECIM = 2`)
            and store data in **bounded deques**; memory & redraw time stay
            constant.
          • Four live panes:
              1. Temperature (°C) - MotorT only
              2. Load (g) - GY, GZ
              3. Acceleration (G, time domain)
              4. Acceleration FFT (magnitude)
          • FFT recomputed every second from the newest ≤ 4 096 decimated
            samples (≈ 8.2 s window @ 2 ms spacing).
          • On stop, generates Excel with metadata/metrics worksheets, converts
            JSONL to CSV, and creates static PNG plots for load cells and acceleration.
            Output: "Excel Report", "CSV Data", "Load Cell PNG", "Acceleration PNG", "FFT PNG".

@version  2025-12-11 Integrated CSV converter with PNG generation, removed IR/AM sensors
"""

from __future__ import annotations

###############################################################################
# Standard & 3rd-party imports                                                #
###############################################################################
import json
import queue
import threading
import time
import sys
import math
from collections import deque
from datetime import datetime
from pathlib import Path
from typing import Any, Dict, Tuple, Optional, List, TextIO

import numpy as np
import pandas as pd
import serial
import serial.tools.list_ports
from openpyxl import Workbook
from openpyxl.utils.dataframe import dataframe_to_rows
import csv

# For PNG generation
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt

# PyQt and PyQtGraph imports
from PyQt5.QtWidgets import (QApplication, QMainWindow, QVBoxLayout, QHBoxLayout,
                            QPushButton, QLabel, QComboBox, QDialog, QFormLayout,
                            QLineEdit, QDialogButtonBox, QWidget, QSplitter)
from PyQt5.QtCore import QTimer, Qt, pyqtSignal, QObject
from PyQt5.QtGui import QFont, QIcon, QPalette, QColor
import pyqtgraph as pg

# Application version
__version__ = "2.1.0-PyQtGraph"

###############################################################################
# CSV Conversion and PNG Generation Functions                                 #
###############################################################################

def convert_jsonl_to_csv(input_path: Path, output_path: Path) -> None:
    """Convert newline-delimited JSON (JSONL) to CSV.

    - Uses the keys from the first JSON object as the CSV header.
    - Subsequent rows only write those header fields (missing keys become empty).
    """
    with input_path.open('r', encoding='utf-8') as infile, output_path.open('w', newline='', encoding='utf-8') as outfile:
        writer = None
        header = None

        for line in infile:
            line = line.strip()
            if not line:
                continue

            obj = json.loads(line)

            if writer is None:
                header = list(obj.keys())
                writer = csv.DictWriter(outfile, fieldnames=header)
                writer.writeheader()

            # Write only the header columns, fill missing with empty strings
            row = {k: obj.get(k, "") for k in header}
            writer.writerow(row)


def plot_load_cells(input_path: Path, output_image: Path) -> None:
    """Stream the JSONL and render a static plot of GY/GZ over time.

    - Reads line-by-line to handle large files (≥1e6 rows).
    - Uses timestamp field `t` if present; otherwise, x-axis is row index.
    - Optionally downsamples uniformly when extremely large to keep image size reasonable.
    """
    x = []
    g1 = []
    g2 = []

    # Simple uniform stride downsampling target around ~100k points max
    target_points = 100_000
    total = 0

    # First pass: count lines to choose stride
    with input_path.open('r', encoding='utf-8') as f:
        for _ in f:
            total += 1
    stride = max(1, total // target_points) if total > target_points else 1

    # Second pass: collect data with stride
    idx = 0
    with input_path.open('r', encoding='utf-8') as f:
        for line in f:
            if not line.strip():
                idx += 1
                continue
            if (idx % stride) != 0:
                idx += 1
                continue
            obj = json.loads(line)
            # time
            xv = obj.get('t', idx)
            # loads
            g1v = obj.get('GY', None)
            g2v = obj.get('GZ', None)
            if g1v is None and g2v is None:
                idx += 1
                continue
            x.append(float(xv))
            g1.append(float(g1v) if g1v is not None else float('nan'))
            g2.append(float(g2v) if g2v is not None else float('nan'))
            idx += 1

    if not x:
        raise ValueError('No load cell data (G1/G2) found to plot')

    fig, ax = plt.subplots(figsize=(12, 6), dpi=300)
    ax.plot(x, g1, label='y-axis', color='#FFA040')  # GY (LC1) is y-axis
    ax.plot(x, g2, label='z-axis', color='#CC66FF')  # GZ (LC2) is z-axis
    ax.set_xlabel('Time (s)' if any(isinstance(v, float) for v in x[:10]) else 'Sample Index')
    ax.set_ylabel('Load (g)')
    ax.set_title('Load Cell Readings (Static)')
    ax.grid(True, which='both', alpha=0.3)
    ax.legend()
    fig.tight_layout()
    fig.savefig(output_image)
    plt.close(fig)


def _load_acc_series(input_path: Path) -> Tuple[np.ndarray, np.ndarray]:
    """Load full acceleration series (no downsampling).

    Returns (t, acc) where t is an array of timestamps if present (else empty),
    and acc is the acceleration array.
    """
    t_vals: List[float] = []
    acc_vals: List[float] = []

    with input_path.open('r', encoding='utf-8') as f:
        for idx, line in enumerate(f):
            if not line.strip():
                continue
            obj = json.loads(line)
            if 'ACC' not in obj:
                continue
            acc = obj['ACC']
            try:
                acc_f = float(acc)
            except (TypeError, ValueError):
                continue
            acc_vals.append(acc_f)
            # timestamp optional
            t_raw = obj.get('t', None)
            if t_raw is not None:
                try:
                    t_vals.append(float(t_raw))
                except (TypeError, ValueError):
                    # fallback to index if timestamp malformed
                    t_vals.append(float(idx))

    if not acc_vals:
        raise ValueError('No acceleration (ACC) data found')

    if t_vals and len(t_vals) == len(acc_vals):
        return np.asarray(t_vals, dtype=float), np.asarray(acc_vals, dtype=float)
    # No timestamps or mismatched length → return empty t
    return np.array([], dtype=float), np.asarray(acc_vals, dtype=float)


def plot_acc_series(t: np.ndarray, acc: np.ndarray, output_image: Path) -> None:
    x = t if t.size == acc.size and t.size > 0 else np.arange(acc.size, dtype=float)
    xlabel = 'Time (s)' if t.size == acc.size and t.size > 0 else 'Sample Index'

    fig, ax = plt.subplots(figsize=(12, 6), dpi=300)
    ax.plot(x, acc, label='ACC', color='#00CC6A', linewidth=0.8)
    ax.set_xlabel(xlabel)
    ax.set_ylabel('Acceleration (G)')
    ax.set_title('Acceleration (Static, No Downsampling)')
    ax.grid(True, which='both', alpha=0.3)
    ax.legend()
    fig.tight_layout()
    fig.savefig(output_image)
    plt.close(fig)


def plot_acc_fft(t: np.ndarray, acc: np.ndarray, output_image: Path, *, sample_rate_hint: float | None = None, log_x: bool = False) -> None:
    n = acc.size
    if n < 8:
        raise ValueError('Not enough ACC samples for FFT')

    if t.size == n and n > 1:
        diffs = np.diff(t.astype(float))
        # Use median dt for robustness
        dt = float(np.median(diffs)) if np.all(np.isfinite(diffs)) else None
    else:
        dt = None

    if dt is None or dt <= 0:
        if sample_rate_hint and sample_rate_hint > 0:
            dt = 1.0 / float(sample_rate_hint)
        else:
            # Fallback assuming 1 kHz if timing unavailable
            dt = 0.001

    # Detrend and window (Hanning), consistent with GUI
    window = np.hanning(n)
    y = (acc - float(np.mean(acc))) * window
    amps = np.abs(np.fft.rfft(y))
    amps *= 2.0 / np.sum(window)
    freqs = np.fft.rfftfreq(n, dt)

    fig, ax = plt.subplots(figsize=(12, 6), dpi=300)
    if log_x:
        ax.semilogx(freqs, amps, color='#4CA3FF', linewidth=0.8)
        ax.set_xscale('log')
    else:
        ax.plot(freqs, amps, color='#4CA3FF', linewidth=0.8)
    ax.set_xlabel('Frequency (Hz)')
    ax.set_ylabel('Magnitude')
    ax.set_title('Acceleration FFT (Full Sample Set)')
    ax.grid(True, which='both', alpha=0.3)
    fig.tight_layout()
    fig.savefig(output_image)
    plt.close(fig)


###############################################################################
# Axis helpers                                                                #
###############################################################################
class Pow10OnlyLogAxis(pg.AxisItem):
    """Axis that shows labels only at exact powers of 10 on a log-x plot.

    - Keeps gridlines (handled by PlotWidget.showGrid) for all ticks.
    - Suppresses tick text for non-10^n values to reduce clutter.
    """

    _SUP = {
        '-': '⁻', '0': '⁰', '1': '¹', '2': '²', '3': '³', '4': '⁴',
        '5': '⁵', '6': '⁶', '7': '⁷', '8': '⁸', '9': '⁹'
    }

    @classmethod
    def _int_to_superscript(cls, n: int) -> str:
        s = str(n)
        return ''.join(cls._SUP.get(ch, ch) for ch in s)

    def tickStrings(self, values, scale, spacing):  # type: ignore[override]
        labels: list[str] = []
        is_log = bool(getattr(self, 'logMode', False))

        if is_log:
            # In pyqtgraph log mode, tick values are exponents (log10 space)
            for v in values:
                if v is None or not np.isfinite(v):
                    labels.append("")
                    continue
                exp_rounded = int(np.round(v))
                if np.isclose(v, exp_rounded, rtol=0.0, atol=1e-6):
                    labels.append(f"10{self._int_to_superscript(exp_rounded)}")
                else:
                    labels.append("")
        else:
            # Linear axis: only label exact powers of 10 values
            for v in values:
                if v is None or not np.isfinite(v) or v <= 0:
                    labels.append("")
                    continue
                exp = np.log10(v)
                exp_rounded = int(np.round(exp))
                if np.isclose(v, 10 ** exp_rounded, rtol=1e-6, atol=0.0):
                    labels.append(f"10{self._int_to_superscript(exp_rounded)}")
                else:
                    labels.append("")
        return labels

###############################################################################
# Configuration constants                                                     #
###############################################################################
# When running as a PyInstaller .exe, __file__ lives in a temp folder that
# gets deleted on exit. Store persistent output in the user's AppData instead.
if getattr(sys, 'frozen', False):
    # Running as compiled .exe
    _app_data = Path.home() / 'AppData' / 'Local' / 'TestingJig'
    SCRIPT_DIR = _app_data
else:
    # Running as plain Python script
    SCRIPT_DIR = Path(__file__).parent.resolve()

TEMP_DIR = SCRIPT_DIR / "temp_logs"
REPORT_DIR = SCRIPT_DIR / "reports"
for _p in (TEMP_DIR, REPORT_DIR):
    _p.mkdir(parents=True, exist_ok=True)

BAUD_RATE = 921_600  # micro-controller side must match
TIMEOUT_S = 0.10  # 100 ms silence ⇒ end-of-test
POLL_MS = 10  # GUI polling cadence (ms)
REPORT_DECIM = 2  # keep 1 / N frames for plots & Excel
MAX_PLOT_SAMPLES = 11_000  # ≈ 22 s @ 2 ms/frame
MAX_WINDOW_S = 5.0  # seconds visible on screen
REDRAW_INTERVAL_S = 0.05  # 20 Hz full canvas draw (faster than matplotlib)
FFT_UPDATE_S = 1.0  # update FFT every second
FFT_MAX_SAMPLES = 4_096  # 4.1 s window @ 2 ms
SENSOR_KEYS: Tuple[str, ...] = (
    "MotorT",  # motor temperature (°C)
    "GY",      # load cell y-axis (g)
    "GZ",      # load cell z-axis (g)
    "ACC",     # scalar acceleration (G)
)

###############################################################################
# Serial reader thread – UART → JSONL strings                               #
###############################################################################
class SerialReader(threading.Thread):
    """High-performance background thread for decoding CSV frames from UART."""

    def __init__(self, port: str, out_q: "queue.Queue[str]") -> None:
        super().__init__(name="SerialReader", daemon=True)
        self._port = port
        self._q: "queue.Queue[str]" = out_q
        self._stop_evt = threading.Event()
        self._ser: Optional[serial.Serial] = None

    def run(self) -> None:
        """Main thread execution - opens serial port and parses CSV frames."""
        try:
            self._ser = serial.Serial(self._port, BAUD_RATE, timeout=0.05)
            self._ser.set_buffer_size(rx_size=8192, tx_size=1024)
        except (serial.SerialException, AttributeError) as exc:
            self._q.put(json.dumps({"error": f"OpenPort: {exc}"}))
            return

        buf = bytearray()
        error_count: int = 0
        max_errors: int = 10

        while not self._stop_evt.is_set():
            try:
                chunk: bytes = self._ser.read(512)
                if not chunk:
                    continue
                error_count = 0

            except serial.SerialException as exc:
                error_count += 1
                if error_count <= max_errors:
                    self._q.put(json.dumps({"error": f"SerialRead[{error_count}]: {exc}"}))
                if error_count >= max_errors:
                    break
                time.sleep(0.01)
                continue

            buf.extend(chunk)

            while True:
                line_end = buf.find(b'\n')
                if line_end == -1:
                    break

                line_bytes = buf[:line_end]
                buf = buf[line_end + 1:]

                try:
                    line_str = line_bytes.decode("utf-8", errors="replace").strip()
                    if line_str and ',' in line_str:
                        self._q.put(line_str)
                except UnicodeDecodeError:
                    pass

            if len(buf) > 4096:
                buf.clear()

        self._cleanup()

    def _cleanup(self) -> None:
        """Clean up serial connection resources."""
        if self._ser:
            try:
                self._ser.close()
            except serial.SerialException:
                pass
            finally:
                self._ser = None

    def stop(self) -> None:
        """Signal thread to terminate cleanly."""
        self._stop_evt.set()


###############################################################################
# Decimated, bounded ring buffer for plots & Excel                            #
###############################################################################
class DataRing:
    """Memory-efficient ring buffer with decimation for long-duration tests."""

    def __init__(self) -> None:
        self.times: deque[float] = deque(maxlen=MAX_PLOT_SAMPLES)
        self.data: Dict[str, deque[float]] = {
            k: deque(maxlen=MAX_PLOT_SAMPLES) for k in SENSOR_KEYS
        }
        self._frame_count: int = 0
        self._sample_count: int = 0
        self._nan_value: float = float("nan")

    def add_sample(self, ts: float, frame: Dict[str, Any]) -> None:
        """Add sample with automatic decimation and NaN padding."""
        self._frame_count += 1
        self._sample_count += 1

        if self._frame_count % REPORT_DECIM:
            return

        self.times.append(ts)

        for key in SENSOR_KEYS:
            try:
                value = float(frame.get(key, self._nan_value))
                if abs(value) > 1e6:
                    value = self._nan_value
            except (ValueError, TypeError):
                value = self._nan_value
            self.data[key].append(value)

    def to_dataframe(self) -> pd.DataFrame:
        """Convert ring buffer contents to pandas DataFrame."""
        if not self.times:
            return pd.DataFrame()

        times_array = np.array(list(self.times))
        data_dict = {key: np.array(list(values)) for key, values in self.data.items()}

        df = pd.DataFrame(data_dict, index=pd.Index(times_array, name="Time"))
        return df

    def get_statistics(self) -> Dict[str, Any]:
        """Get basic statistics about the ring buffer."""
        return {
            "total_frames_received": self._sample_count,
            "decimated_samples_stored": len(self.times),
            "buffer_utilization": len(self.times) / MAX_PLOT_SAMPLES if MAX_PLOT_SAMPLES > 0 else 0,
            "memory_efficient": len(self.times) < MAX_PLOT_SAMPLES,
        }


###############################################################################
# Metadata dialog                                                            #
###############################################################################
class MetadataDialog(QDialog):
    """Modal dialog for collecting test metadata before data acquisition."""

    FIELDS = ("Test ID", "Burr ID", "Handpiece ID", "Operator")

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setWindowTitle("Test Metadata")
        self.setModal(True)
        self.result_data = {}

        layout = QFormLayout()
        self.fields = {}

        for field in self.FIELDS:
            line_edit = QLineEdit()
            layout.addRow(field + ":", line_edit)
            self.fields[field] = line_edit

        buttons = QDialogButtonBox(QDialogButtonBox.Ok | QDialogButtonBox.Cancel)
        buttons.accepted.connect(self.accept)
        buttons.rejected.connect(self.reject)
        layout.addRow(buttons)

        self.setLayout(layout)

    def accept(self):
        """Collect data and close dialog."""
        self.result_data = {field: edit.text().strip()
                           for field, edit in self.fields.items()}
        super().accept()


###############################################################################
# Main application window                                                     #
###############################################################################
class DrillTestGUI(QMainWindow):
    """High-performance GUI application using PyQtGraph for real-time plotting."""

    def __init__(self):
        super().__init__()
        self.setWindowTitle(f"Drill Performance Test v{__version__} – PyQtGraph")
        self.setGeometry(100, 100, 1400, 900)

        # Runtime state
        self._reader: Optional[SerialReader] = None
        self._q: "queue.Queue[str]" = queue.Queue()
        self._ring: Optional[DataRing] = None
        self._tempfile: Optional[Path] = None
        self._tempfile_handle: Optional[TextIO] = None  # Keep file open for chunked writing
        self._pending_frames: List[str] = []  # Buffer frames for chunked writing
        self._chunk_size: int = 50  # Write every 50 frames
        self._test_running: bool = False
        self._last_rx: float = 0.0
        self._fft_freqs: Optional[np.ndarray] = None
        self._fft_amps: Optional[np.ndarray] = None
        self._metadata: Dict[str, str] = {k: "" for k in MetadataDialog.FIELDS}

        # Performance tracking
        self._frame_count: int = 0
        self._error_count: int = 0

        # Timing for STM32 timestamps
        self._t0_stm32: Optional[float] = None
        self._last_redraw_stm32: float = 0.0
        self._last_fft_stm32: float = 0.0
        self._last_label_update_stm32: float = 0.0

        # Latest live values for quick label updates
        self._latest_motorT: float = float("nan")

        # Setup GUI
        self._setup_ui()

        # Force window to stay on primary screen to maintain consistent DPI
        self._primary_screen = QApplication.primaryScreen()
        self._force_primary_screen()

        # Timer for polling serial queue
        self._timer = QTimer()
        self._timer.timeout.connect(self._poll_serial_queue)
        self._timer.start(POLL_MS)

        # Track which screen we're on to detect moves
        self._current_screen = None

    def moveEvent(self, event):
        """Detect when window moves to a different screen."""
        super().moveEvent(event)

        # Force window to stay on primary screen
        self._force_primary_screen()

        # Get the screen that contains the center of the window
        center_screen = QApplication.screenAt(self.geometry().center())

        # Also check which screen contains the majority of the window area
        window_rect = self.geometry()
        max_overlap = 0
        dominant_screen = None

        for screen in QApplication.screens():
            screen_rect = screen.geometry()
            overlap_rect = window_rect.intersected(screen_rect)
            overlap_area = overlap_rect.width() * overlap_rect.height()

            if overlap_area > max_overlap:
                max_overlap = overlap_area
                dominant_screen = screen

        # Use the dominant screen for DPI calculations
        if dominant_screen and dominant_screen != self._current_screen:
            self._current_screen = dominant_screen

            # If moving to external screen, force refresh immediately
            # If moving back to laptop screen, also refresh
            QTimer.singleShot(50, self._refresh_plot_geometry)
            QTimer.singleShot(150, self._refresh_plot_geometry)

    def _force_primary_screen(self):
        """Force window to stay within primary screen bounds."""
        if not self._primary_screen:
            return

        primary_geometry = self._primary_screen.geometry()
        window_geometry = self.geometry()

        # If window is outside primary screen, move it back
        if not primary_geometry.contains(window_geometry.center()):
            # Calculate new position within primary screen
            new_x = max(primary_geometry.left(),
                       min(window_geometry.left(),
                           primary_geometry.right() - window_geometry.width()))
            new_y = max(primary_geometry.top(),
                       min(window_geometry.top(),
                           primary_geometry.bottom() - window_geometry.height()))

            self.move(new_x, new_y)

            # Resize if necessary to fit
            if window_geometry.width() > primary_geometry.width():
                new_width = primary_geometry.width() - 100  # Leave some margin
                self.resize(new_width, window_geometry.height())

            if window_geometry.height() > primary_geometry.height():
                new_height = primary_geometry.height() - 100  # Leave some margin
                self.resize(self.width(), new_height)

    def keyPressEvent(self, event):
        """Handle keyboard shortcuts."""
        # Press 'R' to manually refresh/realign plot axes
        if event.key() == Qt.Key_R:
            if event.modifiers() & Qt.ShiftModifier:
                # Shift+R: Nuclear option - hide and show to force complete redraw
                self._nuclear_refresh()
                self._status_label.setText("Status: Complete refresh")
            else:
                # R: Standard refresh
                self._refresh_plot_geometry()
                self._status_label.setText("Status: Axes refreshed")
        else:
            super().keyPressEvent(event)

    def _refresh_plot_geometry(self):
        """Force plots to refresh their geometry and realign axes."""
        if not hasattr(self, '_temp_plot'):
            return

        plots = [self._temp_plot, self._load_plot, self._acc_plot, self._fft_plot]
        for plot in plots:
            # Get the plot item and view box
            plot_item = plot.getPlotItem()
            vb = plot_item.vb

            # Clear all axis picture caches and force regeneration
            for axis_name in ['left', 'bottom', 'right', 'top']:
                axis = plot.getAxis(axis_name)
                if axis:
                    # Clear the cached picture
                    if hasattr(axis, 'picture'):
                        axis.picture = None
                    # Force axis to recalculate its size and position
                    axis.setStyle(autoExpandTextSpace=True)
                    axis.update()

            # Clear the GraphicsView's item cache
            plot.viewport().update()

            # Reset view box geometry and trigger full recalc
            vb.updateGeometry()
            vb.updateViewRange()
            vb.update()

            # Force plot item layout recalculation
            plot_item.updateGeometry()
            plot_item.update()

            # Force the entire widget to redraw
            plot.update()
            plot.repaint()

        # Additional refresh for screen changes - force layout recalc
        self.updateGeometry()
        self.update()

    def _recreate_plots(self):
        """Completely recreate all plot widgets to fix axis alignment."""
        if not hasattr(self, '_temp_plot'):
            return

        # Store current data before recreating
        self._store_plot_data()

        # Find the plot area widget and recreate it
        central_widget = self.centralWidget()
        if not central_widget:
            return

        layout = central_widget.layout()
        if not layout:
            return

        # Find and remove the plot widget from layout
        plot_widget = None
        for i in range(layout.count()):
            item = layout.itemAt(i)
            if item and item.widget():
                # Check if this is our plot area widget
                if hasattr(item.widget(), 'layout') and item.widget().layout():
                    child_layout = item.widget().layout()
                    # Look for our plot widgets
                    for j in range(child_layout.count()):
                        child_item = child_layout.itemAt(j)
                        if child_item and child_item.widget():
                            if hasattr(child_item.widget(), '_temp_plot'):
                                plot_widget = item.widget()
                                break
                    if plot_widget:
                        break

        if plot_widget:
            # Remove the old plot widget
            layout.removeWidget(plot_widget)
            plot_widget.hide()
            plot_widget.deleteLater()

            # Create new plot area
            new_plot_widget = self._create_plot_area()
            layout.addWidget(new_plot_widget, 1)

            # Restore the stored data
            self._restore_plot_data()

            # Force layout update
            layout.update()
            self.update()
            QApplication.processEvents()

            self._status_label.setText("Status: Plots recreated for new screen")

    def _store_plot_data(self):
        """Store current plot data before recreation."""
        self._stored_plot_data = {}

        if not hasattr(self, '_temp_plot'):
            return

        plots = {
            'temp': self._temp_plot,
            'load': self._load_plot,
            'acc': self._acc_plot,
            'fft': self._fft_plot
        }

        for plot_name, plot in plots.items():
            plot_item = plot.getPlotItem()
            data_items = plot_item.listDataItems()
            plot_data = []

            for item in data_items:
                x_data, y_data = item.getData()
                pen = item.opts.get('pen', None)
                name = item.opts.get('name', None)
                plot_data.append({
                    'x': x_data.copy() if x_data is not None else None,
                    'y': y_data.copy() if y_data is not None else None,
                    'pen': pen,
                    'name': name
                })

            self._stored_plot_data[plot_name] = plot_data

    def _restore_plot_data(self):
        """Restore plot data after recreation."""
        if not hasattr(self, '_stored_plot_data') or not hasattr(self, '_temp_plot'):
            return

        plots = {
            'temp': self._temp_plot,
            'load': self._load_plot,
            'acc': self._acc_plot,
            'fft': self._fft_plot
        }

        for plot_name, plot in plots.items():
            if plot_name in self._stored_plot_data:
                plot_item = plot.getPlotItem()

                for data in self._stored_plot_data[plot_name]:
                    if data['x'] is not None and data['y'] is not None:
                        plot_item.plot(data['x'], data['y'], pen=data['pen'], name=data['name'])

    def _setup_ui(self):
        """Setup the user interface with PyQtGraph plots."""
        central_widget = QWidget()
        self.setCentralWidget(central_widget)

        # Main horizontal layout
        main_layout = QHBoxLayout(central_widget)

        # Control panel (left side)
        control_panel = self._create_control_panel()
        main_layout.addWidget(control_panel, 0)

        # Plot area (right side)
        plot_widget = self._create_plot_area()
        main_layout.addWidget(plot_widget, 1)

    def _create_control_panel(self) -> QWidget:
        """Create the control panel with connection controls."""
        panel = QWidget()
        panel.setMaximumWidth(200)
        layout = QVBoxLayout(panel)

        # Connection section
        layout.addWidget(QLabel("Connection"))

        self._port_combo = QComboBox()
        self._refresh_ports()
        layout.addWidget(self._port_combo)

        refresh_btn = QPushButton("Refresh")
        refresh_btn.clicked.connect(self._refresh_ports)
        layout.addWidget(refresh_btn)

        self._connect_btn = QPushButton("Connect")
        self._connect_btn.clicked.connect(self._toggle_connection)
        layout.addWidget(self._connect_btn)

        self._status_label = QLabel("Disconnected")
        self._status_label.setWordWrap(True)
        layout.addWidget(self._status_label)

        # Live quick-view labels positioned under status
        self._motor_temp_label = QLabel("Motor: — °C")
        layout.addWidget(self._motor_temp_label)

        layout.addStretch()  # Push everything to top
        return panel

    def _create_plot_area(self) -> QWidget:
        """Create the plot area with 4 PyQtGraph plots."""
        widget = QWidget()
        layout = QVBoxLayout(widget)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(5)

        # Create 4 plot widgets
        self._temp_plot = pg.PlotWidget(title="Temperature (°C)")
        self._load_plot = pg.PlotWidget(title="Load (g)")
        self._acc_plot = pg.PlotWidget(title="Acceleration (G)")
        # FFT plot with custom bottom axis showing only powers of 10 labels
        self._fft_plot = pg.PlotWidget(
            title="Acceleration FFT",
            axisItems={'bottom': Pow10OnlyLogAxis(orientation='bottom')}
        )

        # Configure plots
        plots = [self._temp_plot, self._load_plot, self._acc_plot, self._fft_plot]
        for plot in plots:
            plot.showGrid(x=True, y=True, alpha=0.3)
            plot.setLabel('bottom', 'Time', 's')
            # Only add legends on multi-trace plots (temperature, load)
            if plot in (self._temp_plot, self._load_plot):
                # Add a legend so users can identify traces
                # Note: Curves must be created with a 'name' parameter to appear here
                plot.addLegend()
                # Move legend to a dedicated column on the right side
                try:
                    pi = plot.getPlotItem()
                    legend = getattr(pi, 'legend', None)
                    if legend is not None:
                        # Move legend to a new right-hand column (col=3) outside axes/viewbox
                        legend.setParentItem(None)
                        pi.layout.addItem(legend, 1, 3)
                        # Ensure the viewbox column stretches and the legend column is fixed
                        pi.layout.setColumnStretchFactor(1, 1)
                        pi.layout.setColumnStretchFactor(3, 0)
                        # Reserve width so traces never collide with legend
                        # Temperature legend slightly further right than Load
                        legend_width = 300 if plot is self._temp_plot else 200
                        pi.layout.setColumnFixedWidth(3, legend_width)
                except Exception:
                    # Non-fatal: if reposition fails, legend stays inside the plot
                    # As a fallback, anchor legend to top-right inside the ViewBox
                    try:
                        if legend is not None:
                            legend.setParentItem(pi.vb)
                            legend.anchor((1, 0), (1, 0), offset=(-10, 10))
                    except Exception:
                        pass

    # Set FFT plot specifics
        self._fft_plot.setLogMode(True, False)
        self._fft_plot.setLabel('bottom', 'Frequency', 'Hz')
        self._fft_plot.setLabel('left', 'Magnitude')

        # Add plots to layout
        for plot in plots:
            layout.addWidget(plot)

        # Store plot curves
        self._curves = {}
        self._fft_curve = None

        return widget

    def _refresh_ports(self):
        """Refresh the list of available COM ports."""
        ports = [p.device for p in serial.tools.list_ports.comports()]
        self._port_combo.clear()
        self._port_combo.addItems(ports)

    def _toggle_connection(self):
        """Toggle serial connection."""
        if self._reader:
            self._disconnect()
        else:
            self._connect()

    def _connect(self):
        """Establish serial connection and show metadata dialog."""
        port = self._port_combo.currentText()
        if not port:
            self._status_label.setText("Select a COM port first")
            return

        # Launch reader thread
        self._q = queue.Queue()
        self._reader = SerialReader(port, self._q)
        self._reader.start()

        self._connect_btn.setText("Disconnect")
        self._status_label.setText(f"Connected → {port}")

        # Show metadata dialog
        dialog = MetadataDialog(self)
        if dialog.exec_() == QDialog.Accepted:
            self._metadata.update(dialog.result_data)

    def _disconnect(self):
        """Cleanly shut down serial connection."""
        if self._reader:
            self._reader.stop()
            self._reader.join(timeout=1.0)
            self._reader = None
        self._connect_btn.setText("Connect")
        self._status_label.setText("Disconnected")

    def _poll_serial_queue(self):
        """Main GUI polling loop - processes incoming data."""
        processed_frames = 0
        max_frames_per_poll = 500  # Increased to handle 1000 Hz data rates reliably

        while not self._q.empty() and processed_frames < max_frames_per_poll:
            try:
                raw = self._q.get_nowait()
            except queue.Empty:
                break

            processed_frames += 1

            if raw.startswith('{"error":'):
                try:
                    error_data = json.loads(raw)
                    self._error_count += 1
                    error_msg = error_data.get("error", "Unknown error")
                    self._status_label.setText(f"Error [{self._error_count}]: {error_msg}")
                except json.JSONDecodeError:
                    self._status_label.setText("Error: Malformed error message")
                continue

            try:
                # Parse CSV format: count,timestamp,motortemp,ir1,ir2,am1,am2,g1,g2,accel
                # We skip IR1,IR2,AM1,AM2 and only extract the fields we want
                parts = raw.strip().split(',')
                # Accept legacy 11-field frames (with G3) and new 10-field frames (without G3)
                if len(parts) not in (10, 11):
                    continue

                frame: Dict[str, Any] = {
                    "count": int(parts[0]),
                    "timestamp": int(parts[1]),
                    "MotorT": float(parts[2]),
                    # Skip parts[3]=IR1, parts[4]=IR2, parts[5]=AM1, parts[6]=AM2
                    "GY": float(parts[7]),  # Load cell y-axis
                    "GZ": float(parts[8]),  # Load cell z-axis
                }
                # Map ACC depending on field count; G3 may be present at parts[9]
                if len(parts) == 11:
                    # Format: count,timestamp,motortemp,ir1,ir2,am1,am2,g1,g2,g3,accel
                    frame["ACC"] = float(parts[10])  # ACC at position 10
                else:
                    # Format: count,timestamp,motortemp,ir1,ir2,am1,am2,g1,g2,accel  
                    frame["ACC"] = float(parts[9])   # ACC at position 9
                self._frame_count += 1
            except (ValueError, IndexError):
                continue

            now = time.perf_counter()
            self._last_rx = now

            if not self._test_running:
                self._start_test()

            try:
                stm32_timestamp = frame.get("timestamp", 0) / 1000.0
                self._process_frame(stm32_timestamp, frame)
            except Exception as e:
                print(f"Frame processing error: {e}")
                continue

        # End-of-test detection
        if self._test_running and (time.perf_counter() - self._last_rx) > TIMEOUT_S:
            try:
                self._finish_test()
            except Exception as e:
                print(f"Test finish error: {e}")
                self._status_label.setText(f"Test ended with errors: {e}")
                self._test_running = False

        # Update status periodically
        if self._test_running and self._frame_count % 1000 == 0:
            if self._ring:
                stats = self._ring.get_statistics()
                self._status_label.setText(
                    f"Recording...\nFrames: {self._frame_count}\n"
                    f"Stored: {stats['decimated_samples_stored']}\n"
                    f"Errors: {self._error_count}"
                )

    def _start_test(self):
        """Start a new test session."""
        self._test_running = True
        self._ring = DataRing()
        self._t0_stm32 = None
        self._last_label_update_stm32 = 0.0
        self._latest_motorT = float("nan")

        # Reset live labels at start of test
        self._motor_temp_label.setText("Motor: — °C")

        ts = datetime.now().strftime("%Y%m%d_%H%M%S")
        self._tempfile = TEMP_DIR / f"raw_{ts}.jsonl"
        
        # Open file handle for chunked writing to ensure every frame is captured
        self._tempfile_handle = self._tempfile.open("w", buffering=1, encoding="utf-8")
        self._pending_frames = []

        # Clear plots
        for plot in [self._temp_plot, self._load_plot, self._acc_plot, self._fft_plot]:
            plot.clear()

        self._curves.clear()
        self._fft_curve = None
        self._status_label.setText("Recording…")

    def _process_frame(self, ts: float, frame: Dict[str, Any]):
        """Process individual sensor data frame."""
        # Initialize test start time on first frame
        if self._t0_stm32 is None:
            self._t0_stm32 = ts
            self._last_redraw_stm32 = ts
            self._last_fft_stm32 = ts

        rel_t = ts - self._t0_stm32

        # Update latest values for quick-view labels
        self._latest_motorT = frame.get("MotorT", float("nan"))

        # Raw data logging with chunked writing to ensure every 1ms frame is captured
        if self._tempfile_handle:
            frame_json = json.dumps({"t": rel_t, **frame}) + "\n"
            self._pending_frames.append(frame_json)
            
            # Write in chunks to balance performance and data integrity
            if len(self._pending_frames) >= self._chunk_size:
                self._flush_pending_frames()

        # Decimated ring buffer
        if self._ring:
            self._ring.add_sample(rel_t, frame)

        # Throttled plot refresh
        if (ts - self._last_redraw_stm32) >= REDRAW_INTERVAL_S:
            self._update_plots()
            self._last_redraw_stm32 = ts

        # FFT refresh
        if (ts - self._last_fft_stm32) >= FFT_UPDATE_S:
            self._update_fft()
            self._last_fft_stm32 = ts

    def _flush_pending_frames(self):
        """Flush pending frames to file in chunks for reliable 1ms data capture."""
        if self._tempfile_handle and self._pending_frames:
            try:
                self._tempfile_handle.writelines(self._pending_frames)
                self._tempfile_handle.flush()  # Force write to disk
                self._pending_frames.clear()
            except (OSError, IOError) as e:
                print(f"Error writing data chunk: {e}")
                # Try to continue with next chunk rather than losing data

    def _update_plots(self):
        """Update all plots with new data - much faster with PyQtGraph!"""
        if not self._ring or not self._ring.times:
            # Still update labels if we have latest values
            self._update_live_labels()
            return

        times = np.array(list(self._ring.times))

        # Filter to only show the last MAX_WINDOW_S seconds
        if len(times) > 0:
            latest_time = times[-1]
            time_mask = times >= (latest_time - MAX_WINDOW_S)
            times = times[time_mask]
        else:
            return

        # Temperature plot
        temp_colors = ['#FF4C4C', '#4CA3FF', '#4CFF91', '#FFD700', '#CC88FF']
        temp_keys = ["MotorT"]
        # Compute a right-side margin in time so traces don't reach the very edge
        x_min = float(times[0])
        x_max = float(times[-1])
        x_window = max(x_max - x_min, 1e-3)
        right_pad = max(0.08 * x_window, 0.3)  # 8% of window or at least 0.3 s
        for i, key in enumerate(temp_keys):
            if key in self._ring.data and self._ring.data[key]:
                y_data = np.array(list(self._ring.data[key]))

                # Apply time filtering and remove NaN values
                y_data = y_data[time_mask]
                valid_mask = ~np.isnan(y_data)
                if np.any(valid_mask):
                    x_plot = times[valid_mask]
                    y_plot = y_data[valid_mask]

                    display_name = "Motor" if key == "MotorT" else key
                    if key not in self._curves:
                        self._curves[key] = self._temp_plot.plot(x_plot, y_plot,
                                                               pen=temp_colors[i], name=display_name)
                    else:
                        self._curves[key].setData(x_plot, y_plot)

        # Apply the same padded x-range to time-domain plots
        for plot in (self._temp_plot, self._load_plot, self._acc_plot):
            try:
                plot.setXRange(x_min, x_max + right_pad, padding=0)
            except Exception:
                pass
        # Load plot
        load_colors = ['#FFA040', '#CC66FF', '#00FFFF']
        load_keys = ["GY", "GZ"]
        for i, key in enumerate(load_keys):
            if key in self._ring.data and self._ring.data[key]:
                y_data = np.array(list(self._ring.data[key]))

                # Apply time filtering and remove NaN values
                y_data = y_data[time_mask]
                valid_mask = ~np.isnan(y_data)
                if np.any(valid_mask):
                    x_plot = times[valid_mask]
                    y_plot = y_data[valid_mask]

                    curve_key = f"load_{key}"
                    display_name = 'y' if key == 'GY' else ('z' if key == 'GZ' else key)
                    if curve_key not in self._curves:
                        self._curves[curve_key] = self._load_plot.plot(x_plot, y_plot,
                                                                     pen=load_colors[i], name=display_name)
                    else:
                        self._curves[curve_key].setData(x_plot, y_plot)

    # Acceleration plot
        if "ACC" in self._ring.data and self._ring.data["ACC"]:
            y_data = np.array(list(self._ring.data["ACC"]))

            # Apply time filtering and remove NaN values
            y_data = y_data[time_mask]
            valid_mask = ~np.isnan(y_data)
            if np.any(valid_mask):
                x_plot = times[valid_mask]
                y_plot = y_data[valid_mask]

                if "ACC" not in self._curves:
                    self._curves["ACC"] = self._acc_plot.plot(x_plot, y_plot,
                                                            pen='#00CC6A', name="Acc")
                else:
                    self._curves["ACC"].setData(x_plot, y_plot)

        # Update the quick-view live labels once per redraw
        self._update_live_labels()

    def _update_fft(self):
        """Update FFT plot."""
        if not self._ring or not self._ring.data["ACC"]:
            return

        try:
            y = np.array(list(self._ring.data["ACC"]))[-FFT_MAX_SAMPLES:]
            if y.size < 32:
                return

            valid_mask = ~np.isnan(y)
            if not np.any(valid_mask):
                return

            y_clean = y[valid_mask]
            if y_clean.size < 32:
                return

            window = np.hanning(y_clean.size)
            y_windowed = (y_clean - np.mean(y_clean)) * window

            times = np.array(list(self._ring.times))[-y.size:]
            if times.size < 2:
                dt = 0.002
            else:
                dt = np.median(np.diff(times[valid_mask])) or 0.002

            freqs = np.fft.rfftfreq(y_windowed.size, dt)
            fft_complex = np.fft.rfft(y_windowed)
            amps = np.abs(fft_complex)
            amps *= 2.0 / np.sum(window)

            if self._fft_curve is None:
                # Name provided so it shows up in the legend
                self._fft_curve = self._fft_plot.plot(freqs, amps, pen='#4CA3FF', name='Acc FFT')
            else:
                self._fft_curve.setData(freqs, amps)

            self._fft_freqs = freqs
            self._fft_amps = amps

        except Exception as e:
            print(f"FFT update error: {e}")

    def _finish_test(self):
        """Stop acquisition and generate Excel report, CSV file, and PNG plots."""
        self._test_running = False
        
        # Ensure all pending frames are written to disk before finishing
        self._flush_pending_frames()
        if self._tempfile_handle:
            try:
                self._tempfile_handle.close()
            except (OSError, IOError):
                pass
            finally:
                self._tempfile_handle = None
        
        self._status_label.setText("Analysis…")

        if not self._ring:
            self._status_label.setText("No data captured")
            return

        df = self._ring.to_dataframe()
        metrics = self._compute_metrics(df)

        ts = datetime.now().strftime("%Y%m%d_%H%M%S")
        # Sanitize filename by replacing invalid characters
        fname_id = (self._metadata["Test ID"] or "noID")
        # Replace problematic characters with safe alternatives
        for char in ['/', '\\', ':', '*', '?', '"', '<', '>', '|', ' ']:
            fname_id = fname_id.replace(char, '_')
        
        # Generate Excel report
        excel_filename = REPORT_DIR / f"Report_{ts}_{fname_id}.xlsx"
        self._save_excel(df, metrics, excel_filename)

        # Convert JSONL to CSV and generate PNGs if we have the temp file
        if self._tempfile and self._tempfile.exists():
            try:
                self._status_label.setText("Converting to CSV and generating plots…")
                print(f"Debug: Converting JSONL {self._tempfile} to CSV...")
                
                # Generate CSV file
                csv_filename = REPORT_DIR / f"Data_{ts}_{fname_id}.csv"
                convert_jsonl_to_csv(self._tempfile, csv_filename)
                print(f"Debug: CSV conversion complete: {csv_filename}")
                
                # Generate PNG plots
                load_png = REPORT_DIR / f"LoadCells_{ts}_{fname_id}.png"
                acc_png = REPORT_DIR / f"Acceleration_{ts}_{fname_id}.png"
                fft_png = REPORT_DIR / f"AccelerationFFT_{ts}_{fname_id}.png"
                
                # Load cell plot
                try:
                    plot_load_cells(self._tempfile, load_png)
                    print(f"Debug: Load cell plot generated: {load_png}")
                except Exception as e:
                    print(f"Warning: Could not generate load cell plot: {e}")
                
                # Acceleration plots
                try:
                    t_vals, acc_vals = _load_acc_series(self._tempfile)
                    
                    # Time series plot
                    plot_acc_series(t_vals, acc_vals, acc_png)
                    print(f"Debug: Acceleration plot generated: {acc_png}")
                    
                    # FFT plot (with log-x axis)
                    plot_acc_fft(t_vals, acc_vals, fft_png, sample_rate_hint=1000.0, log_x=True)
                    print(f"Debug: FFT plot generated: {fft_png}")
                    
                except Exception as e:
                    print(f"Warning: Could not generate acceleration plots: {e}")
                
                self._status_label.setText(f"Complete → Excel: {excel_filename.name}, CSV: {csv_filename.name}, PNGs generated")
                
            except Exception as e:
                print(f"Error during CSV/PNG generation: {e}")
                import traceback
                traceback.print_exc()
                self._status_label.setText(f"Excel saved → {excel_filename.name} (CSV/PNG failed)")
        else:
            print(f"Debug: Tempfile check failed - _tempfile: {self._tempfile}, exists: {self._tempfile.exists() if self._tempfile else 'N/A'}")
            self._status_label.setText(f"Excel saved → {excel_filename.name}")

    @staticmethod
    def _compute_metrics(df: pd.DataFrame) -> Dict[str, Any]:
        """Compute comprehensive test metrics."""
        m: Dict[str, Any] = {}

        try:
            # Load cell metrics
            for key in ("GY", "GZ"):
                if key in df.columns and not df[key].isna().all():
                    valid_data = df[key].dropna()
                    if len(valid_data) > 0:
                        m[f"Max_{key}"] = float(valid_data.max())
                        m[f"Min_{key}"] = float(valid_data.min())
                        m[f"Mean_{key}"] = float(valid_data.mean())
                        m[f"Std_{key}"] = float(valid_data.std())

                        if len(df.index) > 1:
                            time_vals = df.index.values
                            data_vals = df[key].fillna(0).values
                            m[f"Integ_{key}"] = float(np.trapezoid(data_vals, x=time_vals))

            # Temperature analysis
            if "MotorT" in df.columns and not df["MotorT"].isna().all():
                temp_data = df["MotorT"].dropna()
                if len(temp_data) > 0:
                    m["Max_MotorT"] = float(temp_data.max())
                    m["Min_MotorT"] = float(temp_data.min())
                    m["Mean_MotorT"] = float(temp_data.mean())
                    m["ΔMotorT"] = float(temp_data.max() - temp_data.min())

                    if len(temp_data) > 10:
                        time_diff = df.index[-1] - df.index[0]
                        if time_diff > 0:
                            m["TempRiseRate"] = float(m["ΔMotorT"] / time_diff)

            # Acceleration analysis
            if "ACC" in df.columns and len(df) > 10:
                acc_data = df["ACC"].fillna(0)
                sig = acc_data.values

                m["RMS_ACC"] = float(np.sqrt(np.mean(sig**2)))
                m["Peak_ACC"] = float(np.max(np.abs(sig)))
                m["Mean_ACC"] = float(np.mean(sig))
                m["Std_ACC"] = float(np.std(sig))

                if len(df.index) > 1:
                    dt = float(df.index[1] - df.index[0])
                    if dt > 0:
                        windowed_sig = sig * np.hanning(len(sig))
                        freqs = np.fft.rfftfreq(len(windowed_sig), dt)
                        fft_vals = np.abs(np.fft.rfft(windowed_sig))

                        if len(fft_vals) > 1:
                            peak_idx = np.argmax(fft_vals[1:]) + 1
                            m["PeakFreq_ACC"] = float(freqs[peak_idx])
                            m["PeakAmp_ACC"] = float(fft_vals[peak_idx])

                            if np.sum(fft_vals) > 0:
                                m["SpectralCentroid_ACC"] = float(
                                    np.sum(freqs * fft_vals) / np.sum(fft_vals)
                                )

            # Overall test metrics
            if len(df) > 0:
                m["TestDuration"] = float(df.index[-1] - df.index[0]) if len(df.index) > 1 else 0.0
                m["SampleCount"] = len(df)
                m["SampleRate"] = (
                    float(len(df) / m["TestDuration"]) if m["TestDuration"] > 0 else 0.0
                )

        except Exception as e:
            m["MetricsError"] = str(e)
            print(f"Error computing metrics: {e}")

        return m

    def _save_excel(self, df: pd.DataFrame, metrics: Dict[str, Any], filename: Path):
        """Save test data to Excel."""
        try:
            wb = Workbook()

            # Summary sheet
            ws = wb.active
            if ws is not None:
                ws.title = "Summary"
                ws.append(["Field", "Value", "Unit/Description"])

                ws.append(["=== TEST METADATA ===", "", ""])
                for k, v in self._metadata.items():
                    ws.append([k, v, ""])

                ws.append(["", "", ""])
                ws.append(["=== COMPUTED METRICS ===", "", ""])

                metric_units = {
                    "TestDuration": "seconds",
                    "SampleCount": "samples",
                    "SampleRate": "Hz",
                    "TempRiseRate": "°C/s",
                    "RMS_ACC": "G",
                    "Peak_ACC": "G",
                    "PeakFreq_ACC": "Hz",
                    "SpectralCentroid_ACC": "Hz",
                }

                for k, v in metrics.items():
                    unit = metric_units.get(k, "")
                    if k.startswith("Max_") or k.startswith("Min_") or k.startswith("Mean_"):
                        if "T" in k:
                            unit = "°C"
                        elif "G" in k:
                            unit = "g"
                        elif "ACC" in k:
                            unit = "G"
                    elif k.startswith("Integ_"):
                        unit = "g·s"

                    ws.append([k, v, unit])

            # Raw data sheet
            ws2 = wb.create_sheet("RawData")
            if ws2 is not None:
                # Create header with proper axis labels for load cells
                header_row = ["Time [s]"]
                for col in df.columns:
                    if col == "GY":
                        header_row.append(f"Load Cell y-axis [{self._get_unit(col)}]")
                    elif col == "GZ":
                        header_row.append(f"Load Cell z-axis [{self._get_unit(col)}]")
                    else:
                        header_row.append(f"{col} [{self._get_unit(col)}]")
                ws2.append(header_row)

                for row in dataframe_to_rows(df.reset_index(), index=False, header=False):
                    if len(row) > 0 and isinstance(row[0], (int, float)):
                        row[0] = round(float(row[0]), 4)
                    ws2.append(row)

            # FFT sheet
            if self._fft_freqs is not None and self._fft_amps is not None:
                ws3 = wb.create_sheet("FFT_ACC")
                if ws3 is not None:
                    ws3.append(["Frequency [Hz]", "Magnitude [G]"])
                    for f, a in zip(self._fft_freqs, self._fft_amps):
                        ws3.append([round(float(f), 2), round(float(a), 6)])

            wb.save(filename)
            print(f"Successfully saved Excel file: {filename}")

        except Exception as e:
            error_msg = f"Excel save error: {e}"
            print(error_msg)
            self._status_label.setText(error_msg)

    def _get_unit(self, column: str) -> str:
        """Get appropriate unit for a data column."""
        unit_map = {
            "MotorT": "°C",
            "GY": "g",
            "GZ": "g",
            "ACC": "G",
        }
        return unit_map.get(column, "")

    def closeEvent(self, event):
        """Handle application closing with proper cleanup."""
        # Ensure all pending data is written before closing
        self._flush_pending_frames()
        if self._tempfile_handle:
            try:
                self._tempfile_handle.close()
            except (OSError, IOError):
                pass
        
        if self._reader:
            self._reader.stop()
            self._reader.join(timeout=2.0)
        event.accept()

    def _update_live_labels(self) -> None:
        """Update the motor temperature label.

        Throttled implicitly by callers (typically at plot redraw cadence).
        """
        # Motor temperature
        try:
            mt = float(self._latest_motorT)
            motor_text = f"Motor: {mt:.1f} °C" if math.isfinite(mt) else "Motor: — °C"
        except (TypeError, ValueError):
            motor_text = "Motor: — °C"

        self._motor_temp_label.setText(motor_text)


###############################################################################
# Main application entry point                                               #
###############################################################################
def main():
    # Force consistent DPI scaling across all screens
    import os
    os.environ['QT_SCALE_FACTOR'] = '1.0'
    os.environ['QT_AUTO_SCREEN_SCALE_FACTOR'] = '0'
    os.environ['QT_ENABLE_HIGHDPI_SCALING'] = '0'

    # Tell Windows this is a standalone app, not a Python script.
    # This MUST happen before QApplication is created, otherwise Windows
    # ignores the taskbar icon and groups the window under python.exe.
    try:
        import ctypes
        ctypes.windll.shell32.SetCurrentProcessExplicitAppUserModelID(
            u"TestingJig.DrillPerformance.GUI.1"
        )
    except Exception:
        pass  # Non-Windows or call unavailable – silently ignore

    app = QApplication(sys.argv)

    # Resolve icon path: inside the PyInstaller bundle (_MEIPASS) when frozen,
    # otherwise next to this script.
    _base = Path(getattr(sys, '_MEIPASS', Path(__file__).parent))
    _icon_path = _base / 'app_icon.ico'
    _icon = QIcon(str(_icon_path)) if _icon_path.exists() else QIcon()

    # Set on the QApplication so every window + the taskbar button inherits it
    app.setWindowIcon(_icon)

    # Set application style
    app.setStyle('Fusion')

    # ---- Dark theme --------------------------------------------------------
    dark = QPalette()
    _c = QColor
    dark.setColor(QPalette.Window,          _c(45,  45,  45))
    dark.setColor(QPalette.WindowText,      _c(224, 224, 224))
    dark.setColor(QPalette.Base,            _c(30,  30,  30))
    dark.setColor(QPalette.AlternateBase,   _c(53,  53,  53))
    dark.setColor(QPalette.ToolTipBase,     _c(30,  30,  30))
    dark.setColor(QPalette.ToolTipText,     _c(224, 224, 224))
    dark.setColor(QPalette.Text,            _c(224, 224, 224))
    dark.setColor(QPalette.Button,          _c(58,  58,  58))
    dark.setColor(QPalette.ButtonText,      _c(224, 224, 224))
    dark.setColor(QPalette.BrightText,      _c(255, 255, 255))
    dark.setColor(QPalette.Highlight,       _c(41,  121, 255))
    dark.setColor(QPalette.HighlightedText, _c(255, 255, 255))
    dark.setColor(QPalette.Link,            _c(100, 181, 246))
    dark.setColor(QPalette.Disabled, QPalette.ButtonText, _c(110, 110, 110))
    dark.setColor(QPalette.Disabled, QPalette.Text,       _c(110, 110, 110))
    app.setPalette(dark)
    app.setStyleSheet(
        "QToolTip { color: #e0e0e0; background-color: #2d2d2d; border: 1px solid #555; }"
        "QMainWindow { background-color: #2d2d2d; }"
        "QWidget { background-color: #2d2d2d; color: #e0e0e0; }"
        "QDialog { background-color: #2d2d2d; }"
        "QMessageBox { background-color: #2d2d2d; }"
        "QLabel { color: #e0e0e0; }"
        "QPushButton { background-color: #3a3a3a; color: #e0e0e0; "
        "  border: 1px solid #555; border-radius: 4px; padding: 4px 10px; }"
        "QPushButton:hover { background-color: #4a4a4a; }"
        "QPushButton:pressed { background-color: #2a2a2a; }"
        "QPushButton:disabled { color: #6e6e6e; background-color: #333; }"
        "QComboBox { background-color: #3a3a3a; color: #e0e0e0; "
        "  border: 1px solid #555; border-radius: 4px; padding: 2px 8px; }"
        "QComboBox QAbstractItemView { background-color: #2d2d2d; color: #e0e0e0; "
        "  selection-background-color: #3a5070; }"
        "QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: top right; "
        "  width: 20px; margin: 2px 2px 2px 0; border-left: 1px solid #555; border-radius: 3px; }"
        "QComboBox::down-arrow { image: none; width: 0; height: 0; "
        "  border-left: 4px solid transparent; border-right: 4px solid transparent; "
        "  border-top: 5px solid #e0e0e0; }"
        "QLineEdit { background-color: #1e1e1e; color: #e0e0e0; "
        "  border: 1px solid #555; border-radius: 4px; padding: 2px 6px; }"
        "QSplitter::handle { background: #444; }"
        "QScrollBar:horizontal { background: #2a2a2a; height: 10px; margin: 0; }"
        "QScrollBar::handle:horizontal { background: #555; border-radius: 5px; min-width: 20px; }"
        "QScrollBar::handle:horizontal:hover { background: #6e6e6e; }"
        "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }"
        "QScrollBar:vertical { background: #2a2a2a; width: 10px; margin: 0; }"
        "QScrollBar::handle:vertical { background: #555; border-radius: 5px; min-height: 20px; }"
        "QScrollBar::handle:vertical:hover { background: #6e6e6e; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
        "QScrollBar::add-page, QScrollBar::sub-page { background: none; }"
    )

    # Configure PyQtGraph with explicit DPI handling disabled
    pg.setConfigOptions(
        antialias=True,
        background='#2d2d2d',
        foreground='#e0e0e0',
        useOpenGL=False,  # Disable OpenGL to avoid additional DPI issues
    )

    # Create and show main window
    window = DrillTestGUI()
    window.setWindowIcon(_icon)   # set explicitly on the window too for reliable taskbar display
    window.show()

    # Run the application
    sys.exit(app.exec_())
if __name__ == "__main__":
    main()
