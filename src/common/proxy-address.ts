/** What is wrong with a socket proxy's address as a visitor typed it, or ''. */
export function proxyProblem(address: string): string {
  try {
    const { protocol } = new URL(address.replace(/[{}]/g, ''));
    return /^wss?:$/.test(protocol) ? '' : 'The address starts with ws:// or wss://';
  } catch {
    return 'This is not an address';
  }
}
