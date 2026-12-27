// Helpers for what is in the windows.

/** An element with the HTML in it. No style attributes there: a page's Content-Security-Policy may forbid them. */
export function build(html: string, className = ''): HTMLDivElement {
  const element = document.createElement('div');
  element.className = className;
  element.innerHTML = html;
  return element;
}

/** A list box; `choose` gets the index. */
export function fillSelect(
  select: HTMLSelectElement,
  labels: string[],
  selected: number,
  choose: (index: number) => void,
): void {
  select.append(
    ...labels.map((label, i) => {
      const option = document.createElement('option');
      option.text = label;
      option.value = String(i);
      option.defaultSelected = i === selected;
      return option;
    }),
  );
  select.addEventListener('change', () => choose(select.selectedIndex));
}

/** Makes the tabs ([role=tab]) in the element work. */
export function initTabs(element: HTMLElement, first = 0): void {
  const tabs = [...element.querySelectorAll('[role=tab]')];

  const pick = (chosen: Element) => {
    for (const tab of tabs) {
      tab.setAttribute('aria-selected', String(tab === chosen));
      element.querySelector<HTMLElement>('#' + tab.getAttribute('aria-controls'))!.hidden = tab !== chosen;
    }
  };

  tabs.forEach((tab) => tab.addEventListener('click', () => pick(tab)));
  pick(tabs[first]);
}

/** A button for what cannot be undone: it works at its second click. */
export function confirmTwice(button: HTMLButtonElement, action: () => void): void {
  const label = button.textContent;
  let isSure = false;

  button.addEventListener('click', () => {
    if (isSure) {
      action();
    } else {
      isSure = true;
      button.textContent = 'Sure?';
    }
  });

  button.addEventListener('blur', () => {
    isSure = false;
    button.textContent = label;
  });
}
