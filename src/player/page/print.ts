// The context menu's Print...: a picture, on a page of its own.

import type { FlashPlayer } from '../options';

/** Frames until Print...'s picture is taken: its new size makes a still movie draw again first. */
const FRAMES_TO_PRINT = 3;

export function createPrinter(player: FlashPlayer) {
  let framesToPrint = 0;

  return {
    print: () => {
      framesToPrint = FRAMES_TO_PRINT;
      player.resize();
    },
    /** A frame has been drawn: the picture can only be read in the frame that drew it. */
    drawn: () => {
      if (framesToPrint && --framesToPrint === 0) {
        printPicture(player.canvas.toDataURL());
      }
    },
  };
}

export type Printer = ReturnType<typeof createPrinter>;

const PAGE = `<!doctype html>
<style>@page { margin: 1cm } body { margin: 0 } img { max-width: 100%; max-height: 100vh }</style>
<img>`;

function printPicture(url: string): void {
  const frame = document.createElement('iframe');
  frame.style.cssText = 'position: fixed; width: 0; height: 0; border: 0; visibility: hidden';
  frame.srcdoc = PAGE;

  frame.onload = async () => {
    const page = frame.contentWindow!;
    const image = page.document.querySelector('img')!;

    image.src = url;
    // prints what there is
    await image.decode().catch(() => {});
    page.onafterprint = () => frame.remove();
    page.focus();
    page.print();
  };

  document.body.append(frame);
}
