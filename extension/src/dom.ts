/** The element with this id, which the page is known to have. */
export const byId = <T extends HTMLElement = HTMLElement>(id: string) => document.getElementById(id) as T;

/** From here on the switches move: they do not when the page opens with them on. */
export const animateSwitches = () =>
  requestAnimationFrame(() => requestAnimationFrame(() => document.body.classList.add('live')));
