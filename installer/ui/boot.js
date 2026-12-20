// Before the first paint: the look the system is in, so the window never flashes the wrong one.
// The program's hello confirms it a moment later.
"use strict";
(function () {
  const q = new URLSearchParams(location.search);
  const theme = q.get("theme") || (matchMedia("(prefers-color-scheme: light)").matches ? "light" : "dark");
  document.documentElement.dataset.theme = theme;
})();
