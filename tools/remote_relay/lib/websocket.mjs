import { EventEmitter } from 'node:events';
import { STATUS_CODES } from 'node:http';
import { WebSocket, WebSocketServer } from 'ws';

export class Connection extends EventEmitter {
  constructor(socket) {
    super();
    this.socket = socket;
    socket.on('error', () => {}); // The paired close event releases the session.
    socket.on('message', (data, binary) => this.emit('message', binary ? data : data.toString('utf8'), binary));
    socket.on('close', (code, reason) => this.emit('close', code, reason.toString('utf8')));
    socket.on('ping', (data) => this.emit('ping', data));
    socket.on('pong', (data) => this.emit('pong', data));
  }

  get bufferedAmount() { return this.socket.bufferedAmount; }

  send(data, binary = typeof data !== 'string') {
    if (this.socket.readyState === WebSocket.OPEN) this.socket.send(data, { binary });
  }

  ping(data) {
    if (this.socket.readyState === WebSocket.OPEN) this.socket.ping(data);
  }

  close(code, reason) { this.socket.close(code, reason); }
  terminate() { this.socket.terminate(); }
}

export function deviceSockets(protocol, maxPayload) {
  return new WebSocketServer({
    noServer: true, perMessageDeflate: false, clientTracking: false, maxPayload,
    maxFragments: 32, maxBufferedChunks: 1024, maxPendingAutoPongs: 4, closeTimeout: 500,
    handleProtocols: (protocols) => protocols.has(protocol) && protocol,
  });
}

export function acceptUpgrade(server, req, socket, head, accepted) {
  server.handleUpgrade(req, socket, head, (ws) => accepted(new Connection(ws)));
}

export function refuseUpgrade(socket, status, message) {
  const body = Buffer.from(`${message}\n`);
  socket.end(Buffer.concat([
    Buffer.from(`HTTP/1.1 ${status} ${STATUS_CODES[status]}\r\nConnection: close\r\nContent-Type: text/plain\r\nContent-Length: ${body.length}\r\n\r\n`),
    body,
  ]));
}
