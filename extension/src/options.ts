// The extension's options page.

import { showOptionsPage } from './options-page';
import { askForSites, isAllowedOnSites } from './settings';

void showOptionsPage('extension', { isAllowedOnSites, askForSites });
chrome.storage.onChanged.addListener((changed) => {
  if (changed.off) {
    location.reload();
  }
});
