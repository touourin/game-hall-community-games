"use strict";

export const colors = [
  "#54f5c6",
  "#ffad65",
  "#66bcff",
  "#ed90ff",
  "#ffe264",
  "#ff7186",
  "#acf872",
  "#b8abff",
  "#60e4fa",
  "#ff98b2",
];

function rect(c, x, y, w, h, fill, r = 0) {
  c.fillStyle = fill;
  c.beginPath();
  c.roundRect(x, y, w, h, r);
  c.fill();
}

function circle(c, x, y, r, fill) {
  c.fillStyle = fill;
  c.beginPath();
  c.arc(x, y, r, 0, 2 * Math.PI);
  c.fill();
}

function shade(c, y, h, ...colors) {
  const g = c.createLinearGradient(0, y, 0, y + h);
  colors.forEach((color, i) => g.addColorStop(i / (colors.length - 1), color));
  return g;
}

function tile(draw) {
  const el = document.createElement("canvas");
  el.width = el.height = 96;
  draw(el.getContext("2d"));
  return el;
}

function screw(c, x, y) {
  circle(c, x, y + 1, 4, "#ffffff47");
  circle(c, x, y, 4, "#12223897");
  circle(c, x, y - 1, 2.4, "#e2efff7a");
}

function steel(c, outer, red) {
  const face = red ? ["#a45757", "#64394b"] : outer ? ["#536885", "#384e6b"] : ["#657f9f", "#435a79"];
  rect(c, 1, 1, 94, 95, "#080f19", 10);
  rect(c, 3, 3, 90, 89, red ? "#522338" : "#233651", 9);
  rect(c, 3, 2, 90, 78, red ? "#ff8972" : "#8aa5c3", 9);
  rect(c, 4, 6, 88, 76, shade(c, 6, 76, ...face), 8);
  rect(c, 10, 12, 76, 61, "#17253b58", 5);
  rect(c, 11, 14, 74, 60, shade(c, 12, 64, ...face), 5);
  rect(c, 15, 14, 66, 2, "#ffffff16", 1);
  rect(c, 14, 84, 68, 3, "#111e3277", 1);
  if (outer) {
    for (const x of [17, 79]) for (const y of [19, 67]) screw(c, x, y);
    rect(c, 33, 39, 30, 9, "#203650", 2);
    rect(c, 35, 45, 26, 2, "#99c7f650");
  } else {
    screw(c, 18, 21);
    screw(c, 78, 65);
  }
}

function crate(c, variant) {
  rect(c, 3, 4, 90, 92, "#190f12", 8);
  rect(c, 6, 6, 84, 85, "#753a1d", 5);
  rect(c, 6, 4, 84, 79, "#ffca72", 5);
  rect(c, 8, 8, 80, 74, "#d37b36", 4);
  rect(c, 15, 14, 66, 61, "#6c361e", 2);
  for (let i = 0; i < 4; i++) {
    const x = 18 + i * 15;
    rect(
      c,
      x,
      17,
      13.5,
      55,
      shade(c, 17, 55, "#924b24", (i + variant) % 2 ? "#c77635" : "#d68843", "#ac5d28"),
    );
    rect(c, x + 3, 21 + (i % 2) * 18, 2, 20, "#fabb6259");
  }
  c.save();
  c.translate(48, 44);
  for (const direction of [-1, 1]) {
    c.save();
    c.rotate(direction * 0.77);
    rect(c, -6, -43, 15, 88, "#713717", 2);
    rect(c, -6, -43, 12, 86, "#ffc665", 2);
    rect(c, -3, -42, 10, 85, "#e89443", 2);
    c.restore();
  }
  c.restore();
  for (const y of [7, 73]) {
    rect(c, 10, y, 76, 8, "#ee9e4a", 2);
    rect(c, 11, y, 74, 2, "#ffda8a");
    for (const x of [13, 83]) circle(c, x, y + 4, 2.7, "#834122");
  }
  rect(c, 11, 84, 74, 3, "#ac5f25", 1);
}

const terrain = {
  wall: tile((c) => steel(c, false, false)),
  edge: tile((c) => steel(c, true, false)),
  sealed: tile((c) => steel(c, false, true)),
  wood: [tile((c) => crate(c, 0)), tile((c) => crate(c, 1))],
  floor: [0, 1].map((i) =>
    tile((c) => {
      rect(c, 0, 0, 96, 96, i ? "#1b2e45" : "#1f344c");
      rect(c, 1, 1, 94, 2, "#b5dbff0a");
      for (const [x, y] of [
        [15, 19],
        [69, 73],
        [30, 46],
      ])
        rect(c, x, y, 5, 4, "#081a2d38");
    }),
  ),
};

function bomb(c, x, y, size, color, digit) {
  c.save();
  c.translate(x, y);
  c.scale(size / 100, size / 100);
  c.lineWidth = 6;
  c.strokeStyle = "#ffbd5a";
  c.beginPath();
  c.moveTo(8, -26);
  c.quadraticCurveTo(15, -54, 36, -38);
  c.stroke();
  c.save();
  c.translate(36, -38);
  for (let i = 0; i < 4; i++) {
    rect(c, -2, -18, 4, 36, i % 2 ? "#fff698" : "#ff9f36", 2);
    c.rotate(Math.PI / 4);
  }
  circle(c, 0, 0, 7, "#fff8c8");
  c.restore();
  rect(c, -5, -35, 24, 20, color, 4);
  circle(c, 0, 6, 40, color);
  circle(c, 0, 6, 36, shade(c, -30, 60, "#455474", "#101524", "#050915"));
  circle(c, -15, -10, 7, "#f6fbffbb");
  if (digit !== undefined) {
    c.fillStyle = "white";
    c.textAlign = "center";
    c.font = "bold 49px Arial";
    c.fillText(digit, 2, 25);
  } else {
    for (const x of [-6, 10]) rect(c, x, 0, 7, 19, color, 3);
  }
  c.restore();
}


function flame(c, x, y, s, t) {
  c.save();
  c.translate(x, y);
  c.scale(s / 100, s / 100);
  c.shadowColor = "#ff6200";
  c.shadowBlur = s * 0.32;
  rect(c, -49, -49, 98, 98, "#ff780fd9", 14);
  c.shadowBlur = 0;
  const wave = 10 * Math.sin(t / 50 + x);
  c.fillStyle = "#ffdc43";
  c.beginPath();
  c.moveTo(-33, -16);
  c.lineTo(-13, -3);
  c.lineTo(wave, -48);
  c.lineTo(17, -7);
  c.lineTo(31, -27);
  c.bezierCurveTo(66, 59, -61, 66, -33, -16);
  c.fill();
  circle(c, 0, 13, 17, "#fffbd5");
  c.restore();
}

export class Board {
  constructor(canvas) {
    this.canvas = canvas;
    this.ctx = canvas.getContext("2d");
    this.tiles = document.createElement("canvas");
    this.tiles.width = this.tiles.height = canvas.width;
  }

  ground(frame) {
    const n = frame.board.length;
    const step = this.canvas.width / n;
    const c = this.tiles.getContext("2d");
    const key = frame.board.join("");
    if (this.key === key) return;
    this.key = key;
    for (let y = 0; y < n; y++) {
      for (let x = 0; x < n; x++) {
        c.drawImage(terrain.floor[(x + y) % 2], x * step, y * step, step + 1, step + 1);
      }
    }
    for (let y = 0; y < n; y++) {
      for (let x = 0; x < n; x++) {
        const cell = frame.board[y][x];
        if (cell === ".") continue;
        const edge = Math.min(x, y, n - 1 - x, n - 1 - y) === 0;
        let art = terrain.wood[(x + y) % 2];
        if (cell === "#") {
          art = edge ? terrain.edge : x % 2 || y % 2 ? terrain.sealed : terrain.wall;
        }
        const left = x * step,
          top = y * step;
        rect(c, left + step * 0.04, top + step * 0.12, step * 0.96, step * 0.99, "#050a1666", step * 0.09);
        c.drawImage(art, left, top, step, step);
        if (edge && (x + y) % 4 === 0) {
          rect(c, left + step * 0.37, top + step * 0.42, step * 0.26, step * 0.04, "#9cd7ff", 2);
        }
      }
    }
  }

  draw(frame, previous, images, phase, now, human = -1) {
    this.ground(frame);
    const c = this.ctx;
    const s = this.canvas.width / frame.board.length;
    c.drawImage(this.tiles, 0, 0);
    for (const [x, y] of frame.flames) flame(c, (x + 0.5) * s, (y + 0.5) * s, s, now);
    for (const b of frame.bombs) {
      const digit = Math.max(0, b.explode_at - frame.turn);
      const pulse = digit <= 1 ? 1 + 0.08 * Math.sin(now / 40) : 1;
      bomb(c, (b.x + 0.47) * s, (b.y + 0.5) * s, s * pulse, colors[b.owner], digit);
    }
    frame.players.forEach((p, i) => {
      if (i === human && !p.alive && p.death_turn + 1 === frame.turn) {
        c.save();
        c.translate((p.x + 0.5) * s, (p.y + 0.5) * s);
        circle(c, 0, 0, s * 0.36, "#101729ed");
        c.rotate(Math.PI / 4);
        for (let k = 0; k < 2; k++) {
          rect(c, -s * 0.24, -s * 0.05, s * 0.48, s * 0.1, "#fff5df", 3);
          c.rotate(Math.PI / 2);
        }
        c.restore();
      }
      if (!p.alive || !images[i]) return;
      const from = previous?.players[i] || p;
      const moving = from.x !== p.x || from.y !== p.y;
      const t = phase * phase * (3 - 2 * phase);
      const x = (0.5 + from.x + (p.x - from.x) * t) * s;
      const y = (0.5 + from.y + (p.y - from.y) * t) * s;
      const lift = moving ? Math.sin(t * Math.PI) * s * 0.16 : 0;
      const color = colors[i];
      c.save();
      c.translate(x, y);
      c.scale(s / 100, s / 100);
      c.shadowColor = color;
      c.shadowBlur = s * 0.32;
      c.fillStyle = color;
      c.beginPath();
      c.ellipse(0, 31, 47, 19, 0, 0, Math.PI * 2);
      c.fill();
      c.shadowBlur = 0;
      c.fillStyle = "#142038";
      c.beginPath();
      c.ellipse(0, 29, 41, 15, 0, 0, Math.PI * 2);
      c.fill();
      c.translate(0, (-lift * 100) / s);
      const unit = images[i];
      if (unit.naturalWidth) {
        const width = unit.naturalWidth === 512 ? 94 : 149;
        c.drawImage(unit, -width / 2, 45 - width * 0.92, width, width);
      }
      const occupiedAbove =
        frame.bombs.some((b) => b.x === p.x && b.y === p.y - 1) ||
        frame.players.some((q) => q.alive && q.x === p.x && q.y === p.y - 1);
      const scale = frame.board.length >= 21 ? 1.42 : 1.12;
      const tag = i === human ? 90 : i === 9 ? 70 : 55;
      c.translate(0, occupiedAbove ? 46 : -83);
      c.scale(scale, scale);
      c.translate(0, occupiedAbove ? 0 : -38);
      rect(c, -tag / 2 - 3, 0, tag + 6, 38, "#091020", 8);
      rect(c, -tag / 2, 3, tag, 32, i === human ? "#faffdd" : color, 6);
      c.fillStyle = "#0d1829";
      c.font = "900 27px Arial";
      c.textAlign = "center";
      c.fillText(i === human ? "我 P" + (i + 1) : "P" + (i + 1), 0, 29);
      c.restore();
      const under = frame.bombs.find((b) => b.x === p.x && b.y === p.y);
      if (under)
        bomb(
          c,
          x + s * 0.31,
          y + s * 0.23,
          s * 0.61,
          colors[under.owner],
          Math.max(0, under.explode_at - frame.turn),
        );
    });
  }
}
