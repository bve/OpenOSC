// MCP Streamable HTTP endpoint without server-initiated streams. Every request gets one JSON response,
// and tools/call runs the same typed operations as the browser API.
import { RelayError } from './device.mjs';
import { Operations } from './operations.mjs';

export const ProtocolVersions = ['2025-11-25', '2025-06-18', '2025-03-26'];
const ServerInfo = { name: 'openosc-remote-relay', version: '1.0.0' };

function tools(user, devicesFor) {
  const devices = devicesFor(user);
  const list = [{
    name: 'list_devices',
    description: 'Instruments this token may use, whether each is connected, and the permissions granted.',
    inputSchema: { type: 'object', properties: {}, additionalProperties: false },
    annotations: { readOnlyHint: true },
  }];
  for (const op of Operations) {
    const allowed = devices.filter((d) => d.permissions.includes(op.permission)).map((d) => d.id);
    if (!allowed.length) continue;
    list.push({
      name: op.name,
      description: op.description,
      inputSchema: {
        type: 'object',
        properties: { device: { type: 'string', enum: allowed, description: 'Device ID from list_devices' }, ...op.schema },
        required: ['device', ...(op.required || [])],
        additionalProperties: false,
      },
      annotations: { readOnlyHint: op.permission === 'read', destructiveHint: false, openWorldHint: false },
    });
  }
  return list;
}

function rpcError(id, code, message) { return { jsonrpc: '2.0', id: id ?? null, error: { code, message } }; }

export async function handleMcp(req, res, { authenticateUser, devicesFor, runFor, readJson, send, sendError }) {
  if (req.method !== 'POST') return send(res, 405, { error: { code: 'method_not_allowed', message: 'Use POST.' } }, undefined, { Allow: 'POST' });
  let user;
  try { user = authenticateUser(req); } catch (error) { return sendError(res, error); }
  const accepts = String(req.headers.accept || '').split(',').map((entry) => entry.split(';')[0].trim().toLowerCase());
  if (!accepts.includes('application/json') || !accepts.includes('text/event-stream'))
    return send(res, 406, rpcError(null, -32600, 'Accept application/json and text/event-stream.'));
  const version = req.headers['mcp-protocol-version'];
  if (version && !ProtocolVersions.includes(version))
    return send(res, 400, rpcError(null, -32600, `Unsupported MCP-Protocol-Version ${version}`));
  let message;
  try { message = await readJson(req, 65536); } catch (error) { return send(res, 400, rpcError(null, -32700, error.message)); }
  if (Array.isArray(message) || !message || message.jsonrpc !== '2.0' || typeof message.method !== 'string') {
    if (message && message.jsonrpc === '2.0' && message.method === undefined && ('result' in message || 'error' in message))
      return send(res, 202, ''); // A response to a server request: none are sent, so it is ignored.
    return send(res, 400, rpcError(message?.id, -32600, 'Invalid JSON-RPC request'));
  }
  const { id, method, params = {} } = message;
  if (id !== undefined && typeof id !== 'number' && typeof id !== 'string')
    return send(res, 400, rpcError(null, -32600, 'Invalid JSON-RPC request ID'));
  if (params === null || typeof params !== 'object' || Array.isArray(params))
    return send(res, 400, rpcError(id, -32602, 'Expected a parameters object'));
  if (id === undefined) return send(res, 202, ''); // Notifications, including notifications/initialized.
  const reply = (result) => send(res, 200, { jsonrpc: '2.0', id, result });
  switch (method) {
    case 'initialize': {
      const requested = params.protocolVersion;
      return reply({
        protocolVersion: ProtocolVersions.includes(requested) ? requested : ProtocolVersions[0],
        capabilities: { tools: { listChanged: false } },
        serverInfo: ServerInfo,
        instructions: 'Tools read and adjust OpenOSC instruments connected to this relay. Call list_devices first. ' +
          'Each call opens or reuses one instrument session; operations on a device run one at a time.',
      });
    }
    case 'ping': return reply({});
    case 'tools/list': return reply({ tools: tools(user, devicesFor) });
    case 'tools/call': {
      const name = params.name;
      const args = params.arguments ?? {};
      if (typeof name !== 'string' || typeof args !== 'object' || Array.isArray(args) || args === null)
        return send(res, 200, rpcError(id, -32602, 'Invalid tool call'));
      if (name === 'list_devices') {
        const devices = devicesFor(user);
        return reply({ content: [{ type: 'text', text: JSON.stringify(devices) }], structuredContent: { devices } });
      }
      if (!tools(user, devicesFor).some((t) => t.name === name)) return send(res, 200, rpcError(id, -32602, `Unknown tool ${name}`));
      const { device, ...rest } = args;
      try {
        if (typeof device !== 'string') throw new RelayError(400, 'invalid_parameter', 'device is required');
        const result = await runFor(user, device, name, rest);
        if (result.image) {
          return reply({ content: [{ type: 'image', data: result.image.toString('base64'), mimeType: result.mime }] });
        }
        return reply({ content: [{ type: 'text', text: JSON.stringify(result.json) }], structuredContent: result.json });
      } catch (error) {
        if (!(error instanceof RelayError)) throw error;
        return reply({ content: [{ type: 'text', text: `${error.code}: ${error.message}` }], isError: true });
      }
    }
    default: return send(res, 200, rpcError(id, -32601, `Method ${method} not found`));
  }
}
