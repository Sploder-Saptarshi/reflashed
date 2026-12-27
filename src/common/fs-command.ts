/** The function a page has for the fscommand() calls of its element with `id`: <id>_DoFSCommand, as for the plug-in. */
export const pageFsCommand = (id: string | null | undefined): unknown =>
  id ? (window as unknown as Record<string, unknown>)[id + '_DoFSCommand'] : undefined;
