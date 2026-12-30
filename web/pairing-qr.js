// Draws the pairing code as a QR code. It is made here, because an online QR
// service would get to see the code.
//
// A Matter code is always 22 characters, so the smallest QR code
// (version 1, 21 x 21, error correction L) fits every time.

const QR_SIZE = 21;
const QR_DATA_BYTES = 19;
const QR_CHECK_BYTES = 7;
const QR_LETTERS = '0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:';
const QR_FORMAT = '111011111000100';  // level L, mask 0

function qrDataBytes(text) {
  const inBits = (value, length) => value.toString(2).padStart(length, '0');
  const values = [...text].map(letter => QR_LETTERS.indexOf(letter));
  let bits = '0010' + inBits(text.length, 9);
  for (let i = 0; i < values.length; i += 2) {
    bits += i + 1 < values.length ? inBits(values[i] * 45 + values[i + 1], 11) : inBits(values[i], 6);
  }
  if (values.includes(-1) || bits.length > QR_DATA_BYTES * 8) throw new Error('Not a Matter code');
  bits += '0000'.slice(0, QR_DATA_BYTES * 8 - bits.length);
  bits = bits.padEnd(Math.ceil(bits.length / 8) * 8, '0');
  const bytes = bits.match(/.{8}/g).map(byte => parseInt(byte, 2));
  for (let filler = 0xEC; bytes.length < QR_DATA_BYTES; filler ^= 0xEC ^ 0x11) bytes.push(filler);
  return bytes;
}

// Reed-Solomon over GF(256)
function qrCheckBytes(data) {
  const multiply = (a, b) => {
    let product = 0;
    for (; b; b >>= 1, a = (a << 1) ^ (a & 0x80 ? 0x11D : 0)) if (b & 1) product ^= a;
    return product;
  };
  let generator = [1];
  for (let i = 0, root = 1; i < QR_CHECK_BYTES; i++, root = multiply(root, 2)) {
    const shifted = [...generator, 0];
    generator.forEach((factor, at) => { shifted[at + 1] ^= multiply(factor, root); });
    generator = shifted;
  }
  const rest = [...data, ...Array(QR_CHECK_BYTES).fill(0)];
  for (let i = 0; i < data.length; i++) {
    const lead = rest[i];
    generator.forEach((factor, at) => { rest[i + at] ^= multiply(factor, lead); });
  }
  return rest.slice(data.length);
}

function qrModules(text) {
  const grid = Array.from({ length: QR_SIZE }, () => Array(QR_SIZE).fill(null));
  const last = QR_SIZE - 1;

  // The three corners, with their white border
  for (const [top, left] of [[0, 0], [0, last - 6], [last - 6, 0]]) {
    for (let r = -1; r <= 7; r++) for (let c = -1; c <= 7; c++) {
      if (!grid[top + r] || grid[top + r][left + c] === undefined) continue;
      const ring = Math.max(Math.abs(r - 3), Math.abs(c - 3));
      grid[top + r][left + c] = ring !== 2 && ring !== 4;
    }
  }
  for (let i = 8; i <= last - 8; i++) grid[6][i] = grid[i][6] = i % 2 === 0;
  grid[last - 7][8] = true;

  // The format, once around the first corner and once split over the others
  [...QR_FORMAT].forEach((bit, i) => {
    const first = [[8, 0], [8, 1], [8, 2], [8, 3], [8, 4], [8, 5], [8, 7], [8, 8],
                   [7, 8], [5, 8], [4, 8], [3, 8], [2, 8], [1, 8], [0, 8]][i];
    const second = i < 7 ? [last - i, 8] : [8, QR_SIZE - 15 + i];
    for (const [r, c] of [first, second]) grid[r][c] = bit === '1';
  });

  // The data zigzags up and down in columns of two, from the bottom right
  const data = qrDataBytes(text);
  const bits = [...data, ...qrCheckBytes(data)].map(b => b.toString(2).padStart(8, '0')).join('');
  let next = 0;
  let up = true;
  for (let right = last; right > 0; right -= 2, up = !up) {
    if (right === 6) right--;
    for (let step = 0; step < QR_SIZE; step++) {
      const r = up ? last - step : step;
      for (const c of [right, right - 1]) {
        if (grid[r][c] === null) grid[r][c] = (bits[next++] === '1') !== ((r + c) % 2 === 0);
      }
    }
  }
  return grid;
}

// An SVG with the white border that scanners need
function pairingQr(text) {
  const border = 4;
  const size = QR_SIZE + 2 * border;
  let path = '';
  qrModules(text).forEach((row, r) => row.forEach((dark, c) => {
    if (dark) path += 'M' + (c + border) + ' ' + (r + border) + 'h1v1h-1z';
  }));
  const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
  svg.setAttribute('viewBox', '0 0 ' + size + ' ' + size);
  svg.setAttribute('class', 'qr');
  svg.setAttribute('role', 'img');
  svg.setAttribute('aria-label', 'QR code for pairing');
  svg.innerHTML = '<path fill="#fff" d="M0 0h' + size + 'v' + size + 'H0z"/><path d="' + path + '"/>';
  return svg;
}
