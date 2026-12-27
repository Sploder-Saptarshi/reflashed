/**
 * The function a page has for the fscommand() calls of its element: <name>_DoFSCommand, as for the plug-in, or
 * <id>_DoFSCommand, as for Internet Explorer's.
 */
export function pageFsCommand(names: (string | null | undefined)[]): unknown {
  const page = window as unknown as Record<string, unknown>;
  return names.map((name) => (name ? page[name + '_DoFSCommand'] : undefined)).find((found) => found);
}
