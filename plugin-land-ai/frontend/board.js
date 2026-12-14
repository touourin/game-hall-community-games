export const playerColors = ['#b6f963', '#ae91ff', '#58dafa', '#ff9970'];
const landColors = ['#75ab3e', '#7955c4', '#298dad', '#d86645'];
const directions = {R: 0, D: Math.PI / 2, L: Math.PI, U: -Math.PI / 2};

export function draw(canvas, game) {
  const state = game.frame;
  const context = canvas.getContext('2d', {alpha: false});
  const {width, height, protect_radius: radius} = game.config;
  const cell = canvas.width / width;
  // Snap cell boundaries to actual screen pixels to avoid uneven lines on small displays.
  for (let row = 0; row < height; row++) {
    const y = Math.round(row * cell);
    const h = Math.round((row + 1) * cell) - y;
    for (let col = 0; col < width; col++) {
      const owner = '0123'.indexOf(state.owners[row * width + col]);
      const x = Math.round(col * cell);
      context.fillStyle = owner < 0 ? '#1d2330' : landColors[owner];
      context.fillRect(x, y, Math.round((col + 1) * cell) - x, h);
    }
  }
  context.fillStyle = '#070c174d';
  for (let col = 1; col < width; col++) context.fillRect(Math.round(col * cell), 0, 1, canvas.height);
  for (let row = 1; row < height; row++) context.fillRect(0, Math.round(row * cell), canvas.width, 1);
  const zone = cell * (2 * radius + 1) - 2;
  game.spawns.forEach(([x, y], i) => {
    context.strokeStyle = playerColors[i];
    context.lineWidth = Math.max(1, cell / 9);
    context.strokeRect((x - radius) * cell + 1, (y - radius) * cell + 1, zone, zone);
  });
  state.trails.forEach((trail, i) => {
    context.fillStyle = playerColors[i];
    for (const k of trail) {
      context.fillRect((k % width + .08) * cell, (Math.floor(k / width) + .08) * cell, cell * .84, cell * .84);
    }
  });
  state.pos.forEach(([x, y, dir], i) => {
    if (state.players[i].out) return;
    context.save();
    context.translate((x + .5) * cell, (y + .5) * cell);
    if (i === game.human) {
      context.beginPath();
      context.arc(0, 0, cell * 1.15, 0, 2 * Math.PI);
      context.lineWidth = Math.max(2, cell * .17);
      context.strokeStyle = '#fff';
      context.stroke();
    }
    context.rotate(directions[dir]);
    context.fillStyle = playerColors[i];
    context.strokeStyle = '#080c12';
    context.lineWidth = Math.max(1, cell / 8);
    context.beginPath();
    context.roundRect(-cell * .64, -cell * .64, cell * 1.28, cell * 1.28, cell * .2);
    context.fill();
    context.stroke();
    context.fillStyle = '#141821';
    context.beginPath();
    context.moveTo(cell * .36, 0);
    context.lineTo(-cell * .22, -cell * .34);
    context.lineTo(-cell * .22, cell * .34);
    context.fill();
    context.restore();
  });
}
