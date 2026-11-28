// Meteor-M2 LRPT image decoder for the packet log written by the board (lrpt/imglog.c).
// Usage: const img = new LrptImage(); img.feed(Uint8Array); img.channels -> {apid: {rows: [Uint8Array(1568*8)]}}
// Follows the reference decoder (dbdexter meteor_decode): Huffman + JPEG blocks, 14 blocks per packet,
// 14 packets per 8-pixel-high line and channel, 43 packets per line period.
(function (root) {
  const W = 1568, MCU_PER_PKT = 14, MCU_PER_LINE = 196, PKT_PER_PERIOD = 43, MAX_SEQ = 16384, MS_PER_LINE = 1220;
  const QT = [16,11,10,16,24,40,51,61, 12,12,14,19,26,58,60,55, 14,13,16,24,40,57,69,56, 14,17,22,29,51,87,80,62,
              18,22,37,56,68,109,103,77, 24,35,55,64,81,104,113,92, 49,64,78,87,103,121,120,101, 72,92,95,98,112,100,103,99];
  const ZZ = [0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,
              35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63];
  const DC_LEN = [2,3,3,3,3,3,4,5,6,7,8,9];
  const AC_CNT = [0,0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,125];
  const AC_SYM = [1,2,3,0,4,17,5,18,33,49,65,6,19,81,97,7,34,113,20,50,129,145,161,8,35,66,177,193,21,82,209,240,36,51,98,114,130,
    9,10,22,23,24,25,26,37,38,39,40,41,42,52,53,54,55,56,57,58,67,68,69,70,71,72,73,74,83,84,85,86,87,88,89,90,99,100,
    101,102,103,104,105,106,115,116,117,118,119,120,121,122,131,132,133,134,135,136,137,138,146,147,148,149,150,151,152,153,
    154,162,163,164,165,166,167,168,169,170,178,179,180,181,182,183,184,185,186,194,195,196,197,198,199,200,201,202,210,211,
    212,213,214,215,216,217,218,225,226,227,228,229,230,231,232,233,234,241,242,243,244,245,246,247,248,249,250];
  const COS = new Float32Array(64);   // COS[x*8+u] = c(u) * cos((2x+1) u pi / 16)
  for (let x = 0; x < 8; x++) for (let u = 0; u < 8; u++) COS[x * 8 + u] = (u ? 0.5 : Math.SQRT1_2 / 2) * Math.cos((2 * x + 1) * u * Math.PI / 16);

  function dcCat(w) {                 // w: next 16 bits
    if (w >> 14 === 0) return 0;
    if (w >> 13 < 7) return (w >> 13) - 1;
    if (w >> 12 < 0xF) return 6;
    if (w >> 11 < 0x1F) return 7;
    if (w >> 10 < 0x3F) return 8;
    if (w >> 9 < 0x7F) return 9;
    if (w >> 8 < 0xFF) return 10;
    if (w >> 7 < 0x1FF) return 11;
    return -1;
  }

  // Decode one packet's 14 blocks. data: Huffman bytes, q: quality. Returns Uint8Array(14*64) or null.
  function decodeSegment(data, q, state) {
    q = q > 0 ? q : state.lastQ;
    if (!q) return null;
    state.lastQ = q;
    const compr = q < 50 ? Math.floor(5000 / q) : 200 - 2 * q;
    const nbits = data.length * 8;
    let pos = 0;
    const bits = n => {               // read n (<= 16) bits, zero padded past the end
      let v = 0;
      for (let i = 0; i < n; i++, pos++) v = (v << 1) | (pos < nbits ? (data[pos >> 3] >> (7 - (pos & 7))) & 1 : 0);
      return v;
    };
    const peek = n => { const p = pos, v = bits(n); pos = p; return v; };
    const out = new Uint8Array(MCU_PER_PKT * 64), zz = new Int32Array(64), co = new Float32Array(64), tmp = new Float32Array(64);
    let dc = 0;
    for (let m = 0; m < MCU_PER_PKT; m++) {
      if (pos >= nbits) break;        // truncated or corrupt packet: remaining blocks stay black
      zz.fill(0);
      const cat = dcCat(peek(16));
      if (cat < 0) break;
      pos += DC_LEN[cat];
      if (cat) { const e = bits(cat); dc += e >> (cat - 1) ? e : e + 1 - (1 << cat); }
      zz[0] = dc;
      for (let r = 1; r < 64 && pos < nbits; r++) {
        const w = peek(16);
        let first = 0, idx = 0, sym = -1, len = 2;
        for (; len <= 16; len++) {
          const code = w >> (16 - len);
          if (code - first < AC_CNT[len]) { sym = AC_SYM[idx + code - first]; break; }
          first = (first + AC_CNT[len]) << 1; idx += AC_CNT[len];
        }
        if (sym < 0) { pos = nbits; break; }
        pos += len;
        if (sym === 0) break;         // end of block
        const run = sym >> 4, size = sym & 15;
        r += run; if (r > 63) r = 63;
        if (size) { const e = bits(size); zz[r] = e >> (size - 1) ? e : e + 1 - (1 << size); }
      }
      for (let i = 0; i < 64; i++) { const n = ZZ[i]; co[n] = zz[i] * Math.max(1, Math.floor((Math.floor(QT[n] * compr / 50) + 1) / 2)); }
      for (let y = 0; y < 8; y++) for (let x = 0; x < 8; x++) {       // rows
        let s = 0; for (let u = 0; u < 8; u++) s += co[y * 8 + u] * COS[x * 8 + u];
        tmp[y * 8 + x] = s;
      }
      for (let x = 0; x < 8; x++) for (let y = 0; y < 8; y++) {       // columns
        let s = 0; for (let v = 0; v < 8; v++) s += tmp[v * 8 + x] * COS[y * 8 + v];
        s = Math.round(s) + 128;
        out[m * 64 + y * 8 + x] = s < 0 ? 0 : s > 255 ? 255 : s;
      }
    }
    return out;
  }

  class LrptImage {
    constructor() { this.channels = {}; this.tail = new Uint8Array(0); this.firstMs = null; this.packets = 0; this.state = { lastQ: 0 }; }
    get height() { let h = 0; for (const a in this.channels) h = Math.max(h, this.channels[a].rows.length); return h * 8; }
    feed(bytes) {
      let b = bytes;
      if (this.tail.length) { b = new Uint8Array(this.tail.length + bytes.length); b.set(this.tail); b.set(bytes, this.tail.length); }
      let p = 0;
      while (p + 2 <= b.length) {
        const n = b[p] | (b[p + 1] << 8);
        if (n < 14 || n > 2100) { p = b.length; break; }               // corrupt log: stop
        if (p + 2 + n > b.length) break;
        this.packet(b.subarray(p + 2, p + 2 + n));
        p += 2 + n;
      }
      this.tail = b.slice(p);
    }
    packet(r) {
      const apid = r[0], seq = r[1] | (r[2] << 8), ms = (r[3] | (r[4] << 8) | (r[5] << 16) | (r[6] << 24)) >>> 0;
      const mcu = r[7], q = r[12];
      const strip = decodeSegment(r.subarray(13), q, this.state);
      if (this.firstMs === null) this.firstMs = ms;
      let ch = this.channels[apid];
      if (!ch) {
        // a channel that starts late is shifted down by the lines the others already have
        const lost = Math.max(0, Math.floor((ms - this.firstMs) / MS_PER_LINE));
        ch = this.channels[apid] = { apid, rows: [], line: 0, mcuSeq: 0, mpduSeq: ((seq - PKT_PER_PERIOD * lost - 1) % MAX_SEQ + MAX_SEQ) % MAX_SEQ, started: lost > 0 };
        if (!ch.started) ch.mpduSeq = -1;
      }
      this.packets++;
      const mcuSeq = mcu - mcu % MCU_PER_PKT;
      const mpduDelta = ((seq - ch.mpduSeq - 1) % MAX_SEQ + MAX_SEQ) % MAX_SEQ;
      const mcuDelta = ((mcuSeq - ch.mcuSeq) % MCU_PER_LINE + MCU_PER_LINE) % MCU_PER_LINE;
      const linesLost = ch.mpduSeq < 0 ? 0 : Math.floor(mpduDelta / PKT_PER_PERIOD);
      let lost = mcuDelta / MCU_PER_PKT + linesLost * MCU_PER_PKT;
      if (lost > 14 * 2000) lost = 0;                                  // nonsense jump (bad header): ignore
      for (; lost > 0; lost--) this.cache(ch, null);
      ch.mpduSeq = seq; ch.mcuSeq = mcuSeq;
      this.cache(ch, strip);
    }
    cache(ch, strip) {
      let row = ch.rows[ch.line];
      if (!row) row = ch.rows[ch.line] = new Uint8Array(W * 8);
      if (strip) for (let m = 0; m < MCU_PER_PKT; m++) {
        const x0 = (ch.mcuSeq + m) * 8;
        if (x0 + 8 > W) break;
        for (let y = 0; y < 8; y++) row.set(strip.subarray(m * 64 + y * 8, m * 64 + y * 8 + 8), y * W + x0);
      }
      ch.mcuSeq += MCU_PER_PKT;
      if (ch.mcuSeq >= MCU_PER_LINE) { ch.mcuSeq = 0; ch.mpduSeq += PKT_PER_PERIOD - MCU_PER_PKT; ch.line++; }
    }
    // Grey plane of one channel as Uint8Array(W * height), missing lines black
    plane(apid) {
      const h = this.height, out = new Uint8Array(W * h), ch = this.channels[apid];
      if (ch) ch.rows.forEach((r, i) => { if (r) out.set(r, i * 8 * W); });
      return out;
    }
  }
  LrptImage.WIDTH = W;
  root.LrptImage = LrptImage;
})(typeof module !== 'undefined' ? module.exports : window);
