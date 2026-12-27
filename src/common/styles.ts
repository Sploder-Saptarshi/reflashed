/**
 * Adds a style sheet to a shadow root, and returns what changes it. As an object: a Content-Security-Policy may forbid
 * <style>.
 */
export function addStyles(root: ShadowRoot, text: string): (text: string) => void {
  try {
    const sheet = new CSSStyleSheet();
    sheet.replaceSync(text);
    root.adoptedStyleSheets = [...root.adoptedStyleSheets, sheet];
    return (changed) => sheet.replaceSync(changed);
  } catch {
    const style = document.createElement('style');
    style.textContent = text;
    root.prepend(style);
    return (changed) => {
      style.textContent = changed;
    };
  }
}
