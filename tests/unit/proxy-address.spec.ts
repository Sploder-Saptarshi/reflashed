// What the Settings window says about a socket proxy's address that the visitor types (src/common/proxy-address.ts).

import { expect, test } from '@playwright/test';
import { proxyProblem } from '../../src/common/proxy-address';

test('a WebSocket address is fine, with the {host} and {port} that are filled in later', () => {
  expect(proxyProblem('ws://127.0.0.1:8181/{host}/{port}?tls={tls}')).toBe('');
  expect(proxyProblem('wss://proxy.example/{host}')).toBe('');
});

test('others are told what is wrong', () => {
  expect(proxyProblem('https://proxy.example/')).toContain('ws://');
  // without a scheme, "localhost:" is one
  expect(proxyProblem('localhost:8181')).toContain('ws://');
  expect(proxyProblem('proxy.example')).toContain('not an address');
});
