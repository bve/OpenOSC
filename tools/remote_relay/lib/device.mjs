// The relay side of wire protocol openosc.scpi.v1 and the per-device operation queue.
import { EventEmitter } from 'node:events';

export const Subprotocol = 'openosc.scpi.v1';
export const ChunkBytes = 1024;
const ControlBytes = 512;

export class RelayError extends Error {
  constructor(status, code, message) { super(message); this.status = status; this.code = code; }
}
export class ScpiError extends RelayError {
  constructor(scpiCode, text) { super(422, 'instrument_error', `Instrument error ${scpiCode}: ${text}`); this.scpiCode = scpiCode; }
}

// One authenticated WebSocket from a device. Holds at most one SCPI session.
export class DeviceLink extends EventEmitter {
  constructor(ws, device, config, log) {
    super();
    this.ws = ws;
    this.device = device;
    this.config = config;
    this.log = log;
    this.state = 'hello';
    this.info = {};
    this.connectedAt = Date.now();
    this.lastFrameAt = Date.now();
    this.buffer = [];
    this.buffered = 0;
    this.waiter = null;
    this.busyOperation = false;
    this.pending = null; // { resolve, reject, timer } for open/close
    this.closing = null;
    this.helloTimer = setTimeout(() => this.drop('No hello'), config.helloMs);
    this.pingTimer = setInterval(() => this.keepAlive(), Math.min(config.pingMs, config.silenceMs / 3));
    for (const t of [this.helloTimer, this.pingTimer]) t.unref?.();
    ws.on('message', (data, binary) => this.message(data, binary));
    ws.on('ping', () => { this.lastFrameAt = Date.now(); });
    ws.on('pong', () => { this.lastFrameAt = Date.now(); });
    ws.on('close', (code, reason) => this.gone(code, reason));
  }

  get online() { return this.state !== 'hello' && this.state !== 'gone'; }

  keepAlive() {
    if (Date.now() - this.lastFrameAt >= this.config.silenceMs) return this.drop('Device silent');
    this.ws.ping();
  }

  // A protocol violation, a timeout or a stalled operation ends the whole connection. The device
  // reconnects with a new session, so a late reply cannot be taken for the answer to a new command.
  drop(reason) {
    if (this.state === 'gone') return;
    this.log('warn', 'device connection reset', { device: this.device.id, reason });
    this.ws.close(1008, reason.slice(0, 100));
    this.gone(1008, reason);
  }

  gone(code, reason) {
    if (this.state === 'gone') return;
    this.state = 'gone';
    clearTimeout(this.helloTimer);
    clearInterval(this.pingTimer);
    clearTimeout(this.idleTimer);
    const error = new RelayError(503, 'device_disconnected', 'The device disconnected. An in-flight command may have run.');
    this.settle(error);
    this.failReader(error);
    this.emit('gone', code, reason);
  }

  settle(error, value) {
    const pending = this.pending;
    if (!pending) return;
    this.pending = null;
    clearTimeout(pending.timer);
    if (error) pending.reject(error); else pending.resolve(value);
  }

  message(data, binary) {
    this.lastFrameAt = Date.now();
    if (binary) {
      if (this.state === 'closing') return; // Output still in flight when the relay ended the session.
      if (this.state !== 'ready' || !this.busyOperation) return this.drop(`Unexpected binary message in state ${this.state}`);
      if (data.length > ChunkBytes) return this.drop('Binary message larger than 1024 bytes');
      this.buffer.push(data);
      this.buffered += data.length;
      if (this.buffered > (this.limit || ChunkBytes * 4)) return this.drop('Device sent more data than the operation allows');
      return this.wake();
    }
    if (data.length > ControlBytes) return this.drop('Control message too long');
    const space = data.indexOf(' ');
    const word = space < 0 ? data : data.slice(0, space);
    const rest = space < 0 ? '' : data.slice(space + 1);
    if (this.state === 'hello') {
      if (word !== 'hello') return this.drop('First message must be hello');
      if (rest) {
        try {
          const info = JSON.parse(rest);
          if (info && typeof info === 'object' && !Array.isArray(info)) this.info = sanitizeInfo(info);
        } catch { return this.drop('Invalid hello details'); }
      }
      clearTimeout(this.helloTimer);
      this.state = 'idle';
      this.emit('online');
      return;
    }
    if (rest) return this.drop(`Unexpected arguments for ${word}`);
    if (this.state === 'opening' && (word === 'ready' || word === 'busy' || word === 'closed')) {
      this.state = word === 'ready' ? 'ready' : 'idle';
      this.fresh = word === 'ready';
      if (word === 'ready') this.settle(null, true);
      else this.settle(word === 'busy'
        ? new RelayError(409, 'device_busy', 'Another wireless client is using the instrument.')
        : new RelayError(409, 'session_refused', 'The instrument refused the session (USB serial port in use or link unavailable).'));
      return;
    }
    if (word === 'closed' && (this.state === 'ready' || this.state === 'closing')) {
      const expected = this.state === 'closing';
      this.state = 'idle';
      this.clearInput();
      this.settle(null, true);
      if (!expected) this.failReader(new RelayError(409, 'session_closed', 'The instrument ended the session. The last command may or may not have run.'));
      return;
    }
    return this.drop(`Unexpected message ${word.slice(0, 16)} in state ${this.state}`);
  }

  request(word, state, ms, error) {
    return new Promise((resolve, reject) => {
      this.state = state;
      this.pending = { resolve, reject, timer: setTimeout(() => { reject(error); this.pending = null; this.drop(error.message); }, ms) };
      this.ws.send(word);
    });
  }

  async openSession() {
    clearTimeout(this.idleTimer);
    if (this.closing) await this.closing;
    if (this.state === 'ready') return;
    if (this.state !== 'idle') throw new RelayError(503, 'device_unavailable', 'The device is not ready.');
    await this.request('open', 'opening', this.config.openMs,
      new RelayError(504, 'open_timeout', 'The device did not confirm the session in time.'));
  }

  async closeSession() {
    clearTimeout(this.idleTimer);
    if (this.closing) return this.closing;
    if (this.state !== 'ready') return;
    this.closing = this.request('close', 'closing', this.config.closeMs,
      new RelayError(504, 'close_timeout', 'The device did not confirm the end of the session.'))
      .finally(() => { this.closing = null; });
    return this.closing;
  }

  scheduleClose() {
    clearTimeout(this.idleTimer);
    if (this.state !== 'ready') return;
    this.idleTimer = setTimeout(() => this.closeSession().catch(() => {}), this.config.sessionIdleMs);
    this.idleTimer.unref?.();
  }

  // ---- SCPI stream ----
  write(text) {
    if (this.state !== 'ready') throw new RelayError(409, 'session_closed', 'The instrument session ended.');
    const bytes = Buffer.from(text, 'latin1');
    for (let at = 0; at < bytes.length; at += ChunkBytes) this.ws.send(bytes.subarray(at, at + ChunkBytes), true);
  }

  clearInput() { this.buffer = []; this.buffered = 0; }

  wake() {
    const waiter = this.waiter;
    if (waiter && this.buffered >= waiter.need()) { this.waiter = null; waiter.resolve(); }
  }

  failReader(error) {
    const waiter = this.waiter;
    this.waiter = null;
    if (waiter) waiter.reject(error);
  }

  wait(need, deadline) {
    if (this.buffered >= need()) return Promise.resolve();
    if (this.state !== 'ready') return Promise.reject(new RelayError(409, 'session_closed', 'The instrument session ended.'));
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        this.waiter = null;
        reject(new RelayError(504, 'operation_timeout', 'The instrument did not answer in time. An in-flight command may have run.'));
      }, Math.max(0, deadline - Date.now()));
      this.waiter = { need, resolve: () => { clearTimeout(timer); resolve(); }, reject: (e) => { clearTimeout(timer); reject(e); } };
    });
  }

  take(count) {
    // A closed message in the same read as the data can clear the input after the waiter woke.
    if (count > this.buffered) throw new RelayError(409, 'session_closed', 'The instrument ended the session. The last command may or may not have run.');
    const out = Buffer.concat(this.buffer, this.buffered);
    this.buffer = count < out.length ? [out.subarray(count)] : [];
    this.buffered = out.length - count;
    return out.subarray(0, count);
  }

  indexOf(byte) {
    let offset = 0;
    for (const chunk of this.buffer) {
      const at = chunk.indexOf(byte);
      if (at >= 0) return offset + at;
      offset += chunk.length;
    }
    return -1;
  }

  async readLine(deadline, maxBytes = 4096) {
    let found = -1;
    await this.wait(() => {
      found = this.indexOf(10);
      if (found < 0 && this.buffered > maxBytes) return 0; // Resolve and report below.
      return found < 0 ? Infinity : 0;
    }, deadline);
    if (found < 0 || found > maxBytes) throw new RelayError(502, 'reply_too_long', 'The instrument reply was longer than expected.');
    return this.take(found + 1).toString('latin1').replace(/\r?\n$/, '');
  }

  async readExact(count, deadline) {
    await this.wait(() => count, deadline);
    return this.take(count);
  }
}

function sanitizeInfo(info) {
  const out = {};
  for (const key of ['model', 'fw', 'esp']) {
    const value = info[key];
    if (typeof value === 'string' || typeof value === 'number')
      out[key] = String(value).slice(0, 64);
  }
  return out;
}

// One device's operations run one at a time over its current connection.
export class DeviceHub {
  constructor(config, log) {
    this.config = config;
    this.log = log;
    this.links = new Map();
    this.queues = new Map();
  }

  attach(link) {
    const old = this.links.get(link.device.id);
    if (old) old.drop('Replaced by a new connection');
    this.links.set(link.device.id, link);
    link.on('gone', () => { if (this.links.get(link.device.id) === link) this.links.delete(link.device.id); });
  }

  status(id) {
    const link = this.links.get(id);
    if (!link || !link.online) return { online: false };
    return { online: true, session: link.state, since: new Date(link.connectedAt).toISOString(), info: link.info };
  }

  run(id, operation) {
    const link = this.links.get(id);
    if (!link?.online) return Promise.reject(new RelayError(503, 'device_offline', 'The device is not connected.'));
    const queue = this.queues.get(id) || { tail: Promise.resolve(), waiting: 0 };
    this.queues.set(id, queue);
    if (queue.waiting >= this.config.queueLimit)
      return Promise.reject(new RelayError(429, 'queue_full', 'Too many operations are waiting for this device.'));
    ++queue.waiting;
    const result = queue.tail.then(() => {
      if (this.links.get(id) !== link || !link.online)
        throw new RelayError(503, 'device_disconnected', 'The device disconnected before the operation started.');
      return this.execute(link, operation);
    });
    queue.tail = result.catch(() => {}).finally(() => { --queue.waiting; });
    return result;
  }

  async execute(link, operation) {
    const timeout = Math.min(operation.timeoutMs || this.config.operationMs, operation.maxTimeoutMs || Infinity);
    const deadline = Date.now() + timeout;
    await link.openSession();
    link.busyOperation = true;
    link.limit = (operation.maxBytes || 64 * 1024) + 8192;
    try {
      if (link.fresh) link.write('*CLS\n'); // A new session starts with an empty error queue.
      link.fresh = false;
      const result = await operation.run(scpiFor(link, deadline, operation.maxBytes || 64 * 1024));
      if (link.buffered) throw badReply('Unexpected bytes after the reply');
      return result;
    } catch (error) {
      // A timeout or malformed reply can leave answers in flight: end the connection.
      if (!(error instanceof RelayError) || ['operation_timeout', 'reply_too_long', 'bad_reply'].includes(error.code))
        link.drop(error.message);
      else if (error instanceof ScpiError && link.state === 'ready') {
        try { link.write('*CLS\n'); } catch {}
      }
      throw error;
    } finally {
      link.busyOperation = false;
      link.limit = 0;
      if (link.state === 'ready') link.scheduleClose();
    }
  }
}

export function badReply(message) { return new RelayError(502, 'bad_reply', message); }

function scpiFor(link, deadline, maxBytes) {
  const io = {
    async query(command) {
      link.write(`${command}\n`);
      return link.readLine(deadline);
    },
    async error() {
      link.write('SYST:ERR?\n');
      const line = await link.readLine(deadline);
      const match = /^([+-]?\d+),"(.*)"$/.exec(line);
      if (!match) throw badReply(`Unexpected error queue reply: ${line.slice(0, 60)}`);
      return { code: Number(match[1]), text: match[2] };
    },
    async check() {
      const e = await io.error();
      if (e.code !== 0) throw new ScpiError(e.code, e.text);
    },
    async command(command) {
      link.write(`${command}\n`);
      await io.check();
    },
    async queryBlock(command) {
      link.write(`${command}\n`);
      const first = await link.readExact(1, deadline);
      if (first[0] !== 0x23) {
        const rest = await link.readLine(deadline);
        await io.check();
        throw badReply(`Expected a data block, got ${(first.toString('latin1') + rest).slice(0, 40)}`);
      }
      const digits = Number((await link.readExact(1, deadline)).toString('latin1'));
      if (!(digits >= 1 && digits <= 9)) throw badReply('Invalid block header');
      const text = (await link.readExact(digits, deadline)).toString('latin1');
      if (!/^\d+$/.test(text)) throw badReply('Invalid block length');
      const length = Number(text);
      if (length > maxBytes) throw badReply(`Block of ${length} bytes exceeds the ${maxBytes}-byte limit`);
      const data = await link.readExact(length, deadline);
      const end = await link.readExact(1, deadline);
      if (end[0] !== 10) throw badReply('Block is not followed by LF');
      await io.check(); // An interrupted block is padded and queues -230.
      return data;
    },
  };
  return io;
}
