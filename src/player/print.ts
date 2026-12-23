// The context menu's Print...: a picture, on a page of its own.

const PAGE = `<!doctype html>
<style>@page { margin: 1cm } body { margin: 0 } img { max-width: 100%; max-height: 100vh }</style>
<img>`;

export function printPicture(url: string): void {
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
