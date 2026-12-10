// "固件更新" (Firmware update) card: flash the latest published build, or a local .bin, over USB DFU.
//
// The latest build is firmware/manifest.json + firmware/firmware.bin next to this page; the
// GitHub Actions workflow (.github/workflows/pages.yml) builds and publishes both on every
// push to master.  Flow when the board is connected:
//   send `dfu` on the serial port -> the board reboots into its ROM bootloader -> WebUSB opens
//   "STM32 BOOTLOADER" (the browser asks once which device to allow) -> erase / write / verify
//   -> the board restarts -> the page reconnects to its serial port.
// A blank board, or one whose firmware does not start: hold BOOT while plugging in USB, then
// click the button; the same flow continues from the bootloader.

import { usbSupported, DFU_FILTER, isDfuDevice, prepareImage, DfuSeDevice } from './dfu.js';
import { L, bi, onLang } from './i18n.js';

const GRANTED_KEY = 'flapfc.dfuAllowed';   // the browser has allowed "STM32 BOOTLOADER" before
const CDC = { usbVendorId: 0x0483, usbProductId: 0x5740 };
const $ = (id) => document.getElementById(id);
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

const PHASES = {
  erase: [0, 12, '擦除', 'Erasing'],
  write: [12, 72, '写入', 'Writing'],
  verify: [72, 98, '校验', 'Verifying'],
  leave: [98, 100, '重启', 'Restarting'],
};

// an Error that carries its message in both languages
function biError(zh, en) {
  return Object.assign(new Error(L(zh, en)), { zh, en });
}

async function sha256Hex(bytes) {
  const d = new Uint8Array(await crypto.subtle.digest('SHA-256', bytes));
  return Array.from(d, (x) => x.toString(16).padStart(2, '0')).join('');
}

// hooks: serialLink() -> the open serial link or null;  reconnect(port) -> Promise;  log(text)
export function initFlasher(hooks) {
  let latest = null;         // { m: manifest, image }
  let latestError = null;   // { zh, en }
  let board = null;          // the firmware's "hello" object
  let connected = false;
  let busy = false;
  let pick = null;           // resolve() of a pending "选择 Bootloader 设备" click
  let fileImage = null;      // { name, image }

  const btn = $('btn-flash');
  const fileInput = $('fw-file');
  const fileBtn = $('btn-flash-file');
  const cancelBtn = $('btn-flash-cancel');
  const bar = $('fw-progress');

  function status(zh, en = zh, s = '') {
    const el = $('fw-status');
    bi(el, zh, en);
    el.dataset.s = s;
  }

  function progress(pct) {
    bar.hidden = pct == null;
    if (pct != null) bar.firstElementChild.style.width = `${pct.toFixed(1)}%`;
  }

  function render() {
    const m = latest && latest.m;
    $('fw-latest').textContent = m
      ? `v${m.version} · ${m.git} · ${new Date(m.date).toLocaleString(L('zh-CN', 'en-GB'), { dateStyle: 'medium', timeStyle: 'short' })}`
      : latestError ? L(latestError.zh, latestError.en) : L('读取中…', 'Loading…');
    $('fw-board').textContent = board
      ? `v${board.fw}${board.git ? ` · ${board.git}` : ''}`
      : connected ? L('读取中…', 'Reading…') : L('未连接', 'Not connected');

    const badge = $('fw-badge');
    let s = 'unknown', text = '–';
    if (board && m) {
      if (board.git === m.git) { s = 'good'; text = L('已是最新', 'Up to date'); }
      else if (board.git && board.git.endsWith('+')) { s = 'unknown'; text = L('本地开发版本', 'Local build'); }
      else { s = 'warning'; text = L('有新版本', 'Update available'); }
    }
    badge.dataset.s = s;
    badge.textContent = text;

    if (pick) {
      btn.textContent = L('选择 Bootloader 设备', 'Select bootloader device');
      btn.disabled = false;
    } else {
      btn.textContent = m ? L(`烧录最新固件 v${m.version}`, `Flash latest firmware v${m.version}`) : L('烧录最新固件', 'Flash latest firmware');
      btn.disabled = busy || !usbSupported || !latest;
    }
    fileBtn.disabled = busy || !usbSupported;
    cancelBtn.hidden = !pick;
  }

  async function loadLatest() {
    try {
      const r = await fetch('firmware/manifest.json', { cache: 'no-store' });
      if (!r.ok) {
        throw r.status === 404
          ? biError('还没有发布（只能烧录本地文件）', 'Not published yet (local files only)')
          : biError(`读取失败（HTTP ${r.status}）`, `Could not load (HTTP ${r.status})`);
      }
      const m = await r.json();
      const b = await fetch(`firmware/${m.file}?v=${encodeURIComponent(m.git)}`, { cache: 'no-store' });
      if (!b.ok) throw biError(`下载固件失败（HTTP ${b.status}）`, `Firmware download failed (HTTP ${b.status})`);
      const bytes = new Uint8Array(await b.arrayBuffer());
      if (bytes.length !== m.size || (await sha256Hex(bytes)) !== m.sha256) {
        throw biError('固件文件和清单对不上，请刷新页面', 'The firmware file does not match its manifest; reload the page');
      }
      latest = { m, image: prepareImage(bytes) };
      latestError = null;
    } catch (e) {
      latest = null;
      latestError = { zh: e.zh || e.message, en: e.en || e.message };
    }
    render();
  }

  // ---- getting hold of the bootloader

  async function requestDfu() {
    try {
      const d = await navigator.usb.requestDevice({ filters: [DFU_FILTER] });
      localStorage.setItem(GRANTED_KEY, '1');
      return d;
    } catch (e) {
      if (e.name === 'NotFoundError') return null; // the chooser was closed
      throw e;
    }
  }

  // An allowed "STM32 BOOTLOADER" plugged in within ms (connect events only fire for allowed devices).
  function waitForDfu(ms) {
    return new Promise((resolve) => {
      let done = false;
      const finish = (d) => {
        if (done) return;
        done = true;
        navigator.usb.removeEventListener('connect', onConnect);
        clearInterval(poll);
        clearTimeout(timer);
        resolve(d);
      };
      const onConnect = (ev) => { if (isDfuDevice(ev.device)) finish(ev.device); };
      navigator.usb.addEventListener('connect', onConnect);
      const poll = setInterval(async () => {
        const d = (await navigator.usb.getDevices()).find(isDfuDevice);
        if (d) finish(d);
      }, 500);
      const timer = setTimeout(() => finish(null), ms);
    });
  }

  function waitForPickClick() {
    return new Promise((resolve, reject) => {
      pick = { resolve, reject };
      render();
    });
  }

  async function obtainDevice() {
    let dev = (await navigator.usb.getDevices()).find(isDfuDevice);
    if (dev) return dev; // already in the bootloader (BOOT button, or a previous attempt)

    const link = hooks.serialLink();
    if (link) {
      status('正在让板子进入 Bootloader…', 'Putting the board into its bootloader…');
      hooks.log('> dfu');
      link.send('dfu');
    }
    const allowed = localStorage.getItem(GRANTED_KEY) === '1';
    if (link && allowed) {
      dev = await waitForDfu(10000);
      if (dev) return dev;
      status('没有检测到 Bootloader。点“选择 Bootloader 设备”手动选择；还没出现的话，按住 BOOT 重新插 USB。',
        'No bootloader detected. Click “Select bootloader device” to pick it by hand; if it does not appear, hold BOOT and plug USB in again.', 'warning');
    } else if (!navigator.userActivation || navigator.userActivation.isActive) {
      if (link) {
        status('请在浏览器弹窗里选择 “STM32 BOOTLOADER”（板子重启后约 1 秒出现）。只有第一次需要选。',
          'Choose “STM32 BOOTLOADER” in the browser dialog (it appears about 1 s after the board restarts). This is only needed the first time.');
      } else {
        status('按住 BOOT 插上 USB（或已经在 Bootloader 里），然后在浏览器弹窗里选择 “STM32 BOOTLOADER”。',
          'Hold BOOT while plugging in USB (unless the board is already in its bootloader), then choose “STM32 BOOTLOADER” in the browser dialog.');
      }
      return requestDfu();
    } else {
      if (link) status('点“选择 Bootloader 设备”继续。', 'Click “Select bootloader device” to continue.', 'warning');
      else status('按住 BOOT 插上 USB，然后点“选择 Bootloader 设备”。', 'Hold BOOT while plugging in USB, then click “Select bootloader device”.', 'warning');
    }
    await waitForPickClick();
    status('请在浏览器弹窗里选择 “STM32 BOOTLOADER”。', 'Choose “STM32 BOOTLOADER” in the browser dialog.');
    return requestDfu();
  }

  // ---- after flashing: find the board's serial port again

  function waitForSerialPort(ms) {
    if (!('serial' in navigator)) return Promise.resolve(null);
    return new Promise((resolve) => {
      let done = false;
      const match = (p) => {
        const i = p.getInfo();
        return i.usbVendorId === CDC.usbVendorId && i.usbProductId === CDC.usbProductId;
      };
      const finish = (p) => {
        if (done) return;
        done = true;
        navigator.serial.removeEventListener('connect', onConnect);
        clearTimeout(timer);
        resolve(p);
      };
      const onConnect = (ev) => { if (match(ev.target)) finish(ev.target); };
      navigator.serial.addEventListener('connect', onConnect);
      // already back before we started listening, and the only allowed board
      setTimeout(async () => {
        const ports = (await navigator.serial.getPorts()).filter(match);
        if (ports.length === 1) finish(ports[0]);
      }, 2500);
      const timer = setTimeout(() => finish(null), ms);
    });
  }

  // ---- the whole job

  async function run(getImage) {
    if (busy) return;
    busy = true;
    render();
    let dfu = null;
    const wasConnected = !!hooks.serialLink();
    try {
      const { image, label } = await getImage();
      const device = await obtainDevice();
      if (!device) { status('已取消。', 'Cancelled.'); return; }

      dfu = new DfuSeDevice(device);
      status('正在打开 Bootloader…', 'Opening the bootloader…');
      await dfu.open();
      hooks.log(L(`— 烧录 ${label}（${image.length} 字节）—`, `— flashing ${label} (${image.length} bytes) —`));
      await dfu.flash(image, (phase, done, total) => {
        const [a, b, zh, en] = PHASES[phase];
        const pct = Math.round((100 * done) / Math.max(total, 1));
        progress(a + ((b - a) * done) / Math.max(total, 1));
        status(`${zh}中… ${pct}%`, `${en}… ${pct}%`);
      });
      await dfu.close();
      dfu = null;
      progress(100);
      hooks.log(L('— 烧录完成，板子重启 —', '— flash complete, board restarting —'));

      status('烧录完成，板子正在重启…', 'Flash complete, the board is restarting…', 'good');
      const port = await waitForSerialPort(wasConnected ? 15000 : 6000);
      if (port) {
        status('烧录完成，已重新连接。', 'Flash complete, reconnected.', 'good');
        await hooks.reconnect(port);
      } else {
        status('烧录完成。点“连接板子”查看新固件。', 'Flash complete. Click “Connect board” to see the new firmware.', 'good');
      }
    } catch (e) {
      if (e.cancelled) {
        status('已取消。', 'Cancelled.');
      } else {
        status(`烧录没有完成：${e.message}。板子不会变砖：按住 BOOT 重新插 USB，再点一次烧录即可。`,
          `Flashing did not finish: ${e.message}. The board cannot be bricked: hold BOOT, plug USB in again and flash once more.`, 'critical');
        hooks.log(L(`烧录失败：${e.message}`, `Flash failed: ${e.message}`));
      }
      if (dfu) await dfu.close();
    } finally {
      busy = false;
      pick = null;
      setTimeout(() => { if (!busy) progress(null); }, 4000);
      render();
    }
  }

  btn.addEventListener('click', () => {
    if (pick) { const p = pick; pick = null; render(); p.resolve(); return; }
    if (!latest) return;
    run(async () => ({ image: latest.image, label: `v${latest.m.version} (${latest.m.git})` }));
  });

  fileBtn.addEventListener('click', () => fileInput.click());
  fileInput.addEventListener('change', async () => {
    const f = fileInput.files[0];
    fileInput.value = '';
    if (!f) return;
    try {
      fileImage = { name: f.name, image: prepareImage(await f.arrayBuffer()) };
    } catch (e) {
      status(`${f.name}：${e.message}`, `${f.name}: ${e.message}`, 'critical');
      return;
    }
    // choosing the file used up the click; the bootloader may need one more
    run(async () => ({ image: fileImage.image, label: fileImage.name }));
  });

  cancelBtn.addEventListener('click', () => {
    if (!pick) return;
    const p = pick;
    pick = null;
    const e = new Error(L('已取消', 'Cancelled'));
    e.cancelled = true;
    p.reject(e);
  });

  status(''); // replaces the "scripts did not load" hint in index.html
  if (!usbSupported) {
    status('当前浏览器不支持 WebUSB，不能在网页上烧录。请用电脑版 Chrome 或 Edge。',
      'This browser does not support WebUSB, so it cannot flash from the page. Use desktop Chrome or Edge.', 'warning');
  }
  onLang(render);
  render();
  loadLatest();

  return {
    setBoard(hello) { board = hello; render(); },
    setConnected(on) { connected = on; if (!on) board = null; render(); },
  };
}
