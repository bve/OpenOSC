#!/usr/bin/env node
// OpenOSC remote relay. Usage:
//   node relay.mjs serve [config.json]   Start the relay (config path also from OPENOSC_RELAY_CONFIG).
//   node relay.mjs token                 Print a new random token and its SHA-256 for the config file.
import { loadConfig, newToken } from './lib/config.mjs';
import { createRelay, defaultLog } from './lib/server.mjs';

const [command = 'serve', path = process.env.OPENOSC_RELAY_CONFIG] = process.argv.slice(2);

if (command === 'token') {
  const { token, sha256 } = newToken();
  process.stdout.write(`token:  ${token}\nsha256: ${sha256}\n`);
} else if (command === 'serve') {
  if (!path) {
    process.stderr.write('Give the configuration file as an argument or in OPENOSC_RELAY_CONFIG.\n');
    process.exit(2);
  }
  let config;
  try { config = loadConfig(path); } catch (error) {
    process.stderr.write(`Configuration error: ${error.message}\n`);
    process.exit(2);
  }
  const relay = createRelay(config);
  const address = await relay.listen();
  defaultLog('info', 'relay listening', { address: address.address, port: address.port, tls: Boolean(config.tls),
    devicePath: config.devicePath, mcp: config.mcp, devices: config.devices.size, users: config.users.size });
  const stop = () => relay.close().then(() => process.exit(0));
  process.on('SIGINT', stop);
  process.on('SIGTERM', stop);
} else {
  process.stderr.write('Commands: serve [config.json], token\n');
  process.exit(2);
}
