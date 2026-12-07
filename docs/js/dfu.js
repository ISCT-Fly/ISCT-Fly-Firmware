// Flashing the STM32 ROM bootloader (USB DFU with ST's "DfuSe" extensions) through WebUSB.
//
// Same request sequence as dfu-util 0.11 for STM32F4 (`pio run -e dfu -t upload`):
//   clear any error -> erase the sectors the image covers -> write it in wTransferSize chunks
//   -> read it back and compare -> "leave" (the bootloader resets into the new firmware).
// The ROM bootloader itself is never touched, so a failed or interrupted flash can always be
// repeated: hold BOOT while plugging in USB and start again.

export const usbSupported = 'usb' in navigator;
export const DFU_FILTER = { vendorId: 0x0483, productId: 0xdf11 }; // "STM32 BOOTLOADER"
export const isDfuDevice = (d) => d.vendorId === DFU_FILTER.vendorId && d.productId === DFU_FILTER.productId;

const FLASH_BASE = 0x08000000;
const FLASH_SIZE = 512 * 1024;               // STM32F446RE
const SRAM_BASE = 0x20000000;
const SRAM_END = 0x20020000;                 // 128 KB

// DFU 1.1 class requests
const DNLOAD = 1, UPLOAD = 2, GETSTATUS = 3, CLRSTATUS = 4, ABORT = 6;
// DfuSe commands, sent as DNLOAD block 0
const CMD_SET_ADDRESS = 0x21, CMD_ERASE = 0x41;
// DFU states
const S = { dfuIDLE: 2, dfuDNBUSY: 4, dfuDNLOAD_IDLE: 5, dfuMANIFEST: 7, dfuUPLOAD_IDLE: 9, dfuERROR: 10 };
const STATE_NAME = ['appIDLE', 'appDETACH', 'dfuIDLE', 'dfuDNLOAD-SYNC', 'dfuDNBUSY', 'dfuDNLOAD-IDLE',
  'dfuMANIFEST-SYNC', 'dfuMANIFEST', 'dfuMANIFEST-WAIT-RESET', 'dfuUPLOAD-IDLE', 'dfuERROR'];

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// ---------------------------------------------------------------- firmware image

// Strip the 16-byte DFU suffix PlatformIO's dfu environment appends, then check that the image
// starts with a Cortex-M vector table for this chip.  Returns the bytes to write.
export function prepareImage(buf) {
  let b = new Uint8Array(buf);
  const n = b.length;
  if (n > 16 && b[n - 8] === 0x55 && b[n - 7] === 0x46 && b[n - 6] === 0x44 && b[n - 5] === 16) {
    b = b.subarray(0, n - 16); // "UFD" signature, bLength 16
  }
  if (b.length < 64) throw new Error('文件太小，不是固件');
  if (b.length > FLASH_SIZE) throw new Error(`文件 ${b.length} 字节，超过 Flash 容量 512 KB`);
  const v = new DataView(b.buffer, b.byteOffset, b.byteLength);
  const sp = v.getUint32(0, true);
  const reset = v.getUint32(4, true);
  if (sp <= SRAM_BASE || sp > SRAM_END || (reset & 1) === 0 || reset < FLASH_BASE || reset >= FLASH_BASE + b.length) {
    throw new Error('文件开头不是 STM32F446 的中断向量表（需要从 0x08000000 开始的 .bin 原始镜像）');
  }
  return b;
}

// "@Internal Flash  /0x08000000/04*016Kg,01*064Kg,03*128Kg" -> sectors with absolute addresses
export function parseLayout(name) {
  const m = /^@([^/]*)\/(0x[0-9a-fA-F]+)\/(.+)$/.exec((name || '').trim());
  if (!m) return null;
  let addr = parseInt(m[2], 16);
  const sectors = [];
  for (const seg of m[3].split(',')) {
    const s = /^(\d+)\*(\d+)\s*([ BKM]?)([a-g])/.exec(seg.trim());
    if (!s) return null;
    const size = parseInt(s[2], 10) * ({ K: 1024, M: 1024 * 1024 }[s[3]] || 1);
    const type = s[4].charCodeAt(0) - 96; // bit0 readable, bit1 erasable, bit2 writable
    for (let i = 0; i < parseInt(s[1], 10); i++) {
      sectors.push({ start: addr, size, erasable: (type & 2) !== 0, writable: (type & 4) !== 0 });
      addr += size;
    }
  }
  return { name: m[1].trim(), start: sectors.length ? sectors[0].start : 0, sectors };
}

// ---------------------------------------------------------------- device

export class DfuSeDevice {
  constructor(device) {
    this.dev = device;
    this.intf = 0;
    this.xfer = 2048;
    this.layout = null;
  }

  async open() {
    const d = this.dev;
    if (!d.opened) await d.open();
    if (d.configuration === null) await d.selectConfiguration(1);

    const desc = await this.readConfigDescriptor();
    // find the alternate setting whose name describes the internal flash
    let pick = null;
    for (const alt of desc.alts) {
      const name = alt.iInterface ? await this.readString(alt.iInterface) : '';
      const layout = parseLayout(name);
      if (layout && layout.start === FLASH_BASE) { pick = { alt, layout }; break; }
    }
    if (!pick) throw new Error('这个 DFU 设备没有 0x08000000 的 Internal Flash 分区，不是 STM32F4 的 ROM Bootloader');
    this.intf = pick.alt.interface;
    this.layout = pick.layout;
    if (desc.transferSize) this.xfer = desc.transferSize;

    await d.claimInterface(this.intf);
    await d.selectAlternateInterface(this.intf, pick.alt.alternate);
    await this.toIdle();
  }

  async close() {
    try { await this.dev.close(); } catch (e) { /* already gone after "leave" */ }
  }

  // Interface descriptors + the DFU functional descriptor (wTransferSize), straight from the
  // configuration descriptor: WebUSB does not expose class-specific descriptors.
  async readConfigDescriptor() {
    const get = async (len) => {
      const r = await this.dev.controlTransferIn(
        { requestType: 'standard', recipient: 'device', request: 6, value: 0x0200, index: 0 }, len);
      if (r.status !== 'ok') throw new Error('读取 USB 配置描述符失败');
      return new Uint8Array(r.data.buffer, r.data.byteOffset, r.data.byteLength);
    };
    const head = await get(9);
    const total = head[2] | (head[3] << 8);
    const b = await get(total);
    const alts = [];
    let transferSize = 0;
    for (let i = 0; i + 1 < b.length && b[i] > 0; i += b[i]) {
      const type = b[i + 1];
      if (type === 4) alts.push({ interface: b[i + 2], alternate: b[i + 3], iInterface: b[i + 8] });
      if (type === 0x21 && b[i] >= 7) transferSize = b[i + 5] | (b[i + 6] << 8);
    }
    return { alts, transferSize };
  }

  async readString(index) {
    const r = await this.dev.controlTransferIn(
      { requestType: 'standard', recipient: 'device', request: 6, value: 0x0300 | index, index: 0x0409 }, 255);
    if (r.status !== 'ok' || r.data.byteLength < 2) return '';
    const len = Math.min(r.data.getUint8(0), r.data.byteLength);
    let s = '';
    for (let i = 2; i + 1 < len; i += 2) s += String.fromCharCode(r.data.getUint16(i, true));
    return s;
  }

  // ---- DFU class requests
  async out(request, value, data) {
    const r = await this.dev.controlTransferOut(
      { requestType: 'class', recipient: 'interface', request, value, index: this.intf }, data);
    if (r.status !== 'ok') throw new Error(`DFU 请求 ${request} 被拒绝（${r.status}）`);
  }

  async in(request, value, length) {
    const r = await this.dev.controlTransferIn(
      { requestType: 'class', recipient: 'interface', request, value, index: this.intf }, length);
    if (r.status !== 'ok') throw new Error(`DFU 请求 ${request} 被拒绝（${r.status}）`);
    return r.data;
  }

  async getStatus() {
    const d = await this.in(GETSTATUS, 0, 6);
    return { status: d.getUint8(0), poll: d.getUint8(1) | (d.getUint8(2) << 8) | (d.getUint8(3) << 16), state: d.getUint8(4) };
  }

  // from whatever state the bootloader was left in (e.g. "firmware corrupt" on a blank chip) to dfuIDLE
  async toIdle() {
    let st = await this.getStatus();
    if (st.state === S.dfuERROR) {
      await this.out(CLRSTATUS, 0);
      st = await this.getStatus();
    }
    if (st.state !== S.dfuIDLE) {
      await this.out(ABORT, 0);
      st = await this.getStatus();
    }
    if (st.state !== S.dfuIDLE) throw new Error(`Bootloader 状态异常：${STATE_NAME[st.state] || st.state}`);
  }

  // After a DNLOAD: GETSTATUS starts the operation; wait out dfuDNBUSY until dfuDNLOAD-IDLE.
  async waitDownload(what, timeoutMs = 10000) {
    const t0 = performance.now();
    for (;;) {
      const st = await this.getStatus();
      if (st.state === S.dfuERROR || st.status !== 0) {
        await this.out(CLRSTATUS, 0).catch(() => {});
        throw new Error(`${what}失败（DFU status ${st.status}）`);
      }
      if (st.state === S.dfuDNLOAD_IDLE || st.state === S.dfuIDLE) return;
      if (st.state !== S.dfuDNBUSY) throw new Error(`${what}时状态异常：${STATE_NAME[st.state] || st.state}`);
      if (performance.now() - t0 > timeoutMs) throw new Error(`${what}超时`);
      await sleep(Math.max(st.poll, 2));
    }
  }

  async command(cmd, addr, what) {
    const b = new Uint8Array(5);
    b[0] = cmd;
    new DataView(b.buffer).setUint32(1, addr, true);
    await this.out(DNLOAD, 0, b);
    await this.waitDownload(what);
  }

  sectorsFor(start, length) {
    const end = start + length;
    return this.layout.sectors.filter((s) => s.start < end && s.start + s.size > start);
  }

  // ---- the whole job.  progress(phase, done, total); phase: 'erase' | 'write' | 'verify' | 'leave'
  async flash(image, progress = () => {}) {
    const start = FLASH_BASE;
    const sectors = this.sectorsFor(start, image.length);
    if (!sectors.length || sectors[sectors.length - 1].start + sectors[sectors.length - 1].size < start + image.length) {
      throw new Error('镜像超出 Flash 范围');
    }
    for (const s of sectors) {
      if (!s.erasable || !s.writable) throw new Error(`扇区 0x${s.start.toString(16)} 不可写（读保护？）`);
    }

    // erase
    let done = 0;
    const eraseTotal = sectors.reduce((a, s) => a + s.size, 0);
    progress('erase', 0, eraseTotal);
    for (const s of sectors) {
      await this.command(CMD_ERASE, s.start, `擦除 0x${s.start.toString(16)} `);
      done += s.size;
      progress('erase', done, eraseTotal);
    }

    // write: address pointer, then one chunk as block 2 (dfu-util does the same per chunk)
    for (let off = 0; off < image.length; off += this.xfer) {
      const chunk = image.subarray(off, Math.min(off + this.xfer, image.length));
      await this.command(CMD_SET_ADDRESS, start + off, '设置地址');
      await this.out(DNLOAD, 2, chunk);
      await this.waitDownload(`写入 0x${(start + off).toString(16)} `);
      progress('write', off + chunk.length, image.length);
    }

    // read back: address pointer, back to dfuIDLE, then UPLOAD blocks 2, 3, ...
    await this.command(CMD_SET_ADDRESS, start, '设置地址');
    await this.out(ABORT, 0);
    for (let off = 0, block = 2; off < image.length; off += this.xfer, block++) {
      const want = Math.min(this.xfer, image.length - off);
      const d = await this.in(UPLOAD, block, this.xfer);
      const got = new Uint8Array(d.buffer, d.byteOffset, d.byteLength);
      if (got.length < want) throw new Error(`校验时读取 0x${(start + off).toString(16)} 不完整`);
      for (let i = 0; i < want; i++) {
        if (got[i] !== image[off + i]) {
          throw new Error(`校验失败：0x${(start + off + i).toString(16)} 写入 0x${image[off + i].toString(16)}，读回 0x${got[i].toString(16)}`);
        }
      }
      progress('verify', off + want, image.length);
    }
    await this.out(ABORT, 0);

    // leave: address = start of the application, zero-length DNLOAD, GETSTATUS -> manifest + reset
    progress('leave', 0, 1);
    await this.command(CMD_SET_ADDRESS, start, '设置地址');
    await this.out(DNLOAD, 2, new Uint8Array(0));
    try { await this.getStatus(); } catch (e) { /* the device may already be resetting */ }
    progress('leave', 1, 1);
  }
}
