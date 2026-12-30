"use strict";
/* The thermal chart: temperatures on the left axis, duty on the right, on a scope graticule. */

class ThermalChart {
  constructor(canvas) {
    this.canvas = canvas;
    this.g = canvas.getContext("2d");
    this.data = { points: [], preview: [], xMin: 0, xMax: 60 };
    this.show = { element: true, duty: true };
    this.hoverX = null;
    this.area = { left: 44, right: 40, top: 22, bottom: 24 };
    new ResizeObserver(() => this.draw()).observe(canvas);
  }

  /* points: {x, temp, set, element, duty}; preview: {x, set} */
  update(data) {
    this.data = data;
    this.draw();
  }

  size() {
    const w = this.canvas.clientWidth, h = this.canvas.clientHeight, a = this.area;
    return { w, h, x0: a.left, x1: w - a.right, y0: a.top, y1: h - a.bottom };
  }

  timeAt(px) {
    const s = this.size();
    if (px < s.x0 || px > s.x1) return null;
    return this.data.xMin + (px - s.x0) / (s.x1 - s.x0) * (this.data.xMax - this.data.xMin);
  }

  static niceStep(span, count) {
    return [5, 10, 15, 30, 60, 120, 300, 600, 1200, 3600].find(s => span / s <= count) || 7200;
  }

  draw() {
    const g = this.g, s = this.size(), ratio = window.devicePixelRatio || 1;
    if (s.w === 0) return;
    const pw = Math.round(s.w * ratio), ph = Math.round(s.h * ratio);
    if (this.canvas.width !== pw || this.canvas.height !== ph) {
      this.canvas.width = pw;
      this.canvas.height = ph;
    }
    g.setTransform(ratio, 0, 0, ratio, 0, 0);
    g.clearRect(0, 0, s.w, s.h);

    const css = getComputedStyle(document.body);
    const col = name => css.getPropertyValue(name).trim();
    const { xMin, xMax, points, preview } = this.data;
    const X = t => s.x0 + (t - xMin) / (xMax - xMin) * (s.x1 - s.x0);
    const T = c => s.y1 - c / 300 * (s.y1 - s.y0);
    const D = p => s.y1 - p / 100 * (s.y1 - s.y0);

    /* Graticule and axes. */
    g.font = "10px ui-monospace, Menlo, monospace";
    g.lineWidth = 1;
    g.strokeStyle = col("--grid");
    g.fillStyle = col("--muted");
    g.textBaseline = "middle";
    g.beginPath();
    for (let c = 0; c <= 300; c += 50) {
      const y = Math.round(T(c)) + 0.5;
      g.moveTo(s.x0, y);
      g.lineTo(s.x1, y);
      g.textAlign = "right";
      g.fillText(`${c}°`, s.x0 - 6, y);
    }
    const step = ThermalChart.niceStep(xMax - xMin, Math.max(2, (s.x1 - s.x0) / 70));
    g.textAlign = "center";
    for (let t = Math.ceil(xMin / step) * step; t <= xMax; t += step) {
      const x = Math.round(X(t)) + 0.5;
      g.moveTo(x, s.y0);
      g.lineTo(x, s.y1);
      g.fillText(`${t} s`, x, s.y1 + 12);
    }
    g.stroke();
    if (this.show.duty) {
      g.fillStyle = col("--warn");
      g.textAlign = "left";
      for (let p = 0; p <= 100; p += 50) g.fillText(`${p}%`, s.x1 + 6, D(p));
    }

    g.save();
    g.beginPath();
    g.rect(s.x0, s.y0 - 2, s.x1 - s.x0, s.y1 - s.y0 + 4);
    g.clip();
    if (this.show.duty) this.duty(points, X, D, col("--warn"));
    if (this.show.element) this.line(points, "element", X, T, col("--element"), 1.3);
    this.line(preview, "set", X, T, col("--ok"), 1.4, [2, 4]);
    this.line(points, "set", X, T, col("--ok"), 1.8, [5, 4]);
    this.line(points, "temp", X, T, col("--info"), 2.6);
    if (this.hoverX !== null) {
      g.strokeStyle = col("--muted");
      g.lineWidth = 1;
      g.setLineDash([3, 3]);
      g.beginPath();
      g.moveTo(this.hoverX, s.y0);
      g.lineTo(this.hoverX, s.y1);
      g.stroke();
    }
    g.restore();
    this.legend(s, col);
  }

  line(points, key, X, Y, color, width, dash = []) {
    const g = this.g;
    g.strokeStyle = color;
    g.lineWidth = width;
    g.lineJoin = "round";
    g.setLineDash(dash);
    g.beginPath();
    let pen = false;
    for (const p of points) {
      const v = p[key];
      if (v === null || v === undefined) {
        pen = false; /* a gap, not a line across it */
        continue;
      }
      if (pen) g.lineTo(X(p.x), Y(v));
      else g.moveTo(X(p.x), Y(v));
      pen = true;
    }
    g.stroke();
    g.setLineDash([]);
  }

  duty(points, X, Y, color) {
    if (points.length < 2) return;
    const g = this.g;
    const trace = () => {
      let last = points[0].duty || 0;
      g.lineTo(X(points[0].x), Y(last));
      for (const p of points) {
        g.lineTo(X(p.x), Y(last));
        last = p.duty || 0;
        g.lineTo(X(p.x), Y(last));
      }
    };
    g.beginPath();
    g.moveTo(X(points[0].x), Y(0));
    trace();
    g.lineTo(X(points[points.length - 1].x), Y(0));
    g.globalAlpha = 0.1;
    g.fillStyle = color;
    g.fill();
    g.beginPath();
    trace();
    g.globalAlpha = 0.6;
    g.strokeStyle = color;
    g.lineWidth = 1.2;
    g.stroke();
    g.globalAlpha = 1;
  }

  legend(s, col) {
    const g = this.g;
    const items = [["Chamber °C", "--info", []], ["Setpoint °C", "--ok", [5, 4]]];
    if (this.show.element) items.push(["Element °C", "--element", []]);
    if (this.show.duty) items.push(["Duty %", "--warn", []]);
    g.textAlign = "left";
    const widths = items.map(([name]) => g.measureText(name).width + 34);
    let x = Math.max(s.x0, (s.x0 + s.x1 - widths.reduce((a, b) => a + b, 0)) / 2);
    items.forEach(([name, color, dash], i) => {
      g.strokeStyle = col(color);
      g.lineWidth = 2;
      g.setLineDash(dash);
      g.beginPath();
      g.moveTo(x, 8);
      g.lineTo(x + 16, 8);
      g.stroke();
      g.setLineDash([]);
      g.fillStyle = col("--muted");
      g.fillText(name, x + 21, 8);
      x += widths[i];
    });
  }
}
